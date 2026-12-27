# Zombiewood for Windows, Linux and macOS (native port)

**English** · [Español](README.es.md)

A runtime that lets you play **Zombiewood 1.5.3** (an Android game by Gameloft) natively on Windows 10/11 x64, on
Linux x86_64 and on macOS with Apple Silicon. This project is **only the execution environment**. It loads the game's own native library (`libZombieWood.so`, 32-bit ARM)
with a custom ELF loader, runs it through a JIT recompiler (dynarmic) and replaces Android with Windows: bionic
libc/pthread, OpenGL ES 2 (ANGLE on Direct3D 11), audio (SDL2), JNI, video (Media Foundation) and input (keyboard,
mouse, gamepad → virtual touches on the HUD). The Linux build is the same runtime with the system's OpenGL ES (Mesa) instead
of ANGLE and FFmpeg for the videos; see [`docs/LINUX.md`](docs/LINUX.md). The macOS build uses ANGLE on Metal and
AVFoundation for the videos; see [`docs/MACOS.md`](docs/MACOS.md).

> ## ⚠️ The game is not included
> This repository and the download packages **contain no Zombiewood game data** (no code, levels, sounds, videos or
> other files from the APK). The one exception to "nothing from the game" is the program's icon: the published
> executables embed an **icon derived from the game's art**, and also a **mouse cursor made by a third party**. Neither
> image is in this repository (see [below](#application-icon-optional)). Every user must provide **their own legitimate
> copy** of the game; the built-in installer extracts what it needs from your APK. Game files (`*.apk`, `*.obb`, `*.so`,
> `data/`) are excluded in `.gitignore`, and the packaging script refuses to build a zip that contains them.

Status: playable, at 60 fps on Windows (tutorial, movie menu and scene 1 "Body Count" fully completed, with saving and
loading; see [`docs/QA.md`](docs/QA.md) for what has and has not been tested). With 0.3.0, scene 4 was entered and
played briefly but not completed; beyond the first scene, no full scene has a recorded test. A physical gamepad
(DualSense over USB) worked on Windows with 0.2.2; none has been tested with 0.3.0 or on Linux. On Linux it has only
been run under WSL2, where about 20 fps were seen on screen; a native Linux desktop is untested. On macOS (Apple M4 Pro,
macOS 15.8) the owner played a build from source with the window visible, and then opened the packaged, signed `.app`
with a double click: both worked. No gamepad, audio check by ear or full scene is recorded on macOS. Offline only:
Gameloft's servers no longer exist, so the online store, TapJoy, etc. do not work.

> Since 0.3.0 the port menu (F1) is available in **English and Spanish** and follows your system language
> (change it in *Graphics → Menu language*). Older versions only had Spanish menus; some names below still show
> the Spanish label in parentheses for those versions.

## Downloads

From the repository's **Releases** section ([all versions](https://github.com/ChrisDutary/Zombiewood/releases)).
Every file has a `.sha256` next to it.

| System | File | Notes |
|---|---|---|
| **Windows** 10/11 x64 | `Zombiewood-Windows-x64-<version>.zip` | extract and run `zombiewood.exe`; see [Installation](#installation) |
| **Linux** x86_64 (glibc 2.38+) | `Zombiewood-Linux-x86_64-<version>.AppImage` | one file: `chmod +x` and run; data in `~/.local/share/zombiewood`; see [Installation on Linux](#installation-on-linux) |
| **Linux** x86_64 (glibc 2.38+) | `Zombiewood-Linux-x86_64-<version>.tar.gz` | portable folder: data next to the `zombiewood` binary |
| **macOS** 13.3+ on Apple Silicon | `Zombiewood-macOS-arm64-<version>.zip` | `Zombiewood.app`; data in `~/Library/Application Support/Zombiewood`; see [Installation on macOS](#installation-on-macos) |

None of them contains the game: you always need your own APK.

## Requirements

Windows (for Linux see [`docs/LINUX.md`](docs/LINUX.md), for macOS [`docs/MACOS.md`](docs/MACOS.md)):

- Windows 10 or 11, 64-bit.
- A GPU with Direct3D 11 (the default backend); desktop OpenGL as an alternative.
- For videos: Windows Media Foundation (built into Windows; on **N/KN** editions install the *Media Feature Pack*,
  otherwise videos are skipped).
- Your copy of the game, version **1.5.3** (package `techj5gameszombiew153`):
  - the large APK (≈306 MB, with the OBBs inside at `assets/archiveObbCache.zip.001…`), **or**
  - the original APK + `main.1501.….obb` and `patch.15325.….obb`.
  Other versions may not work (the installer warns you if the SHA-256 hashes do not match).
- ~1 GB of free disk space for the installed data.

## Installation

1. Download `Zombiewood-Windows-x64-<version>.zip` from the repository's **Releases** section
   ([all versions](https://github.com/ChrisDutary/Zombiewood/releases)) and extract it into a folder you can
   write to (e.g. `C:\Games\Zombiewood`; **not** `Program Files`, and not inside the zip). It contains `zombiewood.exe`,
   `SDL2.dll`, `libEGL.dll`, `libGLESv2.dll`, `z.dll`, the Visual C++ runtime (`msvcp140.dll`, `vcruntime140.dll`,
   `vcruntime140_1.dll`), `gamecontrollerdb.txt`, `readme.txt`, `LICENSE.txt` and `licenses/`.
   Optional: check the SHA-256 published next to the zip (`Get-FileHash .\Zombiewood-Windows-x64-<version>.zip`).
2. Run `zombiewood.exe`. The exe is not signed: if Windows SmartScreen shows *"Windows protected your PC"*, click
   **More info → Run anyway**. Since there is no data yet, the first-run wizard appears inside the window.
3. **Elegir APK… / Choose APK… (Enter)** → select your APK. It is streamed into `data/` (a few seconds on an SSD), the
   SHA-256 hashes are verified and `zombiewood.json` is written.
4. **Jugar / Play (Enter)**. You will see the logo, the intro (any key skips it) and the game.

Everything the port generates lives next to the exe (or in `ZOMBIEWOOD_HOME` if you set that environment variable):
`data/`, `saves/`, `saves_backup/`, `logs/`, `screens/`, `zombiewood.json`. To uninstall, delete the folder.

Headless: `zombiewood --install=<apk> [--obb=<main.obb> --obb=<patch.obb>] [--install-only]`; `--reinstall` reopens the wizard.

### Installation on Linux

```sh
chmod +x Zombiewood-Linux-x86_64-<version>.AppImage
./Zombiewood-Linux-x86_64-<version>.AppImage
```

or, for the portable folder, `tar xzf Zombiewood-Linux-x86_64-<version>.tar.gz && ./Zombiewood-Linux-x86_64/zombiewood`.
The same wizard appears: **Elegir APK… / Choose APK… (Enter)** opens a `zenity`/`kdialog` file dialog (without them, type
or paste the APK path into the text field), then **Jugar / Play (Enter)**. `--install=<apk> --install-only` works too.

- **Data folder:** the AppImage keeps `data/`, `saves/`, `logs/`, `zombiewood.json`… in `~/.local/share/zombiewood`
  (`$XDG_DATA_HOME/zombiewood`); the tar.gz keeps them next to the binary. `ZOMBIEWOOD_HOME` overrides both.
- **Requirements:** glibc 2.38+ (Ubuntu 24.04, Fedora 39, Debian 13…), X11 or Wayland, OpenGL ES 3.0 (Mesa or the vendor
  driver). SDL2 is bundled; the OpenGL ES/EGL libraries are the system's.
- **Videos** (logo, intro, "movie complete") play with a bundled FFmpeg (LGPL); any key, click or gamepad button skips them.
- **Known limits:** there is no *Backend* option (it is Windows-only); tested only under WSL2 (about 20 fps on screen
  there, videos included); physical gamepads and Steam Deck are untested.
  Saves are compatible with the Windows version (copy `saves/`).

Full guide, troubleshooting (FUSE, software rendering, WSL2) and details: [`docs/LINUX.md`](docs/LINUX.md).

### Installation on macOS

1. Unzip `Zombiewood-macOS-arm64-<version>.zip` and drag `Zombiewood.app` to *Applications* (or any folder). It needs a
   Mac with Apple Silicon (M1 or newer) and macOS 13.3 or newer.
2. **First launch:** the app is signed *ad hoc* and not notarized by Apple (that needs a paid developer account), so macOS
   refuses to open it the first time. Double-click it once, then go to **System Settings → Privacy & Security** and click
   **Open Anyway** next to Zombiewood. On macOS 13 and 14 you can instead Control-click the app → **Open**. Or, in
   Terminal: `xattr -dr com.apple.quarantine /Applications/Zombiewood.app`. After that it opens with a double click.
3. The same wizard appears: **Choose APK… (Enter)** opens the macOS file dialog, then **Play (Enter)**.

- **Data folder:** `~/Library/Application Support/Zombiewood` (`data/`, `saves/`, `logs/`, `zombiewood.json`…);
  `ZOMBIEWOOD_HOME` overrides it. Saves are compatible with Windows and Linux (copy `saves/`).
- **Headless:** `/Applications/Zombiewood.app/Contents/MacOS/Zombiewood --install=<apk> --install-only`.
- **Known limits:** gamepads are untested on macOS; there is no *Backend* option (ANGLE always uses Metal).

Full guide and details: [`docs/MACOS.md`](docs/MACOS.md).

### Updating without losing your progress

Close the game and copy the **contents** of the new zip's `Zombiewood-Win64` folder over your game folder (*Replace the
files in the destination*). The zip only contains the program: `saves/`, `data/` and `zombiewood.json` are never touched.

On Linux, replace the AppImage with the new one (its data lives in `~/.local/share/zombiewood`), or copy the contents of
the new tar.gz's `Zombiewood-Linux-x86_64` folder over yours.

On macOS, replace `Zombiewood.app` with the new one (its data lives in `~/Library/Application Support/Zombiewood`); you
may have to allow it once more as in step 2 of [Installation on macOS](#installation-on-macos).

### Moving your save to another PC

Install the port and your APK on the new PC, launch it once, close it, and copy the contents of your old `saves/` folder
into the new one. Saves are not tied to the machine.

## Default controls

The game only understands touches and the Android BACK/MENU keys; the port translates keyboard and gamepad input into
virtual touches.

| Action | Keyboard / mouse | Gamepad |
|---|---|---|
| Tap (menus, buttons) | left click | — |
| Move | `W A S D` | left stick |
| Aim and shoot | arrow keys, or hold right click | right stick |
| Medkit / weapon / pause / accept | `E` · `Q` · `P` · `Space` | `Y` · `LB` (`L1`) · `Start` · `A` |
| Reload (in a scene) | `R` | `RB` (`R1`) |
| Power-ups in a scene: top left · bottom left · right | `1` · `2` · `3` | `X` · `B` · `A` |
| Store in a scene (bottom centre) | — | `Back` (`Select`, `Create` on PlayStation) |
| Back / game menu | `Esc` · `Tab` | `Back`/`B` (in menus) · `Guide` |
| Port menu · screenshot · fullscreen | `F1` · `F12` · `F11` / `Alt+Enter` | — |
| Game menus: choose · press | — | D-pad or left stick · `A` |

Everything can be remapped from **F1 → Controles (Controls)** (*Cambiar* / Change, then press a key or button; *+* adds
a second binding). `gamecontrollerdb.txt` includes SDL mappings for Windows gamepads; you can add your own.

**Gamepads (0.2.2+):** the *Mando* (Gamepad) section of F1 → Controles shows the connected controller, a live tester and
PlayStation button names. Use **Asistente: mapear con el mando** (gamepad mapping wizard) to assign each action by
pressing it on the controller, and *Intercambiar sticks* to swap which stick moves and which aims. If the controller is
listed but nothing reacts, close Steam/DS4Windows (they can take exclusive control of PlayStation pads) or set
*Driver de mandos* to *Compatibilidad* and restart.

**Navigating the menus with the gamepad (since 0.4.1):** in every menu of the game (also the pause menu, revive, the
results after a scene and the offers after them), the D-pad or the left stick moves the selection between the game's
buttons (the selected one gets darker), `A` (Cross) presses the highlighted button and `B` (Circle) goes back. Long
lists (shop pages, movies) scroll when you reach their edge, left and right move the volume sliders, and `L1`/`R1` (`LB`/`RB`) switch the
shop sections and the Settings pages. The highlight and a small legend only appear while you are using the gamepad
(the first press shows them); with the mouse or keyboard nothing changes, and inside a scene the controls are the same
as before. The first highlighted button is never a buy, unlock, confirm or quit button when there are others. Turn it
off, or remap its buttons (the *Menús / Menus* rows), in **F1 → Controles (Controls)**; key
`menu_nav`. The selected button itself gets darker, as when it is pressed; the port draws no box or line around it.

**Playing a scene with the gamepad (since 0.4.2):** `X`, `B` and `A` use the power-up icons (top left, bottom left,
right), `Back` (Create on a DualSense, Share on a DualShock 4: the small one left of
the touchpad) opens the scene's store and `RB`/`R1` reloads the weapon (`R` on the keyboard, which no longer
switches weapon: that is `Q`/`LB`/`L1`). They only act while you are playing; in the menus and the pause menu `A` and `B`
keep pressing and going back, and `Start` pauses. A button whose icon is not on screen does nothing and
shows no hint (the first scenes have no store, and the weapon hint only shows if you carry more than one), and `A` no longer
touches the aim stick (the character used to shoot downwards). A power-up that costs dollars is bought just as with a
tap. An older `zombiewood.json` gets the new rows automatically; if you had already given one of their keys or buttons
to something else, that row is left empty so your choice is kept.


## Configuration

The **F1** menu (Zombiewood · Gráficos/Graphics · Audio · Controles/Controls · Carpetas/Folders · Ayuda/Help) saves
instantly to `zombiewood.json`: graphics backend (Windows only: D3D11 / OpenGL; requires a restart), internal resolution, filtering,
VSync, FPS limit, fullscreen, volumes, skip videos, language (en, fr, de, es, it, pt, ja, ko, zh, ru; on restart),
gamepad dead zone, backups, and the **zombie cursor** (on/off and size 32/48/64/96 px; keys `cursor` and
`cursor_size`). Since 0.3.0 also: **menu language**, **on-screen touch sticks** (automatic / always show / always
hide), **button hints** next to the HUD and the **new version notice** (*Help → About*; on Linux it needs `curl` or
`wget`). Since 0.4.0, **Hide online features** (*Graphics*, on by default, key `hide_online`) removes the buttons that
need Gameloft's servers: Gameloft LIVE and the green Gameloft logo in the main menu and the Daily Jackpot, the Connect page and the Support
and Privacy Policy buttons in the settings, and Gameloft LIVE and Customer Support in the pause menu. MULTIPLAYER stays
and shows a "Coming soon" notice in the game's own window ("Próximamente" when the game is in Spanish); a click,
`Esc` or `B` closes it. Turning the option off brings the original buttons back. The game files are not changed. The
full reference of keys, environment variables and command-line options is in [`docs/BUILD.md`](docs/BUILD.md).

Saves are stored in `saves/`, and the port makes automatic copies in `saves_backup/` (at startup and every time the game
overwrites a save). The game saves at the end of each scene, in the shop and on its own exit dialog; when you close the
port from the menus it also saves what you did there (for example the Daily Pot spin and its prize). Quitting in the
middle of a scene does not keep that scene's progress, as in the original game. The Daily Pot follows your computer's
clock: come back between 24 and 48 hours after your last spin to move to the next day.

## Troubleshooting

| Symptom | What to do |
|---|---|
| Black window / graphics glitch | Windows: F1 → Gráficos (Graphics) → Backend = `gl` and restart (or `"backend": "gl"` in `zombiewood.json`). Linux: see [`docs/LINUX.md`](docs/LINUX.md#troubleshooting). |
| Missing DLLs (`VCRUNTIME`, `MSVCP140`) | They ship in the zip; make sure you extracted every file. Otherwise install the *Microsoft Visual C++ Redistributable 2015-2022 x64*. |
| No videos / logo | Windows N: install the *Media Feature Pack*; or set `"skip_videos": true`. |
| The installer warns about a different SHA-256 | Your APK/OBB is not the original 1.5.3; it may misbehave. |
| Stuttering | Disable VSync / try another backend; `fps_limit` 0 = unlimited. Check `logs/zombiewood.log`. |
| Choppy or crackling audio | F1 → Audio → *Latencia de audio* (audio latency) = *Segura* (safe) and restart (`"audio_latency": "safe"`). |
| The gamepad does not respond | Open F1 → Controles → *Mando*: if the tester does not react, close Steam/DS4Windows or set the driver to *Compatibilidad* and restart; then use the mapping wizard. |
| "Sending TapJoy request… / Response not valid" messages in the log | Normal without a network; they are summarized automatically. |

If something fails, attach `logs/zombiewood.log` (and any `logs/crash-*.dmp` file, `crash-*.txt` on Linux: since 0.2.2 the
port writes one when it closes unexpectedly). `ZW_TRACE_INPUT=1` traces input.

### My antivirus deletes or blocks `zombiewood.exe`

The exe is not digitally signed and, to run the game's ARM code, it generates machine code at runtime (a JIT). Some
antivirus heuristics (Panda, Microsoft Defender, …) flag that pattern and quarantine the file: a **false positive**.

1. Verify the download: `Get-FileHash .\Zombiewood-Windows-x64-<version>.zip` must match the SHA-256 published with the release.
2. Restore the file from the antivirus' **quarantine** (Panda: *Antivirus → Quarantine*; Defender: *Windows Security →
   Virus & threat protection → Protection history*).
3. Add **your game folder** to the antivirus **exclusions**, so future updates are not removed either.
4. If Windows SmartScreen appears: *More info → Run anyway*.

On school/work computers, do not bypass the administrator's policies; use your own PC.

## Testing it on your PC and reporting results

All the tests in [`docs/QA.md`](docs/QA.md) were done on one PC (Windows 11, NVIDIA RTX 3060; the Linux build on the
same PC, under WSL2; the macOS build on a Mac with an Apple M4 Pro). On an i5-7300 laptop with Intel HD 620 graphics (Windows 10) the game closed about 40 seconds into a
match; that was a bug in ANGLE, fixed in 0.3.1 (see the [changelog](CHANGELOG.md)). If you try it on yours, please report it by opening an
[*issue*](https://github.com/ChrisDutary/Zombiewood/issues) in the repository with:

1. System (Windows version/edition or Linux distribution and desktop), CPU and GPU (Windows: `dxdiag` → Display tab;
   Linux: the `GL_RENDERER` line of the log).
2. How far you got: wizard / APK installation / logo / intro / menu / gameplay, and the FPS (F1 → top bar).
3. Can you hear the audio? Do the videos play? Did you try a gamepad (which one)?
4. If it fails or closes: attach `logs\zombiewood.log` (next to the exe) and, if possible, a screenshot (F12 → `screens\` folder).

Quick fix if it does not start on Windows: in `zombiewood.json` change `"backend": "d3d11"` to `"gl"` and open it again.

## Building from source

See [`docs/BUILD.md`](docs/BUILD.md) (Windows: VS 2022 Build Tools + vcpkg + `win-release` preset; Linux: GCC 13+ and
distro packages + `linux-release` preset; macOS: Command Line Tools + vcpkg + `mac-release` preset, see
[`docs/MACOS.md`](docs/MACOS.md)). To build the packages:

```powershell
pwsh tools\package.ps1 -Clean      # configures, builds, tests and creates Zombiewood-Windows-x64-<version>.zip (+ .sha256)
```

```sh
tools/package-linux.sh --clean     # same on Linux: Zombiewood-Linux-x86_64-<version>.AppImage and .tar.gz (+ .sha256)
tools/package-macos.sh --clean     # same on macOS: signed Zombiewood.app in Zombiewood-macOS-arm64-<version>.zip (+ .sha256)
```

By default the Windows zip is written to `..\zombiewood-build\dist\` (next to the repository folder, not inside it) and the
Linux and macOS packages to `~/zw/dist/`; change it with `-DistDir` / `--dist-dir`.

Technical documentation: [`docs/PLAN.md`](docs/PLAN.md), [`docs/ANALYSIS.md`](docs/ANALYSIS.md) (APK analysis),
[`docs/CONTRACTS.md`](docs/CONTRACTS.md) (interfaces between modules), [`docs/QA.md`](docs/QA.md).

### Application icon (optional)

The icon is not versioned (it is derived from the game's art), but the published packages embed it. To embed one in
`zombiewood.exe`, generate the `.ico` from your image before building:

```powershell
pwsh tools/make_icon.ps1 -Source C:\path\to\your\icon.jpg   # writes resources/zombiewood.ico
```

CMake detects it and uses it as the exe icon (desktop, Explorer, taskbar and window). The Linux build embeds the same
file (window icon, AppImage icon); the scripts that generate it are PowerShell, so create it on Windows or with `pwsh`.

### Game cursor (optional)

Like the icon, the cursor (third-party art) is not versioned, but the published packages embed it. To embed one,
generate the resource from a PNG with transparency (it uses the figure in the left half of the image; `-Whole` uses the
whole image):

```powershell
pwsh tools/make_cursor.ps1 -Source C:\path\to\cursor.png   # writes resources/zombiewood_cursor.bin
```

Without it, the game uses the normal system cursor (Windows, Linux and macOS alike).

## Changelog

Every version and improvement is listed in [`CHANGELOG.md`](CHANGELOG.md). Downloads are in the repository's *Releases* section.

## Credits and third-party licenses

This repository's own code is the runtime (loader, HLE, frontend). It uses, unmodified except where noted:

| Component | Used for | License |
|---|---|---|
| [SDL2](https://libsdl.org) | window, input, gamepads, audio | zlib |
| [ANGLE](https://chromium.googlesource.com/angle/angle) (vcpkg; Windows only) | OpenGL ES 2/3 on Direct3D 11 / OpenGL | 3-clause BSD |
| [dynarmic](https://github.com/azahar-emu/dynarmic) (Azahar fork, commit `a466015`; local *shadow space* patch in the Windows exception handler) and its externals (mcl, xbyak, Zydis/Zycore, fmt, robin-map, biscuit, oaknut) | ARM32 → x64 JIT recompiler | 0BSD (dynarmic); MIT/BSD for the externals |
| [Dear ImGui](https://github.com/ocornut/imgui) v1.91.9 | F1 menu and wizard | MIT |
| [zlib](https://zlib.net) | APK decompression | zlib |
| [nlohmann/json](https://github.com/nlohmann/json) | configuration | MIT |
| [Boost](https://www.boost.org) (ICL, Variant; headers) | dynarmic dependency | Boost Software License |
| [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB) | gamepad mappings (`gamecontrollerdb.txt`) | zlib |
| Windows Media Foundation | H.264/AAC videos (Windows) | system component |
| [FFmpeg](https://ffmpeg.org) 7.1.6 (libavformat, libavcodec, libavutil, libswscale, libswresample; minimal build by `tools/build-ffmpeg-linux.sh`, dynamically linked; Linux only) | H.264/AAC videos (Linux) | LGPL 2.1 or later |
| [linuxdeploy](https://github.com/linuxdeploy/linuxdeploy) | builds the AppImage (packaging tool, not shipped code) | MIT |

The full license texts ship in `licenses/` inside each package (the Linux ones also carry the licenses of the bundled
SDL2 dependencies, and `licenses/ffmpeg.txt` says how FFmpeg was built; its exact source, `ffmpeg-<version>.tar.xz`, is attached to every
release). *Zombiewood* is the property of its respective owners
(Gameloft / TechJ5 Games); this project is not affiliated with them, does not redistribute the game's code or data and
requires a legitimate copy.

## Legal

- **Project license:** this repository's own code and documentation (runtime, tools and docs) are released under the
  [MIT license](LICENSE) — © 2026 ChrisDutary. You may use, modify and redistribute them as long as you keep the
  copyright notice; they are provided "as is", **without warranty of any kind**.
- **The game is not part of the project:** *Zombiewood*, its name, logos, graphics, sounds, videos, code and data are
  the property of Gameloft and their respective owners. This repository and its downloads **do not include** the game's
  code or data (the published executables do embed an icon derived from its art, see below); every user must provide
  their own legitimate copy. The MIT license does **not** apply to that content.
- **No affiliation:** this is an independent, non-profit project, not related to or endorsed by Gameloft. All
  trademarks belong to their owners.
- **Third-party art:** the icon (derived from the game's art) and the cursor embedded in the published executables
  belong to their authors and are not covered by the MIT license; this repository does not include them. The libraries
  used keep their own licenses (see the table above and `licenses/`).
- If you hold any rights and want something removed, open an *issue* in the repository and it will be handled.
