// Videos del juego en Linux y macOS: todavia no hay reproductor (en Windows es Media Foundation, video.cpp).
// Los videos (logo de inicio, intro, "movie complete") se saltan y el juego continua como si hubieran terminado
// o el usuario los hubiera saltado. Ver docs/LINUX.md ("Known limits") y docs/MACOS.md.
#include "frontend/video.h"

#include "core/log.h"

namespace zw::video {
namespace {
#ifdef __APPLE__
constexpr const char* kSystem = "macOS";
#else
constexpr const char* kSystem = "Linux";
#endif
}  // namespace

Result Play(const std::filesystem::path& file, const PlayParams&) {
  static bool told = false;
  if (!told) {
    told = true;
    log::Warn("video: la version de {} aun no reproduce videos; se saltan todos (equivale a skip_videos)", kSystem);
  }
  log::Info("video: {} saltado (sin reproductor en {})", file.filename().string(), kSystem);
  return Result::Skipped;
}

}  // namespace zw::video
