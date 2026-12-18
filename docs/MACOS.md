# Zombiewood on macOS (Apple Silicon)

Target: macOS 13.3 or newer on Apple Silicon (arm64). Developed on macOS 15.8 with an M4 Pro. Intel Macs are not a
target (an x86_64 build was not tried). macOS ships in the same release as Windows and Linux, as
`Zombiewood-macOS-arm64-X.Y.Z.zip`. What has really been run is in [`QA.md`](QA.md).

## Installing (end users)

1. Unzip `Zombiewood-macOS-arm64-<version>.zip` and drag `Zombiewood.app` to *Applications* (or any folder).
2. **First launch.** The app is signed *ad hoc*, not by an identified developer, and it is not notarized (that needs a
   paid Apple account). The first time, macOS refuses to open it ("Apple could not verify…"). Either:
   - double-click it once, then open **System Settings → Privacy & Security**, scroll down and click **Open Anyway** next to
     Zombiewood, and confirm with your password or Touch ID; or
   - on macOS 13 and 14 only: Control-click (right-click) the app → **Open** → **Open** (macOS 15 no longer offers this); or
   - remove the quarantine flag in Terminal: `xattr -dr com.apple.quarantine /Applications/Zombiewood.app`.

   After that it opens normally with a double click. A new version may need the same step once.
3. The first-run wizard appears: **Choose APK… (Enter)** opens the macOS file dialog; then **Play (Enter)**.

`<home>` is `~/Library/Application Support/Zombiewood` (or `ZOMBIEWOOD_HOME` if set): `data/`, `saves/`, `saves_backup/`,
`logs/`, `screens/`, `zombiewood.json`. Its layout and `zombiewood.json` are the same as on Windows and Linux, so saves can
be copied between systems. To uninstall, delete the app and that folder. To update, replace the app; `<home>` is not
touched.

Headless install: `/Applications/Zombiewood.app/Contents/MacOS/Zombiewood --install=<apk> --install-only`. The other
command-line options of [`BUILD.md`](BUILD.md#command-line-and-testing) work the same way through that path.

## Building

Requirements: the **Command Line Tools** (`xcode-select --install`; full Xcode is not needed), **git**, **CMake 3.25+**,
**Ninja**, **pkg-config** and **vcpkg**. None of them needs administrator rights; one way without Homebrew:

```sh
python3 -m venv ~/zw/tools/venv
~/zw/tools/venv/bin/pip install cmake ninja pkgconf
mkdir -p ~/zw/tools/bin
ln -sf ~/zw/tools/venv/bin/{cmake,ctest,ninja} ~/zw/tools/bin/
ln -sf ~/zw/tools/venv/lib/python3*/site-packages/pkgconf/.bin/pkgconf ~/zw/tools/bin/pkg-config
git clone https://github.com/microsoft/vcpkg.git ~/zw/vcpkg && ~/zw/vcpkg/bootstrap-vcpkg.sh -disableMetrics
export PATH=~/zw/tools/bin:$PATH VCPKG_ROOT=~/zw/vcpkg
```

(Homebrew's `cmake ninja pkg-config` work as well.) vcpkg needs `pkg-config`; without it the first port (zlib) fails.

```sh
cmake --preset mac-release      # or mac-debug; the first time vcpkg builds SDL2, ANGLE (Metal), zlib, boost: ~5 min
cmake --build --preset mac-release
ctest --preset mac-release      # the same 8 tests as on Windows and Linux
```

The build directory is `$HOME/zw/build/<preset>`; the result is `src/frontend/Zombiewood.app` (unsigned; run
`Zombiewood.app/Contents/MacOS/Zombiewood` or `open` it). Dependencies come from vcpkg with the overlay triplet
`cmake/triplets/arm64-osx.cmake` (static libraries, except ANGLE, which is a dylib) and the same overlay ANGLE port as
Windows, with its `metal` feature. Dear ImGui and dynarmic are fetched exactly as on the other systems (same pinned
tag/commit); on arm64 dynarmic uses its **arm64 backend**.

## Packaging

```sh
tools/package-macos.sh --clean        # configure + build + ctest + .app + signature + zip + sha256
tools/package-macos.sh --skip-build   # only repackage what is already in the build directory
```

Output (by default in `$HOME/zw/dist/`): the folder `Zombiewood-macOS-arm64/` (`Zombiewood.app`, `readme.txt` from
`tools/package/readme-macos.txt`, `README.md`, `MACOS.md`, `LICENSE.txt`) and `Zombiewood-macOS-arm64-<version>.zip` with
its `.sha256`. Options: `--dist-dir`, `--build-dir`, `--clean`, `--skip-build`, `--skip-tests`, `--self-test`. Same rules as the other
scripts: it fails if the package contains `*.apk/.obb/.mp4/.bar/.dex/.so` or the game's libraries, it refuses to wipe a
staging folder that contains `data/`, `saves/` or `zombiewood.json`, and it also fails if a binary contains a path of the
building machine (`/Users/`, the home folder, the user name, the repository or the build dir, in the executable and the
dylibs) or an absolute `LC_RPATH`. Before packaging it checks that the path check really fires on a test file
(`--self-test` runs only that). `--clean` needs network (vcpkg and FetchContent from GitHub). Without network, configure
by hand with `-DFETCHCONTENT_SOURCE_DIR_IMGUI_SRC=<dir> -DFETCHCONTENT_SOURCE_DIR_DYNARMIC=<dir>` pointing at existing
checkouts of the pinned versions, then run the script without `--clean`; on macOS those paths are trimmed from the
binary. The zip is made with `ditto`, which keeps the signature.

### The bundle

| Path | Contents |
|---|---|
| `Contents/Info.plist` | from `cmake/macos/Info.plist.in`: id `io.github.chrisdutary.zombiewood`, version from `project(VERSION)`, category *games*, `NSHighResolutionCapable`, minimum macOS 13.3 |
| `Contents/MacOS/Zombiewood` | the executable; its only `LC_RPATH` is `@executable_path/../Frameworks` |
| `Contents/Frameworks/` | ANGLE: `liblibEGL_angle.dylib`, `liblibGLESv2_angle.dylib` |
| `Contents/Resources/Zombiewood.icns` | generated at build time (`sips` + `iconutil`) from the PNG that `zw_embed` writes: the optional, unversioned `resources/zombiewood.ico` if it exists, otherwise a generic icon |
| `Contents/Resources/gamecontrollerdb.txt` | SDL_GameControllerDB, macOS entries only (`tools/package/gamecontrollerdb-macos.txt`) |
| `Contents/Resources/LICENSE.txt`, `licenses/` | the port's license and those of SDL2, ANGLE, zlib, nlohmann-json, Boost, Dear ImGui, dynarmic, SDL_GameControllerDB (added by the packaging script) |

At startup the port points SDL at the exact ANGLE files in `Contents/Frameworks` (`SDL_VIDEO_EGL_DRIVER`,
`SDL_VIDEO_GL_DRIVER`), so SDL and the game share one ANGLE. ANGLE uses Metal (`ANGLE_DEFAULT_PLATFORM=metal` unless you
set it yourself); the `backend` key is ignored.

### Signing

`tools/package-macos.sh` signs ad hoc (`codesign --sign -`) with the **hardened runtime**, inside out (the ANGLE dylibs,
then the app), with `cmake/macos/zombiewood.entitlements`:

| Entitlement | Why |
|---|---|
| `com.apple.security.cs.allow-jit` | dynarmic writes its code into `MAP_JIT` memory, switching it per thread with `pthread_jit_write_protect_np`. Signed without it, the app dies with `SIGTRAP` as soon as the JIT starts |
| `com.apple.security.cs.disable-library-validation` | an ad hoc signature has no Team ID, and library validation refuses to load a dylib "from another team": without it dyld does not load `liblibEGL_angle.dylib` ("different Team IDs"). It could go away with a Developer ID certificate |

Nothing else is needed: `allow-unsigned-executable-memory` is not, because only dynarmic generates code and it uses
`MAP_JIT`. Without an Apple account there is no notarization, hence the first-launch step above.

## Known limits

- Not notarized; the first launch needs the step described above.
- A gamepad has not been tested on macOS.
- When the game is started from Finder, the menu language comes from *System Settings → General → Language & Region*
  (`CFLocale`); from a terminal, `LANG`/`LC_*` win, as on Linux.
- If something fails, look in `~/Library/Application Support/Zombiewood/logs/` (`zombiewood.log`, `crash-*.txt`).

## How the macOS port differs internally

| Area | macOS | Where |
|---|---|---|
| CPU | dynarmic arm64 backend; JIT code in `MAP_JIT` memory with per-thread W^X (`pthread_jit_write_protect_np`, inside dynarmic/oaknut) | dynarmic |
| Fastmem faults | dynarmic's **Mach exception port** (`exception_handler_macos.cpp`) handles faults in JIT code. Any other fault is answered `KERN_FAILURE`, the kernel turns it into `SIGSEGV`/`SIGBUS`, and our `sigaction` chain runs: `cpu.cpp` (guest state) → `platform_mac.cpp` (crash report) → default action | `src/cpu/cpu.cpp`, `src/frontend/platform_mac.cpp` |
| Guest memory | host pages are **16 KiB**; guest permissions stay at 4 KiB in software, the host page gets the union (see [CONTRACTS §1.2](CONTRACTS.md#12-pages)) | `src/cpu/guest_memory.cpp` |
| Releasing guest pages | `mmap(MAP_FIXED)` over the range (macOS `MADV_DONTNEED` does not guarantee zero pages) | `src/cpu/guest_memory.cpp` |
| GLES | ANGLE on Metal (vcpkg, dylib in `Contents/Frameworks`) | `cmake/ZwDependencies.cmake`, `src/frontend/settings.cpp`, `src/frontend/platform_mac.cpp` |
| Videos | AVFoundation: two `AVAssetReader`s (H.264 → BGRA, AAC → PCM 16-bit 44.1 kHz stereo), same queueing and A/V clock as the Media Foundation player | `src/frontend/video_mac.mm` |
| File dialog | `NSOpenPanel` on the main thread; AppleScript `choose file` (`osascript`) otherwise | `src/frontend/dialog_mac.mm`, `src/frontend/platform_mac.cpp` |
| Menu language | `LANG`/`LC_*`, then `CFLocaleCopyPreferredLanguages` | `src/frontend/i18n.cpp` |
| Paths | `_NSGetExecutablePath`; `<home>` in `~/Library/Application Support/Zombiewood`; folders open with `open` | `src/core/paths.cpp` |
| Crash report | `logs/crash-<date>.txt`: signal, address, arm64 registers, backtrace, loaded images | `src/frontend/platform_mac.cpp` |
| Version notice | `/usr/bin/curl` | `src/frontend/platform_mac.cpp` |
