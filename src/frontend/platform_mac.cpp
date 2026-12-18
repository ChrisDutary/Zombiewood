// Frontend: piezas especificas de macOS (ver platform.h). Fase 1 del port: lo minimo para arrancar.
// Informe de cierre con registros arm64 y backtrace; dialogo de archivos NSOpenPanel (dialog_mac.mm) u osascript;
// aviso de version con el curl del sistema; sin backends graficos que elegir.
#include "frontend/platform.h"

#include <dlfcn.h>
#include <execinfo.h>
#include <fcntl.h>
#include <mach-o/dyld.h>
#include <signal.h>
#include <spawn.h>
#include <sys/ucontext.h>  // <ucontext.h> exige _XOPEN_SOURCE en macOS
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <utility>

#include "core/log.h"
#include "core/paths.h"
#include "core/platform.h"
#include "frontend/dialog_mac.h"
#include "frontend/i18n.h"

extern char** environ;

// Generados en el build por tools/embed/zw_embed.cpp (tamano 0 si no habia arte en resources/).
extern const unsigned char zw_embedded_cursor[];
extern const unsigned zw_embedded_cursor_size;
extern const unsigned char zw_embedded_icon_rgba[];
extern const unsigned zw_embedded_icon_rgba_size;
extern const int zw_embedded_icon_size;

namespace zw::platform {
namespace {

// ---------------------------------------------------------------------------------------------
// Informe de cierre inesperado: logs/crash-<fecha>.txt con la senal, la direccion, el modulo culpable, los registros,
// un backtrace y las imagenes cargadas, y una linea en zombiewood.log.
// Cadena: dynarmic (puerto de excepciones Mach, solo fallos de codigo JIT) -> cpu.cpp (SIGSEGV/SIGBUS: estado del
// guest) -> este -> accion por defecto.
const char* SigName(int sig) {
  switch (sig) {
    case SIGSEGV: return "SIGSEGV";
    case SIGBUS: return "SIGBUS";
    case SIGILL: return "SIGILL";
    case SIGFPE: return "SIGFPE";
    case SIGABRT: return "SIGABRT";
    case SIGTRAP: return "SIGTRAP";
    default: return "senal";
  }
}

void WriteStr(int fd, const std::string& s) {
  const ssize_t r = ::write(fd, s.data(), s.size());
  (void)r;
}

void CrashSignal(int sig, siginfo_t* info, void* raw) {
  static std::atomic<bool> once{false};
  if (!once.exchange(true)) {
    const auto* uc = static_cast<const ucontext_t*>(raw);
    const void* pc = plat::SignalContextPc(raw);
    void* addr = info ? info->si_addr : nullptr;

    std::string module = "?";
    std::uintptr_t off = 0;
    Dl_info dl{};
    if (pc && dladdr(pc, &dl) && dl.dli_fname) {
      module = std::filesystem::path(dl.dli_fname).filename().string();
      off = reinterpret_cast<std::uintptr_t>(pc) - reinterpret_cast<std::uintptr_t>(dl.dli_fbase);
    }

    std::tm tm{};
    plat::LocalTime(static_cast<std::int64_t>(std::time(nullptr)), tm);
    char name[64];
    std::strftime(name, sizeof name, "crash-%Y%m%d-%H%M%S.txt", &tm);
    std::error_code ec;
    std::filesystem::create_directories(paths::LogsDir(), ec);
    const auto file = paths::LogsDir() / name;
    const int fd = ::open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd >= 0) {
      WriteStr(fd, std::format("Zombiewood ({}) - cierre inesperado\nsenal: {} ({}), codigo {}\ndireccion del fallo: {}\n"
                               "pc: {} = {}+0x{:X}\n\n",
                               plat::Name(), SigName(sig), sig, info ? info->si_code : 0, addr, pc, module, off));
#if defined(__aarch64__)
      if (uc && uc->uc_mcontext) {
        const auto& ss = uc->uc_mcontext->__ss;
        std::string regs;
        for (int r = 0; r < 29; ++r)
          regs += std::format("x{:<2} {:016x}{}", r, static_cast<std::uint64_t>(ss.__x[r]), r % 4 == 3 ? "\n" : "  ");
        WriteStr(fd, regs + "\n");
        // Las macros devuelven un entero o un puntero segun el SDK (ptrauth): el cast estilo C vale para ambos.
        WriteStr(fd, std::format("fp  {:016x}  lr  {:016x}  sp  {:016x}\n\n",
                                 (std::uint64_t)(__darwin_arm_thread_state64_get_fp(ss)),
                                 (std::uint64_t)(__darwin_arm_thread_state64_get_lr(ss)),
                                 (std::uint64_t)(__darwin_arm_thread_state64_get_sp(ss))));
      }
#else
      (void)uc;
#endif
      WriteStr(fd, "backtrace (hilo que fallo; resolver con atos -o zombiewood -l <base> <direccion>):\n");
      void* frames[64];
      const int n = backtrace(frames, 64);
      backtrace_symbols_fd(frames, n, fd);
      WriteStr(fd, "\nimagenes cargadas (base, ruta):\n");
      for (std::uint32_t i = 0, e = _dyld_image_count(); i < e; ++i)
        WriteStr(fd, std::format("{} {}\n", static_cast<const void*>(_dyld_get_image_header(i)), _dyld_get_image_name(i)));
      ::close(fd);
    }
    log::Error("CIERRE INESPERADO: {} en {}+0x{:X} (direccion {}). Informe: logs/{}", SigName(sig), module, off, addr, name);
    log::Shutdown();
  }
  // Accion por defecto y volver: la instruccion se repite (o abort() relanza) y el proceso muere con la senal original.
  signal(sig, SIG_DFL);
  if (sig == SIGABRT) raise(sig);
}

void InstallCrashHandler() {
  // Pila alternativa para el hilo principal: permite informar tambien de un desbordamiento de pila.
  static char alt_stack[64 * 1024];
  stack_t ss{};
  ss.ss_sp = alt_stack;
  ss.ss_size = sizeof alt_stack;
  sigaltstack(&ss, nullptr);
  struct sigaction sa {};
  sa.sa_sigaction = CrashSignal;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigemptyset(&sa.sa_mask);
  for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP}) sigaction(sig, &sa, nullptr);  // SIGTRAP: __builtin_trap en arm64
  void* warm[2];
  backtrace(warm, 2);  // primera llamada fuera del manejador (puede reservar memoria)
}

// Ejecuta argv (ruta absoluta en argv[0]) y devuelve su stdout. ok = termino con codigo 0.
std::string RunCapture(const std::vector<std::string>& args, bool& ok, bool quiet = false) {
  ok = false;
  int fds[2];
  if (pipe(fds) != 0) return {};
  fcntl(fds[0], F_SETFD, FD_CLOEXEC);
  fcntl(fds[1], F_SETFD, FD_CLOEXEC);
  std::vector<char*> argv;
  for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_adddup2(&fa, fds[1], STDOUT_FILENO);
  if (quiet) posix_spawn_file_actions_addopen(&fa, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
  pid_t pid = 0;
  const int err = posix_spawn(&pid, argv[0], &fa, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&fa);
  ::close(fds[1]);
  std::string out;
  if (err == 0) {
    char buf[4096];
    for (ssize_t r; (r = ::read(fds[0], buf, sizeof buf)) > 0;) out.append(buf, static_cast<std::size_t>(r));
    int status = 0;
    waitpid(pid, &status, 0);
    ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
  }
  ::close(fds[0]);
  return out;
}

// Literal de AppleScript entre comillas.
std::string AsQuote(const std::string& s) {
  std::string r = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') r += '\\';
    r += c;
  }
  return r + "\"";
}

}  // namespace

void EarlyInit() {
  InstallCrashHandler();
  std::error_code ec;
  // Zombiewood.app: el ejecutable esta en Contents/MacOS; recursos en Contents/Resources y ANGLE en Contents/Frameworks.
  const auto exe = paths::ExeDir();
  if (const auto db = exe / ".." / "Resources" / "gamecontrollerdb.txt";
      std::filesystem::exists(db, ec) && !std::getenv("SDL_GAMECONTROLLERCONFIG_FILE"))
    SDL_SetHint(SDL_HINT_GAMECONTROLLERCONFIG_FILE, std::filesystem::weakly_canonical(db, ec).c_str());
  SDL_SetHint(SDL_HINT_APP_NAME, "Zombiewood");
  // ANGLE (vcpkg) en Contents/Frameworks. SDL lo busca como libEGL.dylib / libGLESv2.dylib: se le da la ruta exacta de
  // los que ya enlaza el ejecutable (zw_gles, rpath @executable_path/../Frameworks) para que SDL y el juego usen la
  // MISMA instancia de ANGLE.
  for (const auto& [var, file] : {std::pair{"SDL_VIDEO_EGL_DRIVER", "liblibEGL_angle.dylib"},
                                  std::pair{"SDL_VIDEO_GL_DRIVER", "liblibGLESv2_angle.dylib"}}) {
    if (std::getenv(var)) continue;
    for (const auto& lib : {exe / ".." / "Frameworks" / file, exe / file}) {
      if (!std::filesystem::exists(lib, ec)) continue;
      plat::SetEnv(var, std::filesystem::weakly_canonical(lib, ec).c_str());
      break;
    }
  }
}

void ApplyWindowIcon(SDL_Window* w) {
  const int n = zw_embedded_icon_size;
  if (!w || n <= 0 || zw_embedded_icon_rgba_size != static_cast<unsigned>(n) * n * 4) return;
  SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(const_cast<unsigned char*>(zw_embedded_icon_rgba), n, n, 32, n * 4,
                                                      SDL_PIXELFORMAT_RGBA32);
  if (!s) return;
  SDL_SetWindowIcon(w, s);  // macOS: icono del Dock mientras corre (el del .app llega en la fase 2)
  SDL_FreeSurface(s);
}

bool EmbeddedCursor(const std::uint8_t*& data, std::size_t& size) {
  if (zw_embedded_cursor_size == 0) return false;
  data = zw_embedded_cursor;
  size = zw_embedded_cursor_size;
  return true;
}

bool HasFileDialog() { return true; }  // NSOpenPanel, o osascript fuera del hilo principal

std::vector<std::filesystem::path> OpenFileDialog(SDL_Window*, const char* title, const char*, const char* filter_ext,
                                                  bool multi) {
  // NSOpenPanel (nativo) desde el hilo principal; si no, el "choose file" de AppleScript.
  if (mac::CanUseOpenPanel()) return mac::OpenPanel(title, filter_ext, multi);
  std::vector<std::filesystem::path> out;
  if (::access("/usr/bin/osascript", X_OK) != 0) return out;
  // "of type" acepta extensiones; la lista se devuelve como rutas POSIX, una por linea.
  std::string script = "set fs to choose file with prompt " + AsQuote(title) + " of type {" + AsQuote(filter_ext) + "}";
  if (multi) script += " with multiple selections allowed";
  script += "\nif class of fs is not list then set fs to {fs}\nset out to \"\"\n"
            "repeat with f in fs\nset out to out & POSIX path of f & linefeed\nend repeat\nreturn out";
  bool ok = false;
  const std::string res = RunCapture({"/usr/bin/osascript", "-e", "activate", "-e", script}, ok, true);
  if (!ok) return out;  // cancelado (codigo -128) o error
  for (std::size_t i = 0; i < res.size();) {
    std::size_t j = res.find('\n', i);
    if (j == std::string::npos) j = res.size();
    if (j > i) out.emplace_back(res.substr(i, j - i));
    i = j + 1;
  }
  return out;
}

std::string HttpsGet(const std::string& host, const std::string& path) {
  const std::string url = "https://" + host + path;
  const std::string ua = "Zombiewood-port/" ZW_VERSION, accept = "Accept: application/vnd.github+json";
  bool ok = false;
  std::string body = RunCapture({"/usr/bin/curl", "-fsSL", "--proto", "=https", "--connect-timeout", "5", "--max-time", "15",
                                 "--max-filesize", "4194304", "-A", ua, "-H", accept, url},
                                ok, true);
  if (!ok) {
    log::Info("actualizacion: curl no pudo consultar GitHub");
    body.clear();
  }
  return body;
}

bool RelaunchSelf() { return false; }  // sin backends graficos que elegir en macOS (fase 1)

}  // namespace zw::platform
