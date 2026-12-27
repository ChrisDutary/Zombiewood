// Tests de la migracion del mapa de controles (issue #19, Mapper::Effective en src/frontend/input.cpp). Sin datos del
// juego ni ventana: solo JSON.
#include <cstdio>
#include <string>

#include "frontend/input.h"

using nlohmann::json;
using zw::input::Mapper;

static int g_fail = 0, g_ok = 0;
#define CHECK(c)                                                 \
  do {                                                           \
    if (c) ++g_ok;                                               \
    else {                                                       \
      ++g_fail;                                                  \
      std::printf("FALLO %s:%d: %s\n", __FILE__, __LINE__, #c);  \
    }                                                            \
  } while (0)

static const json* Find(const json& cfg, const std::string& name) {
  for (const auto& b : cfg["buttons"])
    if (b.value("name", std::string()) == name) return &b;
  return nullptr;
}

// "buttons" como lo guardaba la 0.4.1 (sin poderes, tienda ni recargar; "arma" con R y X).
static json OldButtons() {
  json old = Mapper::DefaultConfig()["buttons"];
  json out = json::array();
  for (auto b : old) {
    const std::string n = b.value("name", std::string());
    if (n.rfind("poder", 0) == 0 || n == "tienda" || n == "recargar") continue;
    if (n == "arma") {
      b["keys"] = json::array({"Q", "R"});
      b["pad"] = json::array({"rightshoulder", "x"});
    }
    out.push_back(b);
  }
  return out;
}

int main() {
  // Sin config: los defectos, con los botones nuevos.
  {
    const json cfg = Mapper::Effective(json());
    CHECK(Find(cfg, "recargar") && (*Find(cfg, "recargar"))["keys"] == json::array({"R"}));
    CHECK(Find(cfg, "poder izquierda arriba") && (*Find(cfg, "poder izquierda arriba"))["pad"] == json::array({"x"}));
    CHECK(Find(cfg, "arma") && (*Find(cfg, "arma"))["keys"] == json::array({"Q"}));
  }
  // Config de la 0.4.1 sin tocar: "arma" pasa al defecto nuevo y se anaden los botones con sus teclas.
  {
    json user;
    user["buttons"] = OldButtons();
    const json cfg = Mapper::Effective(user);
    CHECK((*Find(cfg, "arma"))["keys"] == json::array({"Q"}));
    CHECK((*Find(cfg, "arma"))["pad"] == json::array({"leftshoulder"}));
    CHECK(Find(cfg, "recargar") && (*Find(cfg, "recargar"))["keys"] == json::array({"R"}));
    CHECK(Find(cfg, "recargar") && (*Find(cfg, "recargar"))["pad"] == json::array({"rightshoulder"}));
    CHECK(Find(cfg, "poder izquierda arriba") && (*Find(cfg, "poder izquierda arriba"))["pad"] == json::array({"x"}));
    CHECK(Find(cfg, "poder derecha") && (*Find(cfg, "poder derecha"))["pad"] == json::array({"a"}));  // A = aceptar, ya era asi
    CHECK(Find(cfg, "tienda") && (*Find(cfg, "tienda"))["pad"] == json::array({"back"}));
  }
  // El usuario cambio "arma": se respeta, y lo que usa (R, X) no se da a los botones nuevos.
  {
    json user;
    user["buttons"] = OldButtons();
    for (auto& b : user["buttons"])
      if (b["name"] == "arma") {
        b["keys"] = json::array({"R"});
        b["pad"] = json::array({"x"});
      }
    const json cfg = Mapper::Effective(user);
    CHECK((*Find(cfg, "arma"))["keys"] == json::array({"R"}));
    CHECK(Find(cfg, "recargar") && (*Find(cfg, "recargar"))["keys"].empty());
    CHECK(Find(cfg, "recargar") && (*Find(cfg, "recargar"))["pad"] == json::array({"rightshoulder"}));
    CHECK(Find(cfg, "poder izquierda arriba") && (*Find(cfg, "poder izquierda arriba"))["pad"].empty());
  }
  // Un boton nuevo que el usuario ya tenia guardado (version futura) no se duplica.
  {
    json user;
    user["buttons"] = OldButtons();
    user["buttons"].push_back({{"name", "recargar"}, {"action", "reload"}, {"keys", json::array({"T"})}});
    const json cfg = Mapper::Effective(user);
    int n = 0;
    for (const auto& b : cfg["buttons"]) n += b.value("name", std::string()) == "recargar";
    CHECK(n == 1);
    CHECK((*Find(cfg, "recargar"))["keys"] == json::array({"T"}));
  }
  // Mapa guardado por la primera build de prueba (arma RB, recargar LB sin sitio): pasa a arma L1, recargar R1.
  {
    json user;
    user["buttons"] = OldButtons();
    for (auto& b : user["buttons"])
      if (b["name"] == "arma") {
        b["keys"] = json::array({"Q"});
        b["pad"] = json::array({"rightshoulder"});
      }
    user["buttons"].push_back(
        {{"name", "recargar"}, {"action", "reload"}, {"keys", json::array({"R"})}, {"pad", json::array({"leftshoulder"})}, {"when", "scene"}});
    const json cfg = Mapper::Effective(user);
    CHECK((*Find(cfg, "arma"))["pad"] == json::array({"leftshoulder"}));
    CHECK((*Find(cfg, "recargar"))["pad"] == json::array({"rightshoulder"}));
    CHECK((*Find(cfg, "recargar")).contains("x") && (*Find(cfg, "recargar")).contains("y"));
  }
  std::printf("%d ok, %d fallos\n", g_ok, g_fail);
  return g_fail ? 1 : 0;
}
