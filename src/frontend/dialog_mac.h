// Interno del frontend de macOS (platform_mac.cpp <-> dialog_mac.mm).
#pragma once
#include <filesystem>
#include <vector>

namespace zw::platform::mac {
// NSOpenPanel solo funciona en el hilo principal.
bool CanUseOpenPanel();
// Vacio = cancelado.
std::vector<std::filesystem::path> OpenPanel(const char* title, const char* filter_ext, bool multi);
}  // namespace zw::platform::mac
