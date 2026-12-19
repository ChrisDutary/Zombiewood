// Reproductor de los videos del juego en Linux: res/raw/*.mp4 con FFmpeg (libavformat/libavcodec, ver video.h).
// Mismo esquema que video.cpp (Media Foundation, Windows) y video_mac.mm (AVFoundation): un demuxer+decodificador para
// el video (H.264 -> RGBA con libswscale) y otro PROPIO para el audio (AAC -> PCM 16 bits estereo con libswresample,
// decodificado por delante), textura GLES escalada con letterbox en el framebuffer 0 y audio por un dispositivo SDL
// propio. El FFmpeg de los paquetes es una compilacion LGPL minima enlazada dinamicamente
// (tools/build-ffmpeg-linux.sh). Sin FFmpeg al configurar (ZW_HAVE_FFMPEG=0) los videos se saltan, como antes.
#include "frontend/video.h"

#include "core/log.h"

#if ZW_HAVE_FFMPEG

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <GLES3/gl3.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <format>
#include <string>
#include <thread>
#include <vector>

namespace zw::video {
namespace {
using Clock = std::chrono::steady_clock;

constexpr int kChannels = 2;

std::string AvErr(int e) {
  char buf[AV_ERROR_MAX_STRING_SIZE]{};
  av_strerror(e, buf, sizeof buf);
  return buf;
}

// Dibuja la textura del frame en el framebuffer 0 con letterbox (blit desde un FBO de lectura). Igual que en video.cpp.
struct GlTarget {
  GLuint tex = 0, fbo = 0;
  int w = 0, h = 0;
  GLint old_tex = 0, old_draw = 0, old_read = 0, old_unpack = 4;
  GLboolean scissor = GL_FALSE;
  GLboolean mask[4]{};
  GLfloat cc[4]{};
  GLint vp[4]{};

  void Save() {
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &old_tex);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &old_draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &old_read);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &old_unpack);
    scissor = glIsEnabled(GL_SCISSOR_TEST);
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, cc);
    glGetIntegerv(GL_VIEWPORT, vp);
  }
  void Restore() {
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(old_tex));
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(old_draw));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(old_read));
    glPixelStorei(GL_UNPACK_ALIGNMENT, old_unpack);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    glColorMask(mask[0], mask[1], mask[2], mask[3]);
    glClearColor(cc[0], cc[1], cc[2], cc[3]);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    if (fbo) glDeleteFramebuffers(1, &fbo);
    if (tex) glDeleteTextures(1, &tex);
  }
  void Upload(const std::uint8_t* rgba, int fw, int fh) {
    if (!tex) {
      glGenTextures(1, &tex);
      glGenFramebuffers(1, &fbo);
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (fw != w || fh != h) {
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, fw, fh, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      w = fw;
      h = fh;
      glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
      glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    } else {
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, fw, fh, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    }
  }
  void Draw(int dw, int dh, bool linear) {
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glViewport(0, 0, dw, dh);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!tex || !w || !h) return;
    const double sc = std::min(static_cast<double>(dw) / w, static_cast<double>(dh) / h);
    const int rw = static_cast<int>(w * sc + 0.5), rh = static_cast<int>(h * sc + 0.5);
    const int rx = (dw - rw) / 2, ry = (dh - rh) / 2;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    // La imagen va de arriba abajo: invertir Y en el blit.
    glBlitFramebuffer(0, 0, w, h, rx, ry + rh, rx + rw, ry, GL_COLOR_BUFFER_BIT, linear ? GL_LINEAR : GL_NEAREST);
  }
};

// Un fichero abierto con un solo stream seleccionado (video o audio) y su decodificador. Cada uno tiene su propio
// AVFormatContext: el audio se lee por delante sin depender del intercalado del fichero (como en Windows y macOS).
struct Decoder {
  AVFormatContext* fmt = nullptr;
  AVCodecContext* dec = nullptr;
  AVPacket* pkt = nullptr;
  AVFrame* frm = nullptr;
  int idx = -1;
  bool input_eof = false;

  ~Decoder() {
    av_frame_free(&frm);
    av_packet_free(&pkt);
    avcodec_free_context(&dec);
    if (fmt) avformat_close_input(&fmt);
  }

  bool Open(const std::filesystem::path& file, AVMediaType type, bool quiet) {
    const char* what = type == AVMEDIA_TYPE_VIDEO ? "video" : "audio";
    int r = avformat_open_input(&fmt, file.c_str(), nullptr, nullptr);
    if (r < 0) {
      if (!quiet) log::Warn("video: no se puede abrir {} ({})", file.string(), AvErr(r));
      return false;
    }
    if ((r = avformat_find_stream_info(fmt, nullptr)) < 0) {
      if (!quiet) log::Warn("video: {} ilegible ({})", file.string(), AvErr(r));
      return false;
    }
    const AVCodec* codec = nullptr;
    idx = av_find_best_stream(fmt, type, -1, -1, &codec, 0);
    if (idx < 0 || !codec) {
      if (!quiet) log::Warn("video: {} sin pista de {} decodificable ({})", file.string(), what, AvErr(idx));
      return false;
    }
    for (unsigned i = 0; i < fmt->nb_streams; ++i) {
      if (static_cast<int>(i) != idx) fmt->streams[i]->discard = AVDISCARD_ALL;
    }
    dec = avcodec_alloc_context3(codec);
    if (!dec || avcodec_parameters_to_context(dec, fmt->streams[idx]->codecpar) < 0) return false;
    if (type == AVMEDIA_TYPE_VIDEO) {
      dec->thread_count = 0;  // automatico (H.264 por hilos: los videos son 720p a 30 fps)
      dec->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
    }
    if ((r = avcodec_open2(dec, codec, nullptr)) < 0) {
      if (!quiet) log::Warn("video: no se puede abrir el decodificador {} ({})", codec->name, AvErr(r));
      return false;
    }
    pkt = av_packet_alloc();
    frm = av_frame_alloc();
    return pkt && frm;
  }

  // 1 = frame en `frm`; 0 = fin del stream; <0 = error.
  int Next() {
    while (true) {
      int r = avcodec_receive_frame(dec, frm);
      if (r == 0) return 1;
      if (r == AVERROR_EOF) return 0;
      if (r != AVERROR(EAGAIN)) return r;
      if (input_eof) return 0;
      r = av_read_frame(fmt, pkt);
      if (r < 0) {  // fin (o error de lectura): vaciar el decodificador
        avcodec_send_packet(dec, nullptr);
        input_eof = true;
        continue;
      }
      if (pkt->stream_index == idx) {
        r = avcodec_send_packet(dec, pkt);
        if (r < 0 && r != AVERROR(EAGAIN)) log::Debug("video: paquete descartado ({})", AvErr(r));
      }
      av_packet_unref(pkt);
    }
  }

  AVRational time_base() const { return fmt->streams[idx]->time_base; }
};

struct Frame {
  std::int64_t us = 0;  // tiempo de presentacion en microsegundos
  int w = 0, h = 0;
  std::vector<std::uint8_t> rgba;
};

}  // namespace

Result Play(const std::filesystem::path& file, const PlayParams& p) {
  const auto t0 = Clock::now();
  std::error_code ec;
  if (!std::filesystem::exists(file, ec)) {
    log::Warn("video: no existe {} (se salta)", file.string());
    return Result::Failed;
  }
  av_log_set_level(AV_LOG_ERROR);
  Decoder vd;
  if (!vd.Open(file, AVMEDIA_TYPE_VIDEO, false)) return Result::Failed;
  const int vw = vd.dec->width, vh = vd.dec->height;
  if (vw <= 0 || vh <= 0) {
    log::Warn("video: {} con tamano invalido {}x{}", file.string(), vw, vh);
    return Result::Failed;
  }

  // Audio (opcional) con un lector propio.
  Decoder ad;
  SwrContext* swr = nullptr;
  SDL_AudioDeviceID dev = 0;
  int a_rate = 44100;
  if (ad.Open(file, AVMEDIA_TYPE_AUDIO, true)) {
    a_rate = ad.dec->sample_rate > 0 ? ad.dec->sample_rate : 44100;
    AVChannelLayout out_layout = AV_CHANNEL_LAYOUT_STEREO;
    if (swr_alloc_set_opts2(&swr, &out_layout, AV_SAMPLE_FMT_S16, a_rate, &ad.dec->ch_layout, ad.dec->sample_fmt,
                            ad.dec->sample_rate, 0, nullptr) < 0 ||
        swr_init(swr) < 0) {
      log::Warn("video: no se puede convertir el audio de {} (video sin sonido)", file.filename().string());
      swr_free(&swr);
    } else {
      SDL_AudioSpec want{}, got{};
      want.freq = a_rate;
      want.format = AUDIO_S16SYS;
      want.channels = kChannels;
      want.samples = 2048;
      if (SDL_WasInit(SDL_INIT_AUDIO)) dev = SDL_OpenAudioDevice(nullptr, 0, &want, &got, 0);
      if (!dev) log::Warn("video: sin dispositivo de audio ({}), video sin sonido", SDL_GetError());
    }
  }
  log::Info("video: {} {}x{} ({}), audio {}", file.filename().string(), vw, vh, vd.dec->codec->name,
            dev ? std::format("{} Hz x{} ({})", a_rate, kChannels, ad.dec->codec->name) : std::string("no"));

  GlTarget gl;
  gl.Save();
  const float vol = std::clamp(p.volume, 0.0f, 1.0f);
  Result result = Result::Finished;
  bool video_eos = false, audio_eos = !dev, clock_started = false;
  Clock::time_point start;
  long long frames = 0, dropped = 0;
  int dw = 0, dh = 0;

  constexpr std::size_t kMaxFrames = 8;
  constexpr int kAudioAheadMs = 500, kPrerollMs = 250;
  std::deque<Frame> queue;
  int audio_dropouts = 0;
  bool audio_starved = false;
  std::vector<std::vector<std::uint8_t>> pool;  // buffers reutilizables (evita reservar 3 MB por frame)
  std::vector<std::uint8_t> abuf;
  const int bytes_per_ms = std::max(1, a_rate * kChannels * 2 / 1000);
  auto audio_ms = [&] { return dev ? static_cast<int>(SDL_GetQueuedAudioSize(dev)) / bytes_per_ms : 0; };

  SwsContext* sws = nullptr;
  int sws_fmt = -1, sws_cs = -1, sws_range = -1;
  const AVRational vtb = vd.time_base();
  std::int64_t last_us = -1;
  const std::int64_t frame_us = [&] {
    const AVRational fr = av_guess_frame_rate(vd.fmt, vd.fmt->streams[vd.idx], nullptr);
    return fr.num > 0 && fr.den > 0 ? av_rescale(1000000, fr.den, fr.num) : 33333;
  }();

  while (true) {
    if (p.should_skip && p.should_skip()) {
      result = Result::Skipped;
      break;
    }
    bool did_work = false;
    // 1a) Audio: mantener ~0.5 s decodificado por delante (lector independiente).
    while (!audio_eos && audio_ms() < kAudioAheadMs) {
      const int r = ad.Next();
      if (r <= 0) {
        if (r < 0) log::Warn("video: error decodificando el audio ({})", AvErr(r));
        audio_eos = true;
        break;
      }
      did_work = true;
      const int cap = swr_get_out_samples(swr, ad.frm->nb_samples);
      abuf.resize(static_cast<std::size_t>(std::max(cap, 0)) * kChannels * 2);
      std::uint8_t* out = abuf.data();
      const int n = swr_convert(swr, &out, cap, const_cast<const std::uint8_t**>(ad.frm->extended_data),
                                ad.frm->nb_samples);
      av_frame_unref(ad.frm);
      if (n <= 0) continue;
      const std::size_t len = static_cast<std::size_t>(n) * kChannels * 2;
      if (vol < 0.999f) {
        auto* s = reinterpret_cast<std::int16_t*>(abuf.data());
        for (std::size_t i = 0; i < len / 2; ++i) s[i] = static_cast<std::int16_t>(s[i] * vol);
      }
      SDL_QueueAudio(dev, abuf.data(), static_cast<Uint32>(len));
    }
    // 1b) Video: decodificar unos frames por delante; uno por vuelta, o los que hagan falta para alcanzar el reloj si
    // vamos tarde (los atrasados se descartan en el paso 3).
    while (!video_eos && queue.size() < kMaxFrames) {
      const int r = vd.Next();
      if (r < 0) {
        log::Warn("video: error decodificando el video ({})", AvErr(r));
        if (!frames && queue.empty()) result = Result::Failed;
        video_eos = true;
      } else if (r == 0) {
        video_eos = true;
      } else {
        did_work = true;
        AVFrame* in = vd.frm;
        // Matriz YUV -> RGB: BT.709 si el fichero lo dice (o no dice nada y es HD), si no BT.601; rango de TV salvo JPEG.
        const int cs = in->colorspace == AVCOL_SPC_BT709 || (in->colorspace == AVCOL_SPC_UNSPECIFIED && in->height > 576)
                           ? SWS_CS_ITU709
                           : SWS_CS_DEFAULT;
        const int range = in->color_range == AVCOL_RANGE_JPEG ? 1 : 0;
        sws = sws_getCachedContext(sws, in->width, in->height, static_cast<AVPixelFormat>(in->format), in->width,
                                   in->height, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (sws && (in->format != sws_fmt || cs != sws_cs || range != sws_range)) {
          const int* coef = sws_getCoefficients(cs);
          sws_setColorspaceDetails(sws, coef, range, coef, 1, 0, 1 << 16, 1 << 16);
          sws_fmt = in->format;
          sws_cs = cs;
          sws_range = range;
        }
        if (sws) {
          Frame f;
          std::int64_t pts = in->best_effort_timestamp;
          f.us = pts != AV_NOPTS_VALUE ? av_rescale_q(pts, vtb, AVRational{1, 1000000})
                                       : (last_us < 0 ? 0 : last_us + frame_us);
          last_us = f.us;
          f.w = in->width;
          f.h = in->height;
          if (!pool.empty()) {
            f.rgba = std::move(pool.back());
            pool.pop_back();
          }
          f.rgba.resize(static_cast<std::size_t>(f.w) * f.h * 4);
          std::uint8_t* dst[4] = {f.rgba.data(), nullptr, nullptr, nullptr};
          const int dst_stride[4] = {f.w * 4, 0, 0, 0};
          sws_scale(sws, in->data, in->linesize, 0, in->height, dst, dst_stride);
          queue.push_back(std::move(f));
        } else {
          log::Warn("video: formato de imagen no soportado ({})", in->format);
        }
        av_frame_unref(in);
      }
      if (!clock_started || queue.empty() || Clock::now() < start + std::chrono::microseconds(queue.back().us)) break;
    }
    // 2) Arrancar reloj y sonido cuando haya colchon de audio y al menos un frame (o no pueda haber mas).
    if (!clock_started && (!queue.empty() || video_eos) && (audio_eos || audio_ms() >= kPrerollMs)) {
      clock_started = true;
      start = Clock::now() - std::chrono::microseconds(queue.empty() ? 0 : queue.front().us);
      if (dev) SDL_PauseAudioDevice(dev, 0);
    }
    // 3) Presentar el frame que toque.
    if (clock_started && !queue.empty() && Clock::now() >= start + std::chrono::microseconds(queue.front().us)) {
      // Si vamos tarde (p. ej. el compositor de Wayland retiene el swap), descartar los frames cuyo sucesor ya toca:
      // asi la imagen no se queda atras del audio y el video dura lo que debe.
      const auto now = Clock::now();
      while (queue.size() > 1 && now >= start + std::chrono::microseconds(queue[1].us)) {
        pool.push_back(std::move(queue.front().rgba));
        queue.pop_front();
        ++dropped;
      }
      Frame& f = queue.front();
      SDL_GL_GetDrawableSize(p.window, &dw, &dh);
      gl.Upload(f.rgba.data(), f.w, f.h);
      gl.Draw(dw, dh, p.linear_filter);
      if (p.overlay) p.overlay(dw, dh);
      SDL_GL_SwapWindow(p.window);
      ++frames;
      pool.push_back(std::move(f.rgba));
      queue.pop_front();
      did_work = true;
    }
    // Diagnostico: el dispositivo se quedo sin audio antes de terminar el stream (= corte audible).
    if (clock_started && dev && !audio_eos) {
      const bool empty = SDL_GetQueuedAudioSize(dev) == 0;
      if (empty && !audio_starved) ++audio_dropouts;
      audio_starved = empty;
    }
    // 4) Fin: todo leido y todos los frames mostrados (el audio pendiente se drena abajo).
    if (video_eos && audio_eos && queue.empty()) break;
    if (!did_work) std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  sws_freeContext(sws);
  swr_free(&swr);
  // Dejar que termine el audio encolado (si no se salto).
  if (dev) {
    while (result == Result::Finished && SDL_GetQueuedAudioSize(dev) > 0) {
      if (p.should_skip && p.should_skip()) {
        result = Result::Skipped;
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    SDL_CloseAudioDevice(dev);
  }
  gl.Restore();
  const double secs = std::chrono::duration<double>(Clock::now() - t0).count();
  log::Info("video: {} {} ({} frames en {:.1f} s, {} descartados por ir tarde, {} cortes de audio)",
            file.filename().string(),
            result == Result::Finished ? "terminado" : result == Result::Skipped ? "saltado" : "fallo", frames, secs,
            dropped, audio_dropouts);
  return result;
}

}  // namespace zw::video

#else  // !ZW_HAVE_FFMPEG: compilado sin FFmpeg; los videos se saltan y el juego sigue como si hubieran terminado.

namespace zw::video {

Result Play(const std::filesystem::path& file, const PlayParams&) {
  static bool told = false;
  if (!told) {
    told = true;
    log::Warn("video: compilado sin FFmpeg (ver docs/BUILD.md, Linux); se saltan todos los videos");
  }
  log::Info("video: {} saltado (sin reproductor: compilado sin FFmpeg)", file.filename().string());
  return Result::Skipped;
}

}  // namespace zw::video

#endif
