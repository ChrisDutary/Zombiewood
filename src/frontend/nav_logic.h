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


// ---- Issue #19: contorno de un boton a partir de su mascara de toque ----
// `m` = cols x rows (fila a fila), 1 donde el test de toques da el boton; muestras en (ox + c*step, oy + r*step).
// Rellena los huecos (texto, iconos dentro del boton), quita islas pequenas (< 15 % de la mayor) y devuelve los
// contornos cerrados (marching squares en el umbral 0,5, que cae entre una muestra dentro y otra fuera) suavizados
// con dos pasadas de Chaikin. Vacio si la mascara no tiene nada.
struct Pt {
  float x = 0, y = 0;
};
inline std::vector<std::vector<Pt>> MaskContours(std::vector<unsigned char> m, int cols, int rows, float ox, float oy,
                                                 float step) {
  std::vector<std::vector<Pt>> out;
  if (cols <= 0 || rows <= 0 || static_cast<int>(m.size()) != cols * rows) return out;
  // Con un borde de ceros: asi todo contorno es cerrado.
  const int W = cols + 2, H = rows + 2;
  std::vector<unsigned char> g(static_cast<std::size_t>(W * H), 0);
  for (int r = 0; r < rows; ++r)
    for (int c = 0; c < cols; ++c) g[static_cast<std::size_t>((r + 1) * W + c + 1)] = m[static_cast<std::size_t>(r * cols + c)] ? 1 : 0;
  auto at = [&](int r, int c) -> unsigned char& { return g[static_cast<std::size_t>(r * W + c)]; };
  // Huecos: los ceros que no se alcanzan desde el borde.
  {
    std::vector<unsigned char> seen(g.size(), 0);
    std::vector<int> st{0};
    seen[0] = 1;
    while (!st.empty()) {
      const int i = st.back();
      st.pop_back();
      const int r = i / W, c = i % W;
      const int nb[4][2] = {{r - 1, c}, {r + 1, c}, {r, c - 1}, {r, c + 1}};
      for (const auto& n : nb) {
        if (n[0] < 0 || n[1] < 0 || n[0] >= H || n[1] >= W) continue;
        const int j = n[0] * W + n[1];
        if (seen[static_cast<std::size_t>(j)] || g[static_cast<std::size_t>(j)]) continue;
        seen[static_cast<std::size_t>(j)] = 1;
        st.push_back(j);
      }
    }
    for (std::size_t i = 0; i < g.size(); ++i)
      if (!g[i] && !seen[i]) g[i] = 1;
  }
  // Islas: componentes de unos (vecindad 4); se quedan las de al menos el 15 % de la mayor.
  {
    std::vector<int> comp(g.size(), -1);
    std::vector<int> size;
    for (std::size_t s0 = 0; s0 < g.size(); ++s0) {
      if (!g[s0] || comp[s0] >= 0) continue;
      const int id = static_cast<int>(size.size());
      size.push_back(0);
      std::vector<int> st{static_cast<int>(s0)};
      comp[s0] = id;
      while (!st.empty()) {
        const int i = st.back();
        st.pop_back();
        ++size.back();
        const int r = i / W, c = i % W;
        const int nb[4][2] = {{r - 1, c}, {r + 1, c}, {r, c - 1}, {r, c + 1}};
        for (const auto& n : nb) {
          if (n[0] < 0 || n[1] < 0 || n[0] >= H || n[1] >= W) continue;
          const std::size_t j = static_cast<std::size_t>(n[0] * W + n[1]);
          if (!g[j] || comp[j] >= 0) continue;
          comp[j] = id;
          st.push_back(static_cast<int>(j));
        }
      }
    }
    if (size.empty()) return out;
    const int biggest = *std::max_element(size.begin(), size.end());
    for (std::size_t i = 0; i < g.size(); ++i)
      if (g[i] && size[static_cast<std::size_t>(comp[i])] * 100 < biggest * 15) g[i] = 0;
  }
  // Marching squares. Aristas: horizontal (r,c)-(r,c+1) = 2*(r*W+c); vertical (r,c)-(r+1,c) = 2*(r*W+c)+1.
  auto hedge = [&](int r, int c) { return 2 * (r * W + c); };
  auto vedge = [&](int r, int c) { return 2 * (r * W + c) + 1; };
  std::vector<std::pair<int, int>> segs;
  for (int r = 0; r + 1 < H; ++r)
    for (int c = 0; c + 1 < W; ++c) {
      const int tl = at(r, c), tr = at(r, c + 1), br = at(r + 1, c + 1), bl = at(r + 1, c);
      const int k = tl * 8 + tr * 4 + br * 2 + bl;
      const int top = hedge(r, c), bot = hedge(r + 1, c), left = vedge(r, c), right = vedge(r, c + 1);
      switch (k) {
        case 1: case 14: segs.emplace_back(left, bot); break;
        case 2: case 13: segs.emplace_back(bot, right); break;
        case 3: case 12: segs.emplace_back(left, right); break;
        case 4: case 11: segs.emplace_back(top, right); break;
        case 6: case 9: segs.emplace_back(top, bot); break;
        case 7: case 8: segs.emplace_back(left, top); break;
        case 5: segs.emplace_back(left, top); segs.emplace_back(bot, right); break;  // sillas: centro dentro
        case 10: segs.emplace_back(top, right); segs.emplace_back(left, bot); break;
        default: break;
      }
    }
  auto pos = [&](int e) {
    const int cell = e / 2, r = cell / W, c = cell % W;
    const float fr = static_cast<float>(r - 1) + ((e & 1) ? 0.5f : 0.f);
    const float fc = static_cast<float>(c - 1) + ((e & 1) ? 0.f : 0.5f);
    return Pt{ox + fc * step, oy + fr * step};
  };
  // Unir segmentos por sus aristas (cada arista la comparten dos segmentos).
  std::vector<std::vector<int>> by_edge(g.size() * 2);
  for (std::size_t i = 0; i < segs.size(); ++i) {
    by_edge[static_cast<std::size_t>(segs[i].first)].push_back(static_cast<int>(i));
    by_edge[static_cast<std::size_t>(segs[i].second)].push_back(static_cast<int>(i));
  }
  std::vector<unsigned char> used(segs.size(), 0);
  for (std::size_t s0 = 0; s0 < segs.size(); ++s0) {
    if (used[s0]) continue;
    std::vector<Pt> loop;
    int cur = static_cast<int>(s0), edge = segs[s0].first;
    while (cur >= 0 && !used[static_cast<std::size_t>(cur)]) {
      used[static_cast<std::size_t>(cur)] = 1;
      loop.push_back(pos(edge));
      const auto& sg = segs[static_cast<std::size_t>(cur)];
      edge = sg.first == edge ? sg.second : sg.first;
      int next = -1;
      for (int o : by_edge[static_cast<std::size_t>(edge)])
        if (!used[static_cast<std::size_t>(o)]) next = o;
      cur = next;
    }
    if (loop.size() < 3) continue;
    for (int it = 0; it < 2; ++it) {  // Chaikin
      std::vector<Pt> sm;
      sm.reserve(loop.size() * 2);
      for (std::size_t i = 0; i < loop.size(); ++i) {
        const Pt a = loop[i], b = loop[(i + 1) % loop.size()];
        sm.push_back({0.75f * a.x + 0.25f * b.x, 0.75f * a.y + 0.25f * b.y});
        sm.push_back({0.25f * a.x + 0.75f * b.x, 0.25f * a.y + 0.75f * b.y});
      }
      loop = std::move(sm);
    }
    out.push_back(std::move(loop));
  }
  return out;
}

// Envolvente convexa de todos los contornos, con las esquinas redondeadas (dos pasadas de Chaikin): un solo borde
// limpio alrededor del boton aunque otro elemento le tape un trozo (el UnlockBTN sobre una escena) o su dibujo tenga
// entrantes. Vacio si hay menos de 3 puntos.
inline std::vector<Pt> HullOutline(const std::vector<std::vector<Pt>>& loops) {
  std::vector<Pt> p;
  for (const auto& l : loops) p.insert(p.end(), l.begin(), l.end());
  if (p.size() < 3) return {};
  std::sort(p.begin(), p.end(), [](const Pt& a, const Pt& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
  auto cross = [](const Pt& o, const Pt& a, const Pt& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
  std::vector<Pt> h(2 * p.size());
  std::size_t k = 0;
  for (std::size_t i = 0; i < p.size(); ++i) {  // monotone chain
    while (k >= 2 && cross(h[k - 2], h[k - 1], p[i]) <= 0) --k;
    h[k++] = p[i];
  }
  for (std::size_t i = p.size() - 1, t = k + 1; i > 0; --i) {
    while (k >= t && cross(h[k - 2], h[k - 1], p[i - 1]) <= 0) --k;
    h[k++] = p[i - 1];
  }
  h.resize(k > 1 ? k - 1 : k);
  if (h.size() < 3) return {};
  for (int it = 0; it < 2; ++it) {
    std::vector<Pt> sm;
    for (std::size_t i = 0; i < h.size(); ++i) {
      const Pt a = h[i], b = h[(i + 1) % h.size()];
      sm.push_back({0.75f * a.x + 0.25f * b.x, 0.75f * a.y + 0.25f * b.y});
      sm.push_back({0.25f * a.x + 0.75f * b.x, 0.25f * a.y + 0.75f * b.y});
    }
    h = std::move(sm);
  }
  return h;
}

}  // namespace zw::nav
