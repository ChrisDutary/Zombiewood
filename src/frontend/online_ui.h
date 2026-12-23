// Funciones en linea del juego (issue #3, v0.4.0): oculta los botones que dependen de servicios de Gameloft que ya
// no existen y cambia MULTIPLAYER por un aviso "Coming soon" con la ventana de mensajes del propio juego.
// No modifica ningun archivo del juego: usa funciones del .so (FlashManager::SetVisible, CMenu::ShowMsg/HideMsg,
// CTutorialManager) y sustituye en memoria CMenu::showArenaLogin con hle::HookGuestFunction.
//
// Datos (ANALYSIS.md §11.1 / disasm):
//   SingletonFast<FlashManager>::s_instance -> FlashManager*  (+0x24 != 0 con la pelicula Flash cargada)
//   SingletonFast<ZombiesGame>::s_instance  -> ZombiesGame*   (+0x1c8 CMenu*)
//   CMenu+0x4c bit 1 (0x2): mensaje "Popups.Message" abierto (ShowMsg lo pone, el evento MsgHide lo quita)
//   SingletonFast<CTutorialManager>::s_instance: +5 activo (byte), +8 paso, +12 grupo
//   GSMainMenu::OnSetGameData("LoadArena") -> CMenu::showArenaLogin (unico llamador) cuando no hay sesion.
//
// Todo se llama desde el hilo GL (el del contexto), entre frames, salvo el handler del hook, que corre dentro de
// GL2JNILib.step en ese mismo hilo.
#pragma once
#include <string>

namespace zw::online_ui {

// Resuelve simbolos y registra el handler. Despues de cargar el .so. false si falta algo (no se oculta nada).
bool Init();

// Entre frames. `enabled` = ajuste hide_online. Aplica/deshace el ocultado, el hook de MULTIPLAYER y el salto del
// paso del tutorial que solo deja pulsar MULTIPLAYER.
void Update(bool enabled);

// Aviso "Coming soon" abierto (lo abrio el port y el juego no lo ha cerrado).
bool PopupOpen();

// Filtros de entrada mientras el aviso esta abierto: cualquier toque (raton, teclas o botones del mando que el
// port convierte en toques) o la tecla Atras de Android (Esc / B) lo cierran. El cierre es el del juego: se le
// pasa (o se le envia, con un toque) la tecla Atras. Devuelven true si se consumio el evento (no se pasa al juego).
// Las acciones de toque son las de Game.nativeOnTouch: 1 = down, 2 = move, 0 = up. Llamar desde el hilo GL.
bool FilterTouch(int action, int id);
bool FilterAndroidKey(int code);

// Comando de prueba `flashvis <nodo> <0|1>`: FlashManager::SetVisible sobre cualquier nodo. false sin pelicula Flash.
bool SetNodeVisible(const std::string& node, bool visible);

}  // namespace zw::online_ui
