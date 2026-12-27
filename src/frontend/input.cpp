#include "frontend/input.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>

#include "core/log.h"

namespace zw::input {

// Posiciones medidas sobre capturas del HUD a 1280x720 (sticks: centros (170,590) y (1108,590), radio ~82 px;
// botiquin "USE" (1195,390); arma (1150,70); pausa (62,42); boton verde ">>" de dialogos (1095,670)).
nlohmann::json Mapper::DefaultConfig() {
  return nlohmann::json::parse(R"json({
    "deadzone": 0.25,
    "trigger_threshold": 0.4,
    "mouse_touch": true,
    "mouse_aim_button": "right",
    "player_pos": [0.5, 0.45],
    "move_stick": { "x": 0.133, "y": 0.82, "radius": 0.105,
                    "keys": { "up": "W", "down": "S", "left": "A", "right": "D" }, "pad_stick": "left" },
    "aim_stick":  { "x": 0.866, "y": 0.82, "radius": 0.105,
                    "keys": { "up": "Up", "down": "Down", "left": "Left", "right": "Right" }, "pad_stick": "right" },
    "buttons": [
      { "name": "botiquin", "x": 0.934, "y": 0.542, "keys": ["E", "F"],     "pad": ["y"] },
      { "name": "arma",     "x": 0.900, "y": 0.100, "keys": ["Q"],          "pad": ["leftshoulder"] },
      { "name": "pausa",    "x": 0.048, "y": 0.058, "keys": ["P", "Return"], "pad": ["start"] },
      { "name": "aceptar",  "x": 0.855, "y": 0.930, "keys": ["Space"],      "pad": ["a"] },
      { "name": "poder izquierda arriba", "x": 0.066, "y": 0.317, "keys": ["1"], "pad": ["x"], "when": "scene" },
      { "name": "poder izquierda abajo",  "x": 0.066, "y": 0.517, "keys": ["2"], "pad": ["b"], "when": "scene" },
      { "name": "poder derecha",          "x": 0.928, "y": 0.333, "keys": ["3"], "pad": ["a"], "when": "scene" },
      { "name": "tienda",                 "x": 0.525, "y": 0.967, "keys": [],    "pad": ["back"], "when": "scene" },
      { "name": "recargar", "action": "reload", "x": 0.950, "y": 0.160, "keys": ["R"], "pad": ["rightshoulder"], "when": "scene" }
    ],
    "android_keys": [
      { "code": 4,  "keys": ["Escape", "Backspace"], "pad": ["back", "b"] },
      { "code": 82, "keys": ["Tab"], "pad": ["guide"] }
    ],
    "menu_nav": [
      { "name": "confirm", "keys": [], "pad": ["a"] },
      { "name": "up",      "keys": [], "pad": ["dpup"] },
      { "name": "down",    "keys": [], "pad": ["dpdown"] },
      { "name": "left",    "keys": [], "pad": ["dpleft"] },
      { "name": "right",   "keys": [], "pad": ["dpright"] },
      { "name": "tab_prev", "keys": [], "pad": ["leftshoulder"] },
      { "name": "tab_next", "keys": [], "pad": ["rightshoulder"] }
    ]
  })json");
}

namespace {
int Scancode(const std::string& name) {
  const SDL_Scancode sc = SDL_GetScancodeFromName(name.c_str());
  if (sc == SDL_SCANCODE_UNKNOWN) log::Warn("[input] tecla desconocida en la config: \"{}\"", name);
  return sc == SDL_SCANCODE_UNKNOWN ? -1 : static_cast<int>(sc);
}
float Num(const nlohmann::json& j, const char* k, float def) {
  return j.is_object() && j.contains(k) && j[k].is_number() ? j[k].get<float>() : def;
}
std::string Str(const nlohmann::json& j, const char* k, const std::string& def = {}) {
  return j.is_object() && j.contains(k) && j[k].is_string() ? j[k].get<std::string>() : def;
}
}  // namespace

Mapper::Binding Mapper::ParseBinding(const nlohmann::json& j) {
  Binding b;
  if (j.contains("keys") && j["keys"].is_array())
    for (const auto& k : j["keys"])
      if (k.is_string())
        if (int sc = Scancode(k.get<std::string>()); sc >= 0) b.keys.push_back(sc);
  if (j.contains("pad") && j["pad"].is_array())
    for (const auto& p : j["pad"]) {
      if (!p.is_string()) continue;
      const std::string n = p.get<std::string>();
      if (auto btn = SDL_GameControllerGetButtonFromString(n.c_str()); btn != SDL_CONTROLLER_BUTTON_INVALID) {
        b.pad_buttons.push_back(btn);
      } else if (auto ax = SDL_GameControllerGetAxisFromString(n.c_str()); ax != SDL_CONTROLLER_AXIS_INVALID) {
        b.pad_triggers.push_back(ax);
      } else {
        log::Warn("[input] boton de mando desconocido en la config: \"{}\"", n);
      }
    }
  return b;
}

void Mapper::ParseStick(const nlohmann::json& j, Stick& s) {
  s.x = Num(j, "x", s.x);
  s.y = Num(j, "y", s.y);
  s.radius = Num(j, "radius", s.radius);
  if (j.contains("keys") && j["keys"].is_object()) {
    const auto& k = j["keys"];
    auto get = [&](const char* n) { return k.contains(n) && k[n].is_string() ? Scancode(k[n].get<std::string>()) : -1; };
    s.key_up = get("up");
    s.key_down = get("down");
    s.key_left = get("left");
    s.key_right = get("right");
  }
  const std::string ps = Str(j, "pad_stick");
  if (ps == "left") {
    s.axis_x = SDL_CONTROLLER_AXIS_LEFTX;
    s.axis_y = SDL_CONTROLLER_AXIS_LEFTY;
  } else if (ps == "right") {
    s.axis_x = SDL_CONTROLLER_AXIS_RIGHTX;
    s.axis_y = SDL_CONTROLLER_AXIS_RIGHTY;
  } else {
    s.axis_x = s.axis_y = -1;
  }
}

nlohmann::json Mapper::Effective(const nlohmann::json& user) {
  nlohmann::json cfg = DefaultConfig();
  const nlohmann::json defaults_nav = cfg["menu_nav"];
  if (user.is_object()) cfg.merge_patch(user);
  // merge_patch cambia las listas enteras: a un "menu_nav" guardado por una version anterior le faltarian las acciones
  // nuevas (tab_prev / tab_next). Se anaden con su asignacion por defecto.
  if (cfg["menu_nav"].is_array() && cfg["menu_nav"] != defaults_nav)
    for (const auto& d : defaults_nav) {
      const std::string name = d.value("name", std::string());
      const bool has = std::any_of(cfg["menu_nav"].begin(), cfg["menu_nav"].end(), [&](const nlohmann::json& j) {
        return j.is_object() && j.value("name", std::string()) == name;
      });
      if (!has) cfg["menu_nav"].push_back(d);
    }
  // Issue #19: lo mismo con los botones nuevos (poderes, tienda, recargar) en un "buttons" guardado antes. "arma"
  // tenia R y X por defecto (ahora son recargar y un poder): si sigue exactamente como el defecto viejo, se pasa al
  // nuevo. A un boton anadido se le quitan las teclas/botones que el usuario ya uso en otra cosa.
  const nlohmann::json defaults = DefaultConfig();
  if (cfg["buttons"].is_array() && cfg["buttons"] != defaults["buttons"]) {
    auto& arr = cfg["buttons"];
    for (auto& j : arr)
      if (j.is_object() && j.value("name", std::string()) == "arma" &&
          j.value("keys", nlohmann::json::array()) == nlohmann::json::array({"Q", "R"}) &&
          j.value("pad", nlohmann::json::array()) == nlohmann::json::array({"rightshoulder", "x"})) {
        j["keys"] = nlohmann::json::array({"Q"});
        j["pad"] = nlohmann::json::array({"leftshoulder"});
      }
    // La primera build de prueba del issue #19 tenia arma = RB y recargar = LB (sin sitio para la ayuda); el dueno
    // pidio recargar en R1: si siguen exactamente asi, se cambian.
    {
      nlohmann::json* arma = nullptr;
      nlohmann::json* rec = nullptr;
      for (auto& j : arr)
        if (j.is_object() && j.value("name", std::string()) == "arma") arma = &j;
        else if (j.is_object() && j.value("name", std::string()) == "recargar") rec = &j;
      if (arma && rec && (*arma).value("pad", nlohmann::json::array()) == nlohmann::json::array({"rightshoulder"}) &&
          (*rec).value("pad", nlohmann::json::array()) == nlohmann::json::array({"leftshoulder"})) {
        (*arma)["pad"] = nlohmann::json::array({"leftshoulder"});
        (*rec)["pad"] = nlohmann::json::array({"rightshoulder"});
      }
      if (rec && !rec->contains("x") && !rec->contains("y"))  // la ayuda en pantalla, junto a la municion
        for (const auto& d : defaults["buttons"])
          if (d.value("name", std::string()) == "recargar") {
            (*rec)["x"] = d["x"];
            (*rec)["y"] = d["y"];
          }
    }
    // Usa el usuario esta tecla/boton en algo donde el defecto no la tiene?
    auto taken = [&](const char* field, const nlohmann::json& v) {
      for (const char* grp : {"buttons", "android_keys", "menu_nav"}) {
        if (!cfg[grp].is_array()) continue;
        for (const auto& u : cfg[grp]) {
          if (!u.is_object() || !u.contains(field) || !u[field].is_array()) continue;
          if (std::find(u[field].begin(), u[field].end(), v) == u[field].end()) continue;
          const nlohmann::json* def = nullptr;  // la misma entrada en los defectos (por nombre o codigo)
          for (const auto& d : defaults[grp])
            if ((u.contains("name") && d.value("name", std::string()) == u.value("name", std::string())) ||
                (u.contains("code") && d.contains("code") && d["code"] == u["code"]))
              def = &d;
          if (!def || !def->contains(field) || std::find((*def)[field].begin(), (*def)[field].end(), v) == (*def)[field].end())
            return true;
        }
      }
      return false;
    };
    for (const auto& d : defaults["buttons"]) {
      const std::string name = d.value("name", std::string());
      if (std::any_of(arr.begin(), arr.end(), [&](const nlohmann::json& j) { return j.is_object() && j.value("name", std::string()) == name; }))
        continue;
      nlohmann::json add = d;
      for (const char* field : {"keys", "pad"}) {
        nlohmann::json kept = nlohmann::json::array();
        for (const auto& v : d[field])
          if (!taken(field, v)) kept.push_back(v);
        add[field] = kept;
      }
      arr.push_back(add);
    }
  }
  return cfg;
}

void Mapper::Configure(const nlohmann::json& user) {
  const nlohmann::json cfg = Effective(user);
  deadzone_ = Num(cfg, "deadzone", 0.25f);
  trigger_threshold_ = Num(cfg, "trigger_threshold", 0.4f);
  mouse_touch_ = cfg.value("mouse_touch", true);
  const std::string mab = Str(cfg, "mouse_aim_button", "right");
  mouse_aim_button_ = mab == "right" ? SDL_BUTTON_RIGHT : mab == "middle" ? SDL_BUTTON_MIDDLE : 0;
  if (cfg.contains("player_pos") && cfg["player_pos"].is_array() && cfg["player_pos"].size() == 2) {
    player_x_ = cfg["player_pos"][0].get<float>();
    player_y_ = cfg["player_pos"][1].get<float>();
  }
  move_ = {};
  aim_ = {};
  move_.pointer = kMovePointer;
  aim_.pointer = kAimPointer;
  if (cfg.contains("move_stick")) ParseStick(cfg["move_stick"], move_);
  if (cfg.contains("aim_stick")) ParseStick(cfg["aim_stick"], aim_);
  buttons_.clear();
  std::fill(std::begin(scene_pad_mask_), std::end(scene_pad_mask_), false);
  std::fill(std::begin(claimed_pad_), std::end(claimed_pad_), false);
  std::fill(std::begin(claimed_key_), std::end(claimed_key_), false);
  if (cfg.contains("buttons") && cfg["buttons"].is_array()) {
    int ptr = kFirstButtonPointer;
    for (const auto& j : cfg["buttons"]) {
      if (!j.is_object()) continue;
      Button b;
      b.name = Str(j, "name", "boton");
      b.action = Str(j, "action", "");
      b.x = Num(j, "x", b.action.empty() ? 0.5f : -1.f);
      b.y = Num(j, "y", b.action.empty() ? 0.5f : -1.f);
      b.scene_only = Str(j, "when", "") == "scene";
      b.bind = ParseBinding(j);
      b.pointer = ptr++;
      if (b.scene_only)
        for (int p : b.bind.pad_buttons)
          if (p >= 0 && p < 32) scene_pad_mask_[p] = true;
      buttons_.push_back(std::move(b));
    }
  }
  android_keys_.clear();
  if (cfg.contains("android_keys") && cfg["android_keys"].is_array())
    for (const auto& j : cfg["android_keys"]) {
      if (!j.is_object() || !j.contains("code")) continue;
      AndroidKey k;
      k.code = j["code"].get<int>();
      k.bind = ParseBinding(j);
      android_keys_.push_back(std::move(k));
    }
  nav_.clear();
  std::fill(std::begin(nav_key_mask_), std::end(nav_key_mask_), false);
  std::fill(std::begin(nav_pad_mask_), std::end(nav_pad_mask_), false);
  if (cfg.contains("menu_nav") && cfg["menu_nav"].is_array())
    for (const auto& j : cfg["menu_nav"]) {
      if (!j.is_object()) continue;
      NavAction a;
      a.name = Str(j, "name");
      a.bind = ParseBinding(j);
      for (int k : a.bind.keys) nav_key_mask_[k] = true;
      for (int p : a.bind.pad_buttons) nav_pad_mask_[p] = true;
      nav_.push_back(std::move(a));
    }
  log::Info("[input] mapa: mover ({:.3f},{:.3f}) r {:.3f}; apuntar ({:.3f},{:.3f}) r {:.3f}; {} botones, {} teclas Android", move_.x,
            move_.y, move_.radius, aim_.x, aim_.y, aim_.radius, buttons_.size(), android_keys_.size());
}

void Mapper::SetScreen(int w, int h) {
  w_ = w;
  h_ = h;
}

void Mapper::Key(int sc, bool down) {
  if (sc < 0 || sc >= 512) return;
  keys_[sc] = down;
  if (down) {
    key_hit_[sc] = true;
    last_device_ = Device::Keyboard;
    nav_key_last_ = nav_key_mask_[sc];
  }
}
void Mapper::PadButton(int b, bool down) {
  if (b < 0 || b >= 32) return;
  pad_buttons_[b] = down;
  if (down) {
    pad_hit_[b] = true;
    last_device_ = Device::Gamepad;
  }
  any_pad_input_ = true;
}
void Mapper::PadAxis(int a, float v) {
  if (a < 0 || a >= 8) return;
  pad_axes_[a] = v;
  if (std::fabs(v) > 0.2f) any_pad_input_ = true;
  if (std::fabs(v) > 0.5f) last_device_ = Device::Gamepad;  // umbral alto: que la deriva del stick no cambie el modo
}

std::vector<Mapper::HintSource> Mapper::HintSources() const {
  std::vector<HintSource> out;
  for (const auto& b : buttons_) {
    if (b.x < 0) continue;  // sin sitio en pantalla (una accion sin x/y)
    out.push_back({b.name, b.x, b.y, b.bind.keys.empty() ? -1 : b.bind.keys.front(),
                   b.bind.pad_buttons.empty() ? -1 : b.bind.pad_buttons.front()});
  }
  return out;
}

void Mapper::MouseButton(int button, bool down, int x, int y) {
  mouse_x_ = x;
  mouse_y_ = y;
  if (button == SDL_BUTTON_LEFT && mouse_touch_) {
    if (down) last_device_ = Device::Mouse;  // raton como pantalla tactil
    if (down != mouse_left_) {
      mouse_left_ = down;
      mouse_queue_.push_back({down ? 1 : 0, x, y});
    }
  } else if (mouse_aim_button_ && button == mouse_aim_button_) {
    mouse_aim_ = down;
  }
}
void Mapper::MouseMove(int x, int y) {
  mouse_x_ = x;
  mouse_y_ = y;
  if (mouse_left_) {
    // Varios movimientos entre dos frames se funden en uno.
    if (!mouse_queue_.empty() && mouse_queue_.back().action == 2) mouse_queue_.back() = {2, x, y};
    else mouse_queue_.push_back({2, x, y});
  }
}

bool Mapper::Pressed(const Binding& b, bool masked, bool scene_masked) const {
  for (int k : b.keys)
    if (KeyDown(k) && !(masked && nav_key_mask_[k])) return true;
  for (int p : b.pad_buttons)
    if (p >= 0 && p < 32 && pad_buttons_[p] && !(masked && nav_pad_mask_[p]) && !(scene_masked && scene_pad_mask_[p]))
      return true;
  for (int a : b.pad_triggers)
    if (a >= 0 && a < 8 && pad_axes_[a] > trigger_threshold_) return true;
  return false;
}

bool Mapper::Hit(const Binding& b, bool masked, bool scene_masked) const {
  for (int k : b.keys)
    if (k >= 0 && k < 512 && key_hit_[k] && !(masked && nav_key_mask_[k])) return true;
  for (int p : b.pad_buttons)
    if (p >= 0 && p < 32 && pad_hit_[p] && !(masked && nav_pad_mask_[p]) && !(scene_masked && scene_pad_mask_[p]))
      return true;
  return false;
}

void Mapper::SetNavMode(bool on) {
  if (on == nav_mode_) return;
  nav_mode_ = on;
  nav_rep_ = {};
  nav_cmds_.clear();
  log::Info("[input] navegacion de menus con el mando {}", on ? "activa" : "inactiva (escena)");
}

int Mapper::NavPadButton(const std::string& name) const {
  for (const auto& a : nav_)
    if (a.name == name && !a.bind.pad_buttons.empty()) return a.bind.pad_buttons.front();
  return -1;
}
int Mapper::AndroidKeyPadButton(int code) const {
  // Para la leyenda: si B/Circulo esta asignado, mostrarlo antes que Back/Create (por defecto son los dos).
  for (const auto& k : android_keys_) {
    if (k.code != code || k.bind.pad_buttons.empty()) continue;
    for (int p : k.bind.pad_buttons)
      if (p == SDL_CONTROLLER_BUTTON_B) return p;
    return k.bind.pad_buttons.front();
  }
  return -1;
}

// Ordenes de navegacion de este frame: cruceta/teclas (o el stick de mover) con repeticion, y aceptar.
void Mapper::UpdateNav() {
  nav::Dir d = nav::Dir::None;
  for (const auto& a : nav_) {
    if (a.name == "confirm" || a.name == "tab_prev" || a.name == "tab_next") {  // una vez por pulsacion
      if (Hit(a.bind))
        nav_cmds_.push_back(a.name == "confirm" ? NavCmd::Confirm : a.name == "tab_prev" ? NavCmd::TabPrev : NavCmd::TabNext);
      continue;
    }
    if (!(Pressed(a.bind) || Hit(a.bind))) continue;
    if (a.name == "up") d = nav::Dir::Up;
    else if (a.name == "down") d = nav::Dir::Down;
    else if (a.name == "left") d = nav::Dir::Left;
    else if (a.name == "right") d = nav::Dir::Right;
  }
  if (d == nav::Dir::None && move_.axis_x >= 0) d = nav::StickDir(pad_axes_[move_.axis_x], pad_axes_[move_.axis_y], 0.6f);
  switch (nav_rep_.Step(d, SDL_GetTicks64())) {
    case nav::Dir::Up: nav_cmds_.push_back(NavCmd::Up); break;
    case nav::Dir::Down: nav_cmds_.push_back(NavCmd::Down); break;
    case nav::Dir::Left: nav_cmds_.push_back(NavCmd::Left); break;
    case nav::Dir::Right: nav_cmds_.push_back(NavCmd::Right); break;
    default: break;
  }
}

void Mapper::UpdateStick(Stick& s, float vx, float vy, const TouchFn& touch) {
  const float mag = std::sqrt(vx * vx + vy * vy);
  const int cx = static_cast<int>(s.x * w_), cy = static_cast<int>(s.y * h_);
  if (mag < 1e-3f) {
    if (s.active) {
      touch(0, s.last_x, s.last_y, s.pointer);
      s.active = false;
    }
    return;
  }
  if (mag > 1.f) {
    vx /= mag;
    vy /= mag;
  }
  const float r = s.radius * h_;
  const int tx = std::clamp(static_cast<int>(cx + vx * r), 0, w_ - 1);
  const int ty = std::clamp(static_cast<int>(cy + vy * r), 0, h_ - 1);
  if (!s.active) {
    // El dedo "baja" en el centro del stick y se desplaza en el frame siguiente.
    touch(1, cx, cy, s.pointer);
    s.active = true;
    s.last_x = cx;
    s.last_y = cy;
    return;
  }
  // Se reenvia cada frame: Game.nativeOnTouch limita los "move" por tiempo y puede descartar alguno.
  touch(2, tx, ty, s.pointer);
  s.last_x = tx;
  s.last_y = ty;
}

void Mapper::Update(const TouchFn& touch, const KeyFn& key) {
  // Raton -> puntero 0.
  for (const auto& e : mouse_queue_) touch(e.action, e.x, e.y, kMousePointer);
  mouse_queue_.clear();

  auto stick_vec = [&](const Stick& s, float& vx, float& vy) {
    vx = (KeyDown(s.key_right) ? 1.f : 0.f) - (KeyDown(s.key_left) ? 1.f : 0.f);
    vy = (KeyDown(s.key_down) ? 1.f : 0.f) - (KeyDown(s.key_up) ? 1.f : 0.f);
    if (vx != 0 || vy != 0) {
      const float m = std::sqrt(vx * vx + vy * vy);
      vx /= m;
      vy /= m;
      return;
    }
    // En los menus el stick de mover navega y el de apuntar no hace nada (tocaria la zona del stick, que en los menus
    // cae encima del boton de la tienda).
    if (s.axis_x >= 0 && !nav_mode_) {

      const float ax = pad_axes_[s.axis_x], ay = pad_axes_[s.axis_y];
      const float m = std::sqrt(ax * ax + ay * ay);
      if (m > deadzone_) {
        // Reescalar para que el borde de la zona muerta sea 0.
        const float k = std::min(1.f, (m - deadzone_) / (1.f - deadzone_)) / m;
        vx = ax * k;
        vy = ay * k;
        // Un stick virtual tactil necesita un desplazamiento minimo para registrar direccion.
        const float mm = std::sqrt(vx * vx + vy * vy);
        if (mm < 0.35f && mm > 0) {
          vx *= 0.35f / mm;
          vy *= 0.35f / mm;
        }
      }
    }
  };
  float vx, vy;
  stick_vec(move_, vx, vy);
  UpdateStick(move_, vx, vy, touch);

  stick_vec(aim_, vx, vy);
  if (vx == 0 && vy == 0 && mouse_aim_) {
    // Apuntar con el raton: direccion desde el jugador (centro de pantalla) hacia el cursor.
    const float dx = mouse_x_ - player_x_ * w_, dy = mouse_y_ - player_y_ * h_;
    const float m = std::sqrt(dx * dx + dy * dy);
    if (m > 4.f) {
      vx = dx / m;
      vy = dy / m;
    }
  }
  UpdateStick(aim_, vx, vy, touch);

  if (nav_mode_) UpdateNav();
  // Teclas/botones "reclamados" por un boton activo: otro boton con la misma asignacion no se pulsa a la vez (A:
  // "aceptar" si hay un ">>" debajo, si no "poder derecha"). Se liberan al soltarlos.
  for (int p = 0; p < 32; ++p)
    if (!pad_buttons_[p] && !pad_hit_[p]) claimed_pad_[p] = false;
  for (int k = 0; k < 512; ++k)
    if (!keys_[k] && !key_hit_[k]) claimed_key_[k] = false;
  auto claimed = [&](const Binding& bd) {
    for (int k : bd.keys)
      if (k >= 0 && k < 512 && claimed_key_[k] && (keys_[k] || key_hit_[k])) return true;
    for (int p : bd.pad_buttons)
      if (p >= 0 && p < 32 && claimed_pad_[p] && (pad_buttons_[p] || pad_hit_[p])) return true;
    return false;
  };
  for (auto& b : buttons_) {
    // Un toque rapido (pulsar y soltar entre dos frames) cuenta como pulsado durante un frame.
    bool down = (!b.scene_only || playing_) && (Pressed(b.bind, nav_mode_) || (!b.active && Hit(b.bind, nav_mode_)));
    if (down && !b.active && (claimed(b.bind) || (gate_ && !gate_(b.name, b.x, b.y)))) down = false;
    if (down == b.active) continue;
    b.active = down;
    if (down) {
      for (int k : b.bind.keys)
        if (k >= 0 && k < 512 && (keys_[k] || key_hit_[k])) claimed_key_[k] = true;
      for (int p : b.bind.pad_buttons)
        if (p >= 0 && p < 32 && (pad_buttons_[p] || pad_hit_[p])) claimed_pad_[p] = true;
    }
    if (!b.action.empty()) {
      if (down && action_) action_(b.action);
      continue;
    }
    touch(down ? 1 : 0, static_cast<int>(b.x * w_), static_cast<int>(b.y * h_), b.pointer);
  }
  for (auto& k : android_keys_) {
    // Jugando, los botones del mando de los botones de escena (B, Back) son de esos botones, no de la tecla Atras.
    const bool held = Pressed(k.bind, nav_mode_, playing_);
    // El juego actua en key-up: enviar si se solto desde el ultimo frame, o si hubo un toque completo dentro de el.
    if ((k.was_down && !held) || (!k.was_down && !held && Hit(k.bind, nav_mode_, playing_))) key(k.code);
    k.was_down = held;
  }
  std::fill(std::begin(key_hit_), std::end(key_hit_), false);
  std::fill(std::begin(pad_hit_), std::end(pad_hit_), false);
}

void Mapper::ReleaseAll(const TouchFn& touch) {
  std::fill(std::begin(keys_), std::end(keys_), false);
  std::fill(std::begin(pad_buttons_), std::end(pad_buttons_), false);
  std::fill(std::begin(key_hit_), std::end(key_hit_), false);
  std::fill(std::begin(pad_hit_), std::end(pad_hit_), false);
  std::fill(std::begin(pad_axes_), std::end(pad_axes_), 0.f);
  mouse_queue_.clear();
  if (mouse_left_) touch(0, mouse_x_, mouse_y_, kMousePointer);
  mouse_left_ = mouse_aim_ = false;
  for (Stick* s : {&move_, &aim_})
    if (s->active) {
      touch(0, s->last_x, s->last_y, s->pointer);
      s->active = false;
    }
  for (auto& b : buttons_)
    if (b.active) {
      touch(0, static_cast<int>(b.x * w_), static_cast<int>(b.y * h_), b.pointer);
      b.active = false;
    }
  for (auto& k : android_keys_) k.was_down = false;
}

}  // namespace zw::input
