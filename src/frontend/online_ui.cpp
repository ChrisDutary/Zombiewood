#include "frontend/online_ui.h"

#include <iterator>
#include <map>
#include <set>
#include <string>

#include "core/log.h"
#include "cpu/cpu.h"
#include "cpu/guest_memory.h"
#include "cpu/hle.h"
#include "jni/jni.h"
#include "loader/loader.h"

namespace zw::online_ui {
namespace {

// Nodos de zombies.swf que se ocultan (ANALYSIS.md §11.1). `restore`: al desactivar la opcion se vuelven a mostrar.
// btn_AGC (Amazon Game Circle) viene oculto de fabrica y no se muestra nunca. ConnectPage solo es visible con su
// pestana elegida: al desactivar no se fuerza (el juego la muestra al pulsar la pestana Connect).
struct Node {
  const char* name;
  bool restore;
};
constexpr Node kNodes[] = {
    {"FreemiumBar.GLLiveBtn", true},             // logo Gameloft LIVE (barra superior, tambien en pelicula/mision)
    {"FreemiumBar.btnGameloft", true},           // logo verde de Gameloft (mas juegos)
    {"FreemiumBar.btn_AGC", false},              // Amazon Game Circle
    // La tragaperras diaria (Daily Jackpot) tiene su propia barra superior.
    {"Popups.SlotMachine.FreemiumBar.GLLiveBtn", true},
    {"Popups.SlotMachine.FreemiumBar.btnGameloft", true},
    {"Popups.SlotMachine.FreemiumBar.btn_AGC", false},
    {"Popups.Options.Fade.tab1", true},          // Ajustes: Support
    {"Popups.Options.Fade.tab5", true},          // Ajustes: Privacy Policy
    {"Popups.Options.Fade.Sub4", true},          // Ajustes: pestana Connect
    {"Popups.Options.Fade.ConnectPage", false},  // Ajustes: pagina Connect
    {"menu_Ingame.gllive", true},                // pausa: logo Gameloft LIVE
    {"menu_Ingame.AboutBTN", true},              // pausa: Customer Support
};

// Tutorial: grupo 3, pasos 32-33 = "Let's head to the Solo Challenge!" (solo deja pulsar MULTIPLAYER). El juego
// lo termina en el paso 34 al cerrar la ventana de conexion.
constexpr int kTutGroup = 3, kTutTrapFirst = 32, kTutTrapLast = 33, kTutDone = 34;
constexpr unsigned kMenuMsgFlag = 0x2;  // CMenu+0x4c

constexpr const char* kHookName = "zw_online_showArenaLogin";

struct Syms {
  gaddr flash_inst = 0, game_inst = 0, tut_inst = 0;
  gaddr set_visible = 0, show_msg = 0, hide_msg = 0, show_arena_login = 0, hide_arena_login = 0, show_ad = 0;
  gaddr tut_set_step = 0, tut_deactivate = 0, compare_language = 0;
};
Syms g_s;
bool g_ok = false;        // se puede ocultar
bool g_can_hook = false;  // se puede sustituir MULTIPLAYER (y saltar el paso del tutorial)
bool g_hooked = false, g_hidden = false, g_popup = false;
int g_close_frames = 0;   // frames desde que se pidio al juego cerrar el aviso (0 = no se ha pedido)
constexpr int kCloseFallbackFrames = 30;
std::set<int> g_swallow;  // ids de toques que empezaron con el aviso abierto: se consumen hasta su "up"

// Cadena guest permanente (se reutiliza; no se libera).
gaddr Str(const std::string& s) {
  static std::map<std::string, gaddr> cache;
  gaddr& g = cache[s];
  if (!g) g = mem::StrDup(s);
  return g;
}
// Objeto std::string del juego (COW de GNU: una palabra que apunta a los caracteres). CMenu::ShowMsg solo lee esa
// palabra (ldr r1,[r1] -> ASValue::setString), asi que basta con un puntero a una cadena C.
gaddr FakeStdString(const std::string& s) {
  static std::map<std::string, gaddr> cache;
  gaddr& g = cache[s];
  if (!g) {
    g = GuestMemory::Alloc(4);
    if (g) mem::W32(g, Str(s));
  }
  return g;
}

gaddr Instance(gaddr sym) { return sym && GuestMemory::IsMapped(sym, 4) ? mem::R32(sym) : 0; }

gaddr FlashManager() {
  const gaddr fm = Instance(g_s.flash_inst);
  return fm && GuestMemory::IsMapped(fm, 0x28) && mem::R32(fm + 0x24) ? fm : 0;
}

gaddr Menu() {
  const gaddr g = Instance(g_s.game_inst);
  if (!g || !GuestMemory::IsMapped(g + 0x1c8, 4)) return 0;
  const gaddr m = mem::R32(g + 0x1c8);
  return m && GuestMemory::IsMapped(m + 0x4c, 4) ? m : 0;
}

void SetVisible(gaddr fm, const char* node, bool v) { call_guest<void>(g_s.set_visible, fm, Str(node), v); }

bool GameIsSpanish() { return g_s.compare_language && call_guest<bool>(g_s.compare_language, Str("ES")); }

void ShowComingSoon(gaddr menu) {
  const bool es = GameIsSpanish();
  // El juego escribe sus textos en UTF-8 y su fuente tiene las vocales con tilde del espanol.
  // La caja del titulo cabe unas 9 letras por linea: "PROXIMAMENTE" entero se partia en "PROXIMAME / NTE".
  const char* title = es ? "PR\xC3\x93XIMA- MENTE" : "COMING SOON";
  const char* body = es ? "Estamos preparando un modo multijugador nuevo." : "A new multiplayer mode is on its way.";
  // Lo mismo que hace showArenaLogin antes de abrir su ventana; hideArenaLogin lo deshace al cerrar.
  mem::W8(menu + 0x518, 1);
  mem::W8(menu + 0x519, 0);
  call_guest<void>(g_s.show_ad, menu, false, false);
  // Popups.ShowMsg(strTitle, strContent, btnVisible): btnVisible = la X de cerrar.
  call_guest<void>(g_s.show_msg, menu, FakeStdString(title), FakeStdString(body), true);
  g_popup = true;
  g_close_frames = 0;
  log::Info("online: MULTIPLAYER -> aviso \"{}\" (idioma del juego {})", es ? "Proximamente" : "Coming soon", es ? "ES" : "otro");
}

// Sustituye a CMenu::showArenaLogin(this): la ventana de inicio de sesion (Facebook / Gameloft LIVE / Google+)
// que abre MULTIPLAYER. Corre dentro de GL2JNILib.step, en el hilo GL.
void HookShowArenaLogin(gaddr menu) {
  if (menu) ShowComingSoon(menu);
}

// Tras el aviso: lo que hace el juego al cerrar su ventana de conexion (evento CloseConnect). Despues de
// showArenaLogin, GSMainMenu pide un estado del tutorial que deja los carteles del menu desactivados (medio
// transparentes); hideArenaLogin los devuelve con CTutorialManager::SetToTutorialStep(34).
void AfterPopup(gaddr menu) {
  if (menu) call_guest<void>(g_s.hide_arena_login, menu);
}

// Cierre de reserva, si el juego no cierra el aviso con Atras: lo que hacen CMenu::HideMsg y el evento MsgHide.
// Deja la ventana en la pila de popups de la pelicula Flash (el siguiente Atras no hace nada), por eso solo se usa
// si falla el cierre normal.
void ForceClosePopup() {
  if (const gaddr menu = Menu()) {
    call_guest<void>(g_s.hide_msg, menu);  // FlashManager::SetVisible("Popups.Message", false)
    mem::W32(menu + 0x4c, mem::R32(menu + 0x4c) & ~kMenuMsgFlag);
    AfterPopup(menu);
  }
  g_popup = false;
  log::Warn("online: el juego no cerro el aviso con Atras; cerrado a mano");
}

// Cierre normal: la tecla Atras de Android, que el juego atiende cerrando la ventana de mensajes como su X (la
// pelicula Flash la saca de su pila y envia MsgHide). Update() ve el bit de CMenu+0x4c a 0 y llama a AfterPopup.
void RequestClose() {
  if (g_close_frames) return;
  g_close_frames = 1;
  jni::call_native("Game_nativeOnKeyDown", 4);
  jni::call_native("Game_nativeOnKeyUp", 4);
}

void SkipTutorialTrap() {
  const gaddr t = Instance(g_s.tut_inst);
  if (!t || !GuestMemory::IsMapped(t, 16) || !mem::R8(t + 5)) return;
  const int step = static_cast<int>(mem::R32(t + 8)), group = static_cast<int>(mem::R32(t + 12));
  if (group != kTutGroup || step < kTutTrapFirst || step > kTutTrapLast) return;
  // SetToTutorialStep devuelve los botones del menu; Deactivate da el tutorial por terminado (sin ella Esc deja de
  // funcionar en Ajustes). No queda guardado: se vuelve a hacer cada vez que aparezca el paso.
  call_guest<void>(g_s.tut_set_step, t, kTutGroup, kTutDone);
  call_guest<void>(g_s.tut_deactivate, t);
  log::Info("online: tutorial grupo {} paso {} (ir a MULTIPLAYER) saltado al paso {}", group, step, kTutDone);
}

}  // namespace

bool Init() {
  auto sym = [](const char* n) { return loader::FindSymbol(n); };
  g_s.flash_inst = sym("_ZN13SingletonFastI12FlashManagerE10s_instanceE");
  g_s.game_inst = sym("_ZN13SingletonFastI11ZombiesGameE10s_instanceE");
  g_s.tut_inst = sym("_ZN13SingletonFastI16CTutorialManagerE10s_instanceE");
  g_s.set_visible = sym("_ZN12FlashManager10SetVisibleEPKcb");
  g_s.show_msg = sym(
      "_ZN5CMenu7ShowMsgERKSbIcSt11char_traitsIcEN6glitch4core10SAllocatorIcLNS2_6memory13E_MEMORY_HINTE0EEEESA_b");
  g_s.hide_msg = sym("_ZN5CMenu7HideMsgEv");
  g_s.show_arena_login = sym("_ZN5CMenu14showArenaLoginEv");
  g_s.hide_arena_login = sym("_ZN5CMenu14hideArenaLoginEv");
  g_s.show_ad = sym("_ZN5CMenu6ShowAdEbb");
  g_s.tut_set_step = sym("_ZN16CTutorialManager17SetToTutorialStepE14TUTORIAL_GROUPi");
  g_s.tut_deactivate = sym("_ZN16CTutorialManager10DeactivateEv");
  g_s.compare_language = sym("_ZN17MenuStringManager15CompareLanguageEPKc");
  g_ok = g_s.flash_inst && g_s.set_visible;
  // Sin el salto del tutorial, MULTIPLAYER no se sustituye: el tutorial dejaria el menu bloqueado.
  g_can_hook = g_ok && g_s.game_inst && g_s.tut_inst && g_s.show_msg && g_s.hide_msg && g_s.show_arena_login &&
               g_s.hide_arena_login && g_s.show_ad &&
               g_s.tut_set_step && g_s.tut_deactivate;
  if (g_can_hook) ZW_HLE(kHookName, HookShowArenaLogin);
  if (!g_ok) log::Warn("online: faltan simbolos de FlashManager; no se ocultan las funciones en linea");
  else if (!g_can_hook) log::Warn("online: faltan simbolos de CMenu/CTutorialManager; MULTIPLAYER se deja como esta");
  return g_ok;
}

void Update(bool enabled) {
  if (!g_ok) return;
  if (g_popup) {
    const gaddr menu = Menu();
    if (!menu || !(mem::R32(menu + 0x4c) & kMenuMsgFlag)) {
      g_popup = false;  // cerrado con Atras, con su X o por el juego (p. ej. HideAllPopups al cambiar de pantalla)
      AfterPopup(menu);
      log::Info("online: aviso cerrado");
    } else if (g_close_frames && ++g_close_frames > kCloseFallbackFrames) {
      ForceClosePopup();
    }
  }
  if (g_can_hook && enabled != g_hooked) {
    const bool ok = enabled ? hle::HookGuestFunction(g_s.show_arena_login, kHookName)
                            : hle::UnhookGuestFunction(g_s.show_arena_login);
    if (ok) g_hooked = enabled;
    else g_can_hook = false;
    log::Info("online: MULTIPLAYER {} ({})", enabled ? "-> aviso Coming soon" : "original", ok ? "ok" : "FALLO");
  }
  const gaddr fm = FlashManager();
  if (!fm) return;
  if (enabled) {
    // El juego vuelve a mostrar algunos (Gameloft LIVE al entrar en el menu principal): se aplica en cada frame.
    // Son 9 llamadas a SetVisible (~0,1 ms, medido en el prototipo).
    for (const Node& n : kNodes) SetVisible(fm, n.name, false);
    if (!g_hidden) log::Info("online: botones en linea ocultos ({})", std::size(kNodes));
    g_hidden = true;
    if (g_hooked) SkipTutorialTrap();
  } else if (g_hidden) {
    for (const Node& n : kNodes)
      if (n.restore) SetVisible(fm, n.name, true);
    g_hidden = false;
    log::Info("online: botones en linea visibles de nuevo");
  }
}

bool PopupOpen() { return g_popup; }

bool SetNodeVisible(const std::string& node, bool visible) {
  const gaddr fm = g_ok ? FlashManager() : 0;
  if (!fm) return false;
  SetVisible(fm, node.c_str(), visible);
  return true;
}

bool FilterTouch(int action, int id) {
  if (action == 1 && g_popup) {
    RequestClose();
    g_swallow.insert(id);
    return true;
  }
  if (!g_swallow.contains(id)) return false;
  if (action == 0) g_swallow.erase(id);
  return true;
}

bool FilterAndroidKey(int code) {
  if (!g_popup || code != 4) return false;  // 4 = KEYCODE_BACK (Esc / Retroceso / B / View)
  // El primer Atras pasa al juego (cierre normal); los siguientes, hasta que se cierre, se consumen para que no
  // lleguen al menu de debajo.
  if (g_close_frames) return true;
  g_close_frames = 1;
  return false;
}

}  // namespace zw::online_ui
