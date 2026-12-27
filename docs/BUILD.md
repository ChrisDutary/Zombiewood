# Building Zombiewood from scratch

Windows x64 is described first; the Linux x86_64 build has [its own section](#linux-x86_64) below, and macOS has
[`MACOS.md`](MACOS.md). The game data, `<home>` layout, `zombiewood.json`, menu, controls and command line are the same on
all three systems.

# Windows x64

## Requirements

- Windows 10/11 x64.
- **Visual Studio 2022 Build Tools** with the "Desktop development with C++" workload (MSVC x64, CMake, Ninja).
- **git**.
- **vcpkg** cloned anywhere, with `bootstrap-vcpkg.bat` already run, and the environment variable **`VCPKG_ROOT`** set to
  that folder. Set it *after* loading the MSVC environment, which replaces it with Visual Studio's own copy of vcpkg
  (not tested with this project).
- Internet access on the first configure (vcpkg and FetchContent download sources).

Dependencies (all pinned):

| Dependency | Source | Pinned by |
|---|---|---|
| SDL2, ANGLE (`angle`, GLES2 on D3D11), zlib, nlohmann-json, boost-icl/variant | vcpkg (manifest mode) | `builtin-baseline` in `vcpkg.json` |
| Dear ImGui v1.91.9 (+ SDL2 / OpenGL3 backends in ES2 mode) | FetchContent | tag |
| dynarmic (azahar-emu, A32 frontend + x64 backend, externals included) | FetchContent | commit `a466015` |

Logging and config only use the standard library (`std::format`); there is no spdlog.

## Building

From a shell with the MSVC environment loaded (for example "x64 Native Tools Command Prompt for VS 2022",
or `call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"`
and add the `cmake`/`ninja` from `Common7\IDE\CommonExtensions\Microsoft\CMake` to `PATH`), at the repository root:

```bat
set VCPKG_ROOT=C:\path\to\vcpkg
cmake --preset win-debug
cmake --build --preset win-debug
ctest --preset win-debug
```

`win-release` works the same way. The build directory lives **outside the repo**, next to it:
`..\zombiewood-build\<preset>`. If that place is synchronized (OneDrive, Dropbox…), choose another one as shown below.

#### Your own paths: `CMakeUserPresets.json`

To keep your paths without setting variables each time, create `CMakeUserPresets.json` at the repository root (ignored by
git; CMake reads it automatically). Its presets need names of their own:

```json
{
  "version": 6,
  "configurePresets": [{
    "name": "win-release-local",
    "inherits": "win-release",
    "binaryDir": "D:/build/zombiewood/win-release",
    "environment": { "VCPKG_ROOT": "D:/vcpkg" }
  }],
  "buildPresets": [{ "name": "win-release-local", "configurePreset": "win-release-local" }],
  "testPresets": [{
    "name": "win-release-local", "configurePreset": "win-release-local",
    "environment": { "ZW_GAMEDATA": "D:/zombiewood-gamedata" },
    "output": { "outputOnFailure": true }
  }]
}
```

Then use `win-release-local` instead of `win-release` in the three commands. `ZW_GAMEDATA` is optional: a folder with your
own `obb/` (the installed `data/` works), which makes the `hle_libc` test also check the real OBBs; without it that part is skipped.

The first configure takes a while (vcpkg builds ANGLE and SDL2 from source; ~10–20 min). Later ones are fast.

## Running

A folder with `zombiewood.exe` + `SDL2.dll`, `libEGL.dll`, `libGLESv2.dll` and `z.dll` is all an end user needs; they
provide the original game themselves (it is never in the repo). `<home>` is `ZOMBIEWOOD_HOME` if set, otherwise the
exe's folder.

```bat
..\zombiewood-build\win-release\src\frontend\zombiewood.exe
```

### First run (installer, T9)

If there is no data (`<home>/data/lib/libZombieWood.so` + main OBB), a wizard appears in the window itself:
**Elegir APK… / Choose APK… (Enter)** opens the Windows file dialog. Either works:

- the large APK (`assets/archiveObbCache.zip.001…00N` with the OBBs inside), or
- the original APK + `main.1501…obb` / `patch.15325…obb` (looked up next to the APK and in `obb/`; if missing, another
  dialog asks for them).

It is streamed into `<home>/data/`: `lib/libZombieWood.so`, `lib/libgenerator.so`, `obb/main…obb`, `obb/patch…obb`,
`res/raw/*.mp4` (+ text files), `assets/colors.conf`, `assets/families.list` and `install.json` (source, SHA-256,
warnings). The SHA-256 of `libZombieWood.so` (1.5.3 = `2855ed9f…fa967c`) and of the OBBs is verified; if they do not
match, a warning is shown (another version may not work). With the 306 MB APK it takes ~1–3 s on an SSD. Then the full
`zombiewood.json` is written and **Jugar / Play (Enter)**.

Headless: `zombiewood --install=<apk> [--obb=<main.obb> --obb=<patch.obb>] [--install-only]`; `--reinstall` reopens
the wizard even if data exists.

### Folders in `<home>`

| Folder / file | Contents |
|---|---|
| `zombiewood.json` (+ `.bak`) | configuration (edited by the F1 menu) |
| `data/` | installed game data + the guest's `/sdcard/android/data/<pkg>/files` (what the game writes) |
| `saves/` | the guest's `/data/data/<pkg>/`: `player.dat`, `zomb.dat`, `level.dat`, `zw_prefs.json`… |
| `saves_backup/` | automatic copies: `<date>_inicio/` at startup and `<date>/` with the previous version of every save the game overwrites (`backups_keep` are kept); `shadow/` is internal |
| `logs/` | `zombiewood.log` + `zombiewood.1.log`…`.4.log` (rotated at startup and past 32 MiB). Identical repeated Info lines (e.g. the game's "Sending TapJoy request… / Response not valid" spam without a network) are summarized as `(xN en 30 s, suprimidas) …`; `ZW_LOG_NODEDUP=1` disables this |
| `screens/` | screenshots (F12) |
| `imgui.ini` | positions of the menu windows |
| `gamecontrollerdb.txt` | optional, extra SDL gamepad mappings |

### `zombiewood.json`

All keys are optional (the comments exist only on this page):

```json
{
  "game_dir": "data",                     // lib/, obb/, res/raw/, assets/ (relative to <home> or absolute)
  "lib": "...", "assets_dir": "...", "videos_dir": "...", "screens_dir": "...",  // override the derived paths
  "vfs": { "data_dir": "data", "saves_dir": "saves", "obb_dir": "..." },
  "backend": "d3d11",                     // ANGLE: "d3d11" | "gl" (desktop OpenGL) | "vulkan" | "d3d9"; on restart (Windows only)
  "width": 1280, "height": 720, "fullscreen": false,
  "internal_width": 1280, "internal_height": 720,   // resolution the game renders at (scaled with letterbox)
  "internal_follows_window": false,                 // true: internal resolution = window (GL2JNILib.resize on change)
  "linear_filter": true, "vsync": true, "fps_limit": 60,   // 0 = unlimited; the game uses real time
  "show_fps": false, "menu_bar": false,             // FPS counter; menu bar visible at startup
  "cursor": "zombie", "cursor_size": 48,            // (0.2.0) embedded zombie cursor | "system"; 32/48/64/96 px
  "pause_on_focus_loss": false,                     // minimizing always pauses (pause + nativeVoxSuspend)
  "volume": 1.0, "video_volume": 1.0, "mute": false,
  "audio_latency": "normal",                        // (0.2.2) "low" 80 ms | "normal" 150 ms | "safe" 250 ms; on restart
  "pad_driver": "auto",                             // (0.2.2) "auto" (SDL HIDAPI) | "compat" (no HIDAPI); on restart
  "ui_language": "auto",                            // (0.3.0) menu/wizard language: "auto" (system) | "es" | "en"
  "hud_sticks": "auto",                             // (0.3.0) touch sticks: "auto" (hide with keyboard/gamepad) | "show" | "hide"
  "button_hints": true,                             // (0.3.0) key/button badges next to the HUD buttons
  "update_check": true,                             // (0.3.0) check GitHub releases once a day (cache: update_check.json)
  "hide_online": true,                              // (0.4.0) hide Gameloft LIVE, Connect, Support, Privacy Policy; MULTIPLAYER says "Coming soon"
  "menu_nav": true,                                 // (0.4.1) navigate the game's menus with the gamepad (D-pad / left stick + highlight)
  "skip_videos": false, "play_logo": true,          // res/raw videos (logo at startup, intro, moviecomplete)
  "language": 0,                                    // 0 en,1 fr,2 de,3 es,4 it,5 pt,6 ja,7 ko,8 zh,9 ru (on restart)
  "backups_keep": 20,                               // number of save backup sets
  "input": { }                                      // see below; the Controls menu writes it in full
}
```

### Menu (F1)

Top bar in the style of Ship of Harkinian, in English or Spanish (`ui_language`; it follows the system by default): **Zombiewood** (pause/resume, screenshot,
quit), **Gráficos / Graphics** (backend on Windows, internal resolution, filtering, VSync, FPS limit, fullscreen, show FPS, skip
videos, game language, menu language, cursor, touch sticks, button hints, hide online features), **Audio** (game and video volume, mute), **Controles / Controls** (remapping: "Cambiar" /
Change, then press a key or gamepad button; "+" adds, "x" deletes; dead zone, mouse; menu navigation with the gamepad
and its *Menús / Menus* rows), **Carpetas / Folders** (open
saves, backups, logs, screenshots, data; back up now) and **Ayuda / Help** (about, new version check). Changes are saved instantly to
`zombiewood.json`; backend and game language require a restart. While the menu owns the mouse or keyboard, those events do
not reach the game.

### Videos

`Game.playCinematicAndroid` (intro and "movie complete") and the Gameloft logo at startup are played with Windows Media
Foundation (the system's H.264/AAC; Windows N needs the Media Feature Pack, otherwise they are skipped). On macOS they
are played with AVFoundation, and on Linux with FFmpeg (see [Videos (FFmpeg)](#videos-ffmpeg)). Any key, click or
gamepad button skips them.
`"skip_videos": true` always skips them.

### Controls

Default controls (the game only understands touches and BACK/MENU: keyboard and gamepad are translated into virtual
touches on the HUD, `src/frontend/input.cpp`):

| Action | Mouse / keyboard | Gamepad |
|---|---|---|
| Tap (menus, buttons) | left click (pointer 0); touch screens: multitouch | — |
| Move | `W A S D` (left virtual stick) | left stick |
| Aim and shoot | arrow keys, or hold right click (shoots toward the cursor) | right stick |
| Medkit / weapon / pause / accept (`>>`) | `E` · `Q` · `P` · `Space` | `Y` · `LB` · `Start` · `A` |
| Reload (scene only, `CPlayer::Reload`; its hint sits under the ammo counter) | `R` | `RB` |
| Power-ups (scene only): top left · bottom left · right | `1` · `2` · `3` | `X` · `B` · `A` |
| Scene store (scene only, `menu_Hud.shop.shopBtn`) | — | `Back` |
| Back (BACK) / MENU | `Esc` · `Tab` | `Back`/`B` (not while playing) · `Guide` |
| Port menu / PNG screenshot / fullscreen | `F1` · `F12` · `F11` or `Alt+Enter` | — |
| Game menus (outside a scene and in its pause menu): choose / press / section | — | D-pad or left stick · `A` · `LB`/`RB` |

**Menu navigation with the gamepad** (`menu_nav`, F1 → *Controls*, on by default; issue #11). In every screen that is not
gameplay (outside a scene, and with a scene loaded: its pause menu, the revive pop-up, the results screen and what
follows it; the loading screen excluded), the D-pad and the left stick (the *move* stick) move the focus between the
game's buttons (shown with the button's own selected state, see *Selected button* below), `A` (Cross) presses the highlighted one and `B` (Circle) goes back. The
highlight and a small legend appear only while the gamepad was the last device used: the first press only shows it.
Inside a scene nothing changes. The right stick does nothing in the menus. Gameplay is told apart from menus by the
game's current state (`Application`'s state list: `GSLevel` while playing) and the Flash input mode (`RenderFX+0xe4`: 0
while playing, 32 with a menu on top). The buttons are the ones the game's Flash engine would hit with a touch
(`src/frontend/pad_nav.*`, see [ANALYSIS §9](ANALYSIS.md#9-input)); `A` sends a touch on the highlighted button. `B`
presses the screen's own back, close or cancel button when there is one (the Settings window ignores Android's BACK
key), otherwise it sends BACK as before. The first highlighted button avoids buy, upgrade, unlock, confirm, quit,
restart and retry buttons when there are others. In a scrolling list (the shop pages, the movie carousel) a direction
along the list with no more buttons that way scrolls it with a finger swipe, and the highlight enters the new items
from that side; a page without buttons (only locked items) is highlighted whole. On a slider (music and FX volume)
left and right drag it a tenth of its length. `LB`/`RB` (`L1`/`R1`) press the previous or next tab of the screen's tab
row: sibling buttons named alike with a final number (`type_0`…`type_5` in the shop, `Sub1`…`Sub3` in Settings), where
the selected one is in a different animation frame.

The `menu_nav` group of `"input"` holds the bindings (`confirm`, `up`, `down`, `left`, `right`, `tab_prev`,
`tab_next`); while navigating, the buttons and keys bound there do not press their HUD button. A `menu_nav` list saved
without some of these actions (by an earlier test build) gets the missing ones with their default binding.

**Scene buttons** (issue #19). A `buttons` entry with `"when": "scene"` (power-ups, store, reload) only acts while
playing (`GSLevel`, not paused, Flash input mode 0); its gamepad buttons do not send their Android key then (`B` and
`Back` are BACK in the menus and power-up/store in a scene). An entry with `"action": "reload"` and no `x`/`y` calls the
game's `CPlayer::Reload` instead of touching the screen. `aceptar` (while playing), the power-ups and the store only
touch their place when the game's Flash engine has a button there that is not a touch stick (`pad_nav::HitTest`):
`A` used to touch the aim stick, so the character shot downwards. With the scene's store open, `B` presses its close
arrow (`shopBtn`). A `buttons` list saved by an earlier version gets the
new entries; keys or buttons the user already gave to something else (where the default does not have them) are left
out of the added entries. `arma` loses `R` and `X` only if it still has exactly the old default (`Q`,`R` /
`rightshoulder`,`x`), to `Q` / `leftshoulder`; a map saved by the first issue #19 test build (`arma` = `rightshoulder`,
`recargar` = `leftshoulder`) is swapped to `arma` = `leftshoulder`, `recargar` = `rightshoulder`. An action entry may have
`x`/`y`: they only place its on-screen hint. A press is claimed by the first button it activates, so `A` on a dialog presses `aceptar` and not
also the right power-up.

**Selected button** (issue #19). The game's button clips in `zombies.swf` have the frame labels `init`, `focus_in`,
`focus_out`, `pressed`, `released`, `disabled` and `activated`; `focus_in` looks like `pressed`, but it is not
the same effect everywhere: CONTINUE or MULTIPLAYER get darker and shrink a little, START, the scene cards and the
`+` buttons are blended with white (they look disabled) and the pause menu's buttons with yellow. The Android game
never uses the focus ones.

`pad_nav::FocusIn` looks for `focus_in` on the focused Character or up to two of its parents
(`CharacterHandle::getFrameIdFromLabel`) and plays it (`CharacterHandle::gotoAndPlay`); leaving the button plays
`focus_out`. `FocusKeep` plays `focus_in` again when the game left the clip stopped in `init`, `focus_out` or at the
end of `released` (after pressing it, or coming back to the screen), and hands the
button over to the darkening below if the game moves it to `disabled`/`activated`. `focus_in` is kept only if it darkens (`Darkens` reads its children's color transforms).
Every other sprite gets a 0.69 darkening through `CharacterHandle::setCxForm`: no label (the EQUIP buttons of the
scene's store), a lightening one, or a clip already in `disabled`/`activated` (the game leaves the pause menu's buttons
in `activated`). Scene cards are nearly black, so the whole card darkens, at 0.5. The original color is
restored when the focus leaves it, if the game did not change it meanwhile. Only the port legend is drawn on top. If neither works (not a sprite), the port draws a dark translucent shape over the button,
measured as below.

**Fallback shape.** For that last case the port measures the focused button's shape: first
`pad_nav::ShapeScanner` samples a fine grid over its box (about 1600 points, 400 per frame): the geometry of the
button's own drawings (`SpriteInstance::hitTest` with `shapeFlag`), or its touch area. Then the port measures what the
button really draws: it reads that region of this frame, hides the button (`Character+0x9f`) only during the next
`GL2JNILib.step`, reads the region again, shows it and does not present that frame (the window repeats the previous
one). Pixels that changed, inside the sampled shape, are the button; if they are under 5 % of it (the `SubMenus` icons
are invisible touch zones over art drawn elsewhere, or only something animated changed) the sampled shape is used. The
outline is the convex hull of that mask (marching squares, holes filled, small islands dropped, rounded corners;
`nav::MaskContours`/`HullOutline`). A new button is highlighted after about 6 frames; the measure is redone when the
focus or its box changes, and skipped while a gamepad tap is in progress. Lists and sliders keep the box.
No yellow line or glow is drawn any more.

**Internal resolution changed at run time.** `GL2JNILib.resize` does not update the Flash root viewport (the game
sets it in `CFlashFX::Update` every frame from its glitch device, which keeps the starting size), so touches and the
gamepad highlight used the old size after changing the resolution in F1 → Graphics or with
`internal_follows_window`. The port now sets `RenderFX::setViewport(0, 0, w, h)` every frame when it differs
(`pad_nav::SyncViewport`; logged once per size).

The `"input"` object (merged over the defaults; `x`,`y` normalized 0–1, `radius` as a fraction of the height; keys =
`SDL_GetScancodeFromName` names, gamepad = `SDL_GameController` names):

```json
"input": {
  "deadzone": 0.25, "mouse_touch": true, "mouse_aim_button": "right", "player_pos": [0.5, 0.45],
  "move_stick": { "x": 0.133, "y": 0.82, "radius": 0.105, "keys": {"up":"W","down":"S","left":"A","right":"D"}, "pad_stick": "left" },
  "aim_stick":  { "x": 0.866, "y": 0.82, "radius": 0.105, "keys": {"up":"Up","down":"Down","left":"Left","right":"Right"}, "pad_stick": "right" },
  "buttons": [ { "name": "botiquin", "x": 0.934, "y": 0.542, "keys": ["E"], "pad": ["y"] } ],
  "android_keys": [ { "code": 4, "keys": ["Escape"], "pad": ["back"] } ],
  "menu_nav": [ { "name": "confirm", "keys": [], "pad": ["a"] }, { "name": "up", "keys": [], "pad": ["dpup"] },
                { "name": "down", "keys": [], "pad": ["dpdown"] }, { "name": "left", "keys": [], "pad": ["dpleft"] },
                { "name": "right", "keys": [], "pad": ["dpright"] }, { "name": "tab_prev", "keys": [], "pad": ["leftshoulder"] },
                { "name": "tab_next", "keys": [], "pad": ["rightshoulder"] } ]
}
```

### Command line and testing

`--lib=<so>`, `--no-audio`, `--uncapped` (no vsync or limit, for measuring; not saved to the json), `--frames=N`,
`--clock-offset=<seconds>` (shifts the wall clock the game sees, e.g. `90000` = 25 hours later, to test the Daily Pot
without touching the system clock; monotonic clocks are not shifted; not saved to the json),
`--shot-every=N`, `--hidden` (hidden window; also skips the logo), `--install=<apk>`, `--obb=<file>`,
`--install-only`, `--reinstall`, `--script=<file>` / `--control=<file>` (test commands: `wait`, `tap`,
`down/move/up`, `key`, `sdlkey`, `pad`, `axis`, `mouse`, `shot`, `pause`, `resume`, `resize`, `quit`, `flashvis <node> <0|1>`
(0.4.0: shows or hides a node of the game's Flash menus), `navdump [step] [name]` (issue #11: logs the buttons the gamepad
navigation finds, with their animation frame, and the scrolling lists, and saves `screens/<name>.png` with their boxes) and, from T9,
`menu [graphics|audio|controls|about|none]`, `wshot <name>` (screenshot of the window, including the menu),
`remap <target> [add]` + `ui key <key>` / `ui pad <button>` (a real SDL event sent to the menu); with `--control` the
lines appended to the file are executed as they arrive), `--load-only <so>` (load diagnostics with the real HLE) and
`--smoke-test[=N]` (T2's window + ImGui test, no game). Environment: `ZW_TRACE_INPUT=1`, `ZW_AUDIO_DUMP=<pcm>`,
`ZW_SETUP_SHOT=<prefix>` (saves `<prefix>_{welcome,installing,done,error}.png` from the first-run wizard),
`ZW_LOG_NODEDUP=1`, `ANGLE_DEFAULT_PLATFORM` (overrides `backend`) and those in CONTRACTS §8.

- The post-build step copies `libEGL.dll`, `libGLESv2.dll` (ANGLE) and `z.dll` next to the exe. The context is
  requested as ES 3.0 (the game uses ES 2.0; the frontend needs `glBlitFramebuffer` to scale the internal framebuffer).

## Linux x86_64

End-user documentation (requirements, AppImage, data folder, known limits) is in [`LINUX.md`](LINUX.md). This section
is about building.

### Requirements

- A recent x86_64 distribution with **GCC 13+** (or Clang 17+ with a libstdc++/libc++ that has `<format>`), **CMake
  3.25+**, **Ninja** and **git**. Developed and tested on Ubuntu 24.04 (also inside WSL2).
- Dependencies come from **distribution packages** (no vcpkg on Linux): SDL2, zlib, nlohmann-json, Boost headers and
  the OpenGL ES / EGL development files. Dear ImGui and dynarmic are fetched by CMake exactly as on Windows (same pinned
  tag/commit); the Windows-only *shadow space* patch to dynarmic is not applied. **There is no ANGLE on Linux**: the
  context is created by SDL on the system's EGL/GLES (`SDL_GL_CONTEXT_PROFILE_ES`, ES 3.0 with a 2.0 fallback).

```sh
# Debian / Ubuntu
sudo apt install build-essential cmake ninja-build pkg-config git \
     libsdl2-dev zlib1g-dev nlohmann-json3-dev libboost-dev libgles-dev libegl-dev
# videos: nasm (to build FFmpeg with tools/build-ffmpeg-linux.sh) or the distribution's FFmpeg development packages
sudo apt install nasm      # or: libavformat-dev libavcodec-dev libswscale-dev libswresample-dev
# optional at run time: zenity (file dialog), curl or wget (new version notice); for packaging: curl file
```

Other distributions: the equivalents of those packages (Fedora: `gcc-c++ cmake ninja-build SDL2-devel zlib-devel
json-devel boost-devel mesa-libGLES-devel mesa-libEGL-devel`; Arch: `base-devel cmake ninja sdl2 zlib nlohmann-json
boost mesa`). These two lists have not been tested.

### Building

```sh
cmake --preset linux-release      # or linux-debug
cmake --build --preset linux-release
ctest --preset linux-release      # the same 9 tests as on Windows
```

The build directory is `$HOME/zw/build/<preset>` (outside the repository; under WSL keep it on the Linux file system,
not under `/mnt/c`). All 9 tests run on Linux: `loader`, `cpu` (fastmem through dynarmic's `SIGSEGV` handler),
`hle_libc` (includes the case-insensitive VFS checks), `hle_gles` (needs a working EGL: a pbuffer context on the default
display; Mesa's llvmpipe is enough), `hle_audio`, `jni`, `installer`, `frontend_nav`, `core_and_cpu_deps`.

Run it from the build tree with `$HOME/zw/build/linux-release/src/frontend/zombiewood`. A build tree is writable, so
`<home>` is the folder of the binary (portable mode); set `ZOMBIEWOOD_HOME` to keep your data elsewhere. See
[`LINUX.md`](LINUX.md#where-the-data-lives-home) for how `<home>` is chosen (AppImage → `~/.local/share/zombiewood`).

Under **WSL2** the default renderer is llvmpipe (software, ~12 fps). Use the GPU with
`GALLIUM_DRIVER=d3d12 ./zombiewood`. If the window is black, add `SDL_VIDEODRIVER=wayland` (~20 fps on screen; see
[`LINUX.md`](LINUX.md#troubleshooting)). With the black X11 window the FPS counter still says 60: that is the game loop,
not what is presented.

### Videos (FFmpeg)

`src/frontend/video_linux.cpp` plays the videos with FFmpeg (libavformat + libavcodec for H.264/AAC, libswscale for
YUV → RGBA, libswresample for 16-bit stereo PCM), with the same scheme as `video.cpp` and `video_mac.mm`: on the GL
thread inside `GL2JNILib.step`, its own SDL audio device, ~0.5 s of audio decoded ahead with its own demuxer, 250 ms of
pre-roll, letterboxed blit to framebuffer 0, and the GL state restored. One Linux addition: frames that are already late
when the next one is due are dropped (counted in the log), so a slow compositor cannot make the picture drift from the
sound. CMake finds FFmpeg with pkg-config:

```sh
tools/build-ffmpeg-linux.sh                 # once: FFmpeg 7.1.6 into $HOME/zw/ffmpeg/7.1.6 (~1 min, needs nasm)
cmake --preset linux-release -DZW_FFMPEG_ROOT=$HOME/zw/ffmpeg/7.1.6
```

- `ZW_FFMPEG_ROOT` = the prefix of `tools/build-ffmpeg-linux.sh`. Only that FFmpeg is used (`PKG_CONFIG_LIBDIR`), its
  `.so` files are copied to `lib/` next to the binary and the binary's RUNPATH is only `$ORIGIN/lib`. This is what the
  packages ship.
- Without `ZW_FFMPEG_ROOT` the distribution's FFmpeg (`libavformat-dev`…) is used if pkg-config finds it. Fine for
  development; **do not ship it**: Debian and Ubuntu build FFmpeg with `--enable-gpl` and many external libraries.
- Without either, the build still works and the videos are skipped (a CMake warning and `compilado sin FFmpeg` in the
  log). `-DZW_REQUIRE_VIDEO=ON` turns that into an error; `tools/package-linux.sh` uses it.

Why this FFmpeg: the project is MIT and the packages bundle every library except GL/EGL and glibc. FFmpeg's libraries
are LGPL-2.1-or-later unless built with `--enable-gpl`/`--enable-nonfree`, and the LGPL allows an MIT program to use them
when they are **dynamically linked** and shipped with their license, their source and a way to replace them.
`tools/build-ffmpeg-linux.sh` downloads the release tarball (pinned by SHA-256; the signature was checked with the FFmpeg
release key when it was pinned), configures it with `--disable-everything` plus only the mov demuxer, the h264/aac
decoders and parsers and the file protocol, no external libraries (`--disable-autodetect`) and no programs, refuses a
configuration that is not LGPL, and writes `share/licenses/ffmpeg/ffmpeg.txt` (license, source URL, SHA-256 and the exact
configure line), which the packages ship as `licenses/ffmpeg.txt`; the tarball itself is published with each release
(see [Packaging](#packaging)). The result is five unmodified shared libraries of
about 4 MB with no dependencies beyond glibc, which fits both the AppImage and the tar.gz (linuxdeploy picks them up from
`lib/`). The libraries embed their configure line, so the script configures with the neutral prefix
`/opt/zombiewood-ffmpeg` and installs through a staging folder: no path of the build machine ends up in them.
The system FFmpeg (not bundled, loaded at run time) was rejected because its soname changes between distributions
(`libavcodec.so.60` on Ubuntu 24.04, `.61` on Debian 13…); bundling the distribution's build was rejected because it is
GPL and pulls in dozens of codec libraries; GStreamer would need its plugins installed on the user's system.

### Optional icon and cursor

The same optional, unversioned files as on Windows: `resources/zombiewood.ico` and `resources/zombiewood_cursor.bin`.
If they exist at configure time, the build tool `tools/embed/zw_embed.cpp` turns them into data compiled into the
binary (window icon on X11, zombie cursor) and writes `src/frontend/zombiewood.png` in the build tree, which the
packaging script uses as the AppImage icon. Without them: system cursor, no window icon and a generic package icon.

### Packaging

```sh
tools/package-linux.sh --clean        # configure + build + ctest + AppImage + tar.gz
tools/package-linux.sh --skip-build   # only repackage what is already in the build directory
```

Output (by default in `$HOME/zw/dist/`): `Zombiewood-Linux-x86_64-<version>.AppImage` and
`Zombiewood-Linux-x86_64-<version>.tar.gz`, each with a `.sha256`, `ffmpeg-<ffmpeg version>.tar.xz` + `.sha256` (the
source of the bundled FFmpeg, see below), plus the staging folders `AppDir/` and `Zombiewood-Linux-x86_64/`. Options: `--dist-dir`, `--build-dir`, `--ffmpeg-dir`, `--clean`, `--skip-build`, `--skip-tests`.

- FFmpeg: the script runs `tools/build-ffmpeg-linux.sh` (does nothing if it is already built; `--ffmpeg-dir` picks
  the prefix) and configures with `-DZW_FFMPEG_ROOT=… -DZW_REQUIRE_VIDEO=ON`. It fails if the binary is not linked with
  FFmpeg, if its RUNPATH is not exactly `$ORIGIN/lib`, or if any of the five bundled FFmpeg libraries is missing, is not
  "LGPL version 2.1 or later" or was configured with `--enable-gpl`, `--enable-version3` or `--enable-nonfree`.
- FFmpeg source: `tools/build-ffmpeg-linux.sh` keeps the verified tarball in `<prefix>/src/`, and the script copies it
  to the dist folder as `ffmpeg-<version>.tar.xz` with a `.sha256`, after checking it again against the SHA-256 pinned
  in `tools/build-ffmpeg-linux.sh`. It fails if the tarball is missing or does not match, or if `licenses/ffmpeg.txt` is
  from an older prefix that does not point to it (a prefix built before this change is rebuilt automatically).
- The AppImage is built with [linuxdeploy](https://github.com/linuxdeploy/linuxdeploy) (downloaded once into
  `<dist>/tools/`). It bundles SDL2 and its dependencies (PulseAudio client, libdecor, xkbcommon, X11 extension
  libraries…) and **excludes** `libGLESv2`/`libEGL`/`libGLdispatch`, glibc and the base X11/Wayland libraries, which must
  be the host's. The script fails if a GL/EGL or libc library ends up in the bundle.
- Release binaries link libstdc++/libgcc statically (`-DZW_STATIC_CXX_RUNTIME=ON`), so they only need glibc
  (2.38 or newer when built on Ubuntu 24.04).
- Same rules as `package.ps1`: the script fails if a package contains `*.apk/.obb/.mp4/.bar/.dex`, the game's `.so`
  files or any `.so` outside the bundled `lib/` folder, and it refuses to wipe a staging folder that contains `data/`,
  `saves/` or `zombiewood.json`. Both packages include `readme.txt` (`tools/package/readme-linux.txt`), `README.md`,
  `LINUX.md`, `LICENSE.txt`, `licenses/` and `gamecontrollerdb.txt` (Linux entries, `tools/package/gamecontrollerdb-linux.txt`).

### Platform differences in the code

See the tables at the end of [`LINUX.md`](LINUX.md#how-the-linux-port-differs-internally). In short: most platform code lives
in `src/core/platform.*`, `src/core/paths.cpp`, `src/frontend/platform_{win,linux,mac}.cpp` (interface in `platform.h`) and
`src/frontend/video.cpp` / `video_linux.cpp` (FFmpeg), plus `#ifdef _WIN32` blocks in `core/log.cpp`, `cpu/guest_memory.cpp`,
`cpu/cpu.cpp`, `hle/libc/vfs.cpp`, `hle/libc/zip.cpp`, `frontend/i18n.cpp`, `frontend/settings.cpp` and `frontend/platform.h`. CMake
exposes GLES as the `zw_gles`/`zw_egl` targets (ANGLE on Windows and macOS, system libraries on Linux). macOS also adds
`#ifdef __APPLE__` branches in `core/platform.cpp`, `core/paths.cpp`, `cpu/guest_memory.cpp`, `frontend/i18n.cpp` and
`frontend/settings.cpp`, plus `frontend/video_mac.mm` and `frontend/dialog_mac.mm`; see
[`MACOS.md`](MACOS.md#how-the-macos-port-differs-internally).

## macOS arm64

Requirements, the `mac-debug`/`mac-release` presets, the `Zombiewood.app` bundle, signing, packaging
(`tools/package-macos.sh`) and how it differs internally are in [`MACOS.md`](MACOS.md). In short: Command Line Tools +
CMake + Ninja + pkg-config + vcpkg (`VCPKG_ROOT`), build in `$HOME/zw/build/<preset>`, triplet
`cmake/triplets/arm64-osx.cmake`, ANGLE on Metal, ad hoc signature with the hardened runtime.

## Packaging the release (T10)

```powershell
pwsh tools\package.ps1 -Clean        # configures (win-release preset), builds, runs ctest, stages and zips
pwsh tools\package.ps1 -SkipBuild    # only repackages what is already in the build directory
```

It loads the MSVC environment itself and needs `VCPKG_ROOT`, or `-Preset` with a preset from your `CMakeUserPresets.json`.

Output (by default in `..\zombiewood-build\dist\`, next to the repository): a `Zombiewood-Win64\` folder with `zombiewood.exe`,
`SDL2.dll`, `libEGL.dll`, `libGLESv2.dll`, `z.dll`, the Visual C++ runtime (`msvcp140.dll`, `vcruntime140.dll`,
`vcruntime140_1.dll`), `gamecontrollerdb.txt` (Windows entries only, `tools/package/`), `readme.txt`
(`tools/package/readme.txt`), `README.md`, `LICENSE.txt` and `licenses/`; plus `Zombiewood-Windows-x64-<version>.zip`
(+ `.sha256`). The script fails if the package contains `*.apk/.obb/.so/.mp4/.bar/.dex`, and it refuses to wipe the
staging folder if it contains `data/`, `saves/` or `zombiewood.json`. Parameters: `-DistDir`, `-BuildDir` (default
`..\zombiewood-build\win-release`, also with `-Preset`), `-Preset`, `-Clean`, `-SkipBuild`, `-SkipTests`. `-Clean` does a true from-scratch build (vcpkg + FetchContent clones: ~15-20 min, needs a
network).

The binaries do not contain the paths of the machine that builds them: `CMakeLists.txt` trims `__FILE__`, and the vcpkg
triplet in `cmake/triplets/` does the same for SDL2, ANGLE and zlib, and keeps only the file name of their PDBs.

ANGLE comes from an overlay port in `cmake/ports/angle` (`VCPKG_OVERLAY_PORTS` in the Windows presets): the port of the
pinned baseline (`chromium_7258`, port-version 2) copied unchanged, plus `100-input-layout-key-padding.patch`, which fixes a
crash in ANGLE's D3D11 input-layout cache (see the changelog). Its port-version is 3 so that vcpkg rebuilds it. Files under
`cmake/ports/` must keep LF line endings (`.gitattributes`), or vcpkg fails to apply the patches. If you update the vcpkg
baseline, compare the new official port with this copy and check whether ANGLE already fixed `PackedAttributeLayout`.

QA with real Windows input lives in `tools/qa/` (`qa_phase1…5`) and its results in [`QA.md`](QA.md). Every phase needs `-Qa
<folder>`; phase 1 also needs `-Zip` and `-Apk`, and it **deletes the `-Qa` folder** first (only if it is empty or phase 1
created it).

Since 0.2.2 the exe is a windowed app: Windows never creates a console for it. When started from a terminal it attaches to
that console, so the output of `--install`, `--load-only`, etc. still shows there.

## Publishing a release

1. Date the version in `CHANGELOG.md`, merge into `main`, and build the packages from that commit with the three scripts
   (`tools/package.ps1` on Windows, `tools/package-linux.sh` on Linux, `tools/package-macos.sh` on a Mac).
   Copy the optional `resources/zombiewood.ico` and `resources/zombiewood_cursor.bin` into the checkout you build from
   first (they are not versioned): without them the build still succeeds, but the packages have no app icon and the
   system cursor (CMake prints `Sin icono de la app` / `Sin cursor del juego`; the game logs `el ejecutable no trae cursor
   zombi incrustado`). This happened to the first 0.4.0-test.1 packages.
2. Tag that commit `vX.Y.Z` and create **one** GitHub release with the Windows zip, the AppImage, the tar.gz, the macOS
   zip (`Zombiewood-macOS-arm64-X.Y.Z.zip`), the FFmpeg source `ffmpeg-<ffmpeg version>.tar.xz` written by
   `tools/package-linux.sh` (LGPL source of the libraries bundled on Linux), and their `.sha256` files. The notes explain how to update on each system
   without losing the saved game, and on macOS how to open the app the first time ([`MACOS.md`](MACOS.md#installing-end-users)). Releases have been marked as *pre-release* so far, so GitHub has no "latest" release: link to the
   Releases page instead.
3. The in-game notice (`src/frontend/update_check.cpp`) uses the first release GitHub lists that is not a draft and whose
   tag does not contain `-test`; pre-releases count. Test builds must therefore keep `-test` in their tag.

## Target layout

`zw_core` (log/config/paths/platform), `zw_installer` (T9: APK → data, zlib + a built-in SHA-256), `zw_loader`, `zw_cpu` (+ `zw_cpu_deps` =
dynarmic), `zw_hle_libc`, `zw_hle_gles`, `zw_hle_audio`, `zw_jni`, `zw_frontend` (SDL2 window + GLES context, startup,
GL thread, input; T9: wizard, ImGui menu, Media Foundation videos, save backups; 0.2.0: cursor) and the `zombiewood`
executable. `ctest`: 10 tests, including `installer` (synthetic APKs, does not need the game data) and `frontend_nav`
(the gamepad menu navigation geometry) and `frontend_input` (saved control maps, both in `tests/frontend/`). zlib comes from

vcpkg (declared in `vcpkg.json`, `find_package(ZLIB)`).

Optional embedded resources (not versioned): `resources/zombiewood.ico` (`tools/make_icon.ps1`) and
`resources/zombiewood_cursor.bin` (`tools/make_cursor.ps1`); CMake adds the matching `.rc` only if the file exists.

## Notes

- **Debug outside vcvars**: the `win-debug` exe uses the debug CRT (`msvcp140d.dll`, ...). Run it from a shell with
  vcvars loaded, or add `...\BuildTools\VC\Redist\MSVC\<ver>\debug_nonredist\x64\Microsoft.VC143.DebugCRT` to `PATH`.
  `win-release` does not have this requirement.
- The post-build step also copies `z.dll` (vcpkg's ANGLE imports it even in debug).
- **ANGLE and ETC1** (measured on an RTX 3060 / D3D11): ANGLE 2.1.7258 exposes an `OpenGL ES 3.0` context,
  `GL_OES_compressed_ETC2_*`, `GL_EXT_texture_compression_dxt1`, `GL_ANGLE_texture_compression_dxt5`, but **NOT**
  `GL_OES_compressed_ETC1_RGB8_texture` or `GL_OES_depth_texture`. ETC2 RGB8 decodes ETC1 blocks identically, so T5 can
  map `GL_ETC1_RGB8_OES` to `GL_COMPRESSED_RGB8_ETC2` (or decompress on the CPU).
