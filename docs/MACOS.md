# Zombiewood on macOS (Apple Silicon) — work in progress

Status: **phase 1 of the port, built from source only**. There is no package, no `.app` and no release for macOS yet.
What has really been run is listed in [`QA.md`](QA.md#unreleased--macos-arm64-phase-1-2026-12-18).

Target: macOS 13.3 or newer on Apple Silicon (arm64). Developed on macOS 15.8 with an M4 Pro. Intel Macs are not a
target (an x86_64 build was not tried).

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

The build directory is `$HOME/zw/build/<preset>`. Dependencies come from vcpkg with the overlay triplet
`cmake/triplets/arm64-osx.cmake` (static libraries, except ANGLE, which is a dylib) and the same overlay ANGLE port as
Windows, with its `metal` feature. Dear ImGui and dynarmic are fetched exactly as on the other systems (same pinned
tag/commit); on arm64 dynarmic uses its **arm64 backend**.

## Running

```sh
export ZOMBIEWOOD_HOME=~/zw/home-test          # optional; see below
~/zw/build/mac-release/src/frontend/zombiewood --install=/path/to/your.apk --install-only
~/zw/build/mac-release/src/frontend/zombiewood
```

`<home>` is `ZOMBIEWOOD_HOME` if set, otherwise `~/Library/Application Support/Zombiewood` (never the folder of the
binary). Its layout and `zombiewood.json` are the same as on Windows and Linux, so saves can be copied between systems.

The build copies `liblibEGL_angle.dylib` and `liblibGLESv2_angle.dylib` (ANGLE) next to the binary; at startup the port
points SDL at those exact files (`SDL_VIDEO_EGL_DRIVER`, `SDL_VIDEO_GL_DRIVER`) so SDL and the game share one ANGLE.
ANGLE uses Metal (`ANGLE_DEFAULT_PLATFORM=metal` unless you set it yourself); the `backend` key is ignored.

## Known limits (phase 1)

- No `.app` bundle, no signing or notarization, no package: run the binary from the build tree.
- Videos are skipped, as on Linux (no player yet).
- The file dialog is AppleScript's `choose file` (`osascript`); typing or pasting the path also works.
- The menu language follows `LANG`/`LC_*`; when started outside a terminal those are usually unset, so it falls back to
  English. Choose it in *Graphics → Menu language*.
- Not exercised by a person: window interaction, keyboard/mouse play, gamepad, fullscreen, audio by ear.

## How the macOS port differs internally

| Area | macOS | Where |
|---|---|---|
| CPU | dynarmic arm64 backend; JIT code in `MAP_JIT` memory with per-thread W^X (`pthread_jit_write_protect_np`, inside dynarmic/oaknut) | dynarmic |
| Fastmem faults | dynarmic's **Mach exception port** (`exception_handler_macos.cpp`) handles faults in JIT code. Any other fault is answered `KERN_FAILURE`, the kernel turns it into `SIGSEGV`/`SIGBUS`, and our `sigaction` chain runs: `cpu.cpp` (guest state) → `platform_mac.cpp` (crash report) → default action | `src/cpu/cpu.cpp`, `src/frontend/platform_mac.cpp` |
| Guest memory | host pages are **16 KiB**; guest permissions stay at 4 KiB in software, the host page gets the union (see [CONTRACTS §1.2](CONTRACTS.md#12-pages)) | `src/cpu/guest_memory.cpp` |
| Releasing guest pages | `mmap(MAP_FIXED)` over the range (macOS `MADV_DONTNEED` does not guarantee zero pages) | `src/cpu/guest_memory.cpp` |
| GLES | ANGLE on Metal (vcpkg, dylib) | `cmake/ZwDependencies.cmake`, `src/frontend/settings.cpp` |
| Paths | `_NSGetExecutablePath`; `<home>` in `~/Library/Application Support/Zombiewood`; folders open with `open` | `src/core/paths.cpp` |
| Crash report | `logs/crash-<date>.txt`: signal, address, arm64 registers, backtrace, loaded images | `src/frontend/platform_mac.cpp` |
| Version notice | `/usr/bin/curl` | `src/frontend/platform_mac.cpp` |
| Videos | skipped | `src/frontend/video_linux.cpp` (shared with Linux) |

## Next (phase 2)

- `.app` bundle with `Info.plist`, icon (`.icns` built from the optional, unversioned `resources/zombiewood.ico`),
  ANGLE in `Contents/Frameworks`, ad-hoc signing; a hardened runtime would need the `com.apple.security.cs.allow-jit`
  entitlement. Packaging script and release asset (`Zombiewood-macOS-arm64-X.Y.Z.zip`), which needs the owner's
  decision on how macOS joins the "same release" rule.
- Real-window QA by a person: keyboard/mouse, Retina scaling, fullscreen (`F11`, Spaces), gamepad, audio by ear.
- Videos with AVFoundation (or a shared decoder for Linux and macOS).
- Menu language from `CFLocale` instead of `LANG`.
