#pragma once
#include <filesystem>

namespace zw::paths {
// Carpeta del ejecutable.
std::filesystem::path ExeDir();
// Carpeta de datos/logs/config: variable de entorno ZOMBIEWOOD_HOME si existe, si no ExeDir().
// Linux: dentro de un AppImage (o si ExeDir() no se puede escribir) es $XDG_DATA_HOME/zombiewood
// (por defecto ~/.local/share/zombiewood); ver docs/LINUX.md.
// macOS: ~/Library/Application Support/Zombiewood (nunca la carpeta del ejecutable).
std::filesystem::path Home();
// true si Home() es la carpeta del ejecutable (Windows siempre; Linux: .tar.gz extraido; macOS nunca).
bool IsPortable();
std::filesystem::path LogsDir();
std::filesystem::path ConfigFile();  // <Home>/zombiewood.json
std::filesystem::path DefaultGameDir();  // <Home>/data (destino del instalador)
std::filesystem::path SavesDir();        // <Home>/saves (= /data/data/<pkg> del guest, ver VfsConfig)
// Abre una carpeta en el Explorador / gestor de archivos (xdg-open en Linux, open en macOS); la crea si no existe.
void OpenFolder(const std::filesystem::path& p);
}  // namespace zw::paths
