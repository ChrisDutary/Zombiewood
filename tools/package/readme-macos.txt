ZOMBIEWOOD for macOS on Apple Silicon (native port) - version @VERSION@
=====================================================================

This package does NOT include the game. You need your own legitimate copy of
Zombiewood 1.5.3 (Android APK by Gameloft/TechJ5, package
techj5gameszombiew153). Zombiewood runs by loading the files from that APK;
none of its code or data is redistributed here. (The program embeds an icon
derived from the game's art and a third-party mouse cursor.)

REQUIREMENTS
- A Mac with Apple Silicon (M1 or newer) and macOS 13.3 or newer.
  Intel Macs are not supported.
- Your APK (the "big" one with archiveObbCache, or the APK + the main/patch OBBs).

INSTALLATION
1. Unzip Zombiewood-macOS-arm64-@VERSION@.zip and drag Zombiewood.app to
   Applications (or any folder).
2. The app is signed "ad hoc", not by an identified Apple developer, so the
   first time macOS refuses to open it ("Apple could not verify..."). Either:
   - double-click it once, then open System Settings > Privacy & Security,
     scroll down and click "Open Anyway" next to Zombiewood, and confirm; or
   - on macOS 13 and 14 you can instead Control-click (right-click) the app,
     choose Open, and confirm (macOS 15 no longer offers this); or
   - in Terminal: xattr -dr com.apple.quarantine /Applications/Zombiewood.app
   After that it opens normally with a double click.
3. Since there is no data yet, a wizard appears: "Choose APK... (Enter)"
   ("Elegir APK" in Spanish) -> select your APK. It takes a few seconds.
4. "Play (Enter)" ("Jugar").
Everything that gets created (data/, saves/, saves_backup/, logs/,
zombiewood.json) goes to ~/Library/Application Support/Zombiewood (set
ZOMBIEWOOD_HOME to use another folder). To remove the game, delete the app and
that folder.

Headless install (Terminal):
  /Applications/Zombiewood.app/Contents/MacOS/Zombiewood --install=/path/to/your.apk --install-only

UPDATING
Replace Zombiewood.app with the new one. Your saves, data and settings live in
~/Library/Application Support/Zombiewood and are not touched. You may need to
allow the new app once more (step 2).

DEFAULT CONTROLS
  Move: W A S D             Aim/shoot: arrow keys, or right click
  Medkit: E   Weapon: Q   Pause: P   Accept (>>): Space
  Back: Esc   Game menu: Tab   Port menu: F1
  Screenshot: F12   Fullscreen: F11 or Alt+Enter
  Gamepad: sticks, A/B/X/Y, RB, Start, Back (remappable in F1 > Controls)

KNOWN LIMITS ON macOS
- Not notarized by Apple (see step 2).
- Gamepads are untested on macOS so far.
- If something fails, check logs/zombiewood.log (and logs/crash-*.txt) in
  ~/Library/Application Support/Zombiewood.

Full documentation, configuration and licenses: README.md, MACOS.md,
LICENSE.txt and Zombiewood.app/Contents/Resources/licenses/.
The port menu is in English and Spanish: F1 > Graphics > Menu language.
