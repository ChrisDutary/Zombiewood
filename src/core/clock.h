// Reloj de pared que ve el juego (time, gettimeofday, clock_gettime(REALTIME), System.currentTimeMillis,
// Game.GetCurrentTime). Por defecto es el reloj del sistema; --clock-offset=<segundos> lo desplaza (solo QA,
// no se guarda en zombiewood.json): permite probar el Daily Pot (issue #12) sin cambiar la hora del sistema.
// Los relojes monotonos (clock, CLOCK_MONOTONIC, getSystemUpTimeMillis) no se desplazan.
#pragma once
#include <cstdint>

namespace zw::clock {

// Segundos que se suman al reloj de pared (pueden ser negativos). Llamar antes de arrancar el juego.
void SetWallOffset(std::int64_t seconds);
std::int64_t WallOffset();

// Reloj de pared con el desplazamiento aplicado, en microsegundos desde 1970-01-01 UTC.
std::int64_t WallNowUs();
inline std::int64_t WallNowMs() { return WallNowUs() / 1000; }

}  // namespace zw::clock
