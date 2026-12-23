#include "frontend/hud.h"

#include <string>


#include "cpu/guest_memory.h"
#include "loader/loader.h"

namespace zw::hud {

namespace {
gaddr Game() {
  static const gaddr sym = loader::FindSymbol("_ZN13SingletonFastI11ZombiesGameE10s_instanceE");
  if (!sym || !GuestMemory::IsMapped(sym, 4)) return 0;
  return mem::R32(sym);
}
// Estado actual de la maquina de estados de Application (Application::XperiaToggleJoysticks hace lo mismo para saber si
// esta en "GSLevel"): Application+0x20 = lista de estados (centinela), +0x24 = ultimo nodo; nodo+8 = GameState*;
// GameState+4 = nombre (char[]).
std::string StateName() {
  static const gaddr sym = loader::FindSymbol("_ZN13SingletonFastI11ApplicationE10s_instanceE");
  if (!sym || !GuestMemory::IsMapped(sym, 4)) return {};
  const gaddr app = mem::R32(sym);
  if (!app || !GuestMemory::IsMapped(app + 0x20, 8)) return {};
  const gaddr tail = mem::R32(app + 0x24);
  if (!tail || tail == app + 0x20 || !GuestMemory::IsMapped(tail + 8, 4)) return {};
  const gaddr gs = mem::R32(tail + 8);
  if (!gs || !GuestMemory::IsMapped(gs + 4, 32)) return {};
  std::string s;
  for (gaddr p = gs + 4; s.size() < 32; ++p) {
    const char c = static_cast<char>(mem::R8(p));
    if (!c || static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7e) break;
    s.push_back(c);
  }
  return s;
}
}  // namespace

GameState Read() {

  GameState st;
  const gaddr game = Game();
  if (!game || !GuestMemory::IsMapped(game, 0x1d8)) return st;
  st.valid = true;
  st.level = mem::R32(game + 0x1c4);
  st.loaded = mem::R8(game + 0x100);
  st.pause_flag = mem::R8(game + 0x1d4);
  // +0x100 solo vale 1 un instante al terminar de cargar (QA 0.3.0): "en escena" = hay CLevel y ya termino de cargar
  // al menos una vez desde que aparecio ese CLevel. Durante la pantalla de carga el CLevel ya existe pero no cuenta.
  static unsigned loaded_for = 0;  // CLevel* que ya termino de cargar
  if (st.level == 0) loaded_for = 0;
  else if (st.loaded) loaded_for = st.level;
  st.in_level = st.level != 0 && loaded_for == st.level;
  st.paused = st.in_level && st.pause_flag != 0;
  st.state = StateName();
  return st;
}

DailyBonus ReadDailyBonus() {
  DailyBonus d;
  const gaddr game = Game();
  if (!game || !GuestMemory::IsMapped(game + 0x1e4, 0x34)) return d;
  const gaddr db = game + 0x1e4;
  d.valid = true;
  d.claim = mem::R32(db + 0x14);
  d.start = mem::R32(db + 0x18);
  d.day = mem::R32(db + 0x30);
  return d;
}

}  // namespace zw::hud
