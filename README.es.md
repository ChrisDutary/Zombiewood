# Zombiewood para Windows, Linux y macOS (port nativo)

[English](README.md) · **Español**

Runtime para jugar **Zombiewood 1.5.3** (juego de Android, de Gameloft) de forma nativa en Windows 10/11 x64, en Linux x86_64 y en macOS con Apple Silicon; este proyecto es **solo el entorno de ejecución**. Carga la biblioteca nativa del propio
juego (`libZombieWood.so`, ARM de 32 bits) con un cargador ELF propio, la ejecuta con un recompilador JIT (dynarmic) y
sustituye Android por Windows: libc/pthread de bionic, OpenGL ES 2 (ANGLE sobre Direct3D 11), audio (SDL2), JNI, vídeo
(Media Foundation) y entrada (teclado, ratón, mando → toques virtuales sobre el HUD). La versión de Linux es el mismo
runtime con el OpenGL ES del sistema (Mesa) en lugar de ANGLE y FFmpeg para los vídeos; ver [`docs/LINUX.md`](docs/LINUX.md).
La versión de macOS usa ANGLE sobre Metal y AVFoundation para los vídeos; ver [`docs/MACOS.md`](docs/MACOS.md).

> ## ⚠️ No incluye el juego
> Este repositorio y los paquetes de descarga **no contienen datos del juego Zombiewood** (ni código, ni niveles, ni
> sonidos, ni vídeos, ni otros archivos del APK). La única excepción a "nada del juego" es el icono del programa: los
> ejecutables publicados llevan incrustado un **icono derivado del arte del juego**, y también un **cursor de ratón
> hecho por un tercero**. Ninguna de las dos imágenes está en este repositorio (ver [más
> abajo](#icono-de-la-aplicación-opcional)). Cada usuario debe aportar **su propia copia legítima** del juego; el
> instalador integrado extrae lo necesario de tu APK. Los archivos del juego (`*.apk`, `*.obb`, `*.so`, `data/`) están
> excluidos en `.gitignore` y el script de empaquetado se niega a generar un zip que los contenga.

Estado: jugable, a 60 fps en Windows (tutorial, menú de películas y la escena 1 "Body Count" completa, con guardado y
carga; ver [`docs/QA.md`](docs/QA.md) para lo probado y lo no probado). Con la 0.3.0 se entró en la escena 4 y se jugó
un momento, sin completarla; más allá de la primera, no hay registro de ninguna escena probada entera. Un mando físico
(DualSense por USB) funcionó en Windows con la 0.2.2; ninguno se ha probado con la 0.3.0 ni en Linux. En Linux solo se
ha ejecutado bajo WSL2, donde se vieron unos 20 fps en pantalla; un escritorio Linux nativo está sin probar. En macOS
(Apple M4 Pro, macOS 15.8) el dueño jugó una build compilada desde el código con la ventana visible y luego abrió con
doble clic el `.app` empaquetado y firmado: ambos funcionaron. En macOS no hay registro de mando, audio comprobado de
oído ni escena completa. Sin
conexión: los servidores de Gameloft ya no existen, así que tienda online, TapJoy, etc. no funcionan.

> Desde la 0.3.0 el menú del port (F1) y el asistente están en **español e inglés** y siguen el idioma del sistema (se
> cambia en *Gráficos → Idioma del menú*).

## Descargas

En la sección **Releases** del repositorio ([todas las versiones](https://github.com/ChrisDutary/Zombiewood/releases)).
Cada archivo tiene su `.sha256` al lado.

| Sistema | Archivo | Notas |
|---|---|---|
| **Windows** 10/11 x64 | `Zombiewood-Windows-x64-<versión>.zip` | descomprime y ejecuta `zombiewood.exe`; ver [Instalación](#instalación) |
| **Linux** x86_64 (glibc 2.38+) | `Zombiewood-Linux-x86_64-<versión>.AppImage` | un solo archivo: `chmod +x` y ejecutar; datos en `~/.local/share/zombiewood`; ver [Instalación en Linux](#instalación-en-linux) |
| **Linux** x86_64 (glibc 2.38+) | `Zombiewood-Linux-x86_64-<versión>.tar.gz` | carpeta portable: los datos quedan junto al binario `zombiewood` |
| **macOS** 13.3+ con Apple Silicon | `Zombiewood-macOS-arm64-<versión>.zip` | `Zombiewood.app`; datos en `~/Library/Application Support/Zombiewood`; ver [Instalación en macOS](#instalación-en-macos) |

Ninguno incluye el juego: siempre necesitas tu propio APK.

## Requisitos

Windows (para Linux ver [`docs/LINUX.md`](docs/LINUX.md), para macOS [`docs/MACOS.md`](docs/MACOS.md)):

- Windows 10 u 11 de 64 bits.
- GPU con Direct3D 11 (el backend por defecto); alternativamente OpenGL de escritorio.
- Para los vídeos: Windows Media Foundation (incluido en Windows; en ediciones **N/KN** instala el *Media Feature Pack*, si
  no, los vídeos se saltan).
- Tu copia del juego, versión **1.5.3** (paquete `techj5gameszombiew153`):
  - el APK grande (≈306 MB, trae los OBB dentro en `assets/archiveObbCache.zip.001…`), **o**
  - el APK original + `main.1501.….obb` y `patch.15325.….obb`.
  Otras versiones pueden no funcionar (el instalador avisa si los SHA-256 no coinciden).
- ~1 GB libre en disco para los datos instalados.

## Instalación

1. Descarga `Zombiewood-Windows-x64-<versión>.zip` desde la sección **Releases** del repositorio
   ([todas las versiones](https://github.com/ChrisDutary/Zombiewood/releases)) y descomprímelo
   en una carpeta con permiso de escritura (p. ej. `C:\Juegos\Zombiewood`, **no** en `Archivos de programa` ni dentro del
   zip). Contiene `zombiewood.exe`, `SDL2.dll`, `libEGL.dll`, `libGLESv2.dll`, `z.dll`, el runtime de Visual C++
   (`msvcp140.dll`, `vcruntime140.dll`, `vcruntime140_1.dll`), `gamecontrollerdb.txt`, `readme.txt`, `LICENSE.txt` y `licenses/`.
   Opcional: comprueba el SHA-256 publicado junto al zip (`Get-FileHash .\Zombiewood-Windows-x64-<versión>.zip`).
2. Ejecuta `zombiewood.exe`. El exe no está firmado: si Windows SmartScreen muestra *"Windows protegió tu PC"*, pulsa
   **Más información → Ejecutar de todas formas**. Como aún no hay datos, aparece el asistente de primer arranque dentro de la ventana.
3. **Elegir APK… (Enter)** → selecciona tu APK. Se extrae en streaming a `data/` (unos segundos en un SSD), se verifican los
   SHA-256 y se escribe `zombiewood.json`.
4. **Jugar (Enter)**. Verás el logo, la intro (cualquier tecla la salta) y el juego.

Todo lo que genera el port queda junto al exe (o en `ZOMBIEWOOD_HOME` si defines esa variable de entorno): `data/`, `saves/`,
`saves_backup/`, `logs/`, `screens/`, `zombiewood.json`. Para desinstalar, borra la carpeta.

Sin interfaz: `zombiewood --install=<apk> [--obb=<main.obb> --obb=<patch.obb>] [--install-only]`; `--reinstall` reabre el asistente.

### Instalación en Linux

```sh
chmod +x Zombiewood-Linux-x86_64-<versión>.AppImage
./Zombiewood-Linux-x86_64-<versión>.AppImage
```

o, para la carpeta portable, `tar xzf Zombiewood-Linux-x86_64-<versión>.tar.gz && ./Zombiewood-Linux-x86_64/zombiewood`.
Aparece el mismo asistente: **Elegir APK… (Enter)** abre un diálogo de archivos de `zenity`/`kdialog` (si no están
instalados, escribe o pega la ruta del APK en el campo de texto) y luego **Jugar (Enter)**. También funciona
`--install=<apk> --install-only`.

- **Carpeta de datos:** el AppImage guarda `data/`, `saves/`, `logs/`, `zombiewood.json`… en `~/.local/share/zombiewood`
  (`$XDG_DATA_HOME/zombiewood`); el tar.gz los deja junto al binario. `ZOMBIEWOOD_HOME` tiene prioridad sobre ambos.
- **Requisitos:** glibc 2.38 o superior (Ubuntu 24.04, Fedora 39, Debian 13…), X11 o Wayland, OpenGL ES 3.0 (Mesa o el
  driver del fabricante). SDL2 va incluido; las bibliotecas OpenGL ES/EGL son las del sistema.
- **Vídeos** (logo, intro, "movie complete"): se reproducen con un FFmpeg incluido (LGPL); cualquier tecla, clic o botón
  del mando los salta.
- **Límites conocidos:** no hay opción *Backend* (es solo de Windows); probado solo bajo WSL2 (allí, unos 20 fps en
  pantalla, también en los vídeos); mandos físicos y Steam Deck sin probar. Las
  partidas son compatibles con la versión de Windows (copia `saves/`).

Guía completa, solución de problemas (FUSE, renderizado por software, WSL2) y detalles (en inglés):
[`docs/LINUX.md`](docs/LINUX.md).

### Instalación en macOS

1. Descomprime `Zombiewood-macOS-arm64-<versión>.zip` y arrastra `Zombiewood.app` a *Aplicaciones* (o a cualquier
   carpeta). Necesita un Mac con Apple Silicon (M1 o posterior) y macOS 13.3 o superior.
2. **Primera vez:** la app está firmada *ad hoc* y Apple no la ha notarizado (hace falta una cuenta de desarrollador de
   pago), así que macOS se niega a abrirla la primera vez. Haz doble clic una vez, ve a **Ajustes del Sistema →
   Privacidad y seguridad** y pulsa **Abrir igualmente** junto a Zombiewood. En macOS 13 y 14 también puedes hacer
   Control-clic en la app → **Abrir**. O, en Terminal: `xattr -dr com.apple.quarantine /Applications/Zombiewood.app`.
   Después se abre con doble clic.
3. Aparece el mismo asistente: **Elegir APK… (Enter)** abre el diálogo de archivos de macOS y luego **Jugar (Enter)**.

- **Carpeta de datos:** `~/Library/Application Support/Zombiewood` (`data/`, `saves/`, `logs/`, `zombiewood.json`…);
  `ZOMBIEWOOD_HOME` tiene prioridad. Las partidas son compatibles con Windows y Linux (copia `saves/`).
- **Sin ventana:** `/Applications/Zombiewood.app/Contents/MacOS/Zombiewood --install=<apk> --install-only`.
- **Límites conocidos:** mandos sin probar en macOS; no hay opción *Backend* (ANGLE siempre usa Metal).

Guía completa y detalles (en inglés): [`docs/MACOS.md`](docs/MACOS.md).

### Actualizar sin perder tu partida

Cierra el juego y copia el **contenido** de la carpeta `Zombiewood-Win64` del zip nuevo encima de tu carpeta del juego
(*Reemplazar los archivos en el destino*). El zip solo trae el programa: `saves/`, `data/` y `zombiewood.json` no se tocan.

En Linux, sustituye el AppImage por el nuevo (sus datos están en `~/.local/share/zombiewood`) o copia el contenido de la
carpeta `Zombiewood-Linux-x86_64` del tar.gz nuevo encima de la tuya.

En macOS, sustituye `Zombiewood.app` por la nueva (sus datos están en `~/Library/Application Support/Zombiewood`); puede
que tengas que permitirla otra vez como en el paso 2 de [Instalación en macOS](#instalación-en-macos).

### Pasar tu partida a otra PC

Instala el port y tu APK en la PC nueva, ábrelo una vez, ciérralo y copia el contenido de tu carpeta `saves/` en la nueva.
Las partidas no están atadas a la máquina.

## Controles por defecto

El juego solo entiende toques y las teclas BACK/MENU de Android; el port traduce teclado y mando a toques virtuales.

| Acción | Teclado / ratón | Mando |
|---|---|---|
| Tocar (menús, botones) | clic izquierdo | — |
| Mover | `W A S D` | stick izquierdo |
| Apuntar y disparar | flechas, o mantener clic derecho | stick derecho |
| Botiquín / arma / pausa / aceptar | `E` · `Q` · `P` · `Espacio` | `Y` · `LB` (`L1`) · `Start` · `A` |
| Recargar (en una escena) | `R` | `RB` (`R1`) |
| Poderes en una escena: arriba a la izquierda · abajo a la izquierda · derecha | `1` · `2` · `3` | `X` · `B` · `A` |
| Tienda en una escena (abajo en el centro) | — | `Back` (`Select`, `Create` en PlayStation) |
| Atrás / menú del juego | `Esc` · `Tab` | `Back`/`B` (en los menús) · `Guide` |
| Menú del port · captura · pantalla completa | `F1` · `F12` · `F11` / `Alt+Enter` | — |
| Menús del juego: elegir · pulsar | — | cruceta o stick izquierdo · `A` |

Todo es remapeable desde **F1 → Controles** (botón *Cambiar* y pulsa una tecla o botón; *+* añade un segundo enlace).
`gamecontrollerdb.txt` incluye mapeos SDL de mandos de Windows; puedes añadir los tuyos.

**Mandos (0.2.2+):** la sección *Mando* de F1 → Controles muestra el mando conectado, un probador en vivo y los nombres de
botones de PlayStation. Usa **Asistente: mapear con el mando** para asignar cada acción pulsándola en el mando, e
*Intercambiar sticks* para cambiar cuál mueve y cuál apunta. Si el mando aparece pero no reacciona, cierra Steam/DS4Windows
(pueden quedarse con el control exclusivo de los mandos de PlayStation) o pon *Driver de mandos* en *Compatibilidad* y reinicia.

**Navegar los menús con el mando (desde la 0.4.1):** en todos los menús del juego (también la pausa, revivir, los
resultados al terminar una escena y las ofertas que vienen después), la cruceta o el stick izquierdo mueven la selección
entre los botones del juego (el elegido se oscurece), `A` (Cruz) pulsa el botón resaltado y `B` (Círculo) vuelve atrás.
Las listas largas (páginas de la tienda, películas) avanzan al llegar a su borde, izquierda y derecha mueven los controles
de volumen, y `L1`/`R1` (`LB`/`RB`) cambian las secciones de la tienda y las páginas de Ajustes. El resaltado y una
pequeña leyenda solo aparecen mientras usas el mando (la primera pulsación los muestra); con el ratón o el teclado no
cambia nada, y dentro de una escena los controles son los mismos de antes. El primer botón resaltado nunca es uno de
comprar, desbloquear, confirmar o salir si hay otros. Se desactiva, o se remapean sus botones (las filas *Menús*), en
**F1 → Controles**; clave `menu_nav`. El botón elegido se oscurece, como al pulsarlo; el port no
dibuja ninguna caja ni línea alrededor.

**Jugar una escena con el mando (desde la 0.4.2):** `X`, `B` y `A` usan los iconos de poderes (arriba a la izquierda, abajo a
la izquierda, derecha), `Back` (Create en un DualSense, Share en un DualShock 4: el pequeño a la izquierda del
panel táctil) abre la tienda de la escena y `RB`/`R1` recarga el arma (`R` en el teclado, que ya
no cambia de arma: eso es `Q`/`LB`/`L1`). Solo actúan mientras juegas; en los menús y en la pausa `A` y `B` siguen pulsando y
volviendo atrás, y `Start` pausa. Un botón cuyo icono no está en pantalla no hace nada ni
muestra su ayuda (las primeras escenas no tienen tienda, y la del arma solo sale si llevas más de una), y `A` ya no toca el stick de
apuntar (el personaje disparaba hacia abajo). Un poder que cuesta dólares se compra igual que con un toque. Un
`zombiewood.json` anterior recibe las filas nuevas solo; si ya habías dado una de sus teclas o botones a otra cosa, esa
fila queda vacía para respetar tu elección.


## Configuración

El menú **F1** (Zombiewood · Gráficos · Audio · Controles · Carpetas · Ayuda) guarda al instante en `zombiewood.json`:
backend gráfico (solo Windows: D3D11 / OpenGL; pide reiniciar), resolución interna, filtrado, VSync, límite de FPS, pantalla completa,
volúmenes, saltar vídeos, idioma (en, fr, de, es, it, pt, ja, ko, zh, ru; al reiniciar), zona muerta del mando, copias de
seguridad, y el **cursor zombi** (on/off y tamaño 32/48/64/96 px; claves `cursor` y `cursor_size`). Desde la 0.3.0
también: **idioma del menú** (español/inglés, por defecto el del sistema), **sticks táctiles en pantalla** (automático /
mostrar siempre / ocultar siempre), **ayudas de botones** junto al HUD y el **aviso de versión nueva** (*Ayuda → Acerca de*;
en Linux necesita `curl` o `wget`). Desde la 0.4.0, **Ocultar funciones en línea** (*Gráficos*, activada por defecto,
clave `hide_online`) quita los botones que necesitan los servidores de Gameloft: Gameloft LIVE y el logo verde de
Gameloft del menú principal y del Daily Jackpot, la página Connect y los botones Support y Privacy Policy de los ajustes, y Gameloft LIVE y
Customer Support del menú de pausa. MULTIPLAYER se queda y muestra un aviso «Próximamente» en la ventana del propio
juego («Coming soon» si el juego no está en español); un clic, `Esc` o `B` lo cierran. Al desactivar la opción vuelven
los botones originales. No se modifica ningún archivo del juego. La referencia completa de claves, variables de entorno
y opciones de línea de comandos está en [`docs/BUILD.md`](docs/BUILD.md).

Las partidas están en `saves/` y el port hace copias automáticas en `saves_backup/` (al arrancar y cada vez que el juego
sobrescribe un save). El juego guarda al terminar cada escena, en la tienda y en su propio diálogo de salida; al cerrar
el port desde los menús también se guarda lo que hiciste en ellos (por ejemplo, el giro del Daily Pot y su premio). Salir
en mitad de una escena no conserva el progreso de esa escena, como en el juego original. El Daily Pot sigue el reloj del
ordenador: vuelve entre 24 y 48 horas después de tu último giro para pasar al día siguiente.

## Problemas comunes

| Síntoma | Qué hacer |
|---|---|
| Ventana negra / fallo gráfico | Windows: F1 → Gráficos → Backend = `gl` y reinicia (o `"backend": "gl"` en `zombiewood.json`). Linux: ver [`docs/LINUX.md`](docs/LINUX.md#troubleshooting). |
| Faltan DLL (`VCRUNTIME`, `MSVCP140`) | Vienen en el zip: comprueba que extrajiste todos los archivos. Si no, instala el *Microsoft Visual C++ Redistributable 2015-2022 x64*. |
| Sin vídeos / logo | Windows N: instala el *Media Feature Pack*; o pon `"skip_videos": true`. |
| El instalador avisa de SHA-256 distinto | Tu APK/OBB no es la 1.5.3 original; puede funcionar mal. |
| Tirones | Quita VSync/prueba otro backend; `fps_limit` 0 = sin límite. Mira `logs/zombiewood.log`. |
| Audio entrecortado o con chasquidos | F1 → Audio → *Latencia de audio* = *Segura* y reinicia (`"audio_latency": "safe"`). |
| El mando no responde | Abre F1 → Controles → *Mando*: si el probador no reacciona, cierra Steam/DS4Windows o pon el driver en *Compatibilidad* y reinicia; luego usa el asistente de mapeo. |
| Mensajes "Sending TapJoy request… / Response not valid" en el log | Normal sin red; se resumen automáticamente. |

Si algo falla, adjunta `logs/zombiewood.log` (y cualquier `logs/crash-*.dmp`, `crash-*.txt` en Linux: desde la 0.2.2 el port
escribe uno si se cierra inesperadamente). `ZW_TRACE_INPUT=1` traza la entrada.

### Mi antivirus borra o bloquea `zombiewood.exe`

El exe no está firmado digitalmente y, para ejecutar el código ARM del juego, genera código máquina en tiempo real (un
JIT). Algunas heurísticas de antivirus (Panda, Microsoft Defender…) marcan ese patrón y ponen el archivo en cuarentena:
es un **falso positivo**.

1. Verifica la descarga: `Get-FileHash .\Zombiewood-Windows-x64-<versión>.zip` debe coincidir con el SHA-256 publicado en la release.
2. Restaura el archivo desde la **cuarentena** del antivirus (Panda: *Antivirus → Cuarentena*; Defender: *Seguridad de
   Windows → Protección contra virus y amenazas → Historial de protección*).
3. Añade **la carpeta del juego** a las **exclusiones** del antivirus, para que tampoco borre las actualizaciones.
4. Si aparece SmartScreen: *Más información → Ejecutar de todas formas*.

En PCs de la universidad o del trabajo no te saltes las políticas del administrador; usa tu propia PC.

## Probarlo en tu PC y reportar resultados

Todas las pruebas de [`docs/QA.md`](docs/QA.md) se hicieron en una sola PC (Windows 11, NVIDIA RTX 3060; la versión de
Linux en esa misma PC, bajo WSL2; la de macOS en un Mac con Apple M4 Pro). En una laptop i5-7300 con gráficos Intel HD 620 (Windows 10) el juego se cerraba a unos 40 segundos
de empezar la partida; era un bug de ANGLE, corregido en la 0.3.1 (ver el [changelog](CHANGELOG.md)). Si lo
pruebas en la tuya, repórtalo abriendo un
[*issue*](https://github.com/ChrisDutary/Zombiewood/issues) en el repositorio con:

1. Sistema (versión/edición de Windows, o distribución y escritorio de Linux), CPU y GPU (Windows: `dxdiag` → pestaña
   Pantalla; Linux: la línea `GL_RENDERER` del log).
2. Hasta dónde llegaste: asistente / instalación del APK / logo / intro / menú / partida, y los FPS (F1 → barra superior).
3. ¿Se oye el audio? ¿Funcionan los vídeos? ¿Probaste un mando (cuál)?
4. Si falla o se cierra: adjunta `logs\zombiewood.log` (junto al exe) y, si puedes, una captura (F12 → carpeta `screens\`).

Prueba rápida si no arranca en Windows: en `zombiewood.json` cambia `"backend": "d3d11"` por `"gl"` y vuelve a abrirlo.

## Compilar desde el código

Ver [`docs/BUILD.md`](docs/BUILD.md) (Windows: VS 2022 Build Tools + vcpkg + preset `win-release`; Linux: GCC 13+ y
paquetes de la distribución + preset `linux-release`; macOS: Command Line Tools + vcpkg + preset `mac-release`, ver
[`docs/MACOS.md`](docs/MACOS.md)). Para generar los paquetes:

```powershell
pwsh tools\package.ps1 -Clean      # configura, compila, prueba y crea Zombiewood-Windows-x64-<versión>.zip (+ .sha256)
```

```sh
tools/package-linux.sh --clean     # lo mismo en Linux: Zombiewood-Linux-x86_64-<versión>.AppImage y .tar.gz (+ .sha256)
tools/package-macos.sh --clean     # lo mismo en macOS: Zombiewood.app firmada en Zombiewood-macOS-arm64-<versión>.zip (+ .sha256)
```

Por defecto, el zip de Windows se escribe en `..\zombiewood-build\dist\` (junto a la carpeta del repositorio, no dentro) y
los paquetes de Linux y macOS en `~/zw/dist/`; se cambia con `-DistDir` / `--dist-dir`.

Documentación técnica: [`docs/PLAN.md`](docs/PLAN.md), [`docs/ANALYSIS.md`](docs/ANALYSIS.md) (análisis del APK),
[`docs/CONTRACTS.md`](docs/CONTRACTS.md) (interfaces entre módulos), [`docs/QA.md`](docs/QA.md).

### Icono de la aplicación (opcional)

El icono no se versiona (deriva del arte del juego), pero los paquetes publicados lo llevan incrustado. Para incrustar
uno en `zombiewood.exe`, genera el `.ico` desde tu imagen antes de compilar:

```powershell
pwsh tools/make_icon.ps1 -Source C:\ruta\a\tu\icono.jpg   # escribe resources/zombiewood.ico
```

CMake lo detecta y lo usa como icono del exe (escritorio, Explorador, barra de tareas y ventana). La versión de Linux
incrusta el mismo archivo (icono de la ventana y del AppImage); los scripts que lo generan son de PowerShell: créalo en
Windows o con `pwsh`.

### Cursor del juego (opcional)

Igual que el icono, el cursor (arte de terceros) no se versiona, pero los paquetes publicados lo llevan incrustado. Para
incrustar uno, genera el recurso desde un PNG con transparencia (usa la figura de la mitad izquierda de la imagen;
`-Whole` para usar la imagen entera):

```powershell
pwsh tools/make_cursor.ps1 -Source C:\ruta\a\cursor.png   # escribe resources/zombiewood_cursor.bin
```

Sin él, el juego usa el cursor normal del sistema (en Windows, Linux y macOS).

## Historial de cambios

Todas las versiones y mejoras están en [`CHANGELOG.md`](CHANGELOG.md). Descargas en la sección *Releases* del repositorio.

## Créditos y licencias de terceros

El código propio de este repositorio es el runtime (cargador, HLE, frontend). Usa, sin modificar salvo donde se indica:

| Componente | Uso | Licencia |
|---|---|---|
| [SDL2](https://libsdl.org) | ventana, entrada, mandos, audio | zlib |
| [ANGLE](https://chromium.googlesource.com/angle/angle) (vcpkg; solo Windows) | OpenGL ES 2/3 sobre Direct3D 11 / OpenGL | BSD de 3 cláusulas |
| [dynarmic](https://github.com/azahar-emu/dynarmic) (fork de Azahar, commit `a466015`; parche local de *shadow space* en el manejador de excepciones) y sus externals (mcl, xbyak, Zydis/Zycore, fmt, robin-map, biscuit, oaknut) | recompilador JIT ARM32 → x64 | 0BSD (dynarmic); MIT/BSD los externals |
| [Dear ImGui](https://github.com/ocornut/imgui) v1.91.9 | menú F1 y asistente | MIT |
| [zlib](https://zlib.net) | descompresión del APK | zlib |
| [nlohmann/json](https://github.com/nlohmann/json) | configuración | MIT |
| [Boost](https://www.boost.org) (ICL, Variant; cabeceras) | requisito de dynarmic | Boost Software License |
| [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB) | mapeos de mandos (`gamecontrollerdb.txt`) | zlib |
| Windows Media Foundation | vídeos H.264/AAC (Windows) | componente del sistema |
| [FFmpeg](https://ffmpeg.org) 7.1.6 (libavformat, libavcodec, libavutil, libswscale, libswresample; compilación mínima de `tools/build-ffmpeg-linux.sh`, enlazada dinámicamente; solo Linux) | vídeos H.264/AAC (Linux) | LGPL 2.1 o posterior |
| [linuxdeploy](https://github.com/linuxdeploy/linuxdeploy) | genera el AppImage (herramienta de empaquetado, no se distribuye) | MIT |

Los textos de licencia completos viajan en `licenses/` dentro de cada paquete (los de Linux incluyen también las de las dependencias de SDL2 empaquetadas, y `licenses/ffmpeg.txt` indica cómo se compiló FFmpeg; su código fuente exacto, `ffmpeg-<versión>.tar.xz`, va adjunto a cada release). *Zombiewood* es propiedad de sus respectivos titulares
(Gameloft / TechJ5 Games); este proyecto no está afiliado a ellos, no redistribuye el código ni los datos del juego y requiere una copia legítima.

## Legal

- **Licencia del proyecto:** el código y la documentación propios de este repositorio (runtime, herramientas y docs) se
  publican bajo la [licencia MIT](LICENSE) — © 2026 ChrisDutary. Puedes usarlos, modificarlos y redistribuirlos
  manteniendo el aviso de copyright; se entregan "tal cual", **sin garantía de ningún tipo**.
- **El juego no es parte del proyecto:** *Zombiewood*, su nombre, logotipos, gráficos, sonidos, vídeos, código y datos
  son propiedad de Gameloft y de sus respectivos titulares. Este repositorio y sus descargas **no incluyen** el código
  ni los datos del juego (los ejecutables publicados sí llevan un icono derivado de su arte, ver abajo); cada usuario
  debe aportar su propia copia legítima. La licencia MIT **no** se aplica a ese contenido.
- **Sin afiliación:** este es un proyecto independiente y sin ánimo de lucro, sin relación con Gameloft ni respaldado por
  ella. Todas las marcas pertenecen a sus dueños.
- **Arte de terceros:** el icono (derivado del arte del juego) y el cursor incrustados en los ejecutables publicados
  pertenecen a sus autores y no están cubiertos por la licencia MIT; este repositorio no los incluye. Las bibliotecas
  usadas mantienen sus propias licencias (ver la tabla anterior y `licenses/`).
- Si eres titular de algún derecho y quieres que se retire algo, abre un *issue* en el repositorio y se atenderá.
