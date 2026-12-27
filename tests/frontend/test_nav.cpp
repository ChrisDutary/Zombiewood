// Tests de la navegacion espacial de los menus con mando (issue #11, src/frontend/nav_logic.h). Sin datos del juego:
// cajas con la disposicion del menu principal, la tienda y Ajustes medidas con "navdump" (pixeles de 1280x720).
#include <algorithm>
#include <cstdio>
#include <vector>

#include "frontend/nav_logic.h"

using zw::nav::Box;
using zw::nav::Dir;
using zw::nav::TabItem;

static int g_fail = 0, g_ok = 0;
#define CHECK(c)                                                 \
  do {                                                           \
    if (c) ++g_ok;                                               \
    else {                                                       \
      ++g_fail;                                                  \
      std::printf("FALLO %s:%d: %s\n", __FILE__, __LINE__, #c);  \
    }                                                            \
  } while (0)

int main() {
  // Menu principal: 0 ajustes, 1 tragaperras, 2 correo (arriba a la izquierda), 3 CONTINUE, 4 MULTIPLAYER, 5 tienda.
  const std::vector<Box> menu = {{60, 84, 156, 168},    {156, 84, 216, 168}, {216, 84, 276, 168},
                                 {456, 132, 768, 588}, {792, 180, 1128, 540}, {1092, 576, 1236, 696}};
  CHECK(zw::nav::Initial(menu, 1280, 720) == 3);  // CONTINUE: grande y en el centro
  CHECK(zw::nav::Next(menu, 3, Dir::Right) == 4);
  CHECK(zw::nav::Next(menu, 4, Dir::Left) == 3);
  CHECK(zw::nav::Next(menu, 4, Dir::Down) == 5);  // la tienda esta debajo de MULTIPLAYER
  CHECK(zw::nav::Next(menu, 5, Dir::Up) == 4);
  CHECK(zw::nav::Next(menu, 3, Dir::Left) == 2);  // el icono mas cercano a la izquierda
  CHECK(zw::nav::Next(menu, 0, Dir::Right) == 1);
  CHECK(zw::nav::Next(menu, 2, Dir::Left) == 1);
  CHECK(zw::nav::Next(menu, 0, Dir::Left) == -1);  // borde: el foco no se mueve
  CHECK(zw::nav::Next(menu, 4, Dir::Right) == 5);  // la tienda queda abajo a la derecha
  CHECK(zw::nav::Next(menu, 5, Dir::Right) == -1);  // borde
  CHECK(zw::nav::Next(menu, 3, Dir::None) == -1);
  CHECK(zw::nav::Next(menu, 99, Dir::Up) == -1);
  CHECK(zw::nav::Next({}, 0, Dir::Up) == -1);
  CHECK(zw::nav::Initial({}, 1280, 720) == -1);

  // Tienda: dos filas de EQUIP / UPGRADE / BUY. Abajo desde UPGRADE de arriba va al UPGRADE de abajo, no a BUY.
  const std::vector<Box> shop = {{780, 300, 948, 384},  {912, 300, 1128, 396}, {1164, 300, 1284, 384},
                                 {780, 552, 948, 648},  {912, 552, 1128, 648}, {1164, 552, 1284, 648}};
  CHECK(zw::nav::Next(shop, 1, Dir::Down) == 4);
  CHECK(zw::nav::Next(shop, 0, Dir::Down) == 3);
  CHECK(zw::nav::Next(shop, 5, Dir::Up) == 2);
  CHECK(zw::nav::Next(shop, 0, Dir::Right) == 1);  // se solapan un poco en x: sigue contando como "a la derecha"
  CHECK(zw::nav::Next(shop, 1, Dir::Right) == 2);
  CHECK(zw::nav::Next(shop, 4, Dir::Left) == 3);

  // Nearest: el mismo boton recreado un poco desplazado.
  CHECK(zw::nav::Nearest(shop, 1030, 350, 40) == 1);
  CHECK(zw::nav::Nearest(shop, 600, 100, 40) == -1);
  CHECK(zw::nav::Nearest(shop, 600, 100, 1e9f) == 0);

  // Repeticion: paso al pulsar, nada durante el retardo, luego cada intervalo; soltar y volver a pulsar es inmediato.
  zw::nav::Repeater r;
  CHECK(r.Step(Dir::Down, 1000) == Dir::Down);
  CHECK(r.Step(Dir::Down, 1100) == Dir::None);
  CHECK(r.Step(Dir::Down, 1000 + r.delay) == Dir::Down);
  CHECK(r.Step(Dir::Down, 1000 + r.delay + 10) == Dir::None);
  CHECK(r.Step(Dir::Down, 1000 + r.delay + r.interval) == Dir::Down);
  CHECK(r.Step(Dir::None, 2000) == Dir::None);
  CHECK(r.Step(Dir::Down, 2010) == Dir::Down);
  CHECK(r.Step(Dir::Left, 2020) == Dir::Left);  // cambiar de direccion tambien es inmediato

  // Stick: umbral y eje dominante (y positiva = abajo, como SDL).
  CHECK(zw::nav::StickDir(0.2f, 0.1f, 0.6f) == Dir::None);
  CHECK(zw::nav::StickDir(0.9f, 0.3f, 0.6f) == Dir::Right);
  CHECK(zw::nav::StickDir(-0.7f, 0.2f, 0.6f) == Dir::Left);
  CHECK(zw::nav::StickDir(0.3f, -0.8f, 0.6f) == Dir::Up);
  CHECK(zw::nav::StickDir(0.1f, 0.65f, 0.6f) == Dir::Down);


  // Pestanas (fase 2). Tienda: type_0..type_5, la elegida (type_1) en el frame 1; el resto en el 0.
  std::vector<TabItem> tabs = {
      {"FreemiumBar.coins.addbtn", 0, {336, 0, 432, 72}},
      {"newShop.goodsBar.top_all.type_3", 0, {888, 72, 1008, 144}},  // desordenadas a proposito
      {"newShop.goodsBar.top_all.type_0", 0, {504, 72, 624, 144}},
      {"newShop.goodsBar.top_all.type_1", 1, {624, 72, 768, 168}},
      {"newShop.goodsBar.top_all.type_2", 0, {744, 72, 888, 144}},
      {"newShop.goodsBar.top_all.type_4", 0, {1008, 72, 1128, 144}},
      {"newShop.goodsBar.top_all.type_5", 0, {1128, 72, 1248, 144}},
      {"Back", 0, {0, 48, 216, 192}},
  };
  int sel = -1;
  const auto g = zw::nav::TabGroup(tabs, sel);
  CHECK(g.size() == 6);
  CHECK(sel == 1);                                  // type_1, segunda en orden de pantalla
  CHECK(!g.empty() && g.front() == 2 && g.back() == 6);  // ordenadas de izquierda a derecha
  CHECK(zw::nav::TabStep(tabs, 1) == 4);            // R1: type_2
  CHECK(zw::nav::TabStep(tabs, -1) == 2);           // L1: type_0
  tabs[3].frame = 0;
  tabs[2].frame = 1;  // elegida la primera: L1 no hace nada
  CHECK(zw::nav::TabStep(tabs, -1) == -1);
  CHECK(zw::nav::TabStep(tabs, 1) == 3);
  // Ajustes: Sub1..Sub3 (la elegida en el frame 40, las otras en el 49); tab2..tab4 todas en el 0 (no es un grupo).
  const std::vector<TabItem> opts = {
      {"Popups.Options.Fade.Sub1", 40, {240, 24, 840, 144}}, {"Popups.Options.Fade.Sub2", 49, {840, 0, 1008, 456}},
      {"Popups.Options.Fade.Sub3", 49, {984, 0, 1128, 456}}, {"Popups.Options.Fade.tab2", 0, {0, 264, 312, 360}},
      {"Popups.Options.Fade.tab3", 0, {0, 408, 312, 480}},   {"Popups.Options.Fade.tab4", 0, {0, 504, 312, 576}},
  };
  CHECK(zw::nav::TabStep(opts, 1) == 1);
  CHECK(zw::nav::TabStep(opts, -1) == -1);
  // Sin grupo: iconos del menu principal (todos en el mismo frame), dos pestanas (no se sabe cual es la elegida),
  // nombres sin numero, o un numero solo.
  CHECK(zw::nav::TabStep({{"SubMenus.SubMenuIcon01", 0, {}}, {"SubMenus.SubMenuIcon02", 0, {}}, {"SubMenus.SubMenuIcon03", 0, {}}}, 1) == -1);
  CHECK(zw::nav::TabStep({{"a.tab1", 1, {}}, {"a.tab2", 0, {}}}, 1) == -1);
  CHECK(zw::nav::TabStep({{"a.Back", 1, {}}, {"a.Next", 0, {}}, {"a.Play", 0, {}}}, 1) == -1);
  CHECK(zw::nav::TabStep({{"a.1", 1, {}}, {"a.2", 0, {}}, {"a.3", 0, {}}}, 1) == -1);
  CHECK(zw::nav::TabStep({}, 1) == -1);
  // Dos distintas de las demas: tampoco.
  CHECK(zw::nav::TabStep({{"a.t1", 1, {}}, {"a.t2", 2, {}}, {"a.t3", 0, {}}, {"a.t4", 0, {}}}, 1) == -1);

  // Entrada en una lista tras desplazarla. Pagina de la tienda: fila de arriba y fila de abajo, tres columnas.
  const std::vector<Box> page = {{600, 312, 744, 384}, {888, 312, 1032, 384}, {1152, 312, 1272, 384},
                                 {600, 552, 744, 648}, {888, 552, 1032, 648}};
  CHECK(zw::nav::ListEntry(page, Dir::Right, 1212, 348) == 0);  // hacia la derecha: la primera columna, misma fila
  CHECK(zw::nav::ListEntry(page, Dir::Right, 1212, 600) == 3);
  CHECK(zw::nav::ListEntry(page, Dir::Left, 672, 348) == 2);    // hacia la izquierda: la ultima columna
  CHECK(zw::nav::ListEntry(page, Dir::Right, 0, 0) == 0);       // tras cambiar de seccion: arriba a la izquierda
  CHECK(zw::nav::ListEntry({}, Dir::Right, 0, 0) == -1);
  CHECK(zw::nav::ListEntry({{480, 96, 816, 624}}, Dir::Left, 648, 360) == 0);  // carrusel: el poster del centro
  CHECK(zw::nav::ListEntry(page, Dir::None, 0, 0) == -1);
  // Lista vertical: hacia abajo entra por arriba, en la columna de antes.
  const std::vector<Box> col = {{100, 100, 300, 160}, {400, 100, 600, 160}, {100, 200, 300, 260}, {400, 200, 600, 260}};
  CHECK(zw::nav::ListEntry(col, Dir::Down, 500, 0) == 1);
  CHECK(zw::nav::ListEntry(col, Dir::Up, 200, 0) == 2);

  // Gesto: para ver lo de la derecha el dedo va de derecha a izquierda (y para ver lo de abajo, de abajo arriba).
  const auto sw = zw::nav::SwipeFor(Dir::Right, 880, 400, 240);
  CHECK(sw.x0 == 1000 && sw.x1 == 760 && sw.y0 == 400 && sw.y1 == 400);
  const auto su = zw::nav::SwipeFor(Dir::Down, 640, 360, 200);
  CHECK(su.y0 == 460 && su.y1 == 260 && su.x0 == 640);
  const auto sl = zw::nav::SwipeFor(Dir::Left, 640, 360, 200);
  CHECK(sl.x0 == 540 && sl.x1 == 740);

  // Issue #19: contorno de la mascara de toque de un boton.
  {
    auto mask = [](int cols, int rows, auto in) {
      std::vector<unsigned char> m(static_cast<std::size_t>(cols * rows));
      for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) m[static_cast<std::size_t>(r * cols + c)] = in(c, r) ? 1 : 0;
      return m;
    };
    auto bounds = [](const std::vector<zw::nav::Pt>& l, float& x0, float& y0, float& x1, float& y1) {
      x0 = y0 = 1e9f;
      x1 = y1 = -1e9f;
      for (const auto& p : l) {
        x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x), y1 = std::max(y1, p.y);
      }
    };
    // Cuadrado de 6x6 muestras (paso 10, desde 100,200): un contorno, a medio paso fuera de las muestras de los bordes.
    const auto sq = zw::nav::MaskContours(mask(10, 10, [](int c, int r) { return c >= 2 && c < 8 && r >= 2 && r < 8; }),
                                          10, 10, 100, 200, 10);
    CHECK(sq.size() == 1);
    float x0, y0, x1, y1;
    if (!sq.empty()) {
      bounds(sq[0], x0, y0, x1, y1);
      CHECK(x0 > 112 && x0 < 118 && x1 > 172 && x1 < 178);  // muestras 120..170 -> borde ~115..175
      CHECK(y0 > 212 && y0 < 218 && y1 > 272 && y1 < 278);
    }
    // Anillo (boton con el texto que no toca): el hueco se rellena, un solo contorno.
    const auto ring = zw::nav::MaskContours(
        mask(12, 12, [](int c, int r) { return c >= 1 && c < 11 && r >= 1 && r < 11 && !(c >= 4 && c < 8 && r >= 4 && r < 8); }),
        12, 12, 0, 0, 4);
    CHECK(ring.size() == 1);
    // Una isla de una muestra junto a un boton grande se descarta; dos botones parecidos dan dos contornos.
    CHECK(zw::nav::MaskContours(mask(20, 10, [](int c, int r) { return (c < 8 && r < 8) || (c == 15 && r == 5); }), 20, 10, 0, 0, 1)
              .size() == 1);
    CHECK(zw::nav::MaskContours(mask(20, 10, [](int c, int r) { return (c < 8 && r < 8) || (c >= 11 && c < 19 && r < 8); }), 20,
                                10, 0, 0, 1)
              .size() == 2);
    CHECK(zw::nav::MaskContours(mask(4, 4, [](int, int) { return false; }), 4, 4, 0, 0, 1).empty());
    // Envolvente: una "U" (escena con el boton de desbloquear encima) da un solo borde sin el entrante.
    const auto u = zw::nav::MaskContours(
        mask(10, 10, [](int c, int r) { return c >= 1 && c < 9 && r >= 1 && r < 9 && !(c >= 3 && c < 7 && r >= 5); }), 10, 10, 0, 0, 10);
    const auto hull = zw::nav::HullOutline(u);
    CHECK(!hull.empty());
    if (!hull.empty()) {
      bounds(hull, x0, y0, x1, y1);
      CHECK(x0 > 2 && x0 < 8 && x1 > 82 && x1 < 88 && y1 > 75);
      float dmin = 1e9f;  // el centro del entrante (50, 75) queda dentro: ningun punto del borde cerca
      for (const auto& p : hull) dmin = std::min(dmin, std::hypot(p.x - 50, p.y - 75));
      CHECK(dmin > 8);
    }
    CHECK(zw::nav::HullOutline({}).empty());
    // Mascara que llega al borde (boton cortado por la pantalla): sigue cerrado.
    const auto edge = zw::nav::MaskContours(mask(5, 5, [](int, int) { return true; }), 5, 5, 0, 0, 2);
    CHECK(edge.size() == 1 && edge[0].size() >= 8);
  }

  std::printf("frontend_nav: %d ok, %d fallos\n", g_ok, g_fail);
  return g_fail ? 1 : 0;
}
