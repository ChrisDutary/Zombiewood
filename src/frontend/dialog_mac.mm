// Dialogo nativo "abrir archivo" de macOS (NSOpenPanel). Lo usa platform_mac.cpp; si no se puede usar (no estamos en el
// hilo principal), platform_mac.cpp cae al "choose file" de AppleScript.
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include "frontend/dialog_mac.h"

namespace zw::platform::mac {

bool CanUseOpenPanel() { return [NSThread isMainThread]; }

std::vector<std::filesystem::path> OpenPanel(const char* title, const char* filter_ext, bool multi) {
  std::vector<std::filesystem::path> out;
  @autoreleasepool {
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.message = [NSString stringWithUTF8String:title];
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = multi ? YES : NO;
    panel.resolvesAliases = YES;
    // .apk/.obb no tienen un UTI del sistema: un tipo dinamico por extension.
    if (filter_ext && *filter_ext) {
      UTType* t = [UTType typeWithFilenameExtension:[NSString stringWithUTF8String:filter_ext]];
      if (t) panel.allowedContentTypes = @[ t ];
    }
    NSWindow* key = [NSApp keyWindow];
    [NSApp activateIgnoringOtherApps:YES];
    const NSModalResponse r = [panel runModal];
    if (key) [key makeKeyAndOrderFront:nil];  // devolver el foco a la ventana del juego
    if (r != NSModalResponseOK) return out;
    for (NSURL* url in panel.URLs)
      if (url.fileURL && url.path) out.emplace_back(std::string(url.path.UTF8String));
  }
  return out;
}

}  // namespace zw::platform::mac
