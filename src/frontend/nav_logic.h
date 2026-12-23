// Navegacion espacial entre cajas de pantalla (issue #11): a que elemento salta el foco con arriba/abajo/izquierda/
// derecha. Solo geometria, sin dependencias, para poder probarla en ctest (tests/frontend/test_nav.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <vector>

namespace zw::nav {

struct Box {
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  float cx() const { return (x0 + x1) * 0.5f; }
  float cy() const { return (y0 + y1) * 0.5f; }
  float area() const { return (x1 - x0) * (y1 - y0); }
};

enum class Dir { None, Up, Down, Left, Right };

// Siguiente elemento desde `cur` en direccion `d`, o -1 si no hay ninguno en esa direccion (el foco no se mueve).
// Primero se buscan candidatos que empiezan detras del borde del actual en esa direccion (se tolera un solape de un
// cuarto del menor de los dos, porque las cajas de toque se pisan un poco); si no hay, cualquiera cuyo centro este en
// esa direccion. Gana el de menor "distancia principal + 2 x desvio lateral"; el desvio lateral es 0 si las cajas se
// solapan en el eje perpendicular (asi "abajo" prefiere lo que esta justo debajo).
inline int Next(const std::vector<Box>& items, int cur, Dir d) {
  if (cur < 0 || cur >= static_cast<int>(items.size()) || d == Dir::None) return -1;
  const Box& a = items[static_cast<std::size_t>(cur)];
  const bool horiz = d == Dir::Left || d == Dir::Right;
  for (int pass = 0; pass < 2; ++pass) {
    int best = -1;
    float best_score = std::numeric_limits<float>::max();
    for (std::size_t i = 0; i < items.size(); ++i) {
      if (static_cast<int>(i) == cur) continue;
      const Box& b = items[i];
      const float tol = 0.25f * (horiz ? std::min(a.x1 - a.x0, b.x1 - b.x0) : std::min(a.y1 - a.y0, b.y1 - b.y0));
      bool ok = false;
      float main = 0;
      switch (d) {
        case Dir::Right:
          ok = pass == 0 ? b.x0 >= a.x1 - tol : b.cx() > a.cx();
          main = std::max(0.f, b.x0 - a.x1);
          break;
        case Dir::Left:
          ok = pass == 0 ? b.x1 <= a.x0 + tol : b.cx() < a.cx();
          main = std::max(0.f, a.x0 - b.x1);
          break;
        case Dir::Down:
          ok = pass == 0 ? b.y0 >= a.y1 - tol : b.cy() > a.cy();
          main = std::max(0.f, b.y0 - a.y1);
          break;
        default:
          ok = pass == 0 ? b.y1 <= a.y0 + tol : b.cy() < a.cy();
          main = std::max(0.f, a.y0 - b.y1);
          break;
      }
      if (!ok) continue;
      const float side = horiz ? std::max(0.f, std::max(b.y0 - a.y1, a.y0 - b.y1))
                               : std::max(0.f, std::max(b.x0 - a.x1, a.x0 - b.x1));
      // Desempate entre candidatos igual de cerca: centro mas alineado.
      const float align = horiz ? std::fabs(b.cy() - a.cy()) : std::fabs(b.cx() - a.cx());
      const float score = main + 2.f * side + 0.05f * align;
      if (score < best_score) {
        best_score = score;
        best = static_cast<int>(i);
      }
    }
    if (best >= 0) return best;
  }
  return -1;
}

// Elemento inicial de una pantalla nueva: el mas grande cerca del centro (en el menu principal, CONTINUE).
inline int Initial(const std::vector<Box>& items, float w, float h) {
  int best = -1;
  float best_score = -1;
  for (std::size_t i = 0; i < items.size(); ++i) {
    const Box& b = items[i];
    const float dx = (b.cx() - w * 0.5f) / w, dy = (b.cy() - h * 0.5f) / h;
    const float score = std::sqrt(std::max(b.area(), 1.f)) / (1.f + 4.f * std::sqrt(dx * dx + dy * dy));
    if (score > best_score) {
      best_score = score;
      best = static_cast<int>(i);
    }
  }
  return best;
}

// Elemento mas cercano a un punto (para no perder el foco si el elemento enfocado desaparece y vuelve a crearse).
inline int Nearest(const std::vector<Box>& items, float x, float y, float max_dist) {
  int best = -1;
  float bd = max_dist * max_dist;
  for (std::size_t i = 0; i < items.size(); ++i) {
    const float dx = items[i].cx() - x, dy = items[i].cy() - y, d = dx * dx + dy * dy;
    if (d < bd) {
      bd = d;
      best = static_cast<int>(i);
    }
  }
  return best;
}

// Repeticion de direccion mantenida (como un teclado): un paso al pulsar, otro tras `delay` ms y despues uno cada
// `interval` ms. Step() se llama una vez por frame con la direccion pulsada (None = nada) y devuelve el paso a dar.
struct Repeater {
  unsigned delay = 380, interval = 130;
  Dir held = Dir::None;
  unsigned long long next = 0;
  Dir Step(Dir d, unsigned long long now_ms) {
    if (d != held) {
      held = d;
      next = now_ms + delay;
      return d;
    }
    if (d != Dir::None && now_ms >= next) {
      next = now_ms + interval;
      return d;
    }
    return Dir::None;
  }
};

// Direccion de un stick (-1..1, y hacia abajo positiva) con umbral; gana el eje dominante.
inline Dir StickDir(float x, float y, float threshold) {
  const float ax = std::fabs(x), ay = std::fabs(y);
  if (std::max(ax, ay) < threshold) return Dir::None;
  if (ax > ay) return x > 0 ? Dir::Right : Dir::Left;
  return y > 0 ? Dir::Down : Dir::Up;
}

// ---- fase 2: pestanas, listas con scroll ----

// Una pestana candidata: ruta Flash ("newShop.goodsBar.top_all.type_2"), frame actual del sprite y su caja.
struct TabItem {
  std::string path;
  int frame = -1;
  Box box;
};

// Grupo de pestanas de la pantalla: hermanos con el mismo nombre salvo un numero final ("type_0".."type_5",
// "Sub1".."Sub3"), al menos dos, y exactamente uno en un frame distinto del resto (la pestana elegida se dibuja en otro
// frame). Devuelve sus indices en orden de pantalla (izquierda a derecha, o arriba abajo si estan en columna) y en
// `selected` la posicion de la elegida en ese orden; vacio si no hay grupo. Con varios grupos, el de mas pestanas (y a
// igualdad el de mas arriba).
inline std::vector<int> TabGroup(const std::vector<TabItem>& items, int& selected) {
  selected = -1;
  auto key = [](const std::string& path) {
    std::size_t end = path.size();
    while (end > 0 && path[end - 1] >= '0' && path[end - 1] <= '9') --end;
    if (end == path.size() || end == 0) return std::string();  // sin numero final
    const std::size_t dot = path.rfind('.');
    if (dot != std::string::npos && dot + 1 >= end) return std::string();  // el nombre es solo un numero
    return path.substr(0, end);
  };
  std::vector<int> best;
  int best_sel = -1;
  std::vector<bool> used(items.size(), false);
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (used[i]) continue;
    const std::string k = key(items[i].path);
    if (k.empty()) continue;
    std::vector<int> g;
    for (std::size_t j = i; j < items.size(); ++j)
      if (!used[j] && key(items[j].path) == k) {
        used[j] = true;
        g.push_back(static_cast<int>(j));
      }
    if (g.size() < 2) continue;
    // Exactamente uno en un frame distinto del resto, y el resto todos en el mismo (con dos pestanas no se sabe cual
    // es la elegida: las dos son "distintas").
    int odd = -1, odd_count = 0;
    for (int a : g) {
      int same = 0;
      for (int b : g) same += items[static_cast<std::size_t>(b)].frame == items[static_cast<std::size_t>(a)].frame;
      if (same == 1) {
        odd = a;
        ++odd_count;
      }
    }
    if (odd_count != 1) continue;
    bool uniform = true;
    int others = std::numeric_limits<int>::min();
    for (int b : g) {
      if (b == odd) continue;
      const int f = items[static_cast<std::size_t>(b)].frame;
      if (others == std::numeric_limits<int>::min()) others = f;
      else if (f != others) uniform = false;
    }
    if (!uniform) continue;
    float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
    for (int b : g) {
      const Box& bx = items[static_cast<std::size_t>(b)].box;
      minx = std::min(minx, bx.cx());
      maxx = std::max(maxx, bx.cx());
      miny = std::min(miny, bx.cy());
      maxy = std::max(maxy, bx.cy());
    }
    const bool row = maxx - minx >= maxy - miny;
    std::sort(g.begin(), g.end(), [&](int a, int b) {
      const Box &ba = items[static_cast<std::size_t>(a)].box, &bb = items[static_cast<std::size_t>(b)].box;
      return row ? ba.cx() < bb.cx() : ba.cy() < bb.cy();
    });
    const int sel = static_cast<int>(std::find(g.begin(), g.end(), odd) - g.begin());
    const auto top = [&](const std::vector<int>& v) {
      float y = 1e30f;
      for (int b : v) y = std::min(y, items[static_cast<std::size_t>(b)].box.y0);
      return y;
    };
    if (best.empty() || g.size() > best.size() || (g.size() == best.size() && top(g) < top(best))) {
      best = std::move(g);
      best_sel = sel;
    }
  }
  selected = best_sel;
  return best;
}

// Pestana que pulsar con "anterior" (dir < 0) o "siguiente" (dir > 0): indice en `items`, o -1 (sin grupo, o ya en la
// primera/ultima).
inline int TabStep(const std::vector<TabItem>& items, int dir) {
  int sel = -1;
  const auto g = TabGroup(items, sel);
  if (g.empty() || sel < 0 || dir == 0) return -1;
  const int n = sel + (dir > 0 ? 1 : -1);
  return n >= 0 && n < static_cast<int>(g.size()) ? g[static_cast<std::size_t>(n)] : -1;
}

// Tras desplazar una lista hacia `d`: elemento de la lista por el que se entra, el mas cercano al borde por el que
// llega lo nuevo (con Right, el de mas a la izquierda) en la fila (o columna) mas parecida a la de antes (`ref_x`,
// `ref_y`: centro del foco anterior). -1 si la lista no tiene elementos.
inline int ListEntry(const std::vector<Box>& items, Dir d, float ref_x, float ref_y) {
  if (items.empty() || d == Dir::None) return -1;
  const bool horiz = d == Dir::Left || d == Dir::Right;
  float lo = 1e30f, hi = -1e30f;
  for (const Box& b : items) {
    lo = std::min(lo, horiz ? b.cx() : b.cy());
    hi = std::max(hi, horiz ? b.cx() : b.cy());
  }
  int best = -1;
  float best_score = std::numeric_limits<float>::max();
  for (std::size_t i = 0; i < items.size(); ++i) {
    const Box& b = items[i];
    const float along = horiz ? b.cx() : b.cy();
    const float edge = (d == Dir::Right || d == Dir::Down) ? along - lo : hi - along;
    const float cross = horiz ? std::fabs(b.cy() - ref_y) : std::fabs(b.cx() - ref_x);
    const float score = cross + 0.5f * edge;
    if (score < best_score) {
      best_score = score;
      best = static_cast<int>(i);
    }
  }
  return best;
}

// Gesto de dedo que desplaza una lista para ver lo que hay hacia `d` (Right: el dedo va de derecha a izquierda),
// centrado en (cx, cy) y de longitud `len`. Devuelve inicio y fin.
struct Swipe {
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
inline Swipe SwipeFor(Dir d, float cx, float cy, float len) {
  const float h = len * 0.5f;
  switch (d) {
    case Dir::Right: return {cx + h, cy, cx - h, cy};
    case Dir::Left: return {cx - h, cy, cx + h, cy};
    case Dir::Down: return {cx, cy + h, cx, cy - h};
    case Dir::Up: return {cx, cy - h, cx, cy + h};
    default: return {cx, cy, cx, cy};
  }
}

}  // namespace zw::nav
