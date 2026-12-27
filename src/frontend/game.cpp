// Integracion (T8). Hilos, como en Android (ANALYSIS §4):
//   - hilo UI  = hilo principal: SDL (ventana + eventos) y los pasos 0-7 del arranque (JNI_OnLoad, GL2JNILib.init,
//     Game.nativeInit...). Despues solo traduce eventos SDL a una cola.
//   - hilo GL  = hilo del juego: tiene el contexto GLES, ejecuta los pasos 8-13 y el bucle step() + swap.
//     El input se inyecta entre frames desde este hilo (recomendacion de ANALYSIS §10).
// El juego dibuja en un FBO de resolucion interna (el "framebuffer 0" del guest, ver gles::SetDefaultFramebuffer)
// que se escala a la ventana conservando el aspecto.
#include "frontend/game.h"

#include <GLES3/gl3.h>
#include <SDL.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "core/clock.h"
#include "core/config.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/platform.h"
#include "cpu/cpu.h"
#include "cpu/hle.h"
#include "frontend/cursor.h"
#include "frontend/hud.h"
#include "frontend/i18n.h"
#include "frontend/input.h"
#include "frontend/update_check.h"
#include "frontend/menu.h"
#include "frontend/online_ui.h"
#include "frontend/pad_nav.h"
#include "frontend/platform.h"
#include "frontend/png.h"
#include "frontend/saves.h"
#include "frontend/settings.h"
#include "frontend/setup.h"
#include "frontend/video.h"
#include "frontend/window.h"
#include "hle/audio/audio_hle.h"
#include "hle/audio/audio_track.h"
#include "hle/gles/gles.h"
#include "hle/libc/libc.h"
#include "jni/jni.h"
#include "loader/loader.h"

namespace zw {
namespace {
using Clock = std::chrono::steady_clock;

// ---------------------------------------------------------------------------------- eventos UI -> GL
struct Ev {
  enum Type { Key, PadButton, PadAxis, MouseButton, MouseMove, Finger, Drawable, Pause, Resume, Shot, Quit, ToggleMenu, Fullscreen, Sdl } type;
  int a = 0, b = 0, c = 0, d = 0;
  float f = 0;
  SDL_Event raw{};  // evento SDL original (para ImGui); raw.type == 0 si no hay
};
enum UserCode { kUserMinimize = 1, kUserDone = 2, kUserFullscreen = 3, kUserCursor = 4 };

struct Shared {
  std::mutex mu;
  std::vector<Ev> queue;
  std::atomic<bool> done{false};
  std::atomic<int> rc{0};
  std::atomic<float> fps{0}, step_ms{0};
  void Push(const Ev& e) {
    std::lock_guard lk(mu);
    queue.push_back(e);
  }
};
Shared g_sh;
Uint32 g_user_event = 0;

void PostUser(int code, int data = 0) {
  SDL_Event e{};
  e.type = g_user_event;
  e.user.code = code;
  e.user.data1 = reinterpret_cast<void*>(static_cast<std::intptr_t>(data));
  SDL_PushEvent(&e);
}

// Estadisticas de audio para el log (bytes PCM entregados por Vox y pico de amplitud).
std::atomic<std::uint64_t> g_audio_bytes{0};
std::atomic<int> g_audio_peak{0};
std::FILE* g_audio_dump = nullptr;  // ZW_AUDIO_DUMP=<fichero>: PCM crudo que Vox escribe en AudioTrack (diagnostico)

// T6 -> T7: android.media.AudioTrack sobre SDL.
struct SdlTrack final : jni::AudioTrackBackend {
  audio::Track t;
  bool pcm16;
  SdlTrack(int s, int r, int c, int e, int b, int m) : t(s, r, c, e, b, m), pcm16(e == audio::kEncodingPcm16) {
    log::Info("audio: pista {} Hz, {} canales, {} -> {}", r, c == audio::kChannelOutStereo ? 2 : 1, pcm16 ? "PCM16" : "PCM8",
              t.has_device() ? "dispositivo SDL" : "SIN dispositivo (se descarta a tiempo real)");
  }
  void Play() override { t.play(); }
  void Pause() override { t.pause(); }
  void Stop() override { t.stop(); }
  void Release() override { t.release(); }
  int Write(const void* p, int n) override {
    if (pcm16 && n > 1) {
      const auto* smp = static_cast<const std::int16_t*>(p);
      int peak = g_audio_peak.load(std::memory_order_relaxed);
      for (int i = 0; i < n / 2; i += 8) peak = std::max(peak, std::abs(static_cast<int>(smp[i])));
      g_audio_peak.store(peak, std::memory_order_relaxed);
    }
    g_audio_bytes += static_cast<std::uint64_t>(n > 0 ? n : 0);
    if (g_audio_dump && n > 0) std::fwrite(p, 1, static_cast<std::size_t>(n), g_audio_dump);
    return t.write(p, n);
  }
  int PlayState() const override { return t.play_state(); }
};

// ---------------------------------------------------------------------------------- hilo GL
class GlThread {
 public:
  GlThread(const Settings& s, const GameOptions& opt, Window& win, saves::Backup* backup)
      : s_(s), opt_(opt), win_(win), backup_(backup) {}

  void Run() {
    int rc = 0;
    try {
      Init();
      Loop();
    } catch (const GuestFault& f) {
      log::Error("fallo del guest en el hilo GL:\n{}", f.what());
      rc = 70;
    } catch (const GuestExit& e) {
      log::Info("el juego termino (exit {})", e.code);
      rc = e.code;
    } catch (const std::exception& e) {
      log::Error("error en el hilo GL: {}", e.what());
      rc = 1;
    }
    hle::gles::SetDefaultFramebuffer(0);
    menu_.Shutdown();
    SDL_GL_MakeCurrent(win_.sdl(), nullptr);
    g_sh.rc = rc;
    g_sh.done = true;
    PostUser(kUserDone);
  }

 private:
  // ---- framebuffer interno ----
  void AllocFboStorage(int w, int h) {
    GLint old_tex = 0, old_rb = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &old_tex);
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &old_rb);
    glBindTexture(GL_TEXTURE_2D, tex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindRenderbuffer(GL_RENDERBUFFER, rbo_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(old_tex));
    glBindRenderbuffer(GL_RENDERBUFFER, static_cast<GLuint>(old_rb));
    iw_ = w;
    ih_ = h;
  }

  void CreateFbo() {
    int major = 0;
    if (const char* v = reinterpret_cast<const char*>(glGetString(GL_VERSION))) std::sscanf(v, "OpenGL ES %d", &major);
    if (major < 3) {
      // Sin ES3 no hay glBlitFramebuffer: el juego dibuja directamente en la ventana.
      log::Warn("contexto GLES {} < 3: sin framebuffer interno (resolucion interna = ventana)", major);
      direct_ = true;
      iw_ = dw_;
      ih_ = dh_;
      return;
    }
    glGenTextures(1, &tex_);
    glGenRenderbuffers(1, &rbo_);
    glGenFramebuffers(1, &fbo_);
    AllocFboStorage(iw_, ih_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex_, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rbo_);
    const GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE) {
      log::Error("FBO interno incompleto (0x{:x}): se dibuja directamente en la ventana", st);
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      direct_ = true;
      iw_ = dw_;
      ih_ = dh_;
      return;
    }
    hle::gles::SetDefaultFramebuffer(fbo_);
    glViewport(0, 0, iw_, ih_);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
  }

  void UpdateRect() {
    if (direct_) {
      rx_ = ry_ = 0;
      rw_ = dw_;
      rh_ = dh_;
      return;
    }
    const double sc = std::min(static_cast<double>(dw_) / iw_, static_cast<double>(dh_) / ih_);
    rw_ = std::max(1, static_cast<int>(iw_ * sc + 0.5));
    rh_ = std::max(1, static_cast<int>(ih_ * sc + 0.5));
    rx_ = (dw_ - rw_) / 2;
    ry_ = (dh_ - rh_) / 2;
  }

  // Copia el FBO interno a la ventana (letterbox) y presenta. Solo toca estado GL que restaura.
  void Present() {
    if (skip_present_) {  // issue #19: frame con un boton oculto para medirlo; la ventana sigue con el anterior
      skip_present_ = false;
      return;
    }
    if (!direct_) {
      GLint draw_fb = 0, read_fb = 0;
      glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_fb);
      glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fb);
      const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
      GLboolean mask[4];
      GLfloat cc[4];
      glGetBooleanv(GL_COLOR_WRITEMASK, mask);
      glGetFloatv(GL_COLOR_CLEAR_VALUE, cc);
      glDisable(GL_SCISSOR_TEST);
      glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
      glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
      glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo_);
      glClearColor(0, 0, 0, 1);
      glClear(GL_COLOR_BUFFER_BIT);
      glBlitFramebuffer(0, 0, iw_, ih_, rx_, ry_, rx_ + rw_, ry_ + rh_, GL_COLOR_BUFFER_BIT,
                        s_.linear_filter ? GL_LINEAR : GL_NEAREST);
      DrawMenu();
      win_.SwapBuffers();
      glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(draw_fb));
      glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read_fb));
      glColorMask(mask[0], mask[1], mask[2], mask[3]);
      glClearColor(cc[0], cc[1], cc[2], cc[3]);
      if (scissor) glEnable(GL_SCISSOR_TEST);
    } else {
      DrawMenu();
      win_.SwapBuffers();
    }
  }

  void DrawMenu() {
    DrawMenuOnly();
    for (const auto& n : window_shots_) WindowShot(n);
    window_shots_.clear();
  }

  void WindowShot(const std::string& name) {
    std::error_code ec;
    std::filesystem::create_directories(s_.screens_dir, ec);
    std::vector<std::uint8_t> px(static_cast<std::size_t>(dw_) * dh_ * 4);
    GLint read_fb = 0, pack = 4;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fb);
    glGetIntegerv(GL_PACK_ALIGNMENT, &pack);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, dw_, dh_, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glPixelStorei(GL_PACK_ALIGNMENT, pack);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read_fb));
    const auto path = s_.screens_dir / (name + ".png");
    if (WritePngRgba(path, px.data(), dw_, dh_, true)) log::Info("captura de ventana: {}", path.string());
  }

  // v0.3.0: sticks tactiles (ocultar/mostrar) y ayudas de botones, segun el estado del juego (hud.h).
  void UpdateHud() {
    pad_nav::SyncViewport(iw_, ih_);  // issue #19: tras cambiar la resolucion interna en marcha
    const hud::GameState gs = hud::Read();
    if (gs.level != last_raw_[0] || gs.loaded != last_raw_[1] || gs.pause_flag != last_raw_[2]) {
      log::Info("hud: estado del juego level=0x{:08x} cargado={} pausa={}", gs.level, gs.loaded, gs.pause_flag);
      last_raw_[0] = gs.level;
      last_raw_[1] = gs.loaded;
      last_raw_[2] = gs.pause_flag;
    }
    if (const hud::DailyBonus db = hud::ReadDailyBonus();
        db.valid && (db.claim != last_daily_[0] || db.start != last_daily_[1] || db.day != last_daily_[2])) {
      log::Info("daily pot: giro={} inicio={} dia={} (DAY {})", db.claim, db.start, db.day, db.day + 1);
      last_daily_[0] = db.claim;
      last_daily_[1] = db.start;
      last_daily_[2] = db.day;
    }
    if (gs.in_level) {
      const bool hide = s_.hud_sticks == "hide" ||
                        (s_.hud_sticks == "auto" && mapper_.last_device() != input::Mapper::Device::Mouse);
      // Al entrar en una escena el HUD Flash se recrea: reaplicar al entrar, al cambiar y cada
      // 0,5 s (tiempo real, no frames: tras la intro de la escena el HUD vuelve a mostrarlos y a 20 fps se notaba).
      // Issue #19: los 3 s siguientes a entrar, pausar o salir de la pausa, en cada frame: el HUD los vuelve a mostrar
      // al arrancar la escena y entre dos reaplicaciones se veian un momento.
      const auto now = Clock::now();
      if (!was_in_level_ || gs.pause_flag != sticks_pause_) sticks_burst_until_ = now + std::chrono::seconds(3);
      sticks_pause_ = gs.pause_flag;
      if (!was_in_level_ || hide != sticks_hidden_ || now < sticks_burst_until_ ||
          now - sticks_applied_ > std::chrono::milliseconds(500)) {
        jni::call_native("Game_nativeXperiaToggleJoysticks", hide ? kSticksHidden : kSticksVisible);
        if (!was_in_level_ || hide != sticks_hidden_) log::Info("hud: sticks tactiles {}", hide ? "ocultos" : "visibles");
        sticks_hidden_ = hide;
        sticks_applied_ = now;
      }
    }
    if (gs.in_level != was_in_level_) log::Info("hud: {} escena", gs.in_level ? "dentro de" : "fuera de");
    if (gs.state != last_state_) {
      log::Info("hud: estado {}", gs.state.empty() ? "?" : gs.state);
      last_state_ = gs.state;
    }
    was_in_level_ = gs.in_level;

    std::vector<ButtonHint> hints;
    // Solo jugando: no en los resultados (la escena sigue cargada) ni con un popup encima (revivir).
    const bool playing = (gs.state.empty() || gs.state == "GSLevel") && !ib_menu(pad_nav::InputBehavior());
    // Issue #19: los botones de escena (poderes, tienda, recargar) solo jugando: en menus y en pausa B sigue siendo Atras.
    mapper_.SetPlaying(gs.in_level && !gs.paused && !paused_ && playing);
    if (s_.button_hints && gs.in_level && !gs.paused && !paused_ && playing) {
      const bool pad = mapper_.last_device() == input::Mapper::Device::Gamepad;
      const bool ps = pad && PlayStationConnected();
      const float off = 0.075f * rh_;  // la insignia va junto al boton, hacia el centro de la pantalla, sin taparlo
      for (const auto& src : mapper_.HintSources()) {
        if (src.name == "aceptar") continue;  // solo aparece en dialogos
        if (!HintUseful(src, gs)) continue;
        ButtonHint h;
        h.x = rx_ + src.x * rw_ + (src.x < 0.5f ? off : -off);
        h.y = ry_ + src.y * rh_ + (src.y < 0.5f ? off : -off);
        if (pad) {
          if (src.pad < 0) continue;
          SetPadGlyph(h, static_cast<SDL_GameControllerButton>(src.pad), ps);
        } else {
          if (src.key < 0) continue;
          h.glyph = ButtonHint::Key;
          h.text = SDL_GetScancodeName(static_cast<SDL_Scancode>(src.key));
        }
        hints.push_back(std::move(h));
      }
    }
    menu_.SetHints(std::move(hints));
    UpdateNav(gs);
  }

  // Issue #19: la ayuda de un boton solo se ve si ahora hace algo. "arma": el juego rota entre las armas cargadas
  // (CWeaponManager::CycleToNextWeapon, vector en +0x1c/+0x20) y en una escena normal solo carga la equipada. Los que
  // tocan un icono del HUD: si hay un boton del juego debajo (se mira 4 veces por segundo).
  bool HintUseful(const input::Mapper::HintSource& src, const hud::GameState& gs) {
    if (src.name == "arma") return WeaponCount(gs) > 1;
    if (src.name != "botiquin" && src.name != "tienda" && src.name.rfind("poder", 0) != 0) return true;
    auto& st = hint_seen_[src.name];
    const auto now = Clock::now();
    if (now >= st.next) {
      float alpha = 0;
      const std::string path = HudButtonAt(src.x, src.y, &alpha);
      // menu_Hud.GetHit: el destello rojo al recibir un golpe tapa el HUD un momento; se queda como estaba.
      const bool flash = path.find("GetHit") != std::string::npos;
      const bool there = !pad_nav::Ready() || (flash ? st.there : !path.empty() && alpha > 0.1f &&
                                                                            path.find("tutorial") == std::string::npos);
      if (there != st.there || st.next == Clock::time_point{})
        log::Info("ayuda {}: {} ({} alfa {:.2f})", src.name, there ? "visible" : "oculta", path.empty() ? "-" : path, alpha);
      st = {there, now + std::chrono::milliseconds(250)};
    }
    return st.there;
  }

  // Armas entre las que puede cambiar el jugador (CLevel+0x2ac CPlayer*, +0x9c CWeaponManager*), 0 si no se sabe.
  int WeaponCount(const hud::GameState& gs) {
    int n = 0;
    if (gs.level && GuestMemory::IsMapped(gs.level + 0x2ac, 4)) {
      const std::uint32_t player = mem::R32(gs.level + 0x2ac);
      const std::uint32_t mgr = player && GuestMemory::IsMapped(player + 0x9c, 4) ? mem::R32(player + 0x9c) : 0;
      if (mgr && GuestMemory::IsMapped(mgr + 0x1c, 8)) {
        const std::uint32_t begin = mem::R32(mgr + 0x1c), end = mem::R32(mgr + 0x20);
        if (begin && end > begin && end - begin <= 4 * 256) n = static_cast<int>((end - begin) / 4);
      }
    }
    if (n != weapon_count_) log::Info("hud: armas del jugador en la escena: {}", n);
    return weapon_count_ = n;
  }

  // Ruta del boton del HUD bajo (x, y) (0..1), o vacia: ni nada ni los sticks tactiles invisibles.
  std::string HudButtonAt(float x, float y, float* alpha = nullptr) const {
    const std::uint32_t ch = pad_nav::HitTest(x * static_cast<float>(iw_), y * static_cast<float>(ih_));
    std::string path = ch ? pad_nav::PathOf(ch) : std::string();
    if (alpha) *alpha = pad_nav::AlphaOf(ch);
    for (const char* stick : {"stick_bg", "myTrigger", "myJoystick"})
      if (path.find(stick) != std::string::npos) return {};
    return path;
  }

  static void SetPadGlyph(ButtonHint& h, SDL_GameControllerButton b, bool ps) {
    if (ps && b == SDL_CONTROLLER_BUTTON_A) h.glyph = ButtonHint::PsCross;
    else if (ps && b == SDL_CONTROLLER_BUTTON_B) h.glyph = ButtonHint::PsCircle;
    else if (ps && b == SDL_CONTROLLER_BUTTON_X) h.glyph = ButtonHint::PsSquare;
    else if (ps && b == SDL_CONTROLLER_BUTTON_Y) h.glyph = ButtonHint::PsTriangle;
    else if (ps && b == SDL_CONTROLLER_BUTTON_BACK && !OldPlayStationConnected()) h.glyph = ButtonHint::PsCreate;
    else {
      h.glyph = ButtonHint::PadText;
      h.text = PadButtonText(b, ps);
    }
  }

  // ---- issue #19: botones de escena del mando ----
  // La puerta: "aceptar" y los botones de escena tocan su sitio solo si ahi hay un boton del juego. Sin eso, A en plena
  // escena tocaba el stick de apuntar (el ">>" de la intro esta en el mismo sitio) y el personaje disparaba hacia abajo,
  // y un poder sin icono tocaria el suelo. Recargar llama a CPlayer::Reload, como el manejador de GSLevel.
  void InitSceneButtons() {
    reload_fn_ = loader::FindSymbol("_ZN7CPlayer6ReloadEv");
    mapper_.SetButtonGate([this](const std::string& name, float x, float y) {
      if (x < 0 || !pad_nav::Ready()) return true;
      // "aceptar" fuera de la escena (menus, dialogos de toca-para-seguir) no se toca: alli debe pulsar siempre.
      if (name == "aceptar" ? !mapper_.playing() : (name.rfind("poder", 0) != 0 && name != "tienda")) return true;
      const std::string path = HudButtonAt(x, y);
      const bool ok = !path.empty();
      log::Info("boton {}: {} ({})", name, ok ? "pulsa" : "nada debajo", path.empty() ? "-" : path);
      return ok;
    });
    mapper_.SetActionHandler([this](const std::string& action) {
      if (action != "reload") return;
      const hud::GameState gs = hud::Read();
      if (!reload_fn_ || !gs.in_level || !gs.level || !GuestMemory::IsMapped(gs.level + 0x2ac, 4)) return;
      const std::uint32_t player = mem::R32(gs.level + 0x2ac);  // CLevel+0x2ac: CPlayer* (GSLevel lo lee ahi)
      if (!player || !GuestMemory::IsMapped(player + 0x9c, 4)) return;
      try {
        call_guest<void>(reload_fn_, player);
        log::Info("recargar: CPlayer::Reload");
      } catch (const GuestFault& f) {
        log::Warn("recargar: fallo del guest: {}", f.what());
      }
    });
  }

  // ---- issue #11: navegacion de los menus del juego con el mando ----
  // Fuera de escena (o en su menu de pausa) la cruceta / el stick izquierdo mueven un foco entre los botones que el
  // motor Flash del juego encuentra en pantalla (pad_nav), y Aceptar toca el boton enfocado. Solo se sondea mientras
  // el foco se ve (el mando fue lo ultimo que se uso).
  static bool ib_menu(int ib) { return ib > 0; }

  void UpdateNav(const hud::GameState& gs) {

    // Fuera de escena (level == 0; mientras carga una, no), en su menu de pausa, o con la escena cargada pero en otro
    // estado que no es jugar: resultados (GSLevelResult), subida de nivel (GSLevelUp)... (bug de la primera prueba).
    if (const int ib = pad_nav::InputBehavior(); ib != last_input_behavior_) {
      log::Info("nav: input behavior de Flash {} (estado {})", ib, gs.state);
      last_input_behavior_ = ib;
    }
    // Dentro de GSLevel, el input behavior de Flash es 0 mientras se juega y 32 con un menu encima (pausa, y los
    // popups de la escena que llaman a FlashManager::SetInputBehaviour: revivir...). GSLoading no tiene botones.
    const bool loading = gs.state == "GSLoading";
    const bool other_state = !gs.state.empty() && gs.state != "GSLevel" && !loading;
    const bool level_menu = gs.state == "GSLevel" && ib_menu(pad_nav::InputBehavior());
    const bool mode = s_.menu_nav && gs.valid && !loading && (gs.level == 0 || gs.paused || other_state || level_menu) &&
                      !menu_.bar_visible() && pad_nav::Ready();
    mapper_.SetNavMode(mode);
    const bool show = mode && mapper_.nav_input_last();
    if (!show) {
      if (nav_visible_) {
        nav_scan_.Reset();
        nav_targets_.clear();
        nav_lists_.clear();
        nav_scroll_.active = false;
        nav_settle_ = 0;
        nav_focus_ = -1;
        nav_visible_ = false;
        ResetNavShape();
        pad_nav::FocusOut(nav_gfocus_);
        menu_.SetNavHighlight({});
      }
      return;
    }
    nav_visible_ = true;
    const int step = std::max(16, ih_ / 30);
    const int rows = std::max(1, (ih_ / step + 7) / 8);  // una pasada cada ~8 frames (~5 ms por frame a 720p)
    if (nav_settle_ > 0) {
      --nav_settle_;
      nav_scan_.Reset();
    } else if (!nav_gesture_.empty() && nav_scroll_.active) {
      nav_scan_.Reset();  // la lista se esta moviendo
    } else if (nav_scan_.Step(iw_, ih_, step, rows)) {
      auto before = std::exchange(nav_targets_, nav_scan_.result());
      nav_lists_ = nav_scan_.lists();
      if (nav_scroll_.active) {
        // Tras desplazar una lista: entrar por el lado por el que llega lo nuevo, en la misma fila (list = 0: tras
        // cambiar de seccion, cualquier lista).
        nav_scroll_.active = false;
        std::vector<nav::Box> boxes;
        std::vector<int> idx;
        for (std::size_t i = 0; i < nav_targets_.size(); ++i)
          if (nav_targets_[i].list && (nav_targets_[i].list == nav_scroll_.list || !nav_scroll_.list)) {
            const auto& t = nav_targets_[i];
            boxes.push_back({t.x0, t.y0, t.x1, t.y1});
            idx.push_back(static_cast<int>(i));
          }
        const int n = nav::ListEntry(boxes, nav_scroll_.dir, nav_scroll_.x, nav_scroll_.y);
        if (n >= 0) {
          SetNavFocus(idx[static_cast<std::size_t>(n)]);
          nav_focus_auto_ = false;
        } else {
          RefreshNavFocus(before);
        }
      } else {
        RefreshNavFocus(before);
      }
    }

    NavHighlight hl;
    if (nav_focus_ < 0 || nav_scroll_.active) pad_nav::FocusOut(nav_gfocus_);
    if (nav_focus_ >= 0 && !nav_scroll_.active) {
      const auto& t = nav_targets_[static_cast<std::size_t>(nav_focus_)];
      const float sx = static_cast<float>(rw_) / iw_, sy = static_cast<float>(rh_) / ih_;
      // Issue #19: el boton enfocado muestra su propio estado de seleccion (la etiqueta focus_in de su clip: el mismo
      // aspecto que al pulsarlo) si oscurece, o el mismo oscurecido en su color; si nada va, la forma oscurecida del port.
      const bool native = t.kind != pad_nav::Target::Kind::List && pad_nav::FocusIn(nav_gfocus_, t.ch);
      if (native) pad_nav::FocusKeep(nav_gfocus_);
      else if (t.kind == pad_nav::Target::Kind::List) pad_nav::FocusOut(nav_gfocus_);
      if (t.ch != nav_gfocus_logged_) {
        log::Info("nav: foco en {}: {}", t.path,
                  !native ? std::string("resaltado del port")
                  : nav_gfocus_.tinted ? std::string("oscurecido de focus_in en su CxForm")
                                       : "focus_in del juego (" + nav_gfocus_.path + ")");
        nav_gfocus_logged_ = t.ch;
      }
      hl.box = !native;
      hl.visible = native || UpdateNavShape(t);
      hl.x0 = rx_ + t.x0 * sx;
      hl.y0 = ry_ + t.y0 * sy;
      hl.x1 = rx_ + t.x1 * sx;
      hl.y1 = ry_ + t.y1 * sy;
      if (!native && nav_outline_ch_ == t.ch)
        for (const auto& loop : nav_outline_) {
          auto& o = hl.outline.emplace_back();
          for (const auto& p : loop) o.emplace_back(rx_ + p.x * sx, ry_ + p.y * sy);
        }
      const bool ps = PlayStationConnected();
      auto add = [&](int button, const char* text) {
        if (button < 0) return;
        ButtonHint g;
        SetPadGlyph(g, static_cast<SDL_GameControllerButton>(button), ps);
        hl.legend.emplace_back(std::move(g), text);
      };
      if (t.kind == pad_nav::Target::Kind::Button) add(mapper_.NavPadButton("confirm"), T("Aceptar"));
      add(mapper_.AndroidKeyPadButton(4), T("Atras"));
      if (int sel = -1; !nav::TabGroup(NavTabItems(), sel).empty()) {
        add(mapper_.NavPadButton("tab_prev"), "");
        add(mapper_.NavPadButton("tab_next"), T("Seccion"));
      }
    }
    menu_.SetNavHighlight(std::move(hl));
  }

  // Issue #19: contorno del boton enfocado en vez de su caja. Dos pasos: (1) pad_nav::ShapeScanner, unos frames, da la
  // forma de sus dibujos o de su area de toque; (2) se mide lo que de verdad dibuja: la imagen de este frame contra la
  // del siguiente con el boton oculto (Character+0x9f solo durante ese step, y ese frame no se presenta: la
  // ventana repite el anterior), limitado a la forma de (1) para no coger lo que se anima alrededor. Sirve para los
  // botones cuya area de toque es mucho mayor que el dibujo (la tienda, los "+" de la barra). Se rehace al cambiar el
  // foco o la caja. false hasta tener la forma de un boton nuevo (~6 frames): asi no se ve antes el rectangulo grande.
  bool UpdateNavShape(const pad_nav::Target& t) {
    if (t.kind != pad_nav::Target::Kind::Button) {
      ResetNavShape();
      return true;
    }
    const nav::Box& b = nav_shape_for_box_;
    const bool same_box = std::abs(t.x0 - b.x0) < 3 && std::abs(t.y0 - b.y0) < 3 && std::abs(t.x1 - b.x1) < 3 &&
                          std::abs(t.y1 - b.y1) < 3;
    const bool tried = nav_shape_for_ == t.ch && same_box;  // ya hay forma (o se vio que no la hay) de este boton
    if ((nav_shape_.active() && nav_shape_.ch() != t.ch) || (cap_ != Cap::None && cap_ch_ != t.ch)) {
      nav_shape_.Reset();  // el foco se movio a medias
      cap_ = Cap::None;
    }
    if (!nav_shape_.active() && cap_ == Cap::None && !tried) {
      nav_shape_.Start(t.ch, t.x0, t.y0, t.x1, t.y1, iw_, ih_);
      nav_shape_box_ = {t.x0, t.y0, t.x1, t.y1};
    }
    if (nav_shape_.active() && nav_shape_.Step(400)) {
      cap_mask_ = nav_shape_.mask();
      cap_cols_ = nav_shape_.cols();
      cap_rows_ = nav_shape_.rows();
      cap_ox_ = nav_shape_.ox();
      cap_oy_ = nav_shape_.oy();
      cap_step_ = nav_shape_.step();
      cap_ch_ = t.ch;
      cap_path_ = t.path;
      nav_shape_.Reset();
      const auto cells = std::count(cap_mask_.begin(), cap_mask_.end(), static_cast<unsigned char>(1));
      if (cells >= 4 && !t.path.empty()) {
        cap_x0_ = std::clamp(static_cast<int>(cap_ox_ - cap_step_ / 2), 0, iw_ - 1);
        cap_y0_ = std::clamp(static_cast<int>(cap_oy_ - cap_step_ / 2), 0, ih_ - 1);
        const int x1 = std::clamp(static_cast<int>(cap_ox_ + (static_cast<float>(cap_cols_) - 0.5f) * cap_step_) + 1, 1, iw_);
        const int y1 = std::clamp(static_cast<int>(cap_oy_ + (static_cast<float>(cap_rows_) - 0.5f) * cap_step_) + 1, 1, ih_);
        cap_w_ = std::max(0, x1 - cap_x0_);
        cap_h_ = std::max(0, y1 - cap_y0_);
        if (cap_w_ > 0 && cap_h_ > 0) {
          ReadRegion(cap_a_);  // este frame, con el boton
          cap_ = Cap::Hide;
        }
      }
      if (cap_ == Cap::None) FinishNavShape({});
    }
    return nav_shape_for_ == t.ch;
  }

  void ResetNavShape() {
    nav_shape_.Reset();
    cap_ = Cap::None;
    nav_outline_.clear();
    nav_outline_ch_ = nav_shape_for_ = 0;
  }

  void ReadRegion(std::vector<std::uint8_t>& px) {
    px.assign(static_cast<std::size_t>(cap_w_) * cap_h_ * 4, 0);
    GLint read_fb = 0, pack = 4;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fb);
    glGetIntegerv(GL_PACK_ALIGNMENT, &pack);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, direct_ ? 0 : fbo_);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(cap_x0_, ih_ - (cap_y0_ + cap_h_), cap_w_, cap_h_, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glPixelStorei(GL_PACK_ALIGNMENT, pack);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read_fb));
  }

  // Antes del step: ocultar el boton (si no hay un toque del mando en curso, que caeria sobre el boton oculto).
  void NavCaptureBeforeStep() {
    if (cap_ != Cap::Hide || !nav_gesture_.empty()) return;
    if (pad_nav::HideCharacter(cap_ch_, cap_path_, cap_vtable_)) cap_ = Cap::Hidden;
    else FinishNavShape({});
  }
  // Despues del step: leer el frame sin el boton, volver a mostrarlo y no presentar este frame.
  void NavCaptureAfterStep() {
    if (cap_ != Cap::Hidden) return;
    std::vector<std::uint8_t> b;
    ReadRegion(b);
    pad_nav::ShowCharacter(cap_ch_, cap_vtable_);
    skip_present_ = true;
    FinishNavShape(b);
  }

  // Mascara final: lo que cambia al ocultar el boton (si da algo), dentro de la forma del paso 1 ampliada una celda.
  void FinishNavShape(const std::vector<std::uint8_t>& hidden) {
    cap_ = Cap::None;
    std::vector<unsigned char> m = cap_mask_;
    if (!hidden.empty() && hidden.size() == cap_a_.size()) {
      std::vector<unsigned char> d(m.size(), 0);
      for (int r = 0; r < cap_rows_; ++r)
        for (int c = 0; c < cap_cols_; ++c) {
          bool near = false;  // dentro de la forma, o junto a ella
          for (int dr = -1; dr <= 1 && !near; ++dr)
            for (int dc = -1; dc <= 1 && !near; ++dc) {
              const int rr = r + dr, cc = c + dc;
              near = rr >= 0 && cc >= 0 && rr < cap_rows_ && cc < cap_cols_ && cap_mask_[static_cast<std::size_t>(rr * cap_cols_ + cc)];
            }
          if (!near) continue;
          const float cx = cap_ox_ + static_cast<float>(c) * cap_step_, cy = cap_oy_ + static_cast<float>(r) * cap_step_;
          const int bx0 = std::max(0, static_cast<int>(cx - cap_step_ / 2) - cap_x0_);
          const int by0 = std::max(0, static_cast<int>(cy - cap_step_ / 2) - cap_y0_);
          const int bx1 = std::min(cap_w_, static_cast<int>(cx + cap_step_ / 2) - cap_x0_ + 1);
          const int by1 = std::min(cap_h_, static_cast<int>(cy + cap_step_ / 2) - cap_y0_ + 1);
          int n = 0, on = 0;
          for (int y = by0; y < by1; ++y)
            for (int x = bx0; x < bx1; ++x) {
              const std::size_t k = (static_cast<std::size_t>(cap_h_ - 1 - y) * cap_w_ + x) * 4;  // filas de abajo arriba
              int dmax = 0;
              for (int ch = 0; ch < 3; ++ch) dmax = std::max(dmax, std::abs(int{cap_a_[k + ch]} - int{hidden[k + ch]}));
              ++n;
              on += dmax > 28;
            }
          if (n > 0 && on * 100 >= n * 35) d[static_cast<std::size_t>(r * cap_cols_ + c)] = 1;
        }
      const auto dn = std::count(d.begin(), d.end(), static_cast<unsigned char>(1));
      const auto tn = std::count(cap_mask_.begin(), cap_mask_.end(), static_cast<unsigned char>(1));
      // Casi nada: el dibujo no es de este Character (iconos de SubMenus: el boton es una zona invisible) o solo se
      // movio algo animado; entonces la forma del paso 1.
      if (dn >= 4 && dn * 100 >= tn * 5) m = std::move(d);
      log::Info("nav: forma de {}: {} celdas dibujadas de {} de toque", cap_path_, dn,
                std::count(cap_mask_.begin(), cap_mask_.end(), static_cast<unsigned char>(1)));
    }
    const auto cells = std::count(m.begin(), m.end(), static_cast<unsigned char>(1));
    nav_outline_.clear();
    if (cells >= 4)
      if (auto hull = nav::HullOutline(nav::MaskContours(m, cap_cols_, cap_rows_, cap_ox_, cap_oy_, cap_step_)); !hull.empty())
        nav_outline_.push_back(std::move(hull));
    nav_shape_for_ = cap_ch_;
    nav_shape_for_box_ = nav_shape_box_;
    nav_outline_ch_ = nav_outline_.empty() ? 0 : cap_ch_;  // sin forma: el rectangulo
  }

  std::vector<nav::Box> NavBoxes() const {
    std::vector<nav::Box> b;
    for (const auto& t : nav_targets_) b.push_back({t.x0, t.y0, t.x1, t.y1});
    return b;
  }

  void SetNavFocus(int i) {
    nav_focus_ = i;
    if (i < 0) return;
    const auto& t = nav_targets_[static_cast<std::size_t>(i)];
    if (t.ch != nav_focus_ch_ || t.path != nav_focus_path_) log::Info("nav: foco {} ({:.0f},{:.0f})", t.path, t.cx(), t.cy());
    nav_focus_ch_ = t.ch;
    nav_focus_path_ = t.path;
    nav_fx_ = t.cx();
    nav_fy_ = t.cy();
  }

  // Pantalla sondeada de nuevo: conservar el foco en el mismo boton; si ya no esta, el mas cercano (se recreo en su
  // sitio) o el inicial de la pantalla nueva.
  void RefreshNavFocus(const std::vector<pad_nav::Target>& before) {
    int f = -1;
    for (std::size_t i = 0; i < nav_targets_.size(); ++i)
      if (nav_targets_[i].ch == nav_focus_ch_ && nav_targets_[i].path == nav_focus_path_) f = static_cast<int>(i);
    // ¿Sigue siendo la misma pantalla? (la mayoria de los botones de antes siguen ahi: p. ej. tras comprar en la tienda)
    std::size_t kept = 0;
    for (const auto& o : before)
      for (const auto& n : nav_targets_)
        if (o.ch == n.ch && o.path == n.path) {
          ++kept;
          break;
        }
    const bool same_screen = !before.empty() && kept * 2 >= before.size();
    const auto boxes = NavBoxes();
    if (f < 0 && nav_focus_ch_)
      f = nav::Nearest(boxes, nav_fx_, nav_fy_, same_screen ? 1e9f : 0.05f * static_cast<float>(ih_));
    // Mientras el usuario no mueva el foco, el inicial se vuelve a elegir: al abrir una pantalla sus botones aparecen
    // animados y la primera pasada puede ver solo una parte.
    if (nav_focus_auto_) f = -1;
    if (f < 0) {
      f = InitialNavFocus();
      nav_focus_auto_ = true;
    }
    SetNavFocus(f);
  }

  // Foco inicial: el boton grande del centro, con preferencia por los de seguir (Resume, Continue, Play, Go...) y nunca,
  // si hay otros, uno de gastar o de salir (comprar, mejorar, desbloquear, Confirm, Quit, Restart): un A pulsado de mas
  // no debe comprar ni salir (aviso de "arma recomendada", "Salir del juego", desbloquear escena, pausa).
  int InitialNavFocus() const {
    static constexpr std::string_view kAvoid[] = {"buy",     "upgrade", "unlock", "purchase", "addbtn", "add_btn",
                                                  "confirm", "quit",    "exit",   "restart",  "delete", "reset",
                                                  "replay",  "retry"};
    static constexpr std::string_view kPrefer[] = {"resume", "continue", "play", "go",   "next",
                                                   "ok",     "start",    "forward", "skip"};

    auto last_name = [](const std::string& path) {
      std::string last = path.substr(path.rfind('.') + 1);
      for (auto& ch : last) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      return last;
    };
    auto has = [](const std::string& s, auto& list) {
      return std::any_of(std::begin(list), std::end(list), [&](std::string_view w) { return s.find(w) != std::string::npos; });
    };
    // Palabras del nombre ("btnPlay" -> btn, play; "ResumeBTN" -> resume, btn; "Multiplayer" -> multiplayer).
    auto words = [](const std::string& path) {
      const std::string last = path.substr(path.rfind('.') + 1);
      std::vector<std::string> out(1);
      for (std::size_t i = 0; i < last.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(last[i]);
        if (!std::isalpha(c)) {
          if (!out.back().empty()) out.emplace_back();
          continue;
        }
        if (std::isupper(c) && i > 0 && std::islower(static_cast<unsigned char>(last[i - 1])) && !out.back().empty())
          out.emplace_back();
        out.back().push_back(static_cast<char>(std::tolower(c)));
      }
      return out;
    };
    std::vector<nav::Box> prefer, safe;
    std::vector<int> prefer_i, safe_i;
    for (std::size_t i = 0; i < nav_targets_.size(); ++i) {
      const auto& t = nav_targets_[i];
      const std::string last = last_name(t.path);
      if (has(last, kAvoid) || t.kind == pad_nav::Target::Kind::List) continue;
      safe.push_back({t.x0, t.y0, t.x1, t.y1});
      safe_i.push_back(static_cast<int>(i));
      const auto ws = words(t.path);
      const bool pref = std::any_of(ws.begin(), ws.end(), [&](const std::string& wd) {
        return std::find(std::begin(kPrefer), std::end(kPrefer), wd) != std::end(kPrefer);
      });
      if (pref) {
        prefer.push_back(safe.back());
        prefer_i.push_back(static_cast<int>(i));
      }
    }
    const float w = static_cast<float>(iw_), h = static_cast<float>(ih_);
    if (const int s = nav::Initial(prefer, w, h); s >= 0) return prefer_i[static_cast<std::size_t>(s)];
    if (const int s = nav::Initial(safe, w, h); s >= 0) return safe_i[static_cast<std::size_t>(s)];
    return nav::Initial(NavBoxes(), w, h);
  }

  // Gestos de dedo del mando (en el puntero del raton): toque, deslizar una lista, arrastrar un deslizador. Un punto por
  // frame: abajo en el primero, movimientos, arriba en el ultimo (AdvanceNavGesture, desde HandleNav).
  bool StartNavGesture(std::vector<std::pair<int, int>> pts) {
    if (!nav_gesture_.empty() || pts.size() < 2) return false;
    nav_gesture_ = std::move(pts);
    nav_gesture_i_ = 0;
    Touch(1, nav_gesture_[0].first, nav_gesture_[0].second, input::kMousePointer);
    return true;
  }
  void AdvanceNavGesture() {
    if (nav_gesture_.empty()) return;
    const std::size_t i = ++nav_gesture_i_;
    const auto [x, y] = nav_gesture_[i];
    if (i + 1 >= nav_gesture_.size()) {
      Touch(0, x, y, input::kMousePointer);
      nav_gesture_.clear();
      if (nav_scroll_.active) nav_settle_ = 20;  // la lista sigue animandose: esperar antes de sondear
    } else if (nav_gesture_[i] != nav_gesture_[i - 1]) {
      Touch(2, x, y, input::kMousePointer);
    }
  }
  bool NavBusy() const { return !nav_gesture_.empty() || nav_settle_ > 0 || nav_scroll_.active; }

  // Toca un elemento como un dedo: abajo ahora, arriba 3 frames despues.
  void NavTap(const pad_nav::Target& t, const char* why) {
    int x = static_cast<int>(t.hx), y = static_cast<int>(t.hy);
    // Issue #19: el punto es de la ultima pasada; un boton animado (Collect de las regalias) puede haberse movido y el
    // toque caia al lado (habia que pulsar A varias veces). Si ya no esta ahi, buscarlo cerca, del centro hacia fuera.
    // Atravesando dragHandler: en la tienda tapa los botones y, sin eso, los de abajo se tocaban en el borde que
    // asoma por debajo de la capa, donde el juego no hace nada (no se podia comprar).
    if (t.kind == pad_nav::Target::Kind::Button && pad_nav::HitTest(t.hx, t.hy, true) != t.ch) {
      constexpr int kStep = 12, kRings = 8;
      bool found = false;
      for (int r = 1; r <= kRings && !found; ++r)
        for (int dy = -r; dy <= r && !found; ++dy)
          for (int dx = -r; dx <= r && !found; ++dx) {
            if (std::max(std::abs(dx), std::abs(dy)) != r) continue;  // solo el anillo r
            const int px = x + dx * kStep, py = y + dy * kStep;
            if (px < 0 || py < 0 || px >= iw_ || py >= ih_) continue;
            if (pad_nav::HitTest(static_cast<float>(px), static_cast<float>(py), true) == t.ch) {
              log::Info("nav: {} se movio: toque en ({}, {}) en vez de ({}, {})", t.path, px, py, x, y);
              x = px;
              y = py;
              found = true;
            }
          }
    }
    if (StartNavGesture({{x, y}, {x, y}, {x, y}, {x, y}})) log::Info("nav: {} {} -> toque ({}, {})", why, t.path, x, y);
  }

  const pad_nav::ListArea* NavList(std::uint32_t ch) const {
    for (const auto& l : nav_lists_)
      if (l.ch == ch) return &l;
    return nullptr;
  }

  // Desliza la lista para ver lo que hay hacia `d`; al terminar (y pararse la lista) el foco entra por ese lado.
  void NavScroll(const pad_nav::ListArea& l, nav::Dir d, const pad_nav::Target& cur) {
    const bool horiz = d == nav::Dir::Left || d == nav::Dir::Right;
    const float vis = horiz ? l.x1 - l.x0 : l.y1 - l.y0;
    const float item = cur.kind == pad_nav::Target::Kind::List ? vis : (horiz ? cur.x1 - cur.x0 : cur.y1 - cur.y0);
    const float len = std::clamp(item * 1.1f, 0.3f * vis, 0.5f * vis);
    // Por una linea sin botones si la hay (empezar el gesto sobre un boton podria pulsarlo al soltar).
    const float lo = horiz ? l.y0 : l.x0, hi = horiz ? l.y1 : l.x1, mid = (lo + hi) * 0.5f;
    float line = mid;
    for (int k = 0; k < 20; ++k) {
      const float c = mid + static_cast<float>((k + 1) / 2) * (k % 2 ? 12.f : -12.f);
      if (c < lo + 0.1f * (hi - lo) || c > hi - 0.1f * (hi - lo)) continue;
      const nav::Swipe sw = nav::SwipeFor(d, horiz ? l.cx() : c, horiz ? c : l.cy(), len);
      const bool clear = std::none_of(nav_targets_.begin(), nav_targets_.end(), [&](const pad_nav::Target& t) {
        return horiz ? (c >= t.y0 && c <= t.y1 && std::max(sw.x0, sw.x1) >= t.x0 && std::min(sw.x0, sw.x1) <= t.x1)
                     : (c >= t.x0 && c <= t.x1 && std::max(sw.y0, sw.y1) >= t.y0 && std::min(sw.y0, sw.y1) <= t.y1);
      });
      if (clear) {
        line = c;
        break;
      }
    }
    const nav::Swipe sw = nav::SwipeFor(d, horiz ? l.cx() : line, horiz ? line : l.cy(), len);
    std::vector<std::pair<int, int>> pts;
    constexpr int kSteps = 10;
    for (int k = 0; k <= kSteps; ++k) {
      const float f = static_cast<float>(k) / kSteps;
      pts.emplace_back(static_cast<int>(sw.x0 + (sw.x1 - sw.x0) * f), static_cast<int>(sw.y0 + (sw.y1 - sw.y0) * f));
    }
    pts.push_back(pts.back());  // quieto un momento antes de soltar: pasa una pagina, sin inercia
    pts.push_back(pts.back());
    if (!StartNavGesture(std::move(pts))) return;
    log::Info("nav: desplazar {} ({:.0f},{:.0f}) -> ({:.0f},{:.0f})", l.path, sw.x0, sw.y0, sw.x1, sw.y1);
    nav_scroll_ = {true, l.ch, d, cur.cx(), cur.cy()};
    nav_scan_.Reset();
  }

  // Deslizador enfocado: izquierda/derecha arrastran el "handle" un decimo del recorrido.
  void NavSlide(const pad_nav::Target& t, nav::Dir d) {
    float hx = t.hx, hy = t.hy;
    if (float x0, y0, x1, y1; t.handle && pad_nav::WorldBox(t.handle, x0, y0, x1, y1)) {
      hx = (x0 + x1) * 0.5f;
      hy = (y0 + y1) * 0.5f;
    }
    const float dx = (t.x1 - t.x0) * 0.1f * (d == nav::Dir::Right ? 1.f : -1.f);
    const float to = std::clamp(hx + dx, t.x0, t.x1);
    std::vector<std::pair<int, int>> pts;
    constexpr int kSteps = 4;
    for (int k = 0; k <= kSteps; ++k)
      pts.emplace_back(static_cast<int>(hx + (to - hx) * static_cast<float>(k) / kSteps), static_cast<int>(hy));
    pts.push_back(pts.back());
    if (StartNavGesture(std::move(pts))) log::Info("nav: deslizador {} {:.0f} -> {:.0f}", t.path, hx, to);
  }

  std::vector<nav::TabItem> NavTabItems() const {
    std::vector<nav::TabItem> items;
    for (const auto& t : nav_targets_)
      items.push_back({t.kind == pad_nav::Target::Kind::Button ? t.path : std::string(), t.frame, {t.x0, t.y0, t.x1, t.y1}});
    return items;
  }

  // Atras con el foco visible: si la pantalla tiene su propio boton de volver/cerrar/cancelar, se pulsa ese (la ventana
  // de Ajustes no responde a la tecla Atras de Android); si no, la tecla Atras de siempre (en el menu principal abre
  // "Salir del juego").
  bool NavBack() {
    if (!nav_visible_ || !mapper_.nav_mode()) return false;
    static constexpr std::string_view kNames[] = {"back", "btnback", "btn_back", "backbtn", "close", "btnclose",
                                                  "btn_close", "closebtn", "btncancel", "cancel"};
    // Issue #19: la tienda de la escena (menu_Hud.shop) se cierra con su propia flecha (shopBtn); BACK no siempre la
    // cerraba (a veces hacia falta pulsar B dos veces).
    const auto is = [](const pad_nav::Target& t, std::string_view p) { return t.path.compare(0, p.size(), p) == 0; };
    if (std::any_of(nav_targets_.begin(), nav_targets_.end(), [&](const auto& t) { return is(t, "menu_Hud.shop.goods"); }))
      for (const auto& t : nav_targets_)
        if (t.path == "menu_Hud.shop.shopBtn") {
          NavTap(t, "atras");
          return true;
        }
    for (const auto& t : nav_targets_) {
      std::string last = t.path.substr(t.path.rfind('.') + 1);
      for (auto& ch : last) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      if (std::find(std::begin(kNames), std::end(kNames), last) != std::end(kNames)) {
        NavTap(t, "atras");
        return true;
      }
    }
    return false;
  }

  // Ordenes de este frame (despues de mapper_.Update, antes del step del juego).
  void HandleNav() {
    AdvanceNavGesture();
    const auto cmds = mapper_.TakeNav();
    // La primera pulsacion solo muestra el foco (no mover ni pulsar a ciegas).
    if (cmds.empty() || !nav_visible_ || nav_focus_ < 0 || NavBusy()) return;
    using Cmd = input::Mapper::NavCmd;
    for (const auto c : cmds) {
      if (NavBusy()) break;
      const pad_nav::Target cur = nav_targets_[static_cast<std::size_t>(nav_focus_)];
      if (c == Cmd::Confirm) {
        if (cur.kind == pad_nav::Target::Kind::Button) NavTap(cur, "aceptar");
        continue;
      }
      if (c == Cmd::TabPrev || c == Cmd::TabNext) {
        const int dir = c == Cmd::TabPrev ? -1 : 1;
        if (const int n = nav::TabStep(NavTabItems(), dir); n >= 0) {
          NavTap(nav_targets_[static_cast<std::size_t>(n)], dir < 0 ? "pestana anterior" : "pestana siguiente");
          // Seccion nueva: el foco al primer elemento de su lista (arriba a la izquierda), si tiene.
          if (!nav_gesture_.empty()) nav_scroll_ = {true, 0, nav::Dir::Right, 0.f, 0.f};
        }
        continue;
      }
      const nav::Dir d = c == Cmd::Up     ? nav::Dir::Up
                         : c == Cmd::Down ? nav::Dir::Down
                         : c == Cmd::Left ? nav::Dir::Left
                                          : nav::Dir::Right;
      const bool horiz = d == nav::Dir::Left || d == nav::Dir::Right;
      if (cur.kind == pad_nav::Target::Kind::Slider && horiz) {
        NavSlide(cur, d);
        continue;
      }
      // En una lista con scroll, a lo largo de la lista: el siguiente de la lista; si no hay mas, desplazarla.
      if (const auto* l = cur.list ? NavList(cur.list) : nullptr; l && l->horizontal == horiz) {
        std::vector<nav::Box> boxes;
        std::vector<int> idx;
        int at = -1;
        for (std::size_t i = 0; i < nav_targets_.size(); ++i) {
          const auto& t = nav_targets_[i];
          if (t.list != cur.list) continue;
          if (static_cast<int>(i) == nav_focus_) at = static_cast<int>(boxes.size());
          boxes.push_back({t.x0, t.y0, t.x1, t.y1});
          idx.push_back(static_cast<int>(i));
        }
        if (const int n = nav::Next(boxes, at, d); n >= 0) {
          SetNavFocus(idx[static_cast<std::size_t>(n)]);
          nav_focus_auto_ = false;
        } else {
          NavScroll(*l, d, cur);
        }
        continue;
      }
      if (const int n = nav::Next(NavBoxes(), nav_focus_, d); n >= 0) {
        SetNavFocus(n);
        nav_focus_auto_ = false;
      }
    }
  }

  static bool PlayStationConnected() {
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
      if (!SDL_IsGameController(i)) continue;
      const auto t = SDL_GameControllerTypeForIndex(i);
      if (t == SDL_CONTROLLER_TYPE_PS3 || t == SDL_CONTROLLER_TYPE_PS4 || t == SDL_CONTROLLER_TYPE_PS5) return true;
    }
    return false;
  }

  // PS4/PS3: su boton Back lleva el nombre escrito (SHARE / SELECT); el del DualSense solo un simbolo (Create).
  static bool OldPlayStationConnected() {
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
      if (!SDL_IsGameController(i)) continue;
      const auto t = SDL_GameControllerTypeForIndex(i);
      if (t == SDL_CONTROLLER_TYPE_PS3 || t == SDL_CONTROLLER_TYPE_PS4) return true;
    }
    return false;
  }

  static std::string PadButtonText(SDL_GameControllerButton b, bool ps) {
    switch (b) {
      case SDL_CONTROLLER_BUTTON_A: return "A";
      case SDL_CONTROLLER_BUTTON_B: return "B";
      case SDL_CONTROLLER_BUTTON_X: return "X";
      case SDL_CONTROLLER_BUTTON_Y: return "Y";
      case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return ps ? "L1" : "LB";
      case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return ps ? "R1" : "RB";
      case SDL_CONTROLLER_BUTTON_START: return ps ? "Options" : "Start";
      case SDL_CONTROLLER_BUTTON_BACK: return ps ? "Share" : "View";
      case SDL_CONTROLLER_BUTTON_LEFTSTICK: return ps ? "L3" : "LS";
      case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return ps ? "R3" : "RS";
      default: {
        const char* n = SDL_GameControllerGetStringForButton(b);
        return n ? n : "?";
      }
    }
  }

  void DrawMenuOnly() {
    if (!menu_.Active()) return;
    MenuStats st;
    st.fps = g_sh.fps;
    st.step_ms = g_sh.step_ms;
    st.frame = frame_;
    st.internal_w = iw_;
    st.internal_h = ih_;
    st.window_w = dw_;
    st.window_h = dh_;
    st.paused = paused_;
    st.renderer = renderer_;
    menu_.Draw(dw_, dh_, st);
  }

  // ---- videos (T9) ----
  // Eventos durante un video: cualquier pulsacion lo salta; Quit sale. Los "up" y demas se conservan para el juego.
  bool VideoShouldSkip() {
    bool skip = false;
    std::lock_guard lk(g_sh.mu);
    std::vector<Ev> keep;
    for (const Ev& e : g_sh.queue) {
      switch (e.type) {
        case Ev::Quit:
          quit_ = true;
          skip = true;
          keep.push_back(e);
          break;
        case Ev::Key:
        case Ev::PadButton:
        case Ev::MouseButton:
          if (e.b) skip = true;
          else keep.push_back(e);
          break;
        case Ev::Finger:
          if (e.a == 1) skip = true;
          break;
        case Ev::MouseMove:
        case Ev::Sdl:
        case Ev::PadAxis: break;
        case Ev::Drawable:
          dw_ = std::max(1, e.a);
          dh_ = std::max(1, e.b);
          if (s_.follow_window || direct_) pending_resize_ = true;
          UpdateRect();
          break;
        default: keep.push_back(e); break;
      }
    }
    g_sh.queue.swap(keep);
    return skip;
  }

  // Reproduce res/raw/<file>. Como en Android, el juego queda "en segundo plano" (audio de Vox en pausa).
  void PlayVideoFile(const std::string& file) {
    if (s_.skip_videos) {
      log::Info("video: {} saltado (skip_videos)", file);
      return;
    }
    const bool was_paused = audio::global_paused();
    audio::set_global_paused(true);
    video::PlayParams pp;
    pp.window = win_.sdl();
    pp.volume = s_.mute ? 0.0f : s_.video_volume;
    pp.linear_filter = s_.linear_filter;
    pp.should_skip = [this] { return VideoShouldSkip(); };
    video::Play(s_.videos_dir / file, pp);
    audio::set_global_paused(was_paused);
    next_frame_ = Clock::now();
  }

  // Game.playCinematicAndroid(nombre): Java lanza MyVideoView con intro_hd.mp4 si el nombre contiene "intro",
  // si no moviecomplete_hd.mp4 (ANALYSIS §8); al cerrarse llama a SUtils.onVideoFinished.
  void PlayCinematic(const std::string& name) {
    std::string lower = name;
    for (auto& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    std::string file = lower.find("intro") != std::string::npos ? "intro_hd.mp4" : "moviecomplete_hd.mp4";
    std::error_code ec;
    if (file == "moviecomplete_hd.mp4" && !std::filesystem::exists(s_.videos_dir / file, ec)) file = "moviecomplete_ld.mp4";
    log::Info("video: playCinematicAndroid(\"{}\") -> {}", name, file);
    PlayVideoFile(file);
    if (jni::FindNative("GLUtils_SUtils_onVideoFinished")) jni::call_native("GLUtils_SUtils_onVideoFinished");
  }

  void Screenshot(std::string name) {
    std::error_code ec;
    std::filesystem::create_directories(s_.screens_dir, ec);
    if (name.empty()) {
      const auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
      std::tm tm{};
      plat::LocalTime(t, tm);
      char buf[64];
      std::strftime(buf, sizeof buf, "zw_%Y%m%d_%H%M%S", &tm);
      name = std::format("{}_{:06}", buf, frame_);
    }
    std::vector<std::uint8_t> px(static_cast<std::size_t>(iw_) * ih_ * 4);
    GLint read_fb = 0, pack = 4;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fb);
    glGetIntegerv(GL_PACK_ALIGNMENT, &pack);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, direct_ ? 0 : fbo_);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, iw_, ih_, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glPixelStorei(GL_PACK_ALIGNMENT, pack);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read_fb));
    const auto path = s_.screens_dir / (name + ".png");
    if (WritePngRgba(path, px.data(), iw_, ih_, true)) log::Info("captura: {} (frame {})", path.string(), frame_);
    else log::Error("no se pudo escribir la captura {}", path.string());
  }

  // Issue #11 (fase 0): sondea los elementos pulsables, los escribe en el log y guarda una captura con sus cajas.
  void NavDump(int step, const std::string& name) {
    const auto t0 = Clock::now();
    pad_nav::Scanner scan;
    scan.Step(iw_, ih_, step, ih_);
    const auto& targets = scan.result();
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    log::Info("navdump {}: {} elementos, paso {} px, {:.1f} ms", name, targets.size(), step, ms);
    if (int vx, vy, vw, vh; pad_nav::Viewport(vx, vy, vw, vh))
      log::Info("navdump {}: viewport Flash ({}, {}) {}x{}, interno {}x{}", name, vx, vy, vw, vh, iw_, ih_);
    for (std::size_t i = 0; i < targets.size(); ++i) {
      const auto& t = targets[i];
      log::Info("  [{}] {} ({}) caja ({:.0f},{:.0f})-({:.0f},{:.0f}) puntos {} alfa {:.2f} frame {}{} ch=0x{:08x}", i, t.path,
                t.type, t.x0, t.y0, t.x1, t.y1, t.hits, t.alpha, t.frame, t.list ? " en lista" : "", t.ch);
    }
    for (const auto& l : scan.lists())
      log::Info("  lista {} visible ({:.0f},{:.0f})-({:.0f},{:.0f}) {}{}", l.path, l.x0, l.y0, l.x1, l.y1,
                l.horizontal ? "horizontal" : "vertical", l.scrolls ? " con scroll" : "");
    for (const auto& d : scan.drag_areas())
      log::Info("  arrastre {} caja ({:.0f},{:.0f})-({:.0f},{:.0f})", d.path, d.x0, d.y0, d.x1, d.y1);
    std::vector<std::uint8_t> px(static_cast<std::size_t>(iw_) * ih_ * 4);
    GLint read_fb = 0, pack = 4;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fb);
    glGetIntegerv(GL_PACK_ALIGNMENT, &pack);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, direct_ ? 0 : fbo_);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, iw_, ih_, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glPixelStorei(GL_PACK_ALIGNMENT, pack);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read_fb));
    static const std::uint8_t kColors[][3] = {{255, 40, 40}, {40, 255, 40}, {60, 140, 255}, {255, 230, 0},
                                              {255, 0, 255}, {0, 255, 255}, {255, 140, 0}, {255, 255, 255}};
    auto put = [&](int x, int y, const std::uint8_t* c) {
      if (x < 0 || y < 0 || x >= iw_ || y >= ih_) return;
      std::uint8_t* p = &px[(static_cast<std::size_t>(ih_ - 1 - y) * iw_ + x) * 4];  // glReadPixels: de abajo arriba
      p[0] = c[0];
      p[1] = c[1];
      p[2] = c[2];
      p[3] = 255;
    };
    for (std::size_t i = 0; i < targets.size(); ++i) {
      const auto& t = targets[i];
      const auto* c = kColors[i % std::size(kColors)];
      const int x0 = static_cast<int>(t.x0), y0 = static_cast<int>(t.y0), x1 = static_cast<int>(t.x1), y1 = static_cast<int>(t.y1);
      for (int k = 0; k < 3; ++k) {
        for (int x = x0; x <= x1; ++x) {
          put(x, y0 + k, c);
          put(x, y1 - k, c);
        }
        for (int y = y0; y <= y1; ++y) {
          put(x0 + k, y, c);
          put(x1 - k, y, c);
        }
      }
      // indice: i+1 marcas cuadradas en la esquina superior izquierda
      for (std::size_t m = 0; m <= i && m < 12; ++m)
        for (int dy = 0; dy < 6; ++dy)
          for (int dx = 0; dx < 6; ++dx) put(x0 + 5 + static_cast<int>(m) * 9 + dx, y0 + 5 + dy, c);
    }
    std::error_code ec;
    std::filesystem::create_directories(s_.screens_dir, ec);
    const auto path = s_.screens_dir / (name + ".png");
    if (WritePngRgba(path, px.data(), iw_, ih_, true)) log::Info("navdump: captura {}", path.string());
  }

  // ---- nativos ----
  void Touch(int action, int x, int y, int id) {
    if (online_ui::FilterTouch(action, id)) return;  // v0.4.0: un toque cierra el aviso "Coming soon"
    if (trace_input_) log::Info("[input] touch action {} ({}, {}) id {}", action, x, y, id);
    jni::call_native("Game_nativeOnTouch", action, x, y, id);
  }
  void AndroidKey(int code) {
    if (online_ui::FilterAndroidKey(code)) return;  // v0.4.0: Atras (Esc / B) cierra el aviso "Coming soon"
    log::Info("[input] tecla Android {} (down+up)", code);
    jni::call_native("Game_nativeOnKeyDown", code);
    jni::call_native("Game_nativeOnKeyUp", code);
  }
  input::TouchFn TouchSink() {
    return [this](int a, int x, int y, int id) { Touch(a, x, y, id); };
  }

  void SetPaused(bool p) {
    if (p == paused_) return;
    paused_ = p;
    if (p) {
      if (backup_) backup_->Poll();
      mapper_.ReleaseAll(TouchSink());
      log::Info("pausa: GL2JNILib.pause + nativeVoxSuspend");
      jni::call_native("GL2JNILib_pause");
      jni::call_native("Game_nativeVoxSuspend");
      audio::set_global_paused(true);
    } else {
      log::Info("reanudar: GL2JNILib.resume + nativeVoxResume");
      audio::set_global_paused(false);
      jni::call_native("GL2JNILib_resume");
      jni::call_native("Game_nativeVoxResume");
      next_frame_ = Clock::now();
    }
  }

  void Resize(int w, int h) {
    if (w == iw_ && h == ih_) return;
    if (!direct_) AllocFboStorage(w, h);
    iw_ = w;
    ih_ = h;
    mapper_.SetScreen(iw_, ih_);
    glViewport(0, 0, iw_, ih_);
    log::Info("resize: GL2JNILib.resize({}, {})", iw_, ih_);
    jni::call_native("GL2JNILib_resize", iw_, ih_);
  }

  // Pixeles de la ventana -> pixeles internos.
  void ToInternal(int mx, int my, int& ix, int& iy) const {
    ix = std::clamp(static_cast<int>((mx - rx_) * static_cast<double>(iw_) / rw_), 0, iw_ - 1);
    iy = std::clamp(static_cast<int>((my - ry_) * static_cast<double>(ih_) / rh_), 0, ih_ - 1);
  }

  void InitMenu() {
    MenuActions a;
    a.apply_vsync = [this] { SDL_GL_SetSwapInterval(s_.vsync ? 1 : 0); };
    a.set_fullscreen = [](bool on) { PostUser(kUserFullscreen, on ? 1 : 0); };
    // Se pasa el valor en el evento (no se lee Settings desde el hilo UI): tamano > 0 = zombi, 0 = Windows.
    a.apply_cursor = [this] { PostUser(kUserCursor, s_.cursor == "zombie" ? s_.cursor_size : 0); };
    a.apply_resolution = [this] {
      if (direct_) return;
      if (s_.follow_window) pending_resize_ = true;
      else Resize(s_.internal_w, s_.internal_h);
      UpdateRect();
    };
    a.apply_audio = [this] {
      audio::set_master_volume(s_.volume);
      audio::set_muted(s_.mute);
    };
    a.apply_input = [this] {
      mapper_.ReleaseAll(TouchSink());
      mapper_.Configure(s_.input);
      mapper_.SetScreen(iw_, ih_);
    };
    a.set_paused = [this](bool p) { want_pause_ = p; };
    a.screenshot = [this] { shot_names_.push_back(""); };
    a.backup_now = [this] {
      if (backup_) backup_->Snapshot("manual");
    };
    a.quit = [this] { quit_ = true; };
    menu_.Init(win_.sdl(), s_, mapper_, std::move(a));
  }

  void Init() {
    SDL_GL_MakeCurrent(win_.sdl(), win_.gl());
    SDL_GL_SetSwapInterval(s_.vsync ? 1 : 0);
    SDL_GL_GetDrawableSize(win_.sdl(), &dw_, &dh_);
    if (const auto* r = glGetString(GL_RENDERER)) renderer_ = reinterpret_cast<const char*>(r);
    iw_ = s_.follow_window ? dw_ : s_.internal_w;
    ih_ = s_.follow_window ? dh_ : s_.internal_h;
    CreateFbo();
    UpdateRect();
    mapper_.Configure(s_.input);
    mapper_.SetScreen(iw_, ih_);
    audio::set_master_volume(s_.volume);
    audio::set_muted(s_.mute);
    audio::set_latency_ms(s_.AudioLatencyMs());  // antes de que el juego cree su AudioTrack
    InitMenu();
    jni::hooks().play_cinematic = [this](const std::string& n) { PlayCinematic(n); };
    // Splash de Java (logo de Gameloft) antes de que el juego dibuje nada.
    if (s_.play_logo && !opt_.hidden) PlayVideoFile("logo_hd.mp4");
    trace_input_ = std::getenv("ZW_TRACE_INPUT") != nullptr;
    if (!opt_.script.empty()) {
      std::ifstream f(opt_.script);
      for (std::string l; std::getline(f, l);) cmds_.push_back(l);
      log::Info("script: {} comandos de {}", cmds_.size(), opt_.script.string());
    }

    const auto& jc = jni::config();
    auto step = [](const char* what, auto&& fn) {
      const auto t0 = Clock::now();
      fn();
      log::Info("arranque GL: {} ({} ms)", what, std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count());
    };
    step("paso 8: GL2JNILib.initGL", [] { jni::call_native("GL2JNILib_initGL"); });
    step("paso 9: GL2JNILib.getViewSettings", [] { jni::call_native("GL2JNILib_getViewSettings"); });
    step("paso 10: GL2JNILib.getNumExtraContext", [] {
      const int n = jni::call_native<int>("GL2JNILib_getNumExtraContext");
      if (n != 0) log::Warn("el juego pide {} contextos GL extra (no soportado: un solo contexto)", n);
    });
    step("paso 11: GL2JNILib.stateChanged(true)", [] { jni::call_native("GL2JNILib_stateChanged", true); });
    step("paso 12: GetPhoneInfo (modelo, IMEI, GPU, CPU)", [&] {
      jni::call_native("Game_nativeSetPhoneModel", jc.model);
      jni::call_native("Game_nativeSetIMEI", jc.imei);
      jni::call_native("Game_nativeSetGPUInfo", jc.gpu_name);
      jni::call_native("Game_nativeSetCPUInfo", jc.cpu_freq_khz);
    });
    step("paso 13: GL2JNILib.resize", [&] {
      glViewport(0, 0, iw_, ih_);
      jni::call_native("GL2JNILib_resize", iw_, ih_);
    });
    online_ui::Init();  // v0.4.0 (issue #3): funciones en linea
    pad_nav::Init();    // issue #11: navegacion de menus con el mando
    InitSceneButtons();  // issue #19
    log::Info("bucle de juego: {}x{} interno, ventana {}x{}, vsync {}, limite {} fps", iw_, ih_, dw_, dh_, s_.vsync, s_.fps_limit);
  }

  void DrainEvents() {
    std::vector<Ev> evs;
    {
      std::lock_guard lk(g_sh.mu);
      evs.swap(g_sh.queue);
    }
    for (const Ev& e : evs) {
      if (e.raw.type && menu_.ProcessEvent(e.raw)) continue;  // el menu se queda el evento
      switch (e.type) {
        case Ev::Sdl: break;
        case Ev::ToggleMenu: menu_.Toggle(); break;
        case Ev::Fullscreen: s_.fullscreen = e.a != 0; break;
        case Ev::Key: mapper_.Key(e.a, e.b != 0); break;
        case Ev::PadButton: mapper_.PadButton(e.a, e.b != 0); break;
        case Ev::PadAxis: mapper_.PadAxis(e.a, e.f); break;
        case Ev::MouseButton: {
          int x, y;
          ToInternal(e.c, e.d, x, y);
          mapper_.MouseButton(e.a, e.b != 0, x, y);
          break;
        }
        case Ev::MouseMove: {
          int x, y;
          ToInternal(e.c, e.d, x, y);
          mapper_.MouseMove(x, y);
          break;
        }
        case Ev::Finger: {
          int x, y;
          ToInternal(e.c, e.d, x, y);
          if (!paused_) Touch(e.a, x, y, e.b);
          break;
        }
        case Ev::Drawable:
          dw_ = std::max(1, e.a);
          dh_ = std::max(1, e.b);
          if (s_.follow_window || direct_) pending_resize_ = true;
          UpdateRect();
          break;
        case Ev::Pause: want_pause_ = true; break;
        case Ev::Resume: want_pause_ = false; break;
        case Ev::Shot: shot_names_.push_back(""); break;
        case Ev::Quit: quit_ = true; break;
      }
    }
  }

  // Comandos de prueba (--script / --control). Coordenadas en pixeles internos.
  //   wait <frames> | tap <x> <y> [frames] | down|move|up <id> <x> <y> | key <keycode Android>
  //   sdlkey <nombre SDL> down|up | pad <boton> down|up | axis <eje> <valor> | shot [nombre]
  //   mouse <left|right> <down|up> <x> <y> | mousemove <x> <y>
  //   pause | resume | resize <w> <h> | quit | flashvis <nodo> <0|1> | # comentario
  void ExecCommand(const std::string& line) {
    std::istringstream ss(line);
    std::string cmd;
    if (!(ss >> cmd) || cmd[0] == '#') return;
    log::Info("[script] {}", line);
    if (cmd == "wait") {  // en "frames" de 1/60 s (tiempo real: no depende de los fps)
      int n = 0;
      ss >> n;
      wait_until_ = Clock::now() + std::chrono::microseconds(16667LL * std::max(0, n));
    } else if (cmd == "tap") {
      int x = 0, y = 0, n = 4;
      ss >> x >> y >> n;
      Touch(1, x, y, 0);
      cmds_.push_front(std::format("up 0 {} {}", x, y));
      cmds_.push_front(std::format("wait {}", n));
    } else if (cmd == "down" || cmd == "move" || cmd == "up") {
      int id = 0, x = 0, y = 0;
      ss >> id >> x >> y;
      Touch(cmd == "down" ? 1 : cmd == "move" ? 2 : 0, x, y, id);
    } else if (cmd == "key") {
      int code = 4;
      ss >> code;
      AndroidKey(code);
    } else if (cmd == "sdlkey") {
      std::string rest;
      std::getline(ss, rest);
      // "sdlkey <nombre>" = pulsar, "sdlkey <nombre> up" = soltar (el nombre puede tener espacios: "Left Shift").
      while (!rest.empty() && rest.front() == ' ') rest.erase(0, 1);
      while (!rest.empty() && rest.back() == ' ') rest.pop_back();
      const bool down = !(rest.size() > 3 && rest.substr(rest.size() - 3) == " up");
      const std::string name = down ? rest : rest.substr(0, rest.size() - 3);
      mapper_.Key(SDL_GetScancodeFromName(name.c_str()), down);
    } else if (cmd == "pad") {
      std::string b, st;
      ss >> b >> st;
      mapper_.PadButton(SDL_GameControllerGetButtonFromString(b.c_str()), st != "up");
    } else if (cmd == "axis") {
      std::string a;
      float v = 0;
      ss >> a >> v;
      mapper_.PadAxis(SDL_GameControllerGetAxisFromString(a.c_str()), v);
    } else if (cmd == "mouse") {  // mouse <left|right> <down|up> <x> <y>
      std::string b, st;
      int x = 0, y = 0;
      ss >> b >> st >> x >> y;
      mapper_.MouseButton(b == "right" ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT, st != "up", x, y);
    } else if (cmd == "mousemove") {
      int x = 0, y = 0;
      ss >> x >> y;
      mapper_.MouseMove(x, y);
    } else if (cmd == "shot") {
      std::string name;
      ss >> name;
      shot_names_.push_back(name);
    } else if (cmd == "menu") {  // menu [graphics|audio|controls|about|none]: muestra la barra / abre una ventana
      std::string w;
      ss >> w;
      if (w.empty()) menu_.Toggle();
      else menu_.Open(w);
    } else if (cmd == "remap") {  // remap <destino> [add]: el menu espera la siguiente tecla/boton (ver Menu::StartCapture)
      std::string t, add;
      ss >> t >> add;
      menu_.StartCapture(t, add == "add");
    } else if (cmd == "ui") {  // ui key <nombre SDL> | ui pad <boton>: evento SDL real (pasa por el hilo UI y el menu)
      std::string kind, name;
      ss >> kind;
      std::getline(ss, name);
      while (!name.empty() && name[0] == ' ') name.erase(0, 1);
      SDL_Event e{};
      if (kind == "key") {
        e.type = SDL_KEYDOWN;
        e.key.keysym.scancode = SDL_GetScancodeFromName(name.c_str());
        e.key.keysym.sym = SDL_GetKeyFromScancode(e.key.keysym.scancode);
        e.key.state = SDL_PRESSED;
        SDL_PushEvent(&e);
        e.type = SDL_KEYUP;
        e.key.state = SDL_RELEASED;
        SDL_PushEvent(&e);
      } else if (kind == "pad") {
        e.type = SDL_CONTROLLERBUTTONDOWN;
        e.cbutton.button = static_cast<Uint8>(SDL_GameControllerGetButtonFromString(name.c_str()));
        e.cbutton.state = SDL_PRESSED;
        SDL_PushEvent(&e);
        e.type = SDL_CONTROLLERBUTTONUP;
        e.cbutton.state = SDL_RELEASED;
        SDL_PushEvent(&e);
      }
    } else if (cmd == "wshot") {  // captura de la VENTANA (con el menu ImGui), no del framebuffer interno
      std::string name;
      ss >> name;
      window_shots_.push_back(name.empty() ? std::format("win_{:06}", frame_) : name);
      yield_frame_ = true;  // la captura se hace al presentar: no ejecutar mas comandos en este frame
    } else if (cmd == "pause") {
      want_pause_ = true;
    } else if (cmd == "resume") {
      want_pause_ = false;
    } else if (cmd == "resize") {
      int w = 0, h = 0;
      ss >> w >> h;
      if (w > 0 && h > 0) Resize(w, h);
    } else if (cmd == "quit") {
      quit_ = true;
    } else if (cmd == "navdump") {  // navdump [paso] [nombre]: elementos pulsables (issue #11) + captura con sus cajas
      int step = 16;
      std::string name;
      ss >> step >> name;
      NavDump(step, name.empty() ? std::format("nav_{:06}", frame_) : name);
    } else if (cmd == "flashvis") {  // flashvis <nodo Flash> <0|1> (v0.4.0, para buscar nodos de los menus)
      std::string node;
      int v = 0;
      ss >> node >> v;
      if (!online_ui::SetNodeVisible(node, v != 0)) log::Warn("[script] flashvis: pelicula Flash sin cargar");
    } else {
      log::Warn("[script] comando desconocido: {}", cmd);
    }
  }

  void PollControl() {
    if (opt_.control.empty() || frame_ % 6) return;
    std::ifstream f(opt_.control, std::ios::binary);
    if (!f) return;
    f.seekg(0, std::ios::end);
    const std::streamoff size = f.tellg();
    if (size <= control_off_) return;
    f.seekg(control_off_);
    std::string data(static_cast<std::size_t>(size - control_off_), '\0');
    f.read(data.data(), static_cast<std::streamsize>(data.size()));
    const auto last_nl = data.rfind('\n');
    if (last_nl == std::string::npos) return;  // linea a medio escribir
    control_off_ += static_cast<std::streamoff>(last_nl + 1);
    std::istringstream ss(data.substr(0, last_nl));
    for (std::string l; std::getline(ss, l);) {
      if (!l.empty() && l.back() == '\r') l.pop_back();
      cmds_.push_back(l);
    }
  }

  void RunCommands() {
    PollControl();
    if (Clock::now() < wait_until_) return;
    yield_frame_ = false;
    while (!cmds_.empty() && Clock::now() >= wait_until_ && !quit_ && !yield_frame_) {
      const std::string l = cmds_.front();
      cmds_.pop_front();
      ExecCommand(l);
    }
  }

  void Loop() {
    next_frame_ = Clock::now();
    auto stat_t0 = Clock::now();
    int stat_frames = 0;
    double stat_step = 0, stat_step_max = 0;
    while (!quit_) {
      DrainEvents();
      if (quit_) break;
      RunCommands();
      SetPaused(want_pause_);
      if (paused_) {
        // Pausado desde el menu (ventana visible): seguir presentando la ultima imagen + menu.
        if (menu_.Active() && !(SDL_GetWindowFlags(win_.sdl()) & SDL_WINDOW_MINIMIZED)) {
          for (auto& n : shot_names_) Screenshot(n);
          shot_names_.clear();
          Present();
          std::this_thread::sleep_for(std::chrono::milliseconds(16));
        } else {
          std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
        continue;
      }
      if (pending_resize_) {
        pending_resize_ = false;
        Resize(dw_, dh_);
        UpdateRect();
      }
      mapper_.Update(TouchSink(), [this](int code) {
        if (code == 4 && NavBack()) return;
        AndroidKey(code);
      });
      HandleNav();
      // v0.4.0: ocultar los botones en linea antes de que el juego dibuje el frame (lo vuelve a mostrar a veces).
      online_ui::Update(s_.hide_online);

      NavCaptureBeforeStep();  // issue #19
      const auto t0 = Clock::now();
      jni::call_native("GL2JNILib_step");
      const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
      ++frame_;
      NavCaptureAfterStep();
      UpdateHud();
      if (frame_ % 300 == 0) {  // ~5 s: registrar cortes de audio nuevos (diagnostico del audio "lageado")
        const uint64_t u = audio::underrun_count();
        if (u != last_underruns_) {
          log::Info("audio: {} cortes acumulados (+{} en los ultimos ~5 s)", u, u - last_underruns_);
          last_underruns_ = u;
        }
      }
      if (opt_.shot_every > 0 && frame_ % opt_.shot_every == 0) shot_names_.push_back(std::format("auto_{:06}", frame_));
      for (auto& n : shot_names_) Screenshot(n);
      shot_names_.clear();
      Present();

      // estadisticas
      ++stat_frames;
      stat_step += ms;
      stat_step_max = std::max(stat_step_max, ms);
      const double el = std::chrono::duration<double>(Clock::now() - stat_t0).count();
      if (el >= 5.0 || (frame_ <= 3)) {
        const double fps = stat_frames / std::max(el, 1e-6);
        if (frame_ > 3) {
          const std::uint64_t ab = g_audio_bytes.exchange(0);
          const int peak = g_audio_peak.exchange(0);
          log::Info("fps {:.1f} (frame {}; step medio {:.2f} ms, max {:.2f} ms; hilos guest {}; audio {:.0f} KB/s, pico {})", fps,
                    frame_, stat_step / stat_frames, stat_step_max, threads::Count(), ab / 1024.0 / std::max(el, 1e-6), peak);
        }
        else
          log::Info("frame {}: step {:.1f} ms", frame_, ms);
        if (frame_ > 3) {
          g_sh.fps = static_cast<float>(fps);
          g_sh.step_ms = static_cast<float>(stat_step / stat_frames);
        }
        stat_t0 = Clock::now();
        stat_frames = 0;
        stat_step = stat_step_max = 0;
      }
      if (opt_.max_frames > 0 && frame_ >= opt_.max_frames) {
        log::Info("--frames: {} frames ejecutados, saliendo", frame_);
        quit_ = true;
      }

      // frame pacing
      if (s_.fps_limit > 0) {
        const auto period = std::chrono::nanoseconds(1'000'000'000LL / s_.fps_limit);
        next_frame_ += period;
        const auto now = Clock::now();
        if (next_frame_ > now) {
          // Con vsync el swap ya espera: solo dormir si vamos claramente por delante.
          if (!s_.vsync || next_frame_ - now > std::chrono::milliseconds(2)) std::this_thread::sleep_until(next_frame_);
        } else if (now - next_frame_ > std::chrono::milliseconds(100)) {
          next_frame_ = now;  // frame largo (carga): no intentar recuperar
        }
      }
    }
    SaveOnQuit();
    // Cierre ordenado: como onPause de Android.
    if (!paused_) {
      try {
        SetPaused(true);
      } catch (const GuestExit&) {
      }
    }
    // Copia de seguridad de lo que el juego acaba de sobrescribir (SaveOnQuit).
    if (backup_) {
      backup_->Poll();
      backup_->Poll();
    }
    log::Info("bucle de juego terminado tras {} frames", frame_);
  }

  // Issue #12. El juego solo escribe zomb.dat (Daily Pot, tienda, notificaciones...) y vuelve a escribir player.dat desde
  // Application::Save: al terminar una escena, subir de nivel, salir de la tienda, "Collect" y su propio dialogo de salida
  // (GSMainMenu::OnSetGameData: Application::Save + nativeExit). Pausar NO guarda. En Android el proceso sigue vivo en
  // segundo plano; aqui cerrar la ventana termina el proceso y se perdia lo hecho en el menu (el giro del Daily Pot y su
  // premio). Todos los cierres del port (ventana, Alt+F4, Cmd+Q/Dock, SIGINT/SIGTERM via SDL_QUIT, menu F1, --frames,
  // script) terminan el bucle aqui; la salida del propio juego lanza GuestExit y no pasa por aqui (ya guardo el juego).
  // Una sola vez y solo fuera de escena (ZombiesGame+0x1c4 == 0, la condicion de CMenu::Update para el Daily Pot):
  // en mitad de una escena no se guarda, como en el original. Application::Save hace sus propias comprobaciones
  // (Application+0x11f70: guardado activo; no guarda un perfil nuevo sin progreso).
  void SaveOnQuit() {
    if (saved_on_quit_) return;
    saved_on_quit_ = true;
    const hud::GameState gs = hud::Read();
    if (!gs.valid || frame_ == 0) {
      log::Info("cierre: sin guardar (el juego no ha arrancado)");
      return;
    }
    if (gs.level != 0) {
      log::Info("cierre: sin guardar (escena en curso, como en el juego original)");
      return;
    }
    static const gaddr app_sym = loader::FindSymbol("_ZN13SingletonFastI11ApplicationE10s_instanceE");
    static const gaddr save_fn = loader::FindSymbol("_ZN11Application4SaveEb");
    const gaddr app = app_sym && GuestMemory::IsMapped(app_sym, 4) ? mem::R32(app_sym) : 0;
    if (!app || !save_fn || !GuestMemory::IsMapped(app + 0x11f70, 1)) {
      log::Warn("cierre: sin guardar (no se encontro Application::Save)");
      return;
    }
    const unsigned enabled = mem::R8(app + 0x11f70);
    if (!enabled) {
      log::Info("cierre: sin guardar (el juego aun no tiene el guardado activo)");
      return;
    }
    const auto t0 = Clock::now();
    try {
      const auto r = zw::call_guest<std::uint32_t>(save_fn, app, 0u);
      log::Info("cierre: Application::Save(false) -> {} ({} ms)", r,
                std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count());
    } catch (const GuestExit& e) {
      log::Warn("cierre: el juego llamo a exit({}) al guardar", e.code);
    } catch (const GuestFault& f) {
      log::Error("cierre: fallo del guest al guardar:\n{}", f.what());
    }
  }

  Settings s_;  // copia propia: el menu la edita
  const GameOptions& opt_;
  Window& win_;
  saves::Backup* backup_ = nullptr;
  input::Mapper mapper_;
  Menu menu_;
  std::string renderer_;
  GLuint fbo_ = 0, tex_ = 0, rbo_ = 0;
  bool direct_ = false;
  int iw_ = 1280, ih_ = 720;        // resolucion interna
  int dw_ = 1280, dh_ = 720;        // drawable de la ventana
  int rx_ = 0, ry_ = 0, rw_ = 1280, rh_ = 720;  // rectangulo de la imagen en la ventana
  bool paused_ = false, want_pause_ = false, quit_ = false, pending_resize_ = false, trace_input_ = false;
  long long frame_ = 0;
  uint64_t last_underruns_ = 0;
  // v0.3.0 HUD. Valores de Application::XperiaToggleJoysticks: 0 = frame 0 del HUD, !=0 = frame 1 (verificado en QA).
  static constexpr int kSticksVisible = 0, kSticksHidden = 1;
  bool was_in_level_ = false, sticks_hidden_ = false;
  // issue #11
  std::uint32_t reload_fn_ = 0;
  pad_nav::Scanner nav_scan_;
  pad_nav::ShapeScanner nav_shape_;
  struct HintSeen {
    bool there = false;
    Clock::time_point next{};
  };
  std::map<std::string, HintSeen> hint_seen_;  // issue #19: ayudas con boton debajo
  int weapon_count_ = -1;
  pad_nav::Focus nav_gfocus_;  // issue #19: boton con su estado focus_in puesto
  std::uint32_t nav_gfocus_logged_ = 0;
  // issue #19: forma del boton enfocado
  std::vector<std::vector<nav::Pt>> nav_outline_;
  std::uint32_t nav_outline_ch_ = 0, nav_shape_for_ = 0;
  nav::Box nav_shape_for_box_{}, nav_shape_box_{};
  enum class Cap { None, Hide, Hidden };  // medida de lo que dibuja el boton (UpdateNavShape)
  Cap cap_ = Cap::None;
  std::uint32_t cap_ch_ = 0, cap_vtable_ = 0;
  std::string cap_path_;
  std::vector<unsigned char> cap_mask_;
  std::vector<std::uint8_t> cap_a_;
  int cap_cols_ = 0, cap_rows_ = 0, cap_x0_ = 0, cap_y0_ = 0, cap_w_ = 0, cap_h_ = 0;
  float cap_ox_ = 0, cap_oy_ = 0, cap_step_ = 1;
  bool skip_present_ = false;
  std::vector<pad_nav::Target> nav_targets_;
  int nav_focus_ = -1, nav_settle_ = 0;
  std::vector<pad_nav::ListArea> nav_lists_;
  std::vector<std::pair<int, int>> nav_gesture_;
  std::size_t nav_gesture_i_ = 0;
  struct {
    bool active = false;
    std::uint32_t list = 0;
    nav::Dir dir = nav::Dir::None;
    float x = 0, y = 0;
  } nav_scroll_;
  std::uint32_t nav_focus_ch_ = 0;
  std::string nav_focus_path_;
  float nav_fx_ = 0, nav_fy_ = 0;
  bool nav_visible_ = false, nav_focus_auto_ = false;
  int last_input_behavior_ = -2;


  unsigned last_raw_[3] = {};
  std::string last_state_;

  unsigned last_daily_[3] = {~0u, ~0u, ~0u};
  bool saved_on_quit_ = false;
  Clock::time_point sticks_applied_{};
  Clock::time_point sticks_burst_until_{};
  unsigned sticks_pause_ = 0;
  Clock::time_point next_frame_;
  std::deque<std::string> cmds_;
  Clock::time_point wait_until_{};
  std::streamoff control_off_ = 0;
  std::vector<std::string> shot_names_, window_shots_;
  bool yield_frame_ = false;
};

// ---------------------------------------------------------------------------------- hilo UI
template <class Fn>
bool BootStep(const char* what, Fn&& fn) {
  const auto t0 = Clock::now();
  try {
    fn();
    log::Info("arranque: {} ({} ms)", what, std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count());
    return true;
  } catch (const GuestFault& f) {
    log::Error("arranque: {}: fallo del guest:\n{}", what, f.what());
  } catch (const GuestExit& e) {
    log::Error("arranque: {}: el guest llamo a exit({})", what, e.code);
  } catch (const std::exception& e) {
    log::Error("arranque: {}: {}", what, e.what());
  }
  return false;
}

void Fatal(const std::string& msg) {
  log::Error("{}", msg);
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Zombiewood", msg.c_str(), nullptr);
}

void ReportUnimplemented() {
  std::string missing;
  for (const auto& [name, n] : hle::CallCounts())
    if (n && !hle::IsRegistered(name)) missing += std::format("{}x{} ", name, n);
  log::Info("imports sin handler invocados: {}", missing.empty() ? "(ninguno)" : missing);
  // JNI: IDs pedidos sin emulacion (inofensivo mientras no se llamen) y metodos LLAMADOS sin emulacion.
  std::string ids, calls;
  std::size_t n_ids = 0;
  for (const auto& c : jni::Coverage()) {
    if (c.covered) continue;
    if (c.kind == jni::CoverageEntry::Kind::Call) calls += std::format("{}.{}{}x{} ", c.cls, c.name, c.sig, c.count);
    else if (++n_ids <= 200) ids += std::format("{}.{} ", c.cls.substr(c.cls.rfind('/') + 1), c.name);
  }
  log::Info("JNI: metodos Java llamados sin emular: {}", calls.empty() ? "(ninguno)" : calls);
  log::Info("JNI: {} clases/IDs pedidos sin emular (no llamados): {}", n_ids, ids.empty() ? "(ninguno)" : ids);
}

}  // namespace

int RunGame(const GameOptions& opt) {
  Settings s = Settings::Load(&opt);
  log::Info("Zombiewood - home: {}", paths::Home().string());
  if (opt.clock_offset) {
    clock::SetWallOffset(opt.clock_offset);
    log::Warn("--clock-offset: el reloj del juego va desplazado {} s ({:.2f} dias); solo para pruebas", opt.clock_offset,
              static_cast<double>(opt.clock_offset) / 86400.0);
  }

  // Mandos (v0.2.2). "auto": driver HIDAPI de SDL (DualSense/DualShock/Switch Pro nativos). "compat": sin HIDAPI
  // (RawInput/XInput/DirectInput); util si otra app (Steam, DS4Windows) tiene el mando "secuestrado" y no llegan
  // botones. Debe fijarse antes de SDL_Init.
  SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, s.pad_driver == "compat" ? "0" : "1");
  SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, s.pad_driver == "compat" ? "0" : "1");
  SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4, s.pad_driver == "compat" ? "0" : "1");
  SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5_RUMBLE, "0");
  log::Info("mandos: driver '{}'", s.pad_driver);
  log::Info("idioma del menu: {} (preferencia '{}')", i18n::SetLanguage(s.ui_language), s.ui_language);
  if (s.update_check) update::Start(paths::Home());

  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
    log::Error("SDL_Init fallo: {}", SDL_GetError());
    return 1;
  }
  std::error_code ec;
  g_user_event = SDL_RegisterEvents(1);

  // --- ventana (antes que nada: el asistente de instalacion se dibuja en ella) ---
  s.ApplyBackendEnv();
  Window win;
  if (!win.Create(s.win_w, s.win_h, "Zombiewood", opt.hidden)) {
    // Un backend ANGLE que no arranca en esta PC (p. ej. "gl" en una Intel HD) dejaria el juego sin abrir para siempre,
    // porque queda guardado: se vuelve a d3d11, se guarda y se relanza el exe (ANGLE cachea el EGLDisplay fallido, asi
    // que reintentar en el mismo proceso no sirve). No se toca si el usuario fijo ANGLE_DEFAULT_PLATFORM a mano.
    const char* env = std::getenv("ANGLE_DEFAULT_PLATFORM");
    const bool from_env = env && *env && s.backend != env;
    if (platform::kHasGraphicsBackends && s.backend != "d3d11" && !from_env) {
      log::Error("el backend ANGLE '{}' no arranco ({}): se vuelve a d3d11 y se reinicia", s.backend, SDL_GetError());
      s.backend = "d3d11";
      s.Save();
      SDL_Quit();
      plat::SetEnv("ANGLE_DEFAULT_PLATFORM", "");  // la puso ApplyBackendEnv; el proceso hijo la heredaria
      if (platform::RelaunchSelf()) return 0;
      log::Error("no se pudo relanzar el juego; al abrirlo de nuevo ya usara d3d11");
    }
    Fatal(std::string("No se pudo crear la ventana / contexto GLES (ANGLE): ") + SDL_GetError());
    SDL_Quit();
    return 1;
  }
  if (s.fullscreen) SDL_SetWindowFullscreen(win.sdl(), SDL_WINDOW_FULLSCREEN_DESKTOP);
  cursor::Apply(s.cursor, s.cursor_size);  // hilo UI; el juego no lo ve (solo cambia el puntero del sistema)

  // --- primer arranque: instalar los datos del APK del usuario ---
  SetupOptions so;
  so.install_apk = opt.install_apk;
  so.obbs = opt.obbs;
  so.force = opt.reinstall;
  if (!EnsureGameData(win.sdl(), s, so)) {
    log::Info("instalacion cancelada o fallida: saliendo");
    log::Shutdown();
    std::fflush(nullptr);
    std::_Exit(0);
  }
  if (opt.install_only) {
    log::Info("--install-only: datos instalados, saliendo");
    log::Shutdown();
    std::fflush(nullptr);
    std::_Exit(0);
  }
  log::Info("lib: {}", s.lib.string());
  log::Info("obb: {}  datos: {}  saves: {}  videos: {}", s.vfs.obb_dir.string(), s.vfs.data_dir.string(), s.vfs.saves_dir.string(),
            s.videos_dir.string());
  if (!std::filesystem::exists(s.lib, ec)) {
    Fatal("No se encuentra libZombieWood.so en:\n" + s.lib.string() +
          "\n\nIndica \"game_dir\" (o \"lib\") en zombiewood.json o borra la carpeta data/ para reinstalar desde el APK.");
    return 2;
  }
  if (const auto db = paths::Home() / "gamecontrollerdb.txt"; std::filesystem::exists(db, ec)) {
    const int n = SDL_GameControllerAddMappingsFromFile(db.string().c_str());
    log::Info("gamecontrollerdb.txt: {} mapeos", n);
  }

  // Copias de seguridad de la partida (antes de que el juego toque nada).
  static saves::Backup backup;
  backup.Start(s.vfs.saves_dir, paths::Home() / "saves_backup", s.backups_keep);

  // --- HLE + carga (CONTRACTS §9) ---
  if (!GuestMemory::Init()) {
    Fatal("No se pudo reservar la memoria guest (4 GiB de espacio de direcciones).");
    return 2;
  }
  hle::libc::ConfigureVfs(s.vfs);
  hle::libc::Register();
  hle::gles::Register();
  hle::audio::Register();
  jni::Register();
  if (const char* dump = std::getenv("ZW_AUDIO_DUMP")) g_audio_dump = std::fopen(dump, "wb");
  if (!opt.no_audio)
    jni::SetAudioTrackBackend(
        [](int st, int r, int c, int e, int b, int m) { return std::make_unique<SdlTrack>(st, r, c, e, b, m); });

  auto& jc = jni::config();
  jc.screen_w = s.internal_w;
  jc.screen_h = s.internal_h;
  jc.language = s.language;
  jc.assets_dir = s.assets_dir;
  jc.prefs_file = s.vfs.saves_dir / "zw_prefs.json";
  if (!std::filesystem::exists(s.vfs.obb_dir / jc.main_obb, ec))
    log::Error("no existe el OBB principal: {}", (s.vfs.obb_dir / jc.main_obb).string());
  if (!std::filesystem::exists(s.vfs.obb_dir / jc.patch_obb, ec)) {
    log::Warn("no existe el OBB de parche ({}): se omite", jc.patch_obb);
    jc.patch_obb.clear();
  }
  jni::hooks().send_to_background = [] { PostUser(kUserMinimize); };
  jni::hooks().set_current_context = [](int) { return true; };

  if (s.follow_window) {
    int dw, dh;
    SDL_GL_GetDrawableSize(win.sdl(), &dw, &dh);
    jc.screen_w = dw;
    jc.screen_h = dh;
  }
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  win.SwapBuffers();

  loader::Module* m = loader::Load(s.lib);
  if (!m) {
    Fatal("No se pudo cargar " + s.lib.string() + " (ver el log).");
    return 2;
  }
  std::size_t no_handler = 0;
  for (const auto& imp : m->imports())
    if (imp.via == loader::ImportInfo::Via::HleStub && !imp.has_handler) {
      ++no_handler;
      log::Warn("import sin handler: {}", imp.name);
    }
  log::Info("{} cargada en 0x{:08x}: {} imports, {} sin handler", m->name(), m->base(), m->imports().size(), no_handler);

  // --- pasos 0-7 (hilo UI) ---
  bool ok = BootStep("paso 0: .init_array", [&] { loader::RunInit(*m); }) &&
            BootStep("paso 0: JNI_OnLoad", [&] {
              const auto v = loader::CallJniOnLoad(*m, jni::JavaVM());
              if (!v || *v != 0x10004) throw std::runtime_error("JNI_OnLoad no devolvio 0x10004");
            }) &&
            BootStep("paso 2: Game.nativeSetGPUInfo", [&] { jni::call_native("Game_nativeSetGPUInfo", jc.gpu_name); }) &&
            BootStep("paso 4: GL2JNILib.init (createView -> GameRenderer.nativeInit)", [] { jni::call_native("GL2JNILib_init"); }) &&
            BootStep("paso 5: Game.nativeInit", [] { jni::call_native("Game_nativeInit"); });
  if (ok) {
    // Paso 7 y nativeInit de las clases de utilidades (opcionales: solo cachean clases/IDs).
    for (const char* n : {"GLUtils_SUtils_nativeInit", "GLUtils_Device_nativeInit", "DataSharing_nativeInit",
                          "PushNotification_C2DMAndroidUtils_nativeInit", "SendInfo_initMethods",
                          "Java_com_gameloft_GLSocialLib_PlatformAndroid_nativeInit",
                          "Java_com_gameloft_GLSocialLib_facebook_FacebookAndroidGLSocialLib_nativeInit",
                          "Java_com_gameloft_GLSocialLib_GameAPI_GameAPIAndroidGLSocialLib_nativeInit"}) {
      if (!jni::FindNative(n)) continue;
      const std::string what = std::string("paso 7: ") + n;
      BootStep(what.c_str(), [n] { jni::call_native(n); });
    }
  }
  if (!ok) {
    Fatal("El arranque del juego fallo (ver logs/zombiewood.log).");
    log::Shutdown();
    std::fflush(nullptr);
    std::_Exit(3);
  }

  // --- hilo GL ---
  SDL_GL_MakeCurrent(win.sdl(), nullptr);
  GlThread gl(s, opt, win, &backup);
  std::thread gl_thread([&gl] {
    gl.Run();
    threads::DetachCurrent();
  });

  // --- bucle de eventos (hilo UI) ---
  auto push_drawable = [&] {
    int dw, dh;
    SDL_GL_GetDrawableSize(win.sdl(), &dw, &dh);
    g_sh.Push({Ev::Drawable, dw, dh});
  };
  auto to_drawable = [&](int x, int y, int& ox, int& oy) {
    int ww, wh, dw, dh;
    SDL_GetWindowSize(win.sdl(), &ww, &wh);
    SDL_GL_GetDrawableSize(win.sdl(), &dw, &dh);
    ox = ww > 0 ? x * dw / ww : x;
    oy = wh > 0 ? y * dh / wh : y;
  };
  std::vector<SDL_FingerID> fingers;  // dedo SDL -> puntero 10 + indice
  auto finger_slot = [&](SDL_FingerID id, bool add) {
    for (std::size_t i = 0; i < fingers.size(); ++i)
      if (fingers[i] == id) return static_cast<int>(i);
    if (!add) return -1;
    for (std::size_t i = 0; i < fingers.size(); ++i)
      if (fingers[i] == -1) {
        fingers[i] = id;
        return static_cast<int>(i);
      }
    fingers.push_back(id);
    return static_cast<int>(fingers.size() - 1);
  };
  bool fullscreen = s.fullscreen;
  auto push_raw = [](Ev e, const SDL_Event& raw) {
    e.raw = raw;
    g_sh.Push(e);
  };
  auto last_title = Clock::now();
  bool quit_sent = false;
  std::set<SDL_JoystickID> raw_joys;  // joysticks sin mapeo de mando abiertos en crudo
  bool pad_seen = false;              // para registrar la primera entrada de mando recibida
  while (!g_sh.done) {
    SDL_Event ev;
    if (!SDL_WaitEventTimeout(&ev, 100)) ev.type = 0;
    do {
      switch (ev.type) {
        case SDL_QUIT:
          if (!quit_sent) g_sh.Push({Ev::Quit});
          quit_sent = true;
          break;
        case SDL_WINDOWEVENT:
          switch (ev.window.event) {
            case SDL_WINDOWEVENT_CLOSE:
              if (!quit_sent) g_sh.Push({Ev::Quit});
              quit_sent = true;
              break;
            case SDL_WINDOWEVENT_SIZE_CHANGED: push_drawable(); break;
            case SDL_WINDOWEVENT_MINIMIZED: g_sh.Push({Ev::Pause}); break;
            case SDL_WINDOWEVENT_RESTORED: g_sh.Push({Ev::Resume}); break;
            case SDL_WINDOWEVENT_FOCUS_LOST:
              if (s.pause_on_focus_loss) g_sh.Push({Ev::Pause});
              break;
            case SDL_WINDOWEVENT_FOCUS_GAINED:
              if (s.pause_on_focus_loss) g_sh.Push({Ev::Resume});
              break;
          }
          break;
        case SDL_KEYDOWN:
          if (ev.key.repeat) break;
          if (ev.key.keysym.scancode == SDL_SCANCODE_F12) {
            g_sh.Push({Ev::Shot});
          } else if (ev.key.keysym.scancode == SDL_SCANCODE_F1) {
            g_sh.Push({Ev::ToggleMenu});
          } else if (ev.key.keysym.scancode == SDL_SCANCODE_F11 ||
                     (ev.key.keysym.scancode == SDL_SCANCODE_RETURN && (ev.key.keysym.mod & KMOD_ALT))) {
            fullscreen = !fullscreen;
            SDL_SetWindowFullscreen(win.sdl(), fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
            g_sh.Push({Ev::Fullscreen, fullscreen ? 1 : 0});
          } else {
            push_raw({Ev::Key, ev.key.keysym.scancode, 1}, ev);
          }
          break;
        case SDL_KEYUP: push_raw({Ev::Key, ev.key.keysym.scancode, 0}, ev); break;
        case SDL_TEXTINPUT:
        case SDL_MOUSEWHEEL:
          push_raw({Ev::Sdl}, ev);
          break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP: {
          if (ev.button.which == SDL_TOUCH_MOUSEID) break;
          int x, y;
          to_drawable(ev.button.x, ev.button.y, x, y);
          push_raw({Ev::MouseButton, ev.button.button, ev.type == SDL_MOUSEBUTTONDOWN, x, y}, ev);
          break;
        }
        case SDL_MOUSEMOTION: {
          if (ev.motion.which == SDL_TOUCH_MOUSEID) break;
          int x, y;
          to_drawable(ev.motion.x, ev.motion.y, x, y);
          push_raw({Ev::MouseMove, 0, 0, x, y}, ev);
          break;
        }
        case SDL_FINGERDOWN:
        case SDL_FINGERUP:
        case SDL_FINGERMOTION: {
          const int slot = finger_slot(ev.tfinger.fingerId, ev.type == SDL_FINGERDOWN);
          if (slot < 0) break;
          int dw, dh;
          SDL_GL_GetDrawableSize(win.sdl(), &dw, &dh);
          const int action = ev.type == SDL_FINGERDOWN ? 1 : ev.type == SDL_FINGERMOTION ? 2 : 0;
          g_sh.Push({Ev::Finger, action, 10 + slot, static_cast<int>(ev.tfinger.x * dw), static_cast<int>(ev.tfinger.y * dh)});
          if (ev.type == SDL_FINGERUP) fingers[slot] = -1;
          break;
        }
        case SDL_CONTROLLERDEVICEADDED:
          if (SDL_GameController* c = SDL_GameControllerOpen(ev.cdevice.which)) {
            SDL_Joystick* j = SDL_GameControllerGetJoystick(c);
            char guid[64] = {};
            SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(j), guid, sizeof guid);
            const char* types[] = {"desconocido", "Xbox 360", "Xbox One", "PS3", "PS4", "Nintendo Switch Pro", "virtual", "PS5"};
            const int t = static_cast<int>(SDL_GameControllerGetType(c));
            log::Info("mando conectado: {} (tipo {}, {} ejes, {} botones, GUID {}, driver {})",
                      SDL_GameControllerName(c) ? SDL_GameControllerName(c) : "?", t >= 0 && t < 8 ? types[t] : "otro",
                      SDL_JoystickNumAxes(j), SDL_JoystickNumButtons(j), guid,
                      SDL_GetHintBoolean(SDL_HINT_JOYSTICK_HIDAPI, SDL_TRUE) ? "HIDAPI" : "compat");
          } else {
            log::Warn("mando: SDL_GameControllerOpen fallo: {}", SDL_GetError());
          }
          break;
        case SDL_CONTROLLERDEVICEREMOVED:
          if (SDL_GameController* c = SDL_GameControllerFromInstanceID(ev.cdevice.which)) SDL_GameControllerClose(c);
          log::Info("mando desconectado");
          break;
        case SDL_JOYDEVICEADDED:
          // Joystick que SDL no reconoce como mando estandar: se abre en crudo y se traduce por indices
          // (ejes 0-3 = sticks, botones 0..N = botones del mando) para que al menos se pueda remapear.
          if (!SDL_IsGameController(ev.jdevice.which)) {
            if (SDL_Joystick* j = SDL_JoystickOpen(ev.jdevice.which)) {
              raw_joys.insert(SDL_JoystickInstanceID(j));
              log::Warn("joystick sin mapeo de mando: {} ({} ejes, {} botones). Se usa en modo crudo; remapea en F1 > Controles.",
                        SDL_JoystickName(j) ? SDL_JoystickName(j) : "?", SDL_JoystickNumAxes(j), SDL_JoystickNumButtons(j));
            }
          }
          break;
        case SDL_JOYDEVICEREMOVED:
          if (raw_joys.erase(ev.jdevice.which))
            if (SDL_Joystick* j = SDL_JoystickFromInstanceID(ev.jdevice.which)) SDL_JoystickClose(j);
          break;
        case SDL_JOYBUTTONDOWN:
        case SDL_JOYBUTTONUP:
          if (raw_joys.count(ev.jbutton.which) && ev.jbutton.button < SDL_CONTROLLER_BUTTON_MAX)
            g_sh.Push({Ev::PadButton, ev.jbutton.button, ev.type == SDL_JOYBUTTONDOWN});
          break;
        case SDL_JOYAXISMOTION:
          if (raw_joys.count(ev.jaxis.which) && ev.jaxis.axis < SDL_CONTROLLER_AXIS_MAX) {
            Ev e{Ev::PadAxis, ev.jaxis.axis};
            e.f = std::clamp(ev.jaxis.value / 32767.0f, -1.0f, 1.0f);
            g_sh.Push(e);
          }
          break;
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP:
          if (!pad_seen) {
            pad_seen = true;
            log::Info("mando: primera entrada recibida (boton {})",
                      SDL_GameControllerGetStringForButton(static_cast<SDL_GameControllerButton>(ev.cbutton.button)));
          }
          push_raw({Ev::PadButton, ev.cbutton.button, ev.type == SDL_CONTROLLERBUTTONDOWN}, ev);
          break;
        case SDL_CONTROLLERAXISMOTION: {
          if (!pad_seen && std::abs(ev.caxis.value) > 12000) {
            pad_seen = true;
            log::Info("mando: primera entrada recibida (eje {})",
                      SDL_GameControllerGetStringForAxis(static_cast<SDL_GameControllerAxis>(ev.caxis.axis)));
          }
          Ev e{Ev::PadAxis, ev.caxis.axis};
          e.f = std::clamp(ev.caxis.value / 32767.0f, -1.0f, 1.0f);
          g_sh.Push(e);
          break;
        }
        default:
          if (ev.type == g_user_event && ev.user.code == kUserMinimize) SDL_MinimizeWindow(win.sdl());
          if (ev.type == g_user_event && ev.user.code == kUserFullscreen) {
            fullscreen = reinterpret_cast<std::intptr_t>(ev.user.data1) != 0;
            SDL_SetWindowFullscreen(win.sdl(), fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
          }
          if (ev.type == g_user_event && ev.user.code == kUserCursor) {
            const int size = static_cast<int>(reinterpret_cast<std::intptr_t>(ev.user.data1));
            cursor::Apply(size > 0 ? "zombie" : "system", size);
          }
          break;
      }
    } while (SDL_PollEvent(&ev));
    if (Clock::now() - last_title > std::chrono::seconds(1)) {
      last_title = Clock::now();
      const std::string t = std::format("Zombiewood - {:.0f} fps (step {:.1f} ms)", g_sh.fps.load(), g_sh.step_ms.load());
      SDL_SetWindowTitle(win.sdl(), t.c_str());
    }
  }
  gl_thread.join();
  ReportUnimplemented();
  const int rc = g_sh.rc;
  backup.Stop();
  log::Info("saliendo con codigo {}", rc);
  log::Shutdown();
  // Quedan hilos guest vivos (Vox, pool de tareas...): no se destruye nada, se termina el proceso.
  std::fflush(nullptr);
  std::_Exit(rc);
}

}  // namespace zw
