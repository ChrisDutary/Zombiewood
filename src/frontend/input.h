// Input del port (T8): raton, teclado y mando -> eventos tactiles del juego (ANALYSIS §9).
// El juego no tiene soporte nativo de mando/teclado: todo se traduce a toques virtuales sobre los
// controles del HUD (stick izquierdo = mover, stick derecho = apuntar/disparar, botones) y a los dos
// keycodes Android que entiende (BACK = 4, MENU = 82, en key-up).
//
// Mapa configurable en zombiewood.json, objeto "input" (se fusiona sobre los valores por defecto;
// ver DefaultConfig() en input.cpp y docs/BUILD.md). Coordenadas normalizadas: x en [0,1] del ancho,
// y en [0,1] del alto de la resolucion interna; "radius" en fracciones del alto.
#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "frontend/nav_logic.h"

namespace zw::input {

// action: 1 = down, 2 = move, 0 = up (convencion de Game.nativeOnTouch). x, y en pixeles internos.
using TouchFn = std::function<void(int action, int x, int y, int id)>;
using KeyFn = std::function<void(int android_keycode)>;  // se entrega en key-up
using ButtonGate = std::function<bool(const std::string& name, float x, float y)>;  // x, y normalizados (o -1)
using ActionFn = std::function<void(const std::string& action)>;

inline constexpr int kMousePointer = 0, kMovePointer = 1, kAimPointer = 2, kFirstButtonPointer = 3;

class Mapper {
 public:
  static nlohmann::json DefaultConfig();
  // Defaults + config del usuario (merge_patch), con las acciones de "menu_nav" que le falten.
  static nlohmann::json Effective(const nlohmann::json& user);
  // `user` = objeto "input" de zombiewood.json (o null). Los nombres de tecla son los de SDL
  // (SDL_GetScancodeFromName: "W", "Space", "Left Shift"...); los de mando, los de SDL_GameController
  // ("a", "leftshoulder", "righttrigger"...).
  void Configure(const nlohmann::json& user);
  void SetScreen(int w, int h);

  // Eventos crudos (se llaman desde el hilo del juego, entre frames).
  void Key(int sdl_scancode, bool down);
  void PadButton(int sdl_button, bool down);
  void PadAxis(int sdl_axis, float value);                 // -1..1 (gatillos 0..1)
  void MouseButton(int sdl_button, bool down, int x, int y);  // x, y en pixeles internos
  void MouseMove(int x, int y);

  // Emite los toques/teclas pendientes. Llamar una vez por frame.
  void Update(const TouchFn& touch, const KeyFn& key);
  // Suelta todo lo pulsado (pausa / perdida de foco).
  void ReleaseAll(const TouchFn& touch);

  // v0.3.0: ultimo dispositivo usado (para ocultar sticks tactiles en modo auto y elegir las ayudas de botones).
  enum class Device { Keyboard, Mouse, Gamepad };
  Device last_device() const { return last_device_; }
  // Botones del HUD con su primera tecla y su primer boton de mando (para las ayudas en pantalla).
  struct HintSource {
    std::string name;
    float x = 0, y = 0;  // normalizado a la resolucion interna
    int key = -1;        // scancode SDL o -1
    int pad = -1;        // SDL_GameControllerButton o -1
  };
  std::vector<HintSource> HintSources() const;

  // Estado crudo del mando tal como lo recibe el mapeador (para el probador del menu F1).
  float pad_axis(int a) const { return a >= 0 && a < 8 ? pad_axes_[a] : 0.f; }
  bool pad_button(int b) const { return b >= 0 && b < 32 && pad_buttons_[b]; }
  bool any_pad_input() const { return any_pad_input_; }

  // Issue #11: navegacion de los menus del juego. En modo navegacion (fuera de escena o en pausa) los botones de mando
  // y teclas del grupo "menu_nav" (aceptar, arriba, abajo, izquierda, derecha, seccion anterior/siguiente) y el stick
  // de mover dejan de tocar el HUD y se convierten en ordenes; el resto (B = Atras, Start...) sigue igual. Update() las
  // acumula; TakeNav() las recoge una vez por frame.
  // Issue #19. Jugando (lo decide el bucle del juego) se activan los botones "when": "scene". La puerta decide en
  // cada pulsacion si un boton puede tocar su sitio (no, si debajo solo esta el stick de apuntar: "aceptar" sin ">>"
  // disparaba hacia abajo); el manejador recibe las acciones sin sitio en pantalla ("reload").
  void SetPlaying(bool on) { playing_ = on; }
  bool playing() const { return playing_; }
  void SetButtonGate(ButtonGate g) { gate_ = std::move(g); }
  void SetActionHandler(ActionFn f) { action_ = std::move(f); }

  enum class NavCmd { Up, Down, Left, Right, Confirm, TabPrev, TabNext };
  void SetNavMode(bool on);
  bool nav_mode() const { return nav_mode_; }
  std::vector<NavCmd> TakeNav() { return std::exchange(nav_cmds_, {}); }
  // ¿El ultimo dispositivo usado fue el mando (o una tecla de navegacion)? Entonces se dibuja el foco.
  bool nav_input_last() const { return last_device_ == Device::Gamepad || (last_device_ == Device::Keyboard && nav_key_last_); }
  // Primer boton de mando de una accion de navegacion ("confirm", "up"...) o de una tecla Android (4 = Atras); -1 si no hay.
  int NavPadButton(const std::string& name) const;
  int AndroidKeyPadButton(int code) const;

 private:
  struct Binding {
    std::vector<int> keys, pad_buttons, pad_triggers;
  };
  struct Stick {
    float x = 0, y = 0, radius = 0.1f;
    int key_up = -1, key_down = -1, key_left = -1, key_right = -1;
    int axis_x = -1, axis_y = -1;
    int pointer = 0;
    bool active = false;
    int last_x = 0, last_y = 0;
  };
  struct Button {
    std::string name;
    std::string action;      // issue #19: "reload" = no toca la pantalla, llama al manejador de acciones
    bool scene_only = false;  // "when": "scene": solo jugando (poderes, tienda, recargar)
    float x = 0, y = 0;
    Binding bind;
    int pointer = 0;
    bool active = false;
  };
  struct AndroidKey {
    int code = 0;
    Binding bind;
    bool was_down = false;
  };

  struct NavAction {
    std::string name;
    Binding bind;
  };

  static Binding ParseBinding(const nlohmann::json& j);
  static void ParseStick(const nlohmann::json& j, Stick& s);
  // `masked` = en modo navegacion, ignorar las teclas/botones reservados para navegar.
  // `scene_masked` = jugando, ignorar los botones del mando de los botones de escena (para las teclas Android).
  bool Pressed(const Binding& b, bool masked = false, bool scene_masked = false) const;
  bool Hit(const Binding& b, bool masked = false, bool scene_masked = false) const;  // pulsado desde el ultimo Update
  bool KeyDown(int sc) const { return sc >= 0 && sc < 512 && keys_[sc]; }
  void UpdateStick(Stick& s, float vx, float vy, const TouchFn& touch);

  int w_ = 1280, h_ = 720;
  bool keys_[512] = {};
  bool pad_buttons_[32] = {};
  // v0.2.2: pulsaciones "enganchadas" hasta el siguiente Update. Antes, pulsar y soltar dentro del mismo
  // frame se perdia (bug B2: el primer Esc no hacia nada; toques rapidos de boton del mando ignorados).
  bool key_hit_[512] = {};
  bool pad_hit_[32] = {};
  bool any_pad_input_ = false;
  Device last_device_ = Device::Keyboard;
  float pad_axes_[8] = {};
  float deadzone_ = 0.25f, trigger_threshold_ = 0.4f;
  bool mouse_touch_ = true;
  int mouse_aim_button_ = 3;  // SDL_BUTTON_RIGHT; 0 = desactivado
  float player_x_ = 0.5f, player_y_ = 0.5f;
  Stick move_, aim_;
  std::vector<Button> buttons_;
  bool scene_pad_mask_[32] = {}, claimed_pad_[32] = {}, claimed_key_[512] = {};
  bool playing_ = false;
  ButtonGate gate_;
  ActionFn action_;
  std::vector<AndroidKey> android_keys_;
  // navegacion de menus (issue #11)
  std::vector<NavAction> nav_;
  bool nav_mode_ = false, nav_key_last_ = false;
  bool nav_key_mask_[512] = {}, nav_pad_mask_[32] = {};
  nav::Repeater nav_rep_;
  std::vector<NavCmd> nav_cmds_;
  void UpdateNav();
  // raton
  bool mouse_left_ = false, mouse_aim_ = false;
  int mouse_x_ = 0, mouse_y_ = 0;
  struct MouseEv {
    int action, x, y;
  };
  std::vector<MouseEv> mouse_queue_;
};

}  // namespace zw::input
