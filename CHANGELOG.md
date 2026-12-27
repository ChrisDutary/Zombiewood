# Changelog — Zombiewood for Windows, Linux and macOS

Every improvement and change to the port is documented here. Format based on
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions follow [SemVer](https://semver.org/).
Each version is published as a release on [GitHub](https://github.com/ChrisDutary/Zombiewood/releases) with the tag
`vX.Y.Z` and its packages: `Zombiewood-Windows-x64-X.Y.Z.zip` (`Zombiewood-Win64-X.Y.Z.zip` up to 0.2.2), since
0.3.0 `Zombiewood-Linux-x86_64-X.Y.Z.AppImage` / `.tar.gz`, and since 0.3.1 `Zombiewood-macOS-arm64-X.Y.Z.zip`.

**Updating without losing your progress:** close the game and copy the contents of the new zip over your folder
(replace files). The zip only contains the program; `saves/`, `data/` and `zombiewood.json` are never touched.

## [Unreleased]

## [0.4.2] — 2026-12-27

### Added
- **Gamepad buttons for the scene** ([#19](https://github.com/ChrisDutary/Zombiewood/issues/19)): `X`, `B` and `A`
  use the power-up icons (top left, bottom left, right) and `Back`/`Select` opens the scene's store; keyboard `1`, `2`
  and `3` use the power-ups too. They only act while playing: in the menus and the pause menu `A`/`B` keep pressing and
  going back. A button whose icon is not on screen does nothing.
- **Manual reload** ([#19](https://github.com/ChrisDutary/Zombiewood/issues/19)): `R` on the keyboard and `RB`/`R1` on
  the gamepad call the game's own reload (`CPlayer::Reload`); its hint shows under the ammo counter. Remappable in
  F1 → *Controls* (*recargar*).
- **The gamepad shows the game's own selected state** ([#19](https://github.com/ChrisDutary/Zombiewood/issues/19)):
  instead of the port's yellow highlight, the focused button plays its own `focus_in` animation from the game's Flash
  menus (the same look as when it is pressed: darker, slightly smaller) and `focus_out` when the focus leaves it.
  Buttons where that state does not darken them (START, the scene cards, the pause menu, the EQUIP buttons of the
  scene's store) get the same darkening on their own color transform. Only if neither is possible, a dark shape on the button (measured by hiding it during one frame that is
  not shown).
- ctest `frontend_input`: migration of a saved control map.

### Changed
- On-screen button hints in a scene show only when the button does something: no weapon hint when there is a single
  weapon (the usual case), and no store, power-up or medkit hint before the game shows that button (first scenes). The
  DualSense's Create button is drawn with its symbol instead of its name; on a DualShock 4 it reads `Share`.
- Switching weapon moves from `RB` to `LB`/`L1` (and keyboard `Q`); `R` and `X` no longer switch weapon: they are now
  reload and a power-up. A `zombiewood.json`
  with the old default map is moved to the new one; a map the user changed is kept, and new rows do not take a key or
  button the user already gave to something else.
- The F1 → *Controls* action column is wider (the new rows have longer names).

### Fixed
- `A` during a scene made the character shoot downwards: it touched the place of the intro dialog's `>>`, which is the
  aim stick once the dialog is gone. Now it only touches there when a game button is there
  ([#19](https://github.com/ChrisDutary/Zombiewood/issues/19)).
- The gamepad highlight was misplaced, and mouse clicks missed, after changing the internal resolution while the game
  was running (F1 → *Graphics*, or `internal_follows_window`): the game kept converting touches with the size it started
  with. The highlight also follows the buttons' real box more closely and no longer stops on the invisible touch
  sticks when the scene's store is open ([#19](https://github.com/ChrisDutary/Zombiewood/issues/19)).
- The touch sticks could show when a scene started with the gamepad or keyboard: they are now hidden on every frame
  for 3 s after entering, pausing or resuming a scene (not reproduced here;
  [#19](https://github.com/ChrisDutary/Zombiewood/issues/19)).
- Claiming the royalties needed several `A` presses: the press now looks for the button again near its last place
  when it has moved since the scan, as the animated *Collect* button does (not reproduced here: the test save shows no
  royalties; [#19](https://github.com/ChrisDutary/Zombiewood/issues/19)). In the shop that search
  sees through the list's drag layer, so `BUY` and `UPGRADE` on the bottom shelf are pressed at their center.
- `B` in the scene's store sometimes needed two presses: it now presses the store's own close arrow.

## [0.4.1] — 2026-12-23

### Added
- **Navigate the game's menus with the gamepad** ([#11](https://github.com/ChrisDutary/Zombiewood/issues/11)). In every
  screen that is not gameplay, the D-pad and the left stick move a pulsing yellow and orange highlight between the
  game's buttons (main menu, shop, scene selection, movies, mission briefing, settings, Daily Jackpot, pop-ups, pause
  menu, the revive pop-up, the results screen after a scene and the offers that follow it), `A` (Cross) presses the
  highlighted button and `B` (Circle) goes back: it presses the screen's own back, close or cancel button when there is
  one (the Settings window ignores Android's BACK key), otherwise it sends BACK as before. Holding a direction repeats.
  Scrolling lists scroll when the highlight reaches their edge: the shop pages (a page with only locked items is
  highlighted whole, so you can keep going) and the movie carousel, by sending the same swipe a finger would. On the
  music and FX volume sliders left and right drag the slider. `L1`/`R1` (`LB`/`RB`) switch the shop sections and the
  Settings pages (Sounds, Notifications, Language). The highlight and an ES/EN legend (PlayStation or Xbox glyphs) only
  appear while the gamepad is the last device used; the first press only shows them. The first highlighted button
  prefers Resume, Continue, Play or Go and is never a buy, upgrade, unlock, confirm, quit, restart or retry button when
  there are others. While playing the twin-stick controls are unchanged; in the menus the right stick does nothing (it
  used to touch the aim stick's place, which in the menus is the store button), and the HUD button hints only show
  while playing. The port reads the game's current state (`GSLevel`, `GSLevelResult`…) and the Flash input mode to tell
  gameplay from menus. The game has no gamepad navigation of its own: the port asks the game's Flash engine which
  button a touch would hit (`src/frontend/pad_nav.*`, ANALYSIS §9) and sends a touch on the highlighted one. F1 →
  *Controls*: on/off (`menu_nav`, on by default) and seven remappable *Menus* rows (accept, up, down, left, right,
  previous tab, next tab; group `menu_nav` of `"input"`), also asked by the gamepad wizard; a `menu_nav` saved by an
  earlier test build gets the missing rows with their defaults. New script command `navdump` and ctest `frontend_nav`
  (9 tests).

### Changed

- `docs/QA.md`: QA of the 0.4.0 Windows and Linux packages built from `335733d`.

### Known issues
- The unlock price on a locked movie poster cannot be highlighted with the gamepad (tap it with the mouse); the
  Settings left column (Settings/Help/About) uses up/down, not `L1`/`R1`.
- Tested by the owner with a DualSense on Windows; Xbox pads, Linux and macOS at run time were not tested.
- No macOS package yet (as in 0.4.0): Mac users stay on 0.3.1.

## [0.4.0] — 2026-12-23

### Fixed
- **Daily Pot always on day 1** ([#12](https://github.com/ChrisDutary/Zombiewood/issues/12)). The game keeps the Daily
  Pot streak (and the shop, notifications…) in `saves/zomb.dat`, and only writes it at the end of a scene, when leaving
  the shop, on *Collect* and from its own exit dialog; pausing does not save. On Android the app stays alive in the
  background, but closing the port ends the process, so a spin made in the menus (and its prize) was lost and the next
  day started again at DAY 1. Now every orderly exit of the port (closing the window, Alt+F4, F1 → *Salir/Quit*, Cmd+Q
  and the Dock on macOS, SIGINT/SIGTERM on Linux and macOS) calls the game's own `Application::Save` once, **only when no
  scene is loaded**: quitting in the middle of a scene still does not save, as in the original. The game's own exit
  dialog already saves and is not saved twice. The day still comes from the computer's clock, as on Android: claim
  between 24 and 48 hours after the last spin to move to the next day; after more than 48 hours the streak restarts.

### Added
- **Videos on Linux**: the Gameloft logo, the intro and the "movie complete" video now play on Linux like on Windows
  (on the GL thread inside `GL2JNILib.step`, game audio paused and resumed, with sound, skipped by any key, click or
  gamepad button), with FFmpeg (`src/frontend/video_linux.cpp`). Frames that are already late are dropped so the picture
  stays in step with the sound on slow screens (WSLg shows about 20 fps). Windows and macOS are unchanged.
- `tools/build-ffmpeg-linux.sh`: builds the minimal LGPL-2.1-or-later FFmpeg 7.1.6 the Linux packages bundle (only the
  MP4 demuxer, H.264/AAC decoders, libswscale and libswresample; no external libraries; tarball pinned by SHA-256).
  CMake options `ZW_FFMPEG_ROOT` (use that build) and `ZW_REQUIRE_VIDEO`; without FFmpeg the build still works and the
  videos are skipped. See [`docs/BUILD.md`](docs/BUILD.md#videos-ffmpeg).
- `tools/package-linux.sh` builds that FFmpeg if needed, bundles its five libraries in `lib/` (dynamic linking, about
  4 MB) with `licenses/ffmpeg.txt`, and fails if they are missing, not LGPL, or the binary has a RUNPATH other than
  `$ORIGIN/lib`. New option `--ffmpeg-dir`.
- The exact FFmpeg source tarball (`ffmpeg-7.1.6.tar.xz`, checked against the pinned SHA-256) is written next to the
  Linux packages with its `.sha256`, to be attached to every release; `licenses/ffmpeg.txt`, `docs/LINUX.md` and the
  Linux `readme.txt` point to it.
- **Hide online features** (F1 → *Graphics*, key `hide_online`, on by default; issue #3). The buttons that need
  Gameloft's servers disappear: Gameloft LIVE and the green Gameloft logo in the main menu (also on the movie and
  mission screens and in the Daily Jackpot), the Connect page and the Support and Privacy Policy buttons in the settings, and Gameloft LIVE and
  Customer Support in the pause menu. MULTIPLAYER stays: instead of the window asking for Facebook, Gameloft LIVE or
  Google+, it shows "Coming soon" in the game's own message window ("Próximamente" when the game is in Spanish). A
  click or tap anywhere, `Esc` or the gamepad's `B` closes it. Turning the option off brings everything back at once.
  The game files are not changed: the port uses the game's own functions (`FlashManager::SetVisible`, `CMenu::ShowMsg`)
  and replaces `CMenu::showArenaLogin` in memory (see `docs/ANALYSIS.md` §11.1).
  - The tutorial step after the first level that only lets you press MULTIPLAYER ("Let's head to the Solo
    Challenge!") is skipped, so it no longer locks the main menu.
  - As a side effect, `S` / left stick down in the settings no longer opens Privacy Policy, and `P` / `Enter` /
    `Start` in the main menu no longer land on the Gameloft LIVE logo.
- Script command `flashvis <node> <0|1>` (`--control`) to show or hide a node of the Flash menu while testing.
- `hle::UnhookGuestFunction`, which undoes `hle::HookGuestFunction` (a compatible addition, `docs/CONTRACTS.md` §2.8).
- `--clock-offset=<seconds>` (testing only, not saved to `zombiewood.json`): shifts the wall clock the game sees.
- The log records the Daily Pot state when it changes (`daily pot: giro=… inicio=… dia=… (DAY n)`) and what the port
  does on exit (`cierre: …`).

### Changed
- `docs/QA.md`: QA of the 0.3.1 Windows and Linux packages built from `aed2450`, and of the Linux videos.
- `docs/LINUX.md`, `README.md`, `README.es.md` and the Linux `readme.txt`: "No videos yet" is gone; FFmpeg is listed
  among the third-party components.
- `docs/QA.md`: QA of *Hide online features* on Windows and WSL2 (issue #3).
- `docs/QA.md`: QA of the Daily Pot save on exit and `--clock-offset` on Windows and WSL2 (issue #12).
- `docs/QA.md`: smoke test of the 0.4.0-test.1 Windows and Linux packages.
- `docs/BUILD.md`: the release steps now check that the optional icon and cursor are in the build checkout.

### Known issues
- If MULTIPLAYER is pressed right after closing the Daily Jackpot with its X, the game ignores the first Back, so the
  "Coming soon" notice is closed by the port itself after half a second.
- Once, the first Linux run of the installer under WSLg closed after 0.1 s with a Wayland error; running it again worked.
- Linux is still tested only under WSL2 (about 20 fps on screen, videos included).

## [0.3.1] — 2026-12-18

### Added
- `AGENTS.md` (and `CLAUDE.md`, which points to it): guide for coding agents working on this repository.
- `tools/package.ps1 -Preset`, to build with a preset from your own `CMakeUserPresets.json` (explained in
  [`docs/BUILD.md`](docs/BUILD.md#your-own-paths-cmakeuserpresetsjson)).
- **macOS on Apple Silicon** (macOS 13.3+), shipped in the same release as Windows and Linux as
  `Zombiewood-macOS-arm64-X.Y.Z.zip`. See [`docs/MACOS.md`](docs/MACOS.md).
  - `mac-debug`/`mac-release` presets, vcpkg triplet `cmake/triplets/arm64-osx.cmake`, ANGLE on Metal, dynarmic's arm64
    backend with its Mach exception handler for fastmem; `<home>` in `~/Library/Application Support/Zombiewood`.
  - `Zombiewood.app`: `Info.plist` (version from `CMakeLists.txt`, games category, high DPI), `.icns` generated at build
    time, ANGLE in `Contents/Frameworks`, macOS entries of `gamecontrollerdb.txt` and the licenses inside the bundle.
  - `tools/package-macos.sh`: build, ctest, ad hoc signature with the hardened runtime (entitlements `allow-jit` and
    `disable-library-validation`), zip and `.sha256`; it refuses game data and machine paths like the other scripts.
    Its machine-path check (`/Users/`, home, user name, repository, build dir in the executable and the dylibs) runs
    without pipes, which under `pipefail` made it never fire, and tests itself on every run (`--self-test` alone).
  - On macOS `__FILE__` paths of `FETCHCONTENT_SOURCE_DIR_<DEP>` sources outside the build dir are trimmed too
    (`-ffile-prefix-map`), so the binary does not carry paths of the machine that built it.
  - The crash report also catches `SIGTRAP` (`__builtin_trap` on arm64).
  - The game's videos play with AVFoundation, the APK is chosen with the native file dialog (`NSOpenPanel`), and the
    menu language follows the macOS preferences when `LANG` is not set (opened from Finder).

### Changed
- Guest memory works on hosts with 16 KiB pages: permissions are still kept per 4 KiB guest page and each host page
  gets the union of its guest pages (documented in [`docs/CONTRACTS.md`](docs/CONTRACTS.md#12-pages)). Nothing changes
  on Windows x64 or Linux x86_64, whose pages are 4 KiB.
  - On those hosts the guard page under each guest thread stack covers a whole, aligned host page (16 KiB), so a stack
    overflow faults instead of writing into the reservation below it; `GuestMemory::HostPageSize()` is new (compatible
    addition). A host page left with no live guest page after `Protect(kProtNone)` is released (comes back zeroed), and
    remapping a 4 KiB page inside a live host page only zeroes the host pages that were live, not the whole range.
- The host crash logger in `cpu.cpp` reads the faulting PC through `zw::plat::SignalContextPc()` (new in
  `core/platform.h`) instead of reading `REG_RIP` directly.
- **No more paths from the original development PC** in the versioned files. The Windows presets take vcpkg from the
  `VCPKG_ROOT` environment variable and build in `../zombiewood-build/`, next to the repository; `tools/package.ps1` uses
  the same folder by default. The Linux presets are unchanged. Documents use placeholders such as `<dev>`.
- `tools/qa/`: `-Qa` is now mandatory (and `-Zip` and `-Apk` in phase 1). Phase 1 refuses to delete a folder that is not
  empty unless it created it.
- The `hle_libc` test only uses real game data if `ZW_GAMEDATA` is set, and says so when it skips that part.
- `vcpkg.json` no longer repeats the version (it still said 0.1.0); `CMakeLists.txt` is the only place that has it.

### Fixed
- **Crash about 40 seconds into a match on some GPUs** (seen on an Intel HD 620 laptop with Windows 10, in 0.2.1 and
  0.3.0): the game closed with an access violation inside `libGLESv2.dll`. It was a bug in the ANGLE version we use: the
  key of its D3D11 input-layout cache had 4 uninitialized padding bytes that went into the hash, so the cache filled up
  with duplicates and, when it trimmed itself, kept pointers to freed entries. ANGLE is now built from an overlay port
  (`cmake/ports/angle`, same version plus a one-line patch) that removes the padding. Windows only; Linux does not use
  ANGLE.
- **Choosing a graphics backend that does not start on your PC** (for example *OpenGL* on an Intel HD 620) no longer
  leaves the game unable to open: it goes back to *Direct3D 11*, saves that, and restarts itself.
- Binaries no longer contain the folders of the PC that builds them: `__FILE__` is trimmed, and a vcpkg triplet
  (`cmake/triplets/`) does the same for SDL2, ANGLE and zlib and shortens their PDB paths. The published 0.3.0 packages
  still have them. No change in behavior.
- Documentation: the published executables do embed an icon derived from the game's art and a third-party cursor;
  which physical gamepad and scenes were really tested; bug B2 (Esc) was fixed in 0.2.2; the exe creates no console since
  0.2.2; audio queue of 150 ms; full list of platform-specific code; where `package.ps1` leaves the zip; historical parts
  of `docs/PLAN.md`.

## [0.3.0] — 2026-12-17

Usability improvements for Windows and Linux, and the first Linux version. Saves and settings from 0.2.x keep working.

### Added
- **Menu in English and Spanish**: the F1 menu and the first-run wizard follow the system language by default;
  *Graphics → Menu language* switches it instantly (`"ui_language": "auto" | "es" | "en"`). The game's own language
  setting is now labeled *Game language*.
- **Optional on-screen touch sticks** (*Graphics → On-screen touch sticks*, `"hud_sticks"`): *Automatic* hides them
  while you play with keyboard or gamepad and shows them when you use the mouse as touch; or *Always show* / *Always
  hide*. It uses the game's own HUD switch (originally for the Xperia Play); controls keep working with the sticks
  hidden (verified with keyboard and touch input).
- **Button hints**: small badges next to the HUD buttons (medkit, weapon, pause) showing the key or gamepad button to
  press — keycaps for keyboard, PlayStation shapes (✕ ○ □ △) or Xbox letters for gamepads, following the last device
  used. Only shown inside scenes and hidden while paused (`"button_hints"`).
- **New version notice**: at startup the port checks GitHub's public releases (at most once a day, nothing about you
  is sent) and shows a *Download* banner/menu item when a newer version exists (`"update_check"`, toggle in *Help →
  About*). Test builds are ignored. On Linux the request is made with the system's `curl` or `wget`; if neither is
  installed there is simply no notice.
- *About* window shows the port version.
- **Linux x86_64 build (AppImage + tar.gz)**: the same runtime (ELF loader + dynarmic JIT + Android HLE) built natively
  for Linux. Published as `Zombiewood-Linux-x86_64-<version>.AppImage` (data in `~/.local/share/zombiewood`) and
  `Zombiewood-Linux-x86_64-<version>.tar.gz` (portable folder), each with a `.sha256`. It uses the system's OpenGL ES /
  EGL (Mesa or the vendor driver) instead of ANGLE and bundles SDL2. Needs glibc 2.38+. See
  [`docs/LINUX.md`](docs/LINUX.md).
- Linux: first-run wizard with a `zenity`/`kdialog` file dialog, or a text field to type/paste the APK path when
  neither is installed; `--install=<apk>` works as on Windows.
- Linux: case-insensitive lookup of the game's files (the game mixes `android/Android` etc.), crash report
  `logs/crash-<date>.txt` with a backtrace, window icon and zombie cursor embedded from the same optional art files.
- `linux-release` / `linux-debug` CMake presets (GCC/Clang + Ninja, distribution packages) and
  `tools/package-linux.sh`.

### Changed
- **The Windows download is now named `Zombiewood-Windows-x64-<version>.zip`** (it was `Zombiewood-Win64-<version>.zip`), to
  sit next to the Linux packages. The folder inside the zip is still `Zombiewood-Win64`, so updating works as before.
- The game state (in a scene / paused) is read from the game's memory without modifying it, to drive the sticks and
  hints (`src/frontend/hud.cpp`).
- The installer verifies SHA-256 with a built-in implementation instead of Windows BCrypt (same results).
- Platform-specific code was isolated (`src/core/platform.*`, `src/frontend/platform_win.cpp` /
  `platform_linux.cpp`); the Windows behavior is unchanged. The *Backend* option of the F1 menu is only shown on Windows.
- Test harness: `sdlkey <key>` (press without `up`) works again; `ZW_SETUP_SHOT` captures the first-run wizard.

### Known limits (Linux)
- Videos (logo, intro, "movie complete") are not played yet: they are skipped.
- Under WSL2 the window can be black with the default X11 backend (WSLg + Mesa): use `SDL_VIDEODRIVER=wayland`, which
  shows about 20 fps. Higher frame rates on screen have not been verified on Linux.
- Tested only under WSL2 (Ubuntu 24.04); Steam Deck, native Mesa/NVIDIA drivers and physical gamepads are untested.

### Known issues
- A possible unexpected close on an i5-7300 laptop with Intel HD 620 graphics has not been investigated yet. If it
  happens to you, please attach `logs/zombiewood.log` and the `logs/crash-*` file.

## [0.2.2] — 2026-11-15

Input, audio and quality-of-life fixes. Tested by the owner with a DualSense over USB (test builds 1 and 2).
Saves and settings from 0.2.x keep working.

### Fixed
- **Quick key/button taps were lost (bug B2)**: pressing and releasing within the same frame (~16 ms) never reached the
  game, so the first `Esc` often did nothing and fast gamepad taps were ignored. Presses are now latched until the next
  frame. Automated A/B test with instant taps: 0.2.1 delivered 0 of 3, 0.2.2 delivers 3 of 3.
- **Choppy audio at startup**: the audio queue was tight (~100 ms) and refilled immediately after every dropout, which
  sounded "laggy" while the PC was busy translating the game's code. Now the queue is larger (150 ms by default), the
  output buffer is 2048 frames, and after a dropout playback waits until the queue is half full again (a brief silence
  instead of crackling). Measured at startup: 2 dropouts (low), 1 (normal), 0 (safe).
- **Glitchy audio in the startup logo video** (the main source of the "laggy" sound at launch): the video player read
  audio just in time from the same reader as the frames and started the device almost empty, so the sound starved
  while the game was booting. Audio now has its own reader, stays ~0.5 s ahead and playback starts with ~250 ms
  buffered. Measured on `logo_hd.mp4`: **246 audio dropouts → 0**.
- **Black console window flashing at launch**: the exe is now a windowed app (no console is ever created); when started
  from a terminal it attaches to that console so CLI output still shows.

### Added
- **Gamepad section in F1 → Controles**: connected controllers, a live tester (sticks, triggers and pressed buttons as
  the game receives them), PlayStation button names (Cross, Circle, L1, R2…), a "swap sticks" option, and a **guided
  mapping wizard** that asks you to press the gamepad button for each action in turn.
- **Gamepad driver option** (`"pad_driver": "auto" | "compat"`): "compat" disables SDL's HIDAPI driver, for when
  another app (Steam, DS4Windows) holds the controller and no buttons arrive.
- Fallback for joysticks SDL does not recognize as a standard gamepad (opened in raw mode so they can be remapped).
- **Audio latency option** in F1 → Audio (`"audio_latency": "low" | "normal" | "safe"`) and a live dropout counter.
- More diagnostics in the log: controller type/axes/buttons/driver, the first input received from the gamepad, and
  audio dropouts every ~5 s (game) and per video.
- **Crash report**: if the game closes unexpectedly, it writes `logs/crash-<date>.dmp` and a log line with the
  exception code and the faulting module (helps diagnose crashes on other PCs).
- README: section for antivirus false positives (Panda, Defender…) deleting or blocking the exe.

## [0.2.1] — 2026-11-13

Documentation and licensing release; the game runtime is unchanged (0.2.0 saves and settings keep working).

### Added
- **MIT license** (`LICENSE`, © 2026 ChrisDutary) for the project's own code and documentation. The zip will include
  it as `LICENSE.txt`.
- **Legal** section in the README: the game and its content belong to Gameloft and are not covered by the license; the
  project is unaffiliated; third-party art (icon/cursor) is outside the license; contact route for takedown requests.
- **English documentation:** `README.md` is now in English with a Spanish copy in `README.es.md` (linked from both);
  this changelog, everything under `docs/` and the zip's `readme.txt` were translated to English.
- README sections on updating without losing your progress and moving your save to another PC.

### Changed
- The zip now ships `LICENSE.txt`, and its `readme.txt` is in English.
- Task specs in `docs/tasks/` renamed to English file names (`T1-analysis.md`, `T2-skeleton.md`, `T8-integration.md`).
- First build from the dedicated repository (clean build, same pinned dependencies).

## Repository

- 2026-11-13: the project moved to its own public repository, [ChrisDutary/Zombiewood](https://github.com/ChrisDutary/Zombiewood),
  with its full history (it previously lived in the `Zombiewood/` folder of a university repository). Releases 0.1.0
  and 0.2.0 were republished here with the same zips; the tags are now named `v0.1.0` and `v0.2.0`.

## [0.2.0] — 2026-11-13

### Added
- **Zombie cursor** (an arrow with an eye) instead of the Windows arrow, in the game, the wizard and the F1 menu.
  It is the system pointer (the game does not draw it), so it does not affect FPS or game logic.
- Options in **F1 → Gráficos (Graphics)**: *Cursor zombi* (on/off) and *Tamaño del cursor* (cursor size: 32 / 48 / 64 / 96 px).
  New keys in `zombiewood.json`: `"cursor": "zombie" | "system"` and `"cursor_size": 48`.
- `tools/make_cursor.ps1`: generates the cursor (`resources/zombiewood_cursor.bin`, embedded in the exe as a resource)
  from a PNG image with transparency; it crops the figure and uses the tip as the click point.
- This `CHANGELOG.md`.

### Changed
- The package includes the Visual C++ runtime (`msvcp140.dll`, `vcruntime140.dll`, `vcruntime140_1.dll`) so the game
  opens on PCs without the *VC++ Redistributable* (already in the published 0.1.0 zip; now documented).
- `tools/package.ps1` refuses to regenerate the staging folder if it contains `data/`, `saves/` or `zombiewood.json`
  (prevents wiping a save if someone played from `dist\Zombiewood-Win64`).
- README installation guide: download from Releases, SmartScreen notice and a section for reporting tests on other PCs.

### Notes
- The cursor and icon are third-party art and are not versioned; they are embedded in the release exe.
- No changes to the core (CPU/loader/HLE): 0.1.0 saves keep working the same.

## [0.1.0] — 2026-11-13

First playable version.

### Added
- Complete runtime: ARM ELF loader + dynarmic JIT + Android HLE (bionic libc/pthread, OpenGL ES → ANGLE/D3D11,
  AudioTrack audio → SDL2, JNI and emulated Java classes).
- First-run installer from the user's APK (verifies the SHA-256 hashes of version 1.5.3).
- F1 menu in the style of Ship of Harkinian (graphics, audio, controls with remapping, folders, help).
- Game videos via Media Foundation, save backups, rotating logs.
- Controls: mouse as touches; WASD/arrow keys and gamepad as virtual touches on the HUD.
- Application icon.

### Known issues
- In-game, Esc sometimes needs two presses.
- Untested: physical gamepad, scenes 2+, other GPUs. Online services (store, TapJoy, Facebook) are unavailable.
