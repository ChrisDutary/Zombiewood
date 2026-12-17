#include "frontend/setup.h"

#include <GLES2/gl2.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <thread>
#include <utility>
#include <vector>

#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl2.h"
#include "core/config.h"
#include "core/log.h"
#include "core/paths.h"
#include "frontend/i18n.h"
#include "frontend/platform.h"
#include "frontend/png.h"
#include "frontend/settings.h"
#include "imgui.h"
#include "installer/installer.h"

namespace zw {
namespace fs = std::filesystem;
namespace {

std::string U8(const fs::path& p) { return PathToUtf8(p); }

// El instalador (zw_installer) no depende del frontend y escribe sus mensajes en espanol, con nombres de archivo y
// numeros intercalados: aqui se traducen por fragmentos para mostrarlos en el asistente. El log queda como estaba.
std::string TrInstaller(std::string msg) {
  static const char* const kParts[] = {
      "cancelado por el usuario", "no se puede abrir ", "lectura fuera del fichero (ZIP danado?)",
      "no es un ZIP/APK valido (sin directorio central)", "cabecera local ZIP invalida: ", "metodo ZIP ", " no soportado",
      "datos deflate corruptos", "entrada truncada", "CRC incorrecto (APK danado o incompleto)", "CRC incorrecto (APK danado)",
      " truncado", "no se puede escribir ", "disco lleno o error de escritura: ", "Extrayendo ", "Copiando ", "Leyendo el APK",
      "el APK no contiene ", " no contiene ", " (no es Zombiewood?)", " ni assets/", "falta el OBB principal (",
      "Elige el APK grande (con ", ") o indica los .obb.", "falta el OBB de parche (", "el juego arrancara sin el.",
      "OBB no esperado (otra version?): ", "OBB main con SHA-256 desconocido: version distinta o archivo danado.",
      "OBB patch con SHA-256 desconocido: version distinta o archivo danado.", " tiene un SHA-256 desconocido (",
      "no es la version ", " soportada; puede no funcionar.", "libgenerator.so distinto del esperado (no lo usa el port).",
      "infoversion.txt dice ", " (soportada: "};
  for (const char* es : kParts) {
    const char* tr = T(es);
    if (tr == es) continue;
    const std::size_t n = std::char_traits<char>::length(es);
    for (std::size_t i = msg.find(es); i != std::string::npos; i = msg.find(es, i + std::char_traits<char>::length(tr))) msg.replace(i, n, tr);
  }
  return msg;
}

class SetupUi {
 public:
  SetupUi(SDL_Window* w, Settings& s, const SetupOptions& o) : win_(w), s_(s), o_(o) {}

  bool Run() {
    IMGUI_CHECKVERSION();
    ctx_ = ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::StyleColorsDark();
    ImGui::GetStyle().ScaleAllSizes(1.25f);
    ImGui::GetIO().FontGlobalScale = 1.25f;
    ImGui_ImplSDL2_InitForOpenGL(win_, SDL_GL_GetCurrentContext());
    ImGui_ImplOpenGL3_Init("#version 100");
    if (!o_.install_apk.empty()) StartInstall(o_.install_apk, o_.obbs);
    bool ok = false;
    while (!done_) {
      SDL_Event ev;
      while (SDL_PollEvent(&ev)) {
        ImGui_ImplSDL2_ProcessEvent(&ev);
        if (ev.type == SDL_KEYDOWN) {
          log::Debug("setup: tecla {}", SDL_GetScancodeName(ev.key.keysym.scancode));
          // Enter: accion principal (tambien sin foco de ImGui; util para automatizar la prueba).
          if (ev.key.keysym.scancode == SDL_SCANCODE_RETURN || ev.key.keysym.scancode == SDL_SCANCODE_KP_ENTER) enter_ = true;
        }
        if (ev.type == SDL_QUIT || (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_CLOSE)) {
          prog_.cancel = true;
          quit_ = true;
        }
      }
      if (quit_ && !worker_.joinable()) break;
      if (state_ == State::Installing && prog_.finished) {
        worker_.join();
        state_ = res_.ok ? State::Done : State::Error;
        path_focused_ = false;
        if (res_.ok) OnInstalled();
        if (quit_) break;
        // --install sin avisos: continuar directamente.
        if (res_.ok && !o_.install_apk.empty()) {
          ok = true;
          done_ = true;
        }
      }
      Frame(ok);
      std::this_thread::sleep_for(std::chrono::milliseconds(state_ == State::Installing ? 16 : 8));
    }
    if (worker_.joinable()) {
      prog_.cancel = true;
      worker_.join();
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext(ctx_);
    return ok && !quit_;
  }

 private:
  enum class State { Welcome, Installing, Done, Error };

  void StartInstall(const fs::path& apk, std::vector<fs::path> obbs) {
    const auto info = installer::Inspect(apk);
    log::Info("setup: APK {}: zip {}, lib {}, archiveObbCache {} partes, game.apk {}, videos {}", U8(apk), info.ok, info.has_lib,
              info.obb_cache_parts, info.has_inner_apk, info.has_videos);
    if (!info.ok || !info.error.empty()) {
      Fail(T("El archivo elegido no es un APK de Zombiewood valido:\n") + (info.error.empty() ? std::string(T("ZIP ilegible")) : info.error));
      return;
    }
    if (!info.has_obb_cache && obbs.empty()) {
      obbs = installer::FindObbsNear(apk);
      if (obbs.empty()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Zombiewood",
                                 T("Este APK no trae los datos (OBB).\n\nElige ahora los archivos main.1501...obb y "
                                   "patch.15325...obb de tu copia del juego (normalmente en Android/obb/"
                                   "com.gameloft.android.ANMP.GloftZOHM)."),
                                 win_);
        obbs = PickObbDialog(win_);
        if (obbs.empty()) {
          Fail(platform::HasFileDialog() ? T("Sin los archivos .obb no se puede instalar el juego.")
                                         : T("Sin los archivos .obb no se puede instalar el juego.\nCopia main.1501...obb y "
                                             "patch.15325...obb junto al APK (o usa --obb=<archivo>) y vuelve a intentarlo."));
          return;
        }
      }
    }
    src_ = {apk, obbs};
    prog_.done = 0;
    prog_.total = 0;
    prog_.cancel = false;
    prog_.finished = false;
    state_ = State::Installing;
    worker_ = std::thread([this] { res_ = installer::Install(src_, paths::DefaultGameDir(), prog_); });
  }

  void Fail(std::string msg) {
    res_ = {};
    res_.error = std::move(msg);
    state_ = State::Error;
    path_focused_ = false;  // Enter desactiva el campo de texto: devolverle el foco para corregir la ruta sin clic
    log::Error("setup: {}", res_.error);
  }

  void OnInstalled() {
    // zombiewood.json: game_dir -> <home>/data (relativo), sin tocar el resto; recargar ajustes.
    auto cfg = LoadConfig();
    cfg["game_dir"] = "data";
    if (cfg.contains("vfs") && cfg["vfs"].is_object()) cfg["vfs"].erase("obb_dir");
    for (const char* k : {"lib", "assets_dir", "videos_dir"}) cfg.erase(k);
    SaveConfig(cfg);
    s_ = Settings::Load();
    s_.Save();  // escribe todas las claves con sus valores (documenta las opciones al usuario)
  }

  // Campo de texto para escribir o pegar (Ctrl+V) la ruta del APK. Es la unica via cuando no hay dialogo nativo
  // (Linux sin zenity ni kdialog); en el resto de casos no se muestra. `with_exit`: anadir el boton Salir.
  void PathField(float w, bool with_exit) {
    if (platform::HasFileDialog()) return;
    ImGui::Spacing();
    ImGui::TextUnformatted(T("Escribe o pega (Ctrl+V) la ruta completa del APK:"));
    ImGui::SetNextItemWidth(w - 260);
    if (!std::exchange(path_focused_, true)) ImGui::SetKeyboardFocusHere();  // listo para escribir/pegar sin clic
    const bool entered = ImGui::InputText("##apk_path", path_buf_, sizeof path_buf_, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    const bool clicked = ImGui::Button(T("Instalar"), ImVec2(120, 0));
    if (with_exit) {
      ImGui::SameLine();
      if (ImGui::Button(T("Salir"), ImVec2(120, 0))) done_ = true;
    }
    ImGui::TextDisabled("%s", T("Instala zenity o kdialog para tener un dialogo de archivos, o usa --install=<apk>."));
    if (entered || clicked || std::exchange(enter_, false)) {
      // Quitar espacios y comillas de los extremos (rutas arrastradas desde el gestor de archivos) y expandir ~.
      std::string p = path_buf_;
      const auto trim = [](std::string& s) {
        const char* ws = " \t\r\n'\"";
        const auto a = s.find_first_not_of(ws);
        const auto b = s.find_last_not_of(ws);
        s = a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
      };
      trim(p);
      if (p.rfind("file://", 0) == 0) p = p.substr(7);
      if (!p.empty() && p[0] == '~')
        if (const char* home = std::getenv("HOME")) p = std::string(home) + p.substr(1);
      if (!p.empty()) StartInstall(PathFromUtf8(p, fs::current_path()), o_.obbs);
    }
  }

  void Frame(bool& ok) {
    if (state_ == State::Installing || state_ == State::Error) enter_ = false;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::Begin("##setup", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::SetCursorPos(ImVec2(40, 30));
    ImGui::BeginGroup();
    ImGui::TextColored(ImVec4(0.55f, 0.85f, 0.35f, 1), T("ZOMBIEWOOD  -  port nativo para PC"));
    ImGui::Separator();
    ImGui::Spacing();
    const float w = std::min(vp->Size.x - 80, 900.0f);
    ImGui::PushTextWrapPos(40 + w);
    switch (state_) {
      case State::Welcome:
        ImGui::TextUnformatted(T("No se encontraron los datos del juego."));
        ImGui::Spacing();
        ImGui::TextUnformatted(
            T("Este port no incluye ningun archivo de Zombiewood: necesitas tu propia copia del juego para Android "
              "(version 1.5.3). Elige el APK:"));
        ImGui::BulletText(T("el APK grande (incluye assets/archiveObbCache.zip.00N con los OBB), o"));
        ImGui::BulletText(T("el APK original + los archivos main.1501...obb y patch.15325...obb."));
        ImGui::Spacing();
        ImGui::TextDisabled(T("Se extraera en: %s"), U8(paths::DefaultGameDir()).c_str());
        ImGui::Spacing();
        if (platform::HasFileDialog()) {
          if (ImGui::Button(T("Elegir APK... (Enter)"), ImVec2(260, 0)) || std::exchange(enter_, false)) {
            const auto apk = PickApkDialog(win_);
            if (!apk.empty()) StartInstall(apk, o_.obbs);
          }
          ImGui::SameLine();
          if (ImGui::Button(T("Salir"), ImVec2(120, 0))) done_ = true;
        }
        PathField(w, !platform::HasFileDialog());
        break;
      case State::Installing: {
        const double tot = static_cast<double>(prog_.total.load()), dn = static_cast<double>(prog_.done.load());
        const float frac = tot > 0 ? static_cast<float>(std::min(1.0, dn / tot)) : 0.0f;
        ImGui::Text(T("Instalando desde %s"), U8(src_.apk.filename()).c_str());
        ImGui::Spacing();
        ImGui::ProgressBar(frac, ImVec2(w, 0), std::format("{:.0f} / {:.0f} MB", dn / 1048576.0, tot / 1048576.0).c_str());
        ImGui::TextUnformatted(TrInstaller(prog_.Stage()).c_str());
        ImGui::Spacing();
        if (ImGui::Button(T("Cancelar"), ImVec2(160, 0))) prog_.cancel = true;
        break;
      }
      case State::Done:
        ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1), T("Instalacion completada (%zu archivos)."), res_.files.size());
        ImGui::Text("libZombieWood.so: %s", res_.version_ok ? T("version 1.5.3 verificada (SHA-256)") : T("VERSION NO VERIFICADA"));
        for (const auto& wmsg : res_.warnings) ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), T("Aviso: %s"), TrInstaller(wmsg).c_str());
        ImGui::Spacing();
        ImGui::TextDisabled(T("Pulsa F1 durante el juego para abrir el menu (graficos, audio, controles, carpetas)."));
        ImGui::Spacing();
        if (ImGui::Button(T("Jugar (Enter)"), ImVec2(180, 0)) || std::exchange(enter_, false)) {
          ok = true;
          done_ = true;
        }
        ImGui::SameLine();
        if (ImGui::Button(T("Abrir carpeta de datos"), ImVec2(260, 0))) paths::OpenFolder(paths::DefaultGameDir());
        break;
      case State::Error:
        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), T("No se pudo instalar:"));
        ImGui::TextUnformatted(TrInstaller(res_.error).c_str());
        ImGui::Spacing();
        if (platform::HasFileDialog()) {
          if (ImGui::Button(T("Elegir otro APK..."), ImVec2(240, 0))) {
            const auto apk = PickApkDialog(win_);
            if (!apk.empty()) StartInstall(apk, {});
          }
          ImGui::SameLine();
        }
        if (ImGui::Button(T("Ver logs"), ImVec2(140, 0))) paths::OpenFolder(paths::LogsDir());
        ImGui::SameLine();
        if (ImGui::Button(T("Salir"), ImVec2(120, 0))) done_ = true;
        PathField(w, false);
        break;
    }
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    ImGui::End();
    ImGui::Render();
    int dw, dh;
    SDL_GL_GetDrawableSize(win_, &dw, &dh);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, dw, dh);
    glClearColor(0.06f, 0.07f, 0.06f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    CaptureForQa(dw, dh);
    SDL_GL_SwapWindow(win_);
  }

  // QA: ZW_SETUP_SHOT=<prefijo> guarda una captura real del framebuffer del asistente (glReadPixels, antes del swap)
  // en <prefijo>_<estado>.png, 20 frames despues de entrar en cada estado. El asistente corre antes que el juego,
  // asi que los comandos de --script (wshot) no lo alcanzan.
  void CaptureForQa(int dw, int dh) {
    static const char* prefix = std::getenv("ZW_SETUP_SHOT");
    if (!prefix || !*prefix) return;
    if (state_ != shot_state_) {
      shot_state_ = state_;
      shot_frames_ = 0;
    }
    if (++shot_frames_ != 20) return;
    static const char* const kNames[] = {"welcome", "installing", "done", "error"};
    std::vector<std::uint8_t> px(static_cast<std::size_t>(dw) * dh * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, dw, dh, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    const fs::path file = PathFromUtf8(std::string(prefix) + "_" + kNames[static_cast<int>(state_)] + ".png", fs::current_path());
    if (WritePngRgba(file, px.data(), dw, dh, true)) log::Info("setup: captura {}", U8(file));
  }

  SDL_Window* win_;
  Settings& s_;
  const SetupOptions& o_;
  ImGuiContext* ctx_ = nullptr;
  State state_ = State::Welcome;
  State shot_state_ = State::Error;  // != Welcome: la primera captura es la de bienvenida
  int shot_frames_ = 0;
  installer::Progress prog_;
  installer::Source src_;
  installer::Result res_;
  std::thread worker_;
  bool done_ = false, quit_ = false, enter_ = false;
  char path_buf_[2048] = "";
  bool path_focused_ = false;
};

}  // namespace

fs::path PickApkDialog(SDL_Window* owner) {
  auto v = platform::OpenFileDialog(owner, T("Elige el APK de Zombiewood (1.5.3)"), T("APK de Android"), "apk", false);
  return v.empty() ? fs::path() : v.front();
}

std::vector<fs::path> PickObbDialog(SDL_Window* owner) {
  return platform::OpenFileDialog(owner, T("Elige los OBB de Zombiewood (main y patch)"), "OBB", "obb", true);
}

bool EnsureGameData(SDL_Window* win, Settings& s, const SetupOptions& o) {
  std::error_code ec;
  const bool have = fs::exists(s.lib, ec) && fs::exists(s.vfs.obb_dir / installer::kMainObbName, ec);
  if (have && !o.force && o.install_apk.empty()) return true;
  if (!have) log::Info("setup: faltan datos (lib {} / obb {}): asistente de instalacion", U8(s.lib), U8(s.vfs.obb_dir));
  SetupUi ui(win, s, o);
  return ui.Run();
}

}  // namespace zw
