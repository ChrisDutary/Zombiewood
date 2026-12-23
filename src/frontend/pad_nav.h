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


// Caja de un Character en la pantalla interna (getBound + matriz del mundo + Root::logicalToScreen). false si no hay.
bool WorldBox(std::uint32_t ch, float& x0, float& y0, float& x1, float& y1);

// Elemento que recibiria un toque en (x, y) de la pantalla interna, o 0.
std::uint32_t HitTest(float x, float y);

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

}  // namespace zw::pad_nav
