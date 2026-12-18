#include "core/platform.h"

#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#else
#include <strings.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
#include <sys/ucontext.h>  // <ucontext.h> exige _XOPEN_SOURCE en macOS
#include <mach/mach.h>
#else
#include <ucontext.h>
#endif
#endif

namespace zw::plat {

bool LocalTime(std::int64_t t, std::tm& out) {
#ifdef _WIN32
  const __time64_t tt = t;
  return _localtime64_s(&out, &tt) == 0;
#else
  const time_t tt = static_cast<time_t>(t);
  return localtime_r(&tt, &out) != nullptr;
#endif
}

bool GmTime(std::int64_t t, std::tm& out) {
#ifdef _WIN32
  const __time64_t tt = t;
  return _gmtime64_s(&out, &tt) == 0;
#else
  const time_t tt = static_cast<time_t>(t);
  return gmtime_r(&tt, &out) != nullptr;
#endif
}

std::int64_t TimeGm(std::tm& t) {
#ifdef _WIN32
  return _mkgmtime64(&t);
#else
  return static_cast<std::int64_t>(timegm(&t));
#endif
}

std::FILE* OpenFile(const std::filesystem::path& p, const char* mode) {
#ifdef _WIN32
  wchar_t wmode[8] = {};
  for (int i = 0; i < 7 && mode[i]; ++i) wmode[i] = static_cast<wchar_t>(mode[i]);
  return _wfopen(p.c_str(), wmode);
#else
  return std::fopen(p.c_str(), mode);
#endif
}

int Seek64(std::FILE* f, std::int64_t off, int whence) {
#ifdef _WIN32
  return _fseeki64(f, off, whence);
#else
  return fseeko(f, static_cast<off_t>(off), whence);
#endif
}

std::int64_t Tell64(std::FILE* f) {
#ifdef _WIN32
  return _ftelli64(f);
#else
  return static_cast<std::int64_t>(ftello(f));
#endif
}

void SetEnv(const char* name, const char* value) {
#ifdef _WIN32
  _putenv_s(name, value);
#else
  setenv(name, value, 1);
#endif
}

int StrCaseCmp(const char* a, const char* b) {
#ifdef _WIN32
  return _stricmp(a, b);
#else
  return strcasecmp(a, b);
#endif
}

int StrNCaseCmp(const char* a, const char* b, std::size_t n) {
#ifdef _WIN32
  return _strnicmp(a, b, n);
#else
  return strncasecmp(a, b, n);
#endif
}

std::uint64_t TotalRamBytes() {
#ifdef _WIN32
  MEMORYSTATUSEX ms{sizeof ms};
  return GlobalMemoryStatusEx(&ms) ? ms.ullTotalPhys : 0;
#elif defined(__APPLE__)
  std::uint64_t v = 0;
  std::size_t len = sizeof v;
  return sysctlbyname("hw.memsize", &v, &len, nullptr, 0) == 0 ? v : 0;
#else
  const long pages = sysconf(_SC_PHYS_PAGES), psz = sysconf(_SC_PAGESIZE);
  return pages > 0 && psz > 0 ? static_cast<std::uint64_t>(pages) * static_cast<std::uint64_t>(psz) : 0;
#endif
}

std::uint64_t AvailRamBytes() {
#ifdef _WIN32
  MEMORYSTATUSEX ms{sizeof ms};
  return GlobalMemoryStatusEx(&ms) ? ms.ullAvailPhys : 0;
#elif defined(__APPLE__)
  // Sin _SC_AVPHYS_PAGES: paginas libres + inactivas + purgables (lo que el sistema puede dar sin paginar).
  vm_statistics64_data_t st{};
  mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
  if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&st), &n) != KERN_SUCCESS)
    return 0;
  vm_size_t psz = 0;
  if (host_page_size(mach_host_self(), &psz) != KERN_SUCCESS) return 0;
  return (static_cast<std::uint64_t>(st.free_count) + st.inactive_count + st.purgeable_count) * psz;
#else
  const long pages = sysconf(_SC_AVPHYS_PAGES), psz = sysconf(_SC_PAGESIZE);
  return pages > 0 && psz > 0 ? static_cast<std::uint64_t>(pages) * static_cast<std::uint64_t>(psz) : 0;
#endif
}

const char* Name() {
#ifdef _WIN32
  return "Windows x64";
#elif defined(__APPLE__)
  return "macOS arm64";
#else
  return "Linux x86_64";
#endif
}

const void* SignalContextPc(const void* ucontext) {
  if (!ucontext) return nullptr;
#if defined(_WIN32)
  return nullptr;
#elif defined(__APPLE__) && defined(__aarch64__)
  const auto* uc = static_cast<const ucontext_t*>(ucontext);
  if (!uc->uc_mcontext) return nullptr;
#ifdef __darwin_arm_thread_state64_get_pc
  return reinterpret_cast<const void*>(__darwin_arm_thread_state64_get_pc(uc->uc_mcontext->__ss));
#else
  return reinterpret_cast<const void*>(uc->uc_mcontext->__ss.__pc);
#endif
#elif defined(__APPLE__) && defined(__x86_64__)
  const auto* uc = static_cast<const ucontext_t*>(ucontext);
  return uc->uc_mcontext ? reinterpret_cast<const void*>(uc->uc_mcontext->__ss.__rip) : nullptr;
#elif defined(__linux__) && defined(__x86_64__)
  return reinterpret_cast<const void*>(static_cast<const ucontext_t*>(ucontext)->uc_mcontext.gregs[REG_RIP]);
#elif defined(__linux__) && defined(__aarch64__)
  return reinterpret_cast<const void*>(static_cast<const ucontext_t*>(ucontext)->uc_mcontext.pc);
#else
  return nullptr;
#endif
}

}  // namespace zw::plat
