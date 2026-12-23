// Estado del juego visto desde el port (v0.3.0), leido de la memoria del juego SIN modificar nada.
// Sirve para mostrar ayudas de botones y ocultar los sticks tactiles solo dentro de una escena.
//
// Datos (ANALYSIS.md / disasm de ZombiesGame):
//   SingletonFast<ZombiesGame>::s_instance  -> ZombiesGame*
//   ZombiesGame+0x1c4  CLevel* (no nulo con una escena cargada; CleanupLevel lo pone a 0)
//   ZombiesGame+0x100  byte = 1 tras OnLoadLevelEnd (escena terminada de cargar)
//   ZombiesGame+0x1d4  byte = 1 en PauseLevel (menu de pausa)
// Application::XperiaToggleJoysticks(int) (via Game.nativeXperiaToggleJoysticks) cambia el frame de
// "menu_Hud.myJoystick" / "menu_Hud.myTrigger" del HUD Flash; solo actua en el estado "GSLevel".
#pragma once
#include <string>


namespace zw::hud {

struct GameState {
  bool valid = false;     // se pudo leer el estado
  bool in_level = false;  // escena cargada (jugando o en su menu de pausa)
  bool paused = false;
  unsigned level = 0, loaded = 0, pause_flag = 0;  // valores crudos (diagnostico)
  // Issue #11: estado actual de Application ("GSLevel" jugando; "GSLevelResult" resultados; "GSMainMenu"...), o vacio.
  std::string state;
};

// Llamar desde el hilo GL entre frames (lee memoria guest; no ejecuta codigo del juego).
GameState Read();

// Daily Pot (issue #12), solo para el log y QA. CDailyBonus = ZombiesGame+0x1e4 (CMenuSlotMachine::PullHand):
//   +0x14 hora del giro (0 = sin girar en este ciclo), +0x18 inicio del ciclo, +0x30 dia de la racha (0..4 = DAY 1..5).
// CDailyBonus::CheckBonus usa time(): entre 24 h y 48 h tras el giro sube un dia; mas de 48 h vuelve a DAY 1.
struct DailyBonus {
  bool valid = false;
  unsigned claim = 0, start = 0, day = 0;
};
DailyBonus ReadDailyBonus();

}  // namespace zw::hud
