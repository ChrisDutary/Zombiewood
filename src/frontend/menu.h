// Menu ImGui del port (T9), estilo Ship of Harkinian: barra superior que se muestra/oculta con F1.
// Vive en el hilo GL (el del contexto): se dibuja sobre la imagen ya escalada, justo antes del swap.
#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <SDL.h>
#include <nlohmann/json.hpp>

struct ImGuiContext;

namespace zw {

struct Settings;
namespace input { class Mapper; }

struct MenuStats {
  float fps = 0, step_ms = 0;
  long long frame = 0;
  int internal_w = 0, internal_h = 0, window_w = 0, window_h = 0;
  bool paused = false;
  std::string renderer;  // GL_RENDERER
};

// Ayuda de boton en pantalla (v0.3.0): posicion en pixeles de la ventana y que dibujar.
struct ButtonHint {
  enum Glyph { Key, PsCross, PsCircle, PsSquare, PsTriangle, PsCreate, PadText } glyph = Key;
  float x = 0, y = 0;  // centro de la insignia
  std::string text;    // tecla ("E", "Space") o boton ("RB", "A", "R1")
};

// Issue #11: foco de la navegacion con mando sobre un boton del juego (pixeles de la ventana) y leyenda de botones.
struct NavHighlight {
  bool visible = false;
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  // Issue #19: contorno del boton (en la ventana); si esta, se dibuja en vez del rectangulo.
  std::vector<std::vector<std::pair<float, float>>> outline;
  bool box = true;  // issue #19: false = el juego ya muestra la seleccion (focus_in); solo la leyenda
  std::vector<std::pair<ButtonHint, std::string>> legend;  // insignia + texto ya traducido ("Aceptar", "Atras")
};

// Acciones que el menu pide al hilo GL / UI.
struct MenuActions {
  std::function<void()> apply_vsync;           // SDL_GL_SetSwapInterval segun settings
  std::function<void(bool)> set_fullscreen;    // se ejecuta en el hilo UI
  std::function<void()> apply_resolution;      // internal_w/h / follow_window cambiados
  std::function<void()> apply_audio;           // volume / mute cambiados
  std::function<void()> apply_input;           // settings.input cambiado
  std::function<void()> apply_cursor;          // cursor / cursor_size cambiados (se aplica en el hilo UI)
  std::function<void(bool)> set_paused;
  std::function<void()> screenshot;
  std::function<void()> backup_now;
  std::function<void()> quit;
};

class Menu {
 public:
  void Init(SDL_Window* win, Settings& s, input::Mapper& mapper, MenuActions actions);
  void Shutdown();
  bool initialized() const { return ctx_ != nullptr; }

  void Toggle();
  // Abre una ventana del menu por nombre ("graphics", "audio", "controls", "about"); para pruebas/capturas.
  void Open(const std::string& which);
  // Empieza a esperar la tecla/boton para un control ("move_stick.up", "buttons.0"...); para pruebas.
  void StartCapture(const std::string& target, bool add = false);
  bool bar_visible() const { return bar_; }
  // ¿Hay que dibujar algo este frame? (barra, ventanas, contador de FPS, ayudas de botones o aviso)
  bool Active() const;
  // Ayudas de botones a dibujar este frame (vacio = ninguna).
  void SetHints(std::vector<ButtonHint> hints) { hints_ = std::move(hints); }
  void SetNavHighlight(NavHighlight h) { nav_ = std::move(h); }
  // Entrega un evento SDL a ImGui (solo si la barra esta visible). Devuelve true si el menu se lo queda
  // (no debe llegar al juego): captura de tecla para remapear, o ImGui quiere raton/teclado.
  bool ProcessEvent(const SDL_Event& e);
  // Dibuja el menu en el framebuffer 0 (drawable dw x dh). Llamar con el contexto GL actual.
  void Draw(int dw, int dh, const MenuStats& st);

 private:
  void DrawMenuBar(const MenuStats& st);
  void DrawGraphics();
  void DrawAudio();
  void DrawControls();
  void DrawAbout(const MenuStats& st);
  void DrawFps(const MenuStats& st);
  void DrawHints();
  void DrawNav();
  bool ToastVisible() const;
  void DrawUpdateToast();
  void Changed();  // guarda zombiewood.json

  SDL_Window* win_ = nullptr;
  Settings* s_ = nullptr;
  input::Mapper* mapper_ = nullptr;
  MenuActions act_;
  ImGuiContext* ctx_ = nullptr;
  bool bar_ = false;
  bool show_graphics_ = false, show_audio_ = false, show_controls_ = false, show_about_ = false;
  // Remapeo: ruta json del destino ("move_stick/keys/up", "buttons/2", "android_keys/0") y modo.
  std::string capture_;
  bool capture_add_ = false;
  // Asistente de mapeo con el mando (v0.2.2): lista de destinos a capturar en orden; solo acepta botones de mando.
  std::vector<std::string> wizard_;
  std::size_t wizard_pos_ = 0;
  void WizardAdvance();
  void DrawGamepad(nlohmann::json& cfg, bool& changed);
  std::string status_;
  double status_until_ = 0;
  std::vector<ButtonHint> hints_;
  NavHighlight nav_;
  double update_toast_until_ = -1;  // -1 = aun no mostrado
};

}  // namespace zw
