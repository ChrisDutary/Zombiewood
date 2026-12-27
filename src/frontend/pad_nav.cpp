#include "frontend/pad_nav.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "core/log.h"
#include "cpu/cpu.h"
#include "cpu/guest_memory.h"
#include "loader/loader.h"

namespace zw::pad_nav {
namespace {

struct Syms {
  gaddr flash_inst = 0, render_handler = 0;
  gaddr screen_to_logical = 0, movie_width = 0, movie_height = 0, post_translate = 0, get_character = 0;
  gaddr set_visible = 0, world_cxform = 0, current_frame = 0;
  gaddr set_viewport = 0;  // issue #19: RenderFX::setViewport
  gaddr sprite_hit_test = 0;  // issue #19: SpriteInstance::hitTest(x, y, shapeFlag)
  gaddr world_matrix = 0, matrix_transform = 0;
  // issue #19: estado de foco de los botones (CharacterHandle temporal + llamadas por etiqueta)
  gaddr handle_ctor = 0, handle_dtor = 0, goto_play_label = 0, frame_id_label = 0, is_playing = 0;
  gaddr get_cxform = 0, set_cxform = 0;
};
Syms g_s;
bool g_ok = false;
gaddr g_point = 0, g_line = 0, g_xform = 0, g_rect = 0;  // memoria guest de trabajo (permanente)
gaddr g_handle = 0;  // issue #19: un gameswf::CharacterHandle (0x24 bytes)
gaddr g_cx = 0;      // issue #19: un gameswf::CxForm ({mult, add} x r, g, b, a)

gaddr Instance(gaddr sym) { return sym && GuestMemory::IsMapped(sym, 4) ? mem::R32(sym) : 0; }

std::uint32_t Bits(float f) {
  std::uint32_t u;
  std::memcpy(&u, &f, 4);
  return u;
}
float F32(gaddr a) {
  const std::uint32_t u = mem::R32(a);
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}

gaddr RenderFx() {
  const gaddr fm = Instance(g_s.flash_inst);
  if (!fm || !GuestMemory::IsMapped(fm, 0x28)) return 0;
  const gaddr rfx = mem::R32(fm + 0x24);
  return rfx && GuestMemory::IsMapped(rfx, 0x100) ? rfx : 0;
}

std::string CString(gaddr p, std::size_t max = 64) {
  std::string s;
  for (std::size_t i = 0; p && i < max && GuestMemory::IsMapped(p + static_cast<gaddr>(i), 1); ++i) {
    const char c = static_cast<char>(mem::R8(p + static_cast<gaddr>(i)));
    if (!c) break;
    s.push_back(c);
  }
  return s;
}

// gameswf::String: byte 0 = longitud corta, o 0xff -> +0xc puntero a los caracteres; si no, caracteres en +1.
std::string Name(gaddr ch) {
  if (!GuestMemory::IsMapped(ch + 0x48, 4)) return {};
  const gaddr s = mem::R32(ch + 0x48);
  if (!s || !GuestMemory::IsMapped(s, 0x10)) return {};
  return mem::R8(s) == 0xff ? CString(mem::R32(s + 0xc)) : CString(s + 1);
}

// Padre en la lista de visualizacion (Character+0x44, valido si el proxy +0x40 sigue vivo), o 0.
gaddr Parent(gaddr ch) {
  if (!ch || !GuestMemory::IsMapped(ch + 0x40, 8)) return 0;
  const gaddr proxy = mem::R32(ch + 0x40), parent = mem::R32(ch + 0x44);
  if (!parent || !proxy || !GuestMemory::IsMapped(proxy + 4, 1) || !mem::R8(proxy + 4)) return 0;
  return parent;
}

std::string Lower(std::string s) {
  for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
bool EndsWith(const std::string& s, const std::string& end) {
  return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

// Lista con scroll que contiene a `ch`: el ancestro mas cercano cuyo nombre acaba en "list" (shopItemList, filmList).
gaddr ListOf(gaddr ch) {
  gaddr p = Parent(ch);
  for (int depth = 0; p && depth < 12; ++depth, p = Parent(p))
    if (EndsWith(Lower(Name(p)), "list")) return p;
  return 0;
}

std::string Path(gaddr ch) {
  std::vector<std::string> parts;
  for (int depth = 0; ch && depth < 24; ++depth) {
    const std::string n = Name(ch);
    if (!n.empty()) parts.push_back(n);
    if (!GuestMemory::IsMapped(ch + 0x40, 8)) break;
    const gaddr proxy = mem::R32(ch + 0x40), parent = mem::R32(ch + 0x44);
    if (!parent || !proxy || !GuestMemory::IsMapped(proxy + 4, 1) || !mem::R8(proxy + 4)) break;
    ch = parent;
  }
  std::string out;
  for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
    if (!out.empty()) out += '.';
    out += *it;
  }
  return out;
}

std::string TypeName(gaddr ch) {
  if (!GuestMemory::IsMapped(ch, 4)) return "?";
  std::string s = loader::addr2sym(mem::R32(ch));
  // "libZombieWood.so!_ZTVN7gameswf14SpriteInstanceE+0x8" -> "SpriteInstance"
  if (const auto p = s.find("_ZTVN7gameswf"); p != std::string::npos) {
    std::size_t i = p + 13, n = 0;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) n = n * 10 + (s[i++] - '0');
    return s.substr(i, n);
  }
  return s;
}

// Prepara un test: raiz, tamano de la pelicula y la Transform apilada en el render handler. Devuelve la raiz o 0.
struct Ctx {
  gaddr rfx = 0, root = 0, top = 0, rh = 0;
  int mw = 0, mh = 0;
};
bool Begin(Ctx& c) {
  c.rfx = RenderFx();
  if (!c.rfx) return false;
  c.root = mem::R32(c.rfx + 0x28);
  if (!c.root || !GuestMemory::IsMapped(c.root, 0x34)) return false;
  const std::uint32_t behavior = mem::R32(c.rfx + 0xe4);
  c.top = (behavior & 0x2) ? mem::R32(c.root + 0x10) : call_guest<std::uint32_t>(g_s.get_character, c.rfx + 0x2c);
  if (!c.top || !GuestMemory::IsMapped(c.top, 4)) return false;
  c.rh = Instance(g_s.render_handler);
  if (!c.rh || !GuestMemory::IsMapped(c.rh, 0xc)) return false;
  c.mw = static_cast<int>(call_guest<std::uint32_t>(g_s.movie_width, c.root));
  c.mh = static_cast<int>(call_guest<std::uint32_t>(g_s.movie_height, c.root));
  // Transform identidad 4x4 + postTranslate(-W/2*20, -H/2*20, 0), como RenderFX::updateCursor.
  for (int i = 0; i < 16; ++i) mem::W32(g_xform + i * 4, Bits(i % 5 == 0 ? 1.f : 0.f));
  call_guest<void>(g_s.post_translate, g_xform, static_cast<float>(-(c.mw / 2)) * 20.f,
                   static_cast<float>(-(c.mh / 2)) * 20.f, 0.f);
  call_guest<void>(mem::R32(mem::R32(c.rh) + 0x44), c.rh, g_xform, 0u);
  return true;
}
void End(const Ctx& c) { call_guest<void>(mem::R32(mem::R32(c.rh) + 0x48), c.rh); }

gaddr Hit(const Ctx& c, float x, float y) {
  mem::W32(g_point, Bits(x));
  mem::W32(g_point + 4, Bits(y));
  call_guest<void>(g_s.screen_to_logical, c.root, g_point);
  const float lx = F32(g_point), ly = F32(g_point + 4);
  mem::W32(g_line + 0, 0);
  mem::W32(g_line + 4, 0);
  mem::W32(g_line + 8, Bits(-F32(c.rh + 8)));
  mem::W32(g_line + 12, Bits((lx - static_cast<float>(c.mw / 2)) * 20.f));
  mem::W32(g_line + 16, Bits((ly - static_cast<float>(c.mh / 2)) * 20.f));
  mem::W32(g_line + 20, 0);
  const gaddr fn = mem::R32(mem::R32(c.top) + 0x68);
  return call_guest<std::uint32_t>(fn, c.top, lx * 20.f, ly * 20.f, g_line);
}

constexpr int kOffColumns = 5;  // columnas sondeadas fuera de cada borde (~5 x 24 px a 720p)

// Capas transparentes que tapan botones: la zona de arrastre de las listas con scroll (tienda...). La lista decide al
// soltar que elemento hay debajo, asi que un toque en su sitio funciona, pero el sondeo solo veria la capa. Se ocultan
// un momento (FlashManager::SetVisible, restaurado antes del siguiente frame) para ver los botones de debajo.
bool PassThrough(const std::string& path) { return EndsWith(path, "dragHandler"); }

gaddr GuestStr(const std::string& v) {
  static std::unordered_map<std::string, gaddr> cache;
  gaddr& g = cache[v];
  if (!g) g = mem::StrDup(v);
  return g;
}

void SetVisible(const std::string& path, bool v) {
  const gaddr fm = Instance(g_s.flash_inst);
  if (g_s.set_visible && fm) call_guest<void>(g_s.set_visible, fm, GuestStr(path), v);
}

// Opacidad efectiva (Character::getWorldCxForm -> CxForm {r,g,b,a} x {mult, add}: alfa = mult + add/255).
float WorldAlpha(gaddr ch) {
  if (!g_s.world_cxform) return 1.f;
  const gaddr cx = call_guest<std::uint32_t>(g_s.world_cxform, ch);
  if (!cx || !GuestMemory::IsMapped(cx, 32)) return 1.f;
  return F32(cx + 24) + F32(cx + 28) / 255.f;
}

// Caja del Character en la pantalla interna, como CharacterHandle::getWorldBound (vtable+0x120 getBound en el espacio
// del padre, matriz del mundo del padre; Rect {xmin, xmax, ymin, ymax} en twips). A pantalla con la inversa de
// Root::screenToLogical (la conversion que usa el test de toques; es lineal): Root::logicalToScreen no da lo mismo.
bool WorldBoxOf(gaddr root, gaddr ch, float& x0, float& y0, float& x1, float& y1) {
  if (!g_s.world_matrix || !g_s.matrix_transform || !GuestMemory::IsMapped(ch, 0x80)) return false;
  for (int i = 0; i < 4; ++i) mem::W32(g_rect + i * 4, 0);
  call_guest<void>(mem::R32(mem::R32(ch) + 0x120), ch, g_rect);
  const gaddr proxy = mem::R32(ch + 0x40), parent = mem::R32(ch + 0x44);
  if (parent && proxy && GuestMemory::IsMapped(proxy + 4, 1) && mem::R8(proxy + 4)) {
    const gaddr m = call_guest<std::uint32_t>(g_s.world_matrix, parent);
    if (m) call_guest<void>(g_s.matrix_transform, m, g_rect);
  }
  const float r[4] = {F32(g_rect), F32(g_rect + 4), F32(g_rect + 8), F32(g_rect + 12)};
  if (!(r[1] > r[0]) || !(r[3] > r[2])) return false;
  auto logical = [&](float sx, float sy, float& lx, float& ly) {
    mem::W32(g_point, Bits(sx));
    mem::W32(g_point + 4, Bits(sy));
    call_guest<void>(g_s.screen_to_logical, root, g_point);
    lx = F32(g_point);
    ly = F32(g_point + 4);
  };
  float ax, ay, bx, by;
  logical(0.f, 0.f, ax, ay);
  logical(1000.f, 1000.f, bx, by);
  const float kx = (bx - ax) / 1000.f, ky = (by - ay) / 1000.f;
  if (!(std::abs(kx) > 1e-6f) || !(std::abs(ky) > 1e-6f)) return false;
  x0 = (r[0] / 20.f - ax) / kx;
  x1 = (r[1] / 20.f - ax) / kx;
  y0 = (r[2] / 20.f - ay) / ky;
  y1 = (r[3] / 20.f - ay) / ky;
  if (x1 < x0) std::swap(x0, x1);
  if (y1 < y0) std::swap(y0, y1);
  return true;
}

}  // namespace

bool Init() {
  auto sym = [](const char* n) { return loader::FindSymbol(n); };
  g_s.flash_inst = sym("_ZN13SingletonFastI12FlashManagerE10s_instanceE");
  g_s.render_handler = sym("_ZN7gameswf16s_render_handlerE");
  g_s.screen_to_logical = sym("_ZN7gameswf4Root15screenToLogicalERNS_5PointE");
  g_s.movie_width = sym("_ZN7gameswf4Root13getMovieWidthEv");
  g_s.movie_height = sym("_ZN7gameswf4Root14getMovieHeightEv");
  g_s.post_translate = sym("_ZN7gameswf9Transform13postTranslateEfff");
  g_s.get_character = sym("_ZNK7gameswf15CharacterHandle12getCharacterEv");
  g_s.set_visible = sym("_ZN12FlashManager10SetVisibleEPKcb");
  g_s.set_viewport = sym("_ZN7gameswf8RenderFX11setViewportEiiii");
  g_s.sprite_hit_test = sym("_ZN7gameswf14SpriteInstance7hitTestEffb");
  g_s.world_cxform = sym("_ZN7gameswf9Character14getWorldCxFormEv");
  g_s.current_frame = sym("_ZNK7gameswf14SpriteInstance15getCurrentFrameEv");
  g_s.world_matrix = sym("_ZN7gameswf9Character14getWorldMatrixEv");
  g_s.matrix_transform = sym("_ZNK7gameswf6Matrix9transformEPNS_4RectE");
  g_s.handle_ctor = sym("_ZN7gameswf15CharacterHandleC2EPNS_9CharacterE");
  g_s.handle_dtor = sym("_ZN7gameswf15CharacterHandleD2Ev");
  g_s.goto_play_label = sym("_ZN7gameswf15CharacterHandle11gotoAndPlayEPKc");
  g_s.frame_id_label = sym("_ZNK7gameswf15CharacterHandle19getFrameIdFromLabelEPKc");
  g_s.is_playing = sym("_ZNK7gameswf15CharacterHandle9isPlayingEv");
  g_s.get_cxform = sym("_ZNK7gameswf15CharacterHandle9getCxFormEv");
  g_s.set_cxform = sym("_ZNK7gameswf15CharacterHandle9setCxFormERKNS_6CxFormE");
  g_ok = g_s.flash_inst && g_s.render_handler && g_s.screen_to_logical && g_s.movie_width && g_s.movie_height &&
         g_s.post_translate && g_s.get_character;
  if (g_ok) {
    g_point = GuestMemory::Alloc(8);
    g_line = GuestMemory::Alloc(24);
    g_xform = GuestMemory::Alloc(64);
    g_rect = GuestMemory::Alloc(16);
    g_handle = GuestMemory::Alloc(0x28);
    g_cx = GuestMemory::Alloc(32);
    g_ok = g_point && g_line && g_xform && g_rect;
  }
  log::Info("pad_nav: {}", g_ok ? "listo" : "faltan simbolos de gameswf; sin navegacion con mando");
  return g_ok;
}

bool Ready() { return g_ok && RenderFx() != 0; }

bool Viewport(int& x, int& y, int& w, int& h) {
  const gaddr rfx = g_ok ? RenderFx() : 0;
  const gaddr root = rfx ? mem::R32(rfx + 0x28) : 0;
  if (!root || !GuestMemory::IsMapped(root + 0x24, 16)) return false;
  // Root::screenToLogical: viewport {x, y, w, h} en root+0x24..0x30 (enteros).
  x = static_cast<int>(mem::R32(root + 0x24));
  y = static_cast<int>(mem::R32(root + 0x28));
  w = static_cast<int>(mem::R32(root + 0x2c));
  h = static_cast<int>(mem::R32(root + 0x30));
  return w > 0 && h > 0;
}

bool SyncViewport(int w, int h) {
  int x = 0, y = 0, vw = 0, vh = 0;
  if (!g_s.set_viewport || w <= 0 || h <= 0 || !Viewport(x, y, vw, vh)) return false;
  if (x == 0 && y == 0 && vw == w && vh == h) return false;
  try {
    call_guest<void>(g_s.set_viewport, RenderFx(), 0, 0, w, h);
  } catch (const GuestFault& f) {
    log::Warn("pad_nav: fallo del guest en setViewport: {}", f.what());
    return false;
  }
  // El juego lo vuelve a poner en cada frame (CFlashFX::Update, con el tamano de su dispositivo glitch, que no cambia):
  // se corrige en cada frame y se anota una vez por tamano.
  static int logged_w = 0, logged_h = 0;
  if (w != logged_w || h != logged_h) {
    log::Info("flash: viewport ({}, {}) {}x{} -> {}x{} (resolucion interna cambiada en marcha)", x, y, vw, vh, w, h);
    logged_w = w;
    logged_h = h;
  }
  return true;
}

int InputBehavior() {
  const gaddr rfx = g_ok ? RenderFx() : 0;
  return rfx ? static_cast<int>(mem::R32(rfx + 0xe4)) : -1;
}

std::uint32_t HitTest(float x, float y, bool through_drag) {
  if (!g_ok) return 0;
  Ctx c;
  std::vector<std::string> hidden;
  auto restore = [&] {
    for (const auto& p : hidden) SetVisible(p, true);
    hidden.clear();
  };
  try {
    if (!Begin(c)) return 0;
    gaddr r = Hit(c, x, y);
    for (int layer = 0; through_drag && r && layer < 3 && g_s.set_visible; ++layer) {
      std::string p = Path(r);
      if (!PassThrough(p)) break;
      SetVisible(p, false);
      hidden.push_back(std::move(p));
      r = Hit(c, x, y);
    }
    restore();
    End(c);
    return r;
  } catch (const GuestFault& f) {
    log::Warn("pad_nav: fallo del guest en el test: {}", f.what());
    try {
      restore();
    } catch (const GuestFault&) {
    }
    return 0;
  }
}

bool HideCharacter(std::uint32_t ch, const std::string& path, std::uint32_t& vtable) {
  if (!g_ok || !ch || !GuestMemory::IsMapped(ch, 0xa0) || !mem::R8(ch + 0x9f)) return false;
  try {
    if (Path(ch) != path) return false;  // ya no es el mismo Character
  } catch (const GuestFault&) {
    return false;
  }
  vtable = mem::R32(ch);
  mem::W8(ch + 0x9f, 0);
  return true;
}

namespace {
bool FocusSyms() {
  return g_ok && g_handle && g_s.handle_ctor && g_s.handle_dtor && g_s.goto_play_label && g_s.frame_id_label &&
         g_s.is_playing && g_s.current_frame;
}
// CharacterHandle temporal sobre `ch` (como hace el juego en la pila), para las llamadas por etiqueta.
template <class F>
auto WithHandle(gaddr ch, F f) {
  call_guest<std::uint32_t>(g_s.handle_ctor, g_handle, ch);
  auto r = f(g_handle);
  call_guest<void>(g_s.handle_dtor, g_handle);
  return r;
}
int FrameOf(gaddr ch, const char* label) {
  return WithHandle(ch, [&](gaddr h) {
    return static_cast<int>(call_guest<std::uint32_t>(g_s.frame_id_label, h, GuestStr(label)));
  });
}
bool Play(gaddr ch, const char* label) {
  return WithHandle(ch, [&](gaddr h) { return call_guest<std::uint32_t>(g_s.goto_play_label, h, GuestStr(label)) != 0; });
}
bool Playing(gaddr ch) {
  return WithHandle(ch, [&](gaddr h) { return (call_guest<std::uint32_t>(g_s.is_playing, h) & 0xff) != 0; });
}
// CxForm del Character (el que dibuja: Character+0x4c) en `out`, o el que se le pone.
void GetCx(gaddr ch, float out[8]) {
  WithHandle(ch, [&](gaddr h) { return call_guest<std::uint32_t>(g_s.get_cxform, g_cx, h); });
  for (int i = 0; i < 8; ++i) out[i] = F32(g_cx + static_cast<gaddr>(i) * 4);
}
void SetCx(gaddr ch, const float v[8]) {
  for (int i = 0; i < 8; ++i) mem::W32(g_cx + static_cast<gaddr>(i) * 4, Bits(v[i]));
  WithHandle(ch, [&](gaddr h) { return call_guest<std::uint32_t>(g_s.set_cxform, h, g_cx); });
}
constexpr float kFocusDark = 0.69f;  // el oscurecido del fondo en focus_in (BTN_arena y otros: mult 0.69)
constexpr float kCardDark = 0.5f;    // tarjetas de escena: son casi negras, con 0.69 apenas se nota
void Darken(Focus& f) {
  for (int i = 0; i < 8; ++i) f.applied[i] = (i < 6) ? f.orig[i] * f.dark : f.orig[i];  // r, g, b; alfa igual
  SetCx(f.ch, f.applied);
}
int CurrentFrame(gaddr ch) { return static_cast<int>(call_guest<std::uint32_t>(g_s.current_frame, ch)); }
bool Alive(const Focus& f) {
  if (!f.ch || !GuestMemory::IsMapped(f.ch, 0xa0) || mem::R32(f.ch) != f.vtable) return false;
  try {
    return Path(f.ch) == f.path;
  } catch (const GuestFault&) {
    return false;
  }
}
}  // namespace

namespace {
// Lo que hace el focus_in ya puesto en el clip: true si oscurece (algun hijo con mult < 0.85 sin sumar color ni perder
// opacidad) y nada se mezcla con un color claro (mult < 0.85 y add > 0: blanco en las tarjetas de escena y START,
// amarillo en la pausa). Hijos: lista de visualizacion de SpriteInstance (+0xac puntero, +0xb0 cuantos).
bool Darkens(gaddr clip) {
  const gaddr list = mem::R32(clip + 0xac);
  const std::uint32_t n = mem::R32(clip + 0xb0);
  if (!list || n > 256 || !GuestMemory::IsMapped(list, n * 4)) return false;
  bool dark = false;
  for (std::uint32_t i = 0; i < n; ++i) {
    const gaddr c = mem::R32(list + i * 4);
    if (!c || !GuestMemory::IsMapped(c, 0xa0)) continue;
    const gaddr cx = mem::R32(c + 0x4c);
    if (!cx || !GuestMemory::IsMapped(cx, 32)) continue;
    const float mult = (F32(cx) + F32(cx + 8) + F32(cx + 16)) / 3.f;
    const float add = std::max({F32(cx + 4), F32(cx + 12), F32(cx + 20)});
    if (mult >= 0.85f) continue;
    if (add > 1.f) return false;
    if (F32(cx + 24) >= 0.9f) dark = true;
  }
  return dark;
}
}  // namespace

bool FocusIn(Focus& f, std::uint32_t ch) {
  if (ch == f.target && ch) return f.ch && Alive(f);
  FocusOut(f);
  f.target = ch;
  if (!FocusSyms() || !ch) return false;
  try {
    gaddr c = ch;
    for (int depth = 0; c && depth < 3; ++depth, c = Parent(c)) {
      if (!GuestMemory::IsMapped(c, 0xb4)) break;
      const int fi = FrameOf(c, "focus_in");
      if (fi < 0) continue;
      // Los menus enteros (menu_Ingame, menu_Takes...) tambien tienen focus_in, sin pressed: no son botones.
      if (FrameOf(c, "pressed") < 0) break;
      // Desactivado o activado (pestana elegida): es informacion del juego, no se cambia de frame; se oscurece.
      const int dis = FrameOf(c, "disabled"), cur = CurrentFrame(c);
      if (dis >= 0 && cur >= dis) break;
      Play(c, "focus_in");
      if (!Darkens(c)) {
        Play(c, "focus_out");
        break;
      }
      f.ch = c;
      f.vtable = mem::R32(c);
      f.path = Path(c);
      f.f_in = fi;
      f.f_out = FrameOf(c, "focus_out");
      f.f_press = FrameOf(c, "pressed");
      f.f_rel = FrameOf(c, "released");
      f.f_dis = FrameOf(c, "disabled");
      f.keep_wait = 0;
      return true;
    }
  } catch (const GuestFault&) {
  }
  // Sin un focus_in que oscurezca: el mismo oscurecido en su CxForm (solo botones de sprite, no listas ni fondos).
  try {
    if (g_s.get_cxform && g_s.set_cxform && g_cx && GuestMemory::IsMapped(ch, 0xa0) && TypeName(ch) == "SpriteInstance") {
      // Tarjeta de escena (SceneTabs.Scene05.SceneBtn): entera, con su candado y su precio, que son hermanos del boton.
      const gaddr tab = Name(ch) == "SceneBtn" ? Parent(ch) : 0;
      const bool card = tab && GuestMemory::IsMapped(tab, 0xa0) && TypeName(tab) == "SpriteInstance";
      const gaddr c = card ? tab : ch;
      f.ch = c;
      f.vtable = mem::R32(c);
      f.path = Path(c);
      f.tinted = true;
      f.dark = card ? kCardDark : kFocusDark;
      GetCx(c, f.orig);
      Darken(f);
      return true;
    }
  } catch (const GuestFault&) {
  }
  f.ch = 0;
  f.tinted = false;
  return false;
}

void FocusOut(Focus& f) {
  if (f.ch && f.tinted && FocusSyms() && Alive(f)) {
    try {
      float cur[8];
      GetCx(f.ch, cur);
      if (std::equal(cur, cur + 8, f.applied)) SetCx(f.ch, f.orig);  // si el juego lo cambio, es suyo
    } catch (const GuestFault&) {
    }
  } else if (f.ch && FocusSyms() && Alive(f)) {
    try {
      const int cur = CurrentFrame(f.ch);
      const bool focused = cur >= f.f_in && (f.f_out < 0 || cur < f.f_out);
      if (focused && f.f_out >= 0) Play(f.ch, "focus_out");
    } catch (const GuestFault&) {
    }
  }
  f = Focus{};
}

void FocusKeep(Focus& f) {
  if (!f.ch || !FocusSyms()) return;
  if (!Alive(f)) {
    f = Focus{};  // el siguiente FocusIn vuelve a buscar el clip
    return;
  }
  if (f.tinted) {
    try {
      float cur[8];
      GetCx(f.ch, cur);
      if (!std::equal(cur, cur + 8, f.applied)) {  // el juego lo cambio: ese es el nuevo original
        std::copy(cur, cur + 8, f.orig);
        Darken(f);
      }
    } catch (const GuestFault&) {
    }
    return;
  }
  try {
    if (Playing(f.ch)) {
      f.keep_wait = 0;
      return;
    }
    const int cur = CurrentFrame(f.ch);
    if (f.f_dis >= 0 && cur >= f.f_dis) {  // el juego lo paso a disabled/activated: el siguiente FocusIn lo oscurece
      f = Focus{};
      return;
    }
    // Parado en init (pantalla que vuelve), en focus_out (lo dejo el juego) o al final de released (tras pulsarlo).
    const bool init = cur < f.f_in;
    const bool out = f.f_out >= 0 && cur >= f.f_out && f.f_press >= 0 && cur < f.f_press;
    const bool released = f.f_rel >= 0 && cur >= f.f_rel && (f.f_dis < 0 || cur < f.f_dis);
    if (!init && !out && !released) {
      f.keep_wait = 0;
      return;
    }
    if (++f.keep_wait >= 4) {
      f.keep_wait = 0;
      Play(f.ch, "focus_in");
    }
  } catch (const GuestFault&) {
  }
}

void ShowCharacter(std::uint32_t ch, std::uint32_t vtable) {
  if (ch && GuestMemory::IsMapped(ch, 0xa0) && mem::R32(ch) == vtable) mem::W8(ch + 0x9f, 1);
}

float AlphaOf(std::uint32_t ch) {
  if (!g_ok || !ch || !GuestMemory::IsMapped(ch, 0xa0)) return 0.f;
  try {
    return WorldAlpha(ch);
  } catch (const GuestFault&) {
    return 0.f;
  }
}

std::string PathOf(std::uint32_t ch) {
  if (!g_ok || !ch) return {};
  try {
    return Path(ch);
  } catch (const GuestFault&) {
    return {};
  }
}

bool WorldBox(std::uint32_t ch, float& x0, float& y0, float& x1, float& y1) {
  if (!g_ok) return false;
  try {
    const gaddr rfx = RenderFx();
    const gaddr root = rfx ? mem::R32(rfx + 0x28) : 0;
    return root && WorldBoxOf(root, ch, x0, y0, x1, y1);
  } catch (const GuestFault& f) {
    log::Warn("pad_nav: fallo del guest en la caja: {}", f.what());
    return false;
  }
}

void Scanner::Reset() {
  acc_.clear();
  result_.clear();
  drag_acc_.clear();
  drag_.clear();
  list_acc_.clear();
  lists_.clear();
  y_ = -1;
}

// Lista vista por primera vez en esta pasada: su caja entera (con lo que esta fuera de la pantalla) ahora, mientras el
// Character existe seguro (entre frames puede destruirse).
void Scanner::SeeList(std::uint32_t ch, std::uint32_t root) {
  if (!ch || std::any_of(list_acc_.begin(), list_acc_.end(), [&](const ListAcc& l) { return l.a.ch == ch; })) return;
  ListAcc l;
  l.a.ch = ch;
  l.a.path = Path(ch);
  l.ok = WorldBoxOf(root, ch, l.c0, l.d0, l.c1, l.d1);
  list_acc_.push_back(std::move(l));
}

bool Scanner::Step(int w, int h, int step, int rows) {
  if (!g_ok || step < 2 || w <= 0 || h <= 0) return false;
  if (y_ < 0 || w != w_ || h != h_ || step != step_) {  // pasada nueva
    acc_.clear();
    drag_acc_.clear();
    list_acc_.clear();
    w_ = w;
    h_ = h;
    step_ = step;
    y_ = step / 2;
  }
  Ctx c;
  std::vector<std::string> hidden;
  std::unordered_map<gaddr, std::string> pass;  // Character -> ruta si es una capa que se atraviesa

  auto restore = [&] {
    for (const auto& p : hidden) SetVisible(p, true);
    hidden.clear();
  };
  // Tambien unas columnas fuera de la pantalla: un "boton" que sigue mucho mas alla del borde es una pagina apartada
  // (las hojas de Ajustes que no estan seleccionadas quedan a la derecha, tapadas, pero aun reciben toques).
  const int margin = kOffColumns * step;
  try {
    if (!Begin(c)) {
      y_ = -1;
      result_.clear();
      return false;
    }
    for (int r = 0; r < rows && y_ < h; ++r, y_ += step)
      for (int x = step / 2 - margin; x < w + margin; x += step) {
        gaddr e = Hit(c, static_cast<float>(x), static_cast<float>(y_));
        for (int layer = 0; e && layer < 3 && g_s.set_visible; ++layer) {
          auto [pt, fresh] = pass.try_emplace(e);
          if (fresh) {
            const std::string p = Path(e);
            if (PassThrough(p)) pt->second = p;
          }
          if (pt->second.empty()) break;
          if (std::none_of(drag_acc_.begin(), drag_acc_.end(), [&](const DragArea& a) { return a.ch == e; })) {
            DragArea a;  // la capa casi siempre queda debajo de los elementos: su caja real, no la de los puntos
            a.ch = e;
            a.path = pt->second;
            if (WorldBoxOf(c.root, e, a.x0, a.y0, a.x1, a.y1)) {
              a.x0 = std::max(0.f, a.x0);
              a.y0 = std::max(0.f, a.y0);
              a.x1 = std::min(static_cast<float>(w), a.x1);
              a.y1 = std::min(static_cast<float>(h), a.y1);
              if (a.x1 > a.x0 && a.y1 > a.y0) {
                a.list = Parent(e);  // la lista: el padre de la capa (shopItemList)
                SeeList(a.list, c.root);
                drag_acc_.push_back(std::move(a));
              }
            }
          }
          SetVisible(pt->second, false);
          hidden.push_back(pt->second);
          e = Hit(c, static_cast<float>(x), static_cast<float>(y_));
        }
        if (!e) continue;
        const bool off = x < 0 || x >= w;
        auto it = std::find_if(acc_.begin(), acc_.end(), [&](const Acc& a) { return a.t.ch == e; });
        if (it == acc_.end()) {
          Acc a;
          a.t.ch = e;
          a.t.path = Path(e);  // nombre ahora: entre frames el Character puede destruirse
          acc_.push_back(std::move(a));
          it = acc_.end() - 1;
        }
        if (off) {
          it->off = std::max(it->off, x < 0 ? -x : x - w + 1);
          continue;
        }
        if (it->pts.empty()) {  // primer punto en pantalla
          it->t.x0 = it->t.x1 = static_cast<float>(x);
          it->t.y0 = it->t.y1 = static_cast<float>(y_);
          it->t.type = TypeName(e);
          it->t.alpha = WorldAlpha(e);
          if (g_s.current_frame && it->t.type == "SpriteInstance")
            it->t.frame = static_cast<int>(call_guest<std::uint32_t>(g_s.current_frame, e));
          it->t.list = ListOf(e);
          it->wb = WorldBoxOf(c.root, e, it->wx0, it->wy0, it->wx1, it->wy1);
          SeeList(it->t.list, c.root);
          // Partes de un deslizador ("MusicSlider.slot" / ".handle"): se juntan en uno al terminar la pasada.
          if (const gaddr p = Parent(e); p && Lower(Name(p)).find("slider") != std::string::npos) {
            it->slider = p;
            it->handle = Lower(Name(e)) == "handle";
          }
        }
        Target& t = it->t;
        t.x0 = std::min(t.x0, static_cast<float>(x));
        t.x1 = std::max(t.x1, static_cast<float>(x));
        t.y0 = std::min(t.y0, static_cast<float>(y_));
        t.y1 = std::max(t.y1, static_cast<float>(y_));
        ++t.hits;
        it->pts.emplace_back(static_cast<float>(x), static_cast<float>(y_));
      }
    restore();
    End(c);
  } catch (const GuestFault& f) {
    log::Warn("pad_nav: fallo del guest al sondear: {}", f.what());
    try {
      restore();
    } catch (const GuestFault&) {
    }
    y_ = -1;
    return false;
  }

  if (y_ < h) return false;
  // Pasada completa.
  result_.clear();
  const float half = step / 2.f, screen = static_cast<float>(w) * static_cast<float>(h);
  std::vector<std::pair<gaddr, bool>> slider_of;  // por elemento de result_: deslizador y si es su "handle"
  for (auto& a : acc_) {
    Target& t = a.t;
    if (a.pts.empty() || a.off > margin - step) continue;  // fuera de la pantalla / sigue hasta la ultima columna de fuera
    t.x0 -= half;
    t.y0 -= half;
    t.x1 += half;
    t.y1 += half;
    if ((t.x1 - t.x0) * (t.y1 - t.y0) > 0.5f * screen) continue;  // fondo / capa modal (Popups.*.btnLayer)
    if (t.path.find("cheatBtn") != std::string::npos || t.path.find("rotateArea") != std::string::npos ||
        t.path.find("btnLayer") != std::string::npos)  // capa modal, tambien mientras aparece o se va
      continue;
    // Issue #19: los sticks tactiles del HUD (alpha 0 con el mando) no son botones: con la tienda de la escena abierta
    // el foco caia en ellos.
    if (t.path.find("stick_bg") != std::string::npos) continue;
    // Issue #19: el resaltado con la caja real del boton (getBound, su area de toque exacta) en vez de la de los puntos
    // de la rejilla, que se pasa o se queda corta hasta medio paso por cada lado. Solo si casan (IoU >= 0,75): si no,
    // la del juego incluye otra cosa (una capa de toda la pantalla, zonas de toque invisibles, un elemento a medio
    // animar) y se ajusta peor al dibujo que la de la rejilla.
    if (a.wb) {
      const float wx0 = std::max(0.f, a.wx0), wy0 = std::max(0.f, a.wy0);
      const float wx1 = std::min(static_cast<float>(w), a.wx1), wy1 = std::min(static_cast<float>(h), a.wy1);
      const float wa = (wx1 - wx0) * (wy1 - wy0), ga = (t.x1 - t.x0) * (t.y1 - t.y0);
      const float ix = std::min(wx1, t.x1) - std::max(wx0, t.x0), iy = std::min(wy1, t.y1) - std::max(wy0, t.y0);
      if (wx1 > wx0 && wy1 > wy0 && ix > 0 && iy > 0 && ix * iy >= 0.75f * (wa + ga - ix * iy)) {
        t.x0 = wx0;
        t.y0 = wy0;
        t.x1 = wx1;
        t.y1 = wy1;
      }
    }

    // Los botones son SpriteInstance; los GenericCharacter que reciben el raton son fondos (MainMenu, newShop.overlay)
    // que durante una transicion pueden cubrir menos de media pantalla.
    if (t.type == "GenericCharacter") continue;
    const float cx = t.cx(), cy = t.cy();
    float best = 1e30f;
    for (const auto& [px, py] : a.pts) {
      const float d = (px - cx) * (px - cx) + (py - cy) * (py - cy);
      if (d < best) {
        best = d;
        t.hx = px;
        t.hy = py;
      }
    }
    slider_of.emplace_back(a.slider, a.handle);
    result_.push_back(std::move(t));
  }

  // Deslizadores: "slot" + "handle" (+ lo que haya) en un solo elemento con la caja de todos; se toca en el handle.
  for (std::size_t i = 0; i < result_.size(); ++i) {
    const gaddr sl = slider_of[i].first;
    if (!sl) continue;
    Target m = result_[i];
    m.ch = sl;
    m.path = m.path.substr(0, m.path.rfind('.'));
    m.type = "Slider";
    m.kind = Target::Kind::Slider;
    m.hits = 0;
    m.handle = 0;
    for (std::size_t j = i; j < result_.size(); ++j) {
      if (slider_of[j].first != sl) continue;
      const Target& p = result_[j];
      m.x0 = std::min(m.x0, p.x0);
      m.y0 = std::min(m.y0, p.y0);
      m.x1 = std::max(m.x1, p.x1);
      m.y1 = std::max(m.y1, p.y1);
      m.hits += p.hits;
      if (slider_of[j].second || !m.handle) {
        m.handle = p.ch;
        m.hx = p.hx;
        m.hy = p.hy;
      }
    }
    std::vector<Target> kept;
    std::vector<std::pair<gaddr, bool>> kept_of;
    for (std::size_t j = 0; j < result_.size(); ++j) {
      if (j == i) {
        kept.push_back(m);
        kept_of.emplace_back(0, false);
      } else if (slider_of[j].first != sl) {
        kept.push_back(std::move(result_[j]));
        kept_of.push_back(slider_of[j]);
      }
    }
    result_ = std::move(kept);
    slider_of = std::move(kept_of);
  }

  drag_ = std::move(drag_acc_);
  drag_acc_.clear();

  // Listas: lo visible (la zona de arrastre si la tienen; si no, su caja recortada a la pantalla) y si sobresalen.
  lists_.clear();
  for (auto& l : list_acc_) {
    if (!l.ok) continue;
    ListArea a = l.a;
    a.x0 = std::max(0.f, l.c0);
    a.y0 = std::max(0.f, l.d0);
    a.x1 = std::min(static_cast<float>(w), l.c1);
    a.y1 = std::min(static_cast<float>(h), l.d1);
    for (const auto& d : drag_)
      if (d.list == a.ch) {
        a.x0 = d.x0;
        a.y0 = d.y0;
        a.x1 = d.x1;
        a.y1 = d.y1;
      }
    if (!(a.x1 > a.x0) || !(a.y1 > a.y0)) continue;
    const float over_x = std::max(0.f, a.x0 - l.c0) + std::max(0.f, l.c1 - a.x1);
    const float over_y = std::max(0.f, a.y0 - l.d0) + std::max(0.f, l.d1 - a.y1);
    a.horizontal = over_x >= over_y;
    a.scrolls = std::max(over_x, over_y) > 0.1f * (a.horizontal ? a.x1 - a.x0 : a.y1 - a.y0);
    // Una pagina sin botones (tienda: solo armas bloqueadas) se enfoca entera para poder seguir pasando.
    if (a.scrolls && std::none_of(result_.begin(), result_.end(), [&](const Target& t) { return t.list == a.ch; })) {
      Target t;
      t.ch = a.ch;
      t.path = a.path;
      t.type = "List";
      t.kind = Target::Kind::List;
      t.list = a.ch;
      t.x0 = a.x0;
      t.y0 = a.y0;
      t.x1 = a.x1;
      t.y1 = a.y1;
      t.hx = a.cx();
      t.hy = a.cy();
      result_.push_back(std::move(t));
    }
    lists_.push_back(std::move(a));
  }
  // Elementos de listas sin scroll: como botones sueltos.
  for (auto& t : result_)
    if (t.list && std::none_of(lists_.begin(), lists_.end(), [&](const ListArea& a) { return a.ch == t.list && a.scrolls; }))
      t.list = 0;
  list_acc_.clear();
  acc_.clear();
  y_ = -1;
  return true;
}

void ShapeScanner::Start(std::uint32_t ch, float x0, float y0, float x1, float y1, int w, int h, int points) {
  ch_ = ch;
  // El paso sale del area (unas `points` muestras), entre 2 y 12 px a 720p; margen de dos pasos (la caja de la
  // rejilla puede quedarse corta).
  const float scale = static_cast<float>(h) / 720.f;
  const float area = std::max(1.f, (x1 - x0) * (y1 - y0));
  step_ = std::clamp(std::sqrt(area / static_cast<float>(std::max(100, points))), 2.f * scale, 12.f * scale);
  step_ = std::max(1.f, step_);
  const float m = 2 * step_;
  ox_ = std::max(0.f, x0 - m);
  oy_ = std::max(0.f, y0 - m);
  const float ex = std::min(static_cast<float>(w - 1), x1 + m), ey = std::min(static_cast<float>(h - 1), y1 + m);
  cols_ = std::max(0, static_cast<int>((ex - ox_) / step_) + 1);
  rows_ = std::max(0, static_cast<int>((ey - oy_) / step_) + 1);
  mask_.assign(static_cast<std::size_t>(cols_ * rows_), 0);
  vis_.assign(mask_.size(), 0);
  use_vis_ = prepared_ = sprite_ = false;
  next_ = 0;
  total_ = cols_ * rows_;
}

bool ShapeScanner::Step(int budget) {
  if (!active()) return true;
  if (!g_ok) {
    next_ = total_;
    return true;
  }
  Ctx c;
  std::vector<std::string> hidden;
  std::vector<gaddr> clear;  // descendientes con alfa ~0 ocultos (Character+0x9f = visible) durante esta llamada
  auto restore = [&] {
    for (const auto& p : hidden) SetVisible(p, true);
    hidden.clear();
    for (gaddr d : clear) mem::W8(d + 0x9f, 1);
    clear.clear();
  };
  try {
    if (!Begin(c)) {
      next_ = total_;
      return true;
    }
    if (!prepared_) {
      prepared_ = true;
      sprite_ = g_s.sprite_hit_test && GuestMemory::IsMapped(ch_, 0xb4) && TypeName(ch_) == "SpriteInstance";
      if (const gaddr parent = Parent(ch_); sprite_ && parent && g_s.world_matrix) {
        const gaddr m = call_guest<std::uint32_t>(g_s.world_matrix, parent);
        if (m && GuestMemory::IsMapped(m, 24)) {
          const float a = F32(m), b = F32(m + 4), tx = F32(m + 8), cc = F32(m + 12), d = F32(m + 16), ty = F32(m + 20);
          const float det = a * d - b * cc;
          if (std::abs(det) > 1e-9f) {
            inv_[0] = d / det;
            inv_[1] = -b / det;
            inv_[3] = -cc / det;
            inv_[4] = a / det;
            inv_[2] = -(inv_[0] * tx + inv_[1] * ty);
            inv_[5] = -(inv_[3] * tx + inv_[4] * ty);
          } else {
            sprite_ = false;
          }
        }
      }
    }
    if (sprite_) {
      // Ocultar los dibujos transparentes del boton (areas de toque) para que el test de forma solo vea lo visible.
      std::vector<gaddr> st{ch_};
      for (int guard = 0; !st.empty() && guard < 256; ++guard) {
        const gaddr s = st.back();
        st.pop_back();
        if (!GuestMemory::IsMapped(s, 0xb4)) continue;
        const gaddr arr = mem::R32(s + 0xac);
        const int n = static_cast<int>(mem::R32(s + 0xb0));
        if (n <= 0 || n > 256 || !GuestMemory::IsMapped(arr, static_cast<gsize>(n) * 4)) continue;
        for (int i = 0; i < n; ++i) {
          const gaddr d = mem::R32(arr + static_cast<gaddr>(i) * 4);
          if (!d || !GuestMemory::IsMapped(d, 0xa0) || !mem::R8(d + 0x9f)) continue;
          if (WorldAlpha(d) < 0.03f) {
            mem::W8(d + 0x9f, 0);
            clear.push_back(d);
          } else if (TypeName(d) == "SpriteInstance") {
            st.push_back(d);
          }
        }
      }
    }
    for (int n = 0; n < budget && next_ < total_; ++n, ++next_) {
      const int r = next_ / cols_, col = next_ % cols_;
      const float x = ox_ + static_cast<float>(col) * step_, y = oy_ + static_cast<float>(r) * step_;
      gaddr e = Hit(c, x, y);
      for (int layer = 0; e && e != ch_ && layer < 3 && g_s.set_visible; ++layer) {
        const std::string p = Path(e);
        if (!PassThrough(p)) break;
        SetVisible(p, false);
        hidden.push_back(p);
        e = Hit(c, x, y);
      }
      if (e == ch_) mask_[static_cast<std::size_t>(next_)] = 1;
      if (sprite_) {
        mem::W32(g_point, Bits(x));
        mem::W32(g_point + 4, Bits(y));
        call_guest<void>(g_s.screen_to_logical, c.root, g_point);
        const float sx = F32(g_point) * 20.f, sy = F32(g_point + 4) * 20.f;  // escenario, twips
        const float px = inv_[0] * sx + inv_[1] * sy + inv_[2], py = inv_[3] * sx + inv_[4] * sy + inv_[5];
        if (call_guest<std::uint32_t>(g_s.sprite_hit_test, ch_, px, py, 1u) & 0xff) vis_[static_cast<std::size_t>(next_)] = 1;
      }
    }
    if (next_ >= total_) {
      use_vis_ = std::count(vis_.begin(), vis_.end(), static_cast<unsigned char>(1)) >= 4;
    }
    restore();
    End(c);
  } catch (const GuestFault& f) {
    log::Warn("pad_nav: fallo del guest al sondear la forma: {}", f.what());
    try {
      restore();
    } catch (const GuestFault&) {
    }
    next_ = total_;
    std::fill(mask_.begin(), mask_.end(), 0);
  }
  return next_ >= total_;
}

}  // namespace zw::pad_nav
