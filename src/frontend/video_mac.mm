// Reproductor de los videos del juego en macOS: res/raw/*.mp4 con AVFoundation (ver video.h).
// Mismo esquema que video.cpp (Media Foundation, Windows): AVAssetReader con un lector para el video (H.264 -> BGRA) y
// otro PROPIO para el audio (AAC -> PCM 16 bits estereo 44.1 kHz, decodificado por delante), textura GLES (ANGLE)
// escalada con letterbox en el framebuffer 0 y audio por un dispositivo SDL propio. Compilado con ARC.
#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>

#include "frontend/video.h"

#include <GLES3/gl3.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <format>
#include <thread>
#include <vector>

#include "core/log.h"

namespace zw::video {
namespace {
using Clock = std::chrono::steady_clock;

constexpr int kRate = 44100, kChannels = 2;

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

struct Frame {
  std::int64_t us = 0;  // tiempo de presentacion en microsegundos
  int w = 0, h = 0;
  std::vector<std::uint8_t> rgba;
};

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"  // tracksWithMediaType: sincrono, suficiente para un .mp4 local
AVAssetTrack* FirstTrack(AVAsset* asset, AVMediaType type) {
  NSArray<AVAssetTrack*>* t = [asset tracksWithMediaType:type];
  return t.count ? t[0] : nil;
}
#pragma clang diagnostic pop

}  // namespace

Result Play(const std::filesystem::path& file, const PlayParams& p) {
  @autoreleasepool {
    const auto t0 = Clock::now();
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) {
      log::Warn("video: no existe {} (se salta)", file.string());
      return Result::Failed;
    }
    NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:file.c_str()]];
    AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];
    AVAssetTrack* vtrack = FirstTrack(asset, AVMediaTypeVideo);
    if (!vtrack) {
      log::Warn("video: {} sin pista de video (se salta)", file.string());
      return Result::Failed;
    }
    NSError* err = nil;
    AVAssetReader* rv = [AVAssetReader assetReaderWithAsset:asset error:&err];
    AVAssetReaderTrackOutput* ov = [AVAssetReaderTrackOutput
        assetReaderTrackOutputWithTrack:vtrack
                         outputSettings:@{(id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA)}];
    ov.alwaysCopiesSampleData = NO;
    if (!rv || ![rv canAddOutput:ov]) {
      log::Warn("video: no se puede leer {} ({})", file.string(), err ? err.localizedDescription.UTF8String : "?");
      return Result::Failed;
    }
    [rv addOutput:ov];
    if (![rv startReading]) {
      log::Warn("video: AVAssetReader no arranca para {} ({})", file.string(),
                rv.error ? rv.error.localizedDescription.UTF8String : "?");
      return Result::Failed;
    }

    // Audio (opcional) con un lector propio, como en Windows: se decodifica por delante sin depender del intercalado.
    AVAssetReader* ra = nil;
    AVAssetReaderTrackOutput* oa = nil;
    SDL_AudioDeviceID dev = 0;
    if (AVAssetTrack* atrack = FirstTrack(asset, AVMediaTypeAudio)) {
      ra = [AVAssetReader assetReaderWithAsset:asset error:&err];
      NSDictionary* pcm = @{
        AVFormatIDKey : @(kAudioFormatLinearPCM),
        AVSampleRateKey : @(kRate),
        AVNumberOfChannelsKey : @(kChannels),
        AVLinearPCMBitDepthKey : @16,
        AVLinearPCMIsFloatKey : @NO,
        AVLinearPCMIsBigEndianKey : @NO,
        AVLinearPCMIsNonInterleaved : @NO,
      };
      oa = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:atrack outputSettings:pcm];
      if (ra && [ra canAddOutput:oa]) {
        [ra addOutput:oa];
        if (![ra startReading]) ra = nil;
      } else {
        ra = nil;
      }
      if (ra) {
        SDL_AudioSpec want{}, got{};
        want.freq = kRate;
        want.format = AUDIO_S16SYS;
        want.channels = kChannels;
        want.samples = 2048;
        if (SDL_WasInit(SDL_INIT_AUDIO)) dev = SDL_OpenAudioDevice(nullptr, 0, &want, &got, 0);
        if (!dev) log::Warn("video: sin dispositivo de audio ({}), video sin sonido", SDL_GetError());
      }
    }
    const CGSize ns = vtrack.naturalSize;
    log::Info("video: {} {}x{}, audio {}", file.filename().string(), static_cast<int>(ns.width), static_cast<int>(ns.height),
              ra ? std::format("{} Hz x{}", kRate, kChannels) : std::string("no"));

    GlTarget gl;
    gl.Save();
    const float vol = std::clamp(p.volume, 0.0f, 1.0f);
    Result result = Result::Finished;
    bool video_eos = false, audio_eos = !ra || !dev, clock_started = false;
    Clock::time_point start;
    long long frames = 0;
    int dw = 0, dh = 0;

    constexpr std::size_t kMaxFrames = 8;
    constexpr int kAudioAheadMs = 500, kPrerollMs = 250;
    std::deque<Frame> queue;
    int audio_dropouts = 0;
    bool audio_starved = false;
    std::vector<std::vector<std::uint8_t>> pool;
    std::vector<std::uint8_t> abuf;
    constexpr int bytes_per_ms = kRate * kChannels * 2 / 1000;
    auto audio_ms = [&] { return dev ? static_cast<int>(SDL_GetQueuedAudioSize(dev)) / bytes_per_ms : 0; };

    while (true) {
      if (p.should_skip && p.should_skip()) {
        result = Result::Skipped;
        break;
      }
      bool did_work = false;
      // 1a) Audio: mantener ~0.5 s decodificado por delante.
      while (!audio_eos && audio_ms() < kAudioAheadMs) {
        @autoreleasepool {
          CMSampleBufferRef sb = [oa copyNextSampleBuffer];
          if (!sb) {
            audio_eos = true;
            break;
          }
          did_work = true;
          if (CMBlockBufferRef bb = CMSampleBufferGetDataBuffer(sb)) {
            const std::size_t len = CMBlockBufferGetDataLength(bb);
            abuf.resize(len);
            if (len && CMBlockBufferCopyDataBytes(bb, 0, len, abuf.data()) == kCMBlockBufferNoErr) {
              if (vol < 0.999f) {
                auto* s = reinterpret_cast<std::int16_t*>(abuf.data());
                for (std::size_t i = 0; i < len / 2; ++i) s[i] = static_cast<std::int16_t>(s[i] * vol);
              }
              SDL_QueueAudio(dev, abuf.data(), static_cast<Uint32>(len));
            }
          }
          CFRelease(sb);
        }
      }
      // 1b) Video: decodificar unos frames por delante.
      if (!video_eos && queue.size() < kMaxFrames) {
        @autoreleasepool {
          CMSampleBufferRef sb = [ov copyNextSampleBuffer];
          if (!sb) {
            if (rv.status == AVAssetReaderStatusFailed) {
              log::Warn("video: error de lectura ({})", rv.error ? rv.error.localizedDescription.UTF8String : "?");
              if (!frames && queue.empty()) result = Result::Failed;
            }
            video_eos = true;
          } else {
            did_work = true;
            CVImageBufferRef img = CMSampleBufferGetImageBuffer(sb);
            if (img && CVPixelBufferLockBaseAddress(img, kCVPixelBufferLock_ReadOnly) == kCVReturnSuccess) {
              const int fw = static_cast<int>(CVPixelBufferGetWidth(img)), fh = static_cast<int>(CVPixelBufferGetHeight(img));
              const std::size_t stride = CVPixelBufferGetBytesPerRow(img);
              const auto* base = static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddress(img));
              Frame f;
              f.us = static_cast<std::int64_t>(CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(sb)) * 1e6);
              f.w = fw;
              f.h = fh;
              if (!pool.empty()) {
                f.rgba = std::move(pool.back());
                pool.pop_back();
              }
              f.rgba.resize(static_cast<std::size_t>(fw) * fh * 4);
              for (int y = 0; base && y < fh; ++y) {  // BGRA -> RGBA
                const std::uint8_t* src = base + static_cast<std::size_t>(y) * stride;
                std::uint8_t* dst = &f.rgba[static_cast<std::size_t>(y) * fw * 4];
                for (int x = 0; x < fw; ++x, src += 4, dst += 4) {
                  dst[0] = src[2];
                  dst[1] = src[1];
                  dst[2] = src[0];
                  dst[3] = 255;
                }
              }
              CVPixelBufferUnlockBaseAddress(img, kCVPixelBufferLock_ReadOnly);
              queue.push_back(std::move(f));
            }
            CFRelease(sb);
          }
        }
      }
      // 2) Arrancar reloj y sonido cuando haya colchon de audio y al menos un frame (o no pueda haber mas).
      if (!clock_started && (!queue.empty() || video_eos) && (audio_eos || audio_ms() >= kPrerollMs)) {
        clock_started = true;
        start = Clock::now() - std::chrono::microseconds(queue.empty() ? 0 : queue.front().us);
        if (dev) SDL_PauseAudioDevice(dev, 0);
      }
      // 3) Presentar el frame que toque.
      if (clock_started && !queue.empty() && Clock::now() >= start + std::chrono::microseconds(queue.front().us)) {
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
      if (clock_started && dev && !audio_eos) {
        const bool empty = SDL_GetQueuedAudioSize(dev) == 0;
        if (empty && !audio_starved) ++audio_dropouts;
        audio_starved = empty;
      }
      // 4) Fin: todo leido y todos los frames mostrados (el audio pendiente se drena abajo).
      if (video_eos && audio_eos && queue.empty()) break;
      if (!did_work) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    [rv cancelReading];
    if (ra) [ra cancelReading];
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
    log::Info("video: {} {} ({} frames en {:.1f} s, {} cortes de audio)", file.filename().string(),
              result == Result::Finished ? "terminado" : result == Result::Skipped ? "saltado" : "fallo", frames, secs,
              audio_dropouts);
    return result;
  }
}

}  // namespace zw::video
