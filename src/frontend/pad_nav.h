// Navegacion de menus con el mando (issue #11). Encuentra los botones que se pueden pulsar en la pantalla preguntando
// al motor Flash del juego (gameswf) lo mismo que pregunta en cada toque: "que entidad recibe el raton en este punto"
// (RenderFX::updateCursor -> raiz->getTopmostMouseEntity). No pulsa nada ni cambia el estado del juego.
//
// Datos (ANALYSIS.md §9, "Menu navigation with the gamepad" / disasm de gameswf::RenderFX::updateCursor):
//   FlashManager+0x24  RenderFX*;  RenderFX+0x28 Root*;  RenderFX+0x2c CharacterHandle (pelicula raiz)
//   RenderFX+0xe4      input behavior; bit 1 -> se usa Root+0x10 como raiz del test
//   Punto de pantalla -> Root::screenToLogical -> twips (x20). Antes del test se apila en s_render_handler (vtable
//   +0x44 / +0x48) una Transform con postTranslate(-W/2*20, -H/2*20, 0), y se pasa una line3d
//   {0, 0, -render_handler[+8], (lx-W/2)*20, (ly-H/2)*20, 0}. raiz->vtable[+0x68](Point twips, line3d) -> Character*.
//   Character+0x48 gameswf::String* nombre (byte 0 = longitud corta o 0xff -> +0xc puntero); +0x44 padre.
//
// Todo se llama desde el hilo GL (el del contexto), entre frames.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace zw::pad_nav {

// Un elemento pulsable visto en la pantalla interna (pixeles del framebuffer del juego, origen arriba a la izquierda).
struct Target {
  std::uint32_t ch = 0;        // Character* del guest (identidad entre sondeos)
  std::string path;            // "MainMenu.Multiplayer" (nombres de instancia de la pelicula)
  std::string type;            // tipo gameswf (vtable)
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // caja: puntos del sondeo que dieron este elemento (+ media celda)
  float hx = 0, hy = 0;        // punto del sondeo que dio el elemento mas cerca del centro: ahi se "toca" al aceptar
  int hits = 0;                // puntos del sondeo
  float alpha = 1;             // opacidad efectiva (CxForm del mundo)
  int frame = -1;              // SpriteInstance::getCurrentFrame (pestanas: la elegida suele estar en otro frame)
  // Fase 2. Button: un boton. Slider: "slot" + "handle" de un "...Slider" juntos (izquierda/derecha lo arrastran).
  // List: una lista con scroll que en esta pagina no tiene botones (tienda: solo armas bloqueadas).
  enum class Kind { Button, Slider, List } kind = Kind::Button;
  std::uint32_t handle = 0;    // Slider: el Character que se arrastra
  std::uint32_t list = 0;      // lista con scroll a la que pertenece (ancestro "...List" o padre de un dragHandler), o 0

  float cx() const { return (x0 + x1) * 0.5f; }
  float cy() const { return (y0 + y1) * 0.5f; }
};

// Zona de arrastre de una lista con scroll (la capa "...dragHandler" que se atraviesa): donde se ve en pantalla.
struct DragArea {
  std::uint32_t ch = 0;
  std::string path;
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // zona de arrastre en pantalla
  std::uint32_t list = 0;                 // su lista (el padre)
};

// Lista con scroll vista en la pantalla (tienda, carrusel de peliculas...).
struct ListArea {
  std::uint32_t ch = 0;
  std::string path;
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // parte visible (la zona de arrastre si la hay)
  bool horizontal = true;                 // hacia donde sobresale el contenido
  bool scrolls = false;                   // sobresale de lo visible: hay mas que ver
  float cx() const { return (x0 + x1) * 0.5f; }
  float cy() const { return (y0 + y1) * 0.5f; }
};

// Resuelve simbolos. Despues de cargar el .so. false si falta algo (sin navegacion con mando).
bool Init();

// Hay pelicula Flash cargada y se puede sondear.
bool Ready();

// RenderFX+0xe4 (FlashManager::SetInputBehaviour, lo cambian GSLevel, GSLevelResult, CGameUI::ShowRevive...), o -1.
int InputBehavior();
// Issue #19: viewport de la raiz Flash (el que usa Root::screenToLogical), en pixeles internos.
bool Viewport(int& x, int& y, int& w, int& h);
// Issue #19: GL2JNILib.resize no lo cambia (el juego lo pone al cargar el .swf con el tamano de su dispositivo glitch):
// tras cambiar la resolucion interna en marcha, los toques y el resaltado del mando iban con el tamano viejo. Lo pone
// a (0, 0, w, h) si no lo esta (como CFlashFX::Update, que lo repone en cada frame: llamar en cada frame). true si lo
// cambio.
bool SyncViewport(int w, int h);


// Issue #19: oculta un Character visible (Character+0x9f, la marca que miran el dibujo y SpriteInstance::hitTest) si
// sigue siendo el de `path`, para medir lo que dibuja; ShowCharacter lo vuelve a mostrar (si su vtable no cambio).
bool HideCharacter(std::uint32_t ch, const std::string& path, std::uint32_t& vtable);
void ShowCharacter(std::uint32_t ch, std::uint32_t vtable);

// Issue #19: el estado de seleccion propio de los botones del juego. Sus clips traen las etiquetas init, focus_in,
// focus_out, pressed, released, disabled y activated (zombies.swf); focus_in es el aspecto de "pulsado": en unos el
// fondo se oscurece y el icono encoge (Continue, Multiplayer); en otros se mezcla con blanco o amarillo. En Android nadie las usa con foco; aqui se reproducen con
// CharacterHandle::gotoAndPlay al enfocar y al dejar un boton con el mando.
struct Focus {
  std::uint32_t ch = 0, vtable = 0;  // clip con focus_in (el boton o un ancestro cercano)
  std::uint32_t target = 0;          // el Character enfocado que llevo a este clip
  std::string path;
  int f_in = -1, f_out = -1, f_press = -1, f_rel = -1, f_dis = -1;  // frames de las etiquetas (-1: no hay)
  int keep_wait = 0;                  // frames parado fuera de focus_in antes de volver a ponerlo
  // Botones sin un focus_in que oscurezca: sin la etiqueta (EQUIP de la tienda de la escena), con uno que aclara (START,
  // tarjetas de escena, "+") o parados en disabled/activated (los de la pausa). El mismo oscurecido que da focus_in en
  // los demas, con CharacterHandle::setCxForm sobre el propio boton; al dejarlo se repone su CxForm.
  bool tinted = false;
  float dark = 0.69f;                 // cuanto se oscurece
  float orig[8] = {}, applied[8] = {};
};
// Enfoca `ch`: focus_out en el anterior, focus_in en el clip con esa etiqueta (ch o hasta 2 ancestros) si oscurece o, si no,
// el oscurecido de focus_in en su CxForm. false si no se pudo (el que llama decide el resaltado del port). Llamar de
// nuevo con el mismo ch no hace nada.
bool FocusIn(Focus& f, std::uint32_t ch);
// Deja el foco: focus_out si el clip sigue vivo y en el estado de foco.
void FocusOut(Focus& f);
// En cada frame mientras haya foco: si el juego dejo el clip parado en otro estado (tras pulsarlo: released, o init al
// volver a la pantalla), vuelve a focus_in. Si lo paso a disabled o activated, el siguiente
// FocusIn lo oscurece.
void FocusKeep(Focus& f);

// Ruta Flash de un Character ("menu_Hud.powerups.buyitem1.buyBTN"), o vacia.
std::string PathOf(std::uint32_t ch);

// Opacidad efectiva de un Character (0..1; 0 si ya no se puede leer).
float AlphaOf(std::uint32_t ch);

// Caja de un Character en la pantalla interna (getBound + matriz del mundo + Root::logicalToScreen). false si no hay.
bool WorldBox(std::uint32_t ch, float& x0, float& y0, float& x1, float& y1);

// Elemento que recibiria un toque en (x, y) de la pantalla interna, o 0. through_drag: atraviesa las capas dragHandler
// como Scanner (los botones de la tienda estan debajo de una y aun asi reciben el toque).
std::uint32_t HitTest(float x, float y, bool through_drag = false);

// Sondea una rejilla de `step` pixeles sobre la pantalla interna: los elementos que el juego encontraria tocando en
// esos puntos, con la caja de los puntos que dieron cada uno. Repartido en varios frames (unas filas por llamada) para
// no frenar el juego, y sin lo que no son botones: fondos y capas modales que cubren media pantalla o mas, botones de
// desarrollo invisibles (cheatBtn) y zonas de arrastre (rotateArea; dragHandler se atraviesa, ver pad_nav.cpp).

class Scanner {
 public:
  // Sondea `rows` filas mas. true al terminar una pasada completa: result() tiene la pantalla nueva.
  bool Step(int w, int h, int step, int rows);
  void Reset();
  const std::vector<Target>& result() const { return result_; }
  const std::vector<DragArea>& drag_areas() const { return drag_; }
  const std::vector<ListArea>& lists() const { return lists_; }

 private:
  struct Acc {
    Target t;
    std::vector<std::pair<float, float>> pts;  // puntos en pantalla
    int off = 0;                               // hasta donde sigue fuera de la pantalla (px)
    std::uint32_t slider = 0;                  // deslizador al que pertenece (padre "...Slider"), o 0
    bool handle = false;                       // es su parte "handle"
    bool wb = false;                           // issue #19: caja real (getBound) leida al verlo por primera vez
    float wx0 = 0, wy0 = 0, wx1 = 0, wy1 = 0;
  };
  struct ListAcc {
    ListArea a;
    bool ok = false;
    float c0 = 0, d0 = 0, c1 = 0, d1 = 0;  // caja entera
  };
  void SeeList(std::uint32_t ch, std::uint32_t root);
  std::vector<Acc> acc_;
  std::vector<Target> result_;
  std::vector<DragArea> drag_acc_, drag_;
  std::vector<ListArea> lists_;
  std::vector<ListAcc> list_acc_;
  int y_ = -1, w_ = 0, h_ = 0, step_ = 0;
};

// Issue #19: forma de un boton para su resaltado. Rejilla fina sobre su caja (mas un margen). Dos mascaras: lo que se
// ve del boton (SpriteInstance::hitTest con shapeFlag, la geometria de sus dibujos, con los hijos de alfa ~0 ocultos un
// momento: el area de toque invisible de la tienda) y, si eso no da nada, donde el test de toques da ese Character
// (atravesando las capas dragHandler, como Scanner). Repartido en varios frames.
class ShapeScanner {
 public:
  // Empieza otra forma: `ch` en la caja (x0,y0)-(x1,y1) de la pantalla interna (w x h), unas `points` muestras.
  void Start(std::uint32_t ch, float x0, float y0, float x1, float y1, int w, int h, int points = 1600);
  // Sondea hasta `budget` puntos mas. true al terminar (mask() lista; tambien si no hay nada que sondear).
  bool Step(int budget);
  void Reset() { ch_ = 0; next_ = 0; total_ = 0; }
  bool active() const { return ch_ && next_ < total_; }
  std::uint32_t ch() const { return ch_; }
  const std::vector<unsigned char>& mask() const { return use_vis_ ? vis_ : mask_; }
  int cols() const { return cols_; }
  int rows() const { return rows_; }
  float ox() const { return ox_; }
  float oy() const { return oy_; }
  float step() const { return step_; }

 private:
  std::uint32_t ch_ = 0;
  std::vector<unsigned char> mask_, vis_;
  bool use_vis_ = false, prepared_ = false, sprite_ = false;
  float inv_[6] = {1, 0, 0, 0, 1, 0};  // inversa de la matriz del mundo del padre (escenario -> espacio del padre)
  int cols_ = 0, rows_ = 0, next_ = 0, total_ = 0;
  float ox_ = 0, oy_ = 0, step_ = 1;
};

}  // namespace zw::pad_nav
