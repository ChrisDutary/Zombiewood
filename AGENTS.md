# Guide for coding agents

Zombiewood is a native PC runtime (Windows x64, Linux x86_64, macOS on Apple Silicon) for an Android game. **This repository is only the
runtime**: every user brings their own APK, and no game code or data is ever stored or published here.

This file holds the rules and the map. Details live in the linked documents; if they disagree with the code, the code
wins and the document needs a fix.

## Architecture

The game's 32-bit ARM `libZombieWood.so` is loaded by our ELF loader and run by a JIT (dynarmic). Its imports are
served by host code (HLE) that stands in for Android: bionic libc, OpenGL ES, audio and JNI/Java. The frontend owns the
window, the GL context, input (keyboard, mouse and gamepad become virtual touches), the F1 menu and the first-run wizard.

| Path | Contents |
|---|---|
| `src/core/` | log, config, paths, small OS differences (`platform.*`) |
| `src/loader/` | ELF loading, relocations, import resolution |
| `src/cpu/` | dynarmic, guest memory, host/guest calls, guest threads, HLE registration |
| `src/hle/{libc,gles,audio}/` | bionic libc + virtual file system, GLES, AudioTrack on SDL2 |
| `src/jni/` | fake JNI and emulated Java classes |
| `src/installer/` | extracts the user's APK/OBB into `data/` and checks SHA-256 |
| `src/frontend/` | startup, game loop, input, menu, i18n, HUD, videos, save backups, update notice |
| `tests/` | ctest suites, one folder per module |
| `tools/` | packaging, Windows QA scripts (`qa/`), binary analysis (`analysis/`), optional icon/cursor generators |

## What to read

| Task | Document |
|---|---|
| Build, config keys, command line, packaging, publishing | [`docs/BUILD.md`](docs/BUILD.md) |
| Anything on Linux, including troubleshooting | [`docs/LINUX.md`](docs/LINUX.md) |
| Anything on macOS (Apple Silicon): build, `.app`, signing, first launch | [`docs/MACOS.md`](docs/MACOS.md) |
| Change a module or its interface (HLE, CPU, JNI, GL, audio, frontend) | [`docs/CONTRACTS.md`](docs/CONTRACTS.md) |
| How the game behaves: ABI, imports, startup order, files, input | [`docs/ANALYSIS.md`](docs/ANALYSIS.md) |
| What has been tested and what has not | [`docs/QA.md`](docs/QA.md) |
| What changed and when | [`CHANGELOG.md`](CHANGELOG.md) |
| User-facing behavior and installation | [`README.md`](README.md), [`README.es.md`](README.es.md) |
| Why it was built this way | [`docs/PLAN.md`](docs/PLAN.md), `docs/tasks/`: historical, their workflow rules no longer apply |

## Build, test, package

| | Windows (shell with the MSVC environment) | Linux | macOS (Apple Silicon) |
|---|---|---|---|
| Configure | `cmake --preset win-release` | `cmake --preset linux-release` | `cmake --preset mac-release` |
| Build | `cmake --build --preset win-release` | `cmake --build --preset linux-release` | `cmake --build --preset mac-release` |
| Test | `ctest --preset win-release` | `ctest --preset linux-release` | `ctest --preset mac-release` |
| Package | `pwsh tools\package.ps1 -Clean` | `tools/package-linux.sh --clean` | `tools/package-macos.sh --clean` |

Setup is in [BUILD.md](docs/BUILD.md#requirements) (Windows), [its Linux section](docs/BUILD.md#linux-x86_64) and
[MACOS.md](docs/MACOS.md#building). The `mac-*` presets need `VCPKG_ROOT` too and build in `$HOME/zw/build/`. The
`win-*` presets and `tools/package.ps1` need `VCPKG_ROOT` and build in `../zombiewood-build/`, next to the repository.
Put your own paths in `CMakeUserPresets.json` (ignored by git, see
[BUILD.md](docs/BUILD.md#your-own-paths-cmakeuserpresetsjson)), never in versioned files. Build outside the repository.

## Workflow

1. Create a branch from an up-to-date `main`.
2. Make the change, build and run `ctest` on every platform it can affect.
3. For changes to the program, give the owner a test build and wait for their result.
4. Open a pull request to `main` that says what was tested and what was not.
5. The **owner approves the merge**. Use a merge commit, not squash or rebase.
6. The **owner approves publishing** the release. Approval of the merge does not cover it.

Never force-push `main` or push directly to it. Do not create or change tags or releases without approval.

### With every change

- Add it to `CHANGELOG.md` under `[Unreleased]`.
- Update the documents it affects, and `docs/QA.md` with what you really ran.
- Keep `README.md` and `README.es.md` in sync: same sections, same facts.
- Documentation is in English (except `README.es.md`). Existing code comments and log messages are mostly in Spanish;
  follow the file you are editing.

### Releases

Follow [Publishing a release](docs/BUILD.md#publishing-a-release). In addition:

- Set the SemVer version in `project(zombiewood VERSION …)` in `CMakeLists.txt`; packages and the update notice read it.
- One GitHub release per version, for Windows, Linux and macOS together, marked as **pre-release**, with tag `vX.Y.Z`. Test
  builds must have `-test` in the tag, or the update notice offers them to every user.
- Assets: `Zombiewood-Windows-x64-X.Y.Z.zip`, `Zombiewood-Linux-x86_64-X.Y.Z.AppImage`,
  `Zombiewood-Linux-x86_64-X.Y.Z.tar.gz`, `Zombiewood-macOS-arm64-X.Y.Z.zip` and the FFmpeg source
  `ffmpeg-<version>.tar.xz` from `tools/package-linux.sh` (LGPL source of the Linux libraries), each with its `.sha256`.
- The notes say what changed, the known issues, and how to update on each system **without losing the saved game**.

## Fixed rules

- **No game content, ever**: never commit or upload an APK, OBB, game `.so`, extracted data, saves or art (icon, cursor
  and screenshots included). The optional icon and cursor are only embedded in the binary at build time, never
  versioned. Do not weaken `.gitignore` or the packaging checks.
- **This repository is public**: no personal paths, user names, emails, secrets or private notes.
- **Respect `docs/CONTRACTS.md`**, starting with its golden rules. Interface changes must be compatible additions;
  ask the owner before breaking one, and update the document in the same pull request.
- **GL only from the thread that owns the context.** The SDL window and cursor belong to the UI thread. Inject game input
  from the GL thread, between frames.
- **UI text goes through i18n**: write `T("Spanish text")` and add the English entry in `src/frontend/i18n.cpp`. A
  missing entry silently shows Spanish, so check both languages.
- **Keep platform code isolated**: prefer `src/core/platform.*` and `src/frontend/platform_{win,linux,mac}.cpp` (plus the
  macOS `*_mac.mm` files) over new `#ifdef _WIN32` / `__APPLE__` blocks, and keep all three systems building.
- **Saves stay compatible** across versions and between Windows, Linux and macOS. Keep unknown keys in `zombiewood.json`.
- **Test with copies of saves**, never the originals: point `ZOMBIEWOOD_HOME` at a scratch folder. The `tools/qa/`
  scripts ignore that variable and require `-Qa`; phase 1 **deletes** that folder first, so never give it a real game folder.

## Honest QA

Record the date, system, what you did and the evidence. Mark anything not exercised **NOT TESTED**: compiling is not
testing, simulated input is not a physical gamepad, WSL2 is not native Linux, and an FPS counter does not prove an image.

## Decisions already made

Do not reopen these unless the owner asks:

- No save slots.
- No finger cursor.
- The port's menu is in Spanish and English.
- On-screen touch sticks are optional.
- Windows, Linux and macOS ship in the same release.

## Known limits

See [QA.md](docs/QA.md), [LINUX.md](docs/LINUX.md#known-limits) and [MACOS.md](docs/MACOS.md#known-limits) for the current list. If the window is black under
WSLg, run with `SDL_VIDEODRIVER=wayland` (see [troubleshooting](docs/LINUX.md#troubleshooting)).
