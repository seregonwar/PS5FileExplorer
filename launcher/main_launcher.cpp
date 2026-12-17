#include "fs_service.hpp"

#include <onion/log.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <unistd.h>
#include <vector>

#include "injector.h"
#include "logging.hpp"

extern "C" {
extern const unsigned char pfe_shellui_elf_start[];
extern const unsigned char pfe_shellui_elf_end[];
}

namespace {

pid_t find_process_pid(const char* name) {
  if (!name || !*name)
    return -1;
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
  size_t buf_size = 0;
  if (sysctl(mib, 4, nullptr, &buf_size, nullptr, 0) != 0 || buf_size == 0)
    return -1;
  void* buf = std::malloc(buf_size);
  if (!buf)
    return -1;
  if (sysctl(mib, 4, buf, &buf_size, nullptr, 0) != 0) {
    std::free(buf);
    return -1;
  }
  pid_t found = -1;
  char* ptr = static_cast<char*>(buf);
  const char* const end = ptr + buf_size;
  while (ptr < end) {
    auto* ki = reinterpret_cast<struct kinfo_proc*>(ptr);
    if (ki->ki_structsize <= 0 || ptr + ki->ki_structsize > end)
      break;
    ptr += ki->ki_structsize;
    bool match = false;
    if (ki->ki_comm[0] && std::strcmp(ki->ki_comm, name) == 0)
      match = true;
    if (!match && ki->ki_tdname[0] &&
        std::strcmp(ki->ki_tdname, name) == 0)
      match = true;
    if (match) {
      found = ki->ki_pid;
      break;
    }
  }
  std::free(buf);
  return found;
}

} // namespace

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;

  pfe::log_init();
  const size_t module_size =
      static_cast<size_t>(pfe_shellui_elf_end - pfe_shellui_elf_start);
  pfe::log_line(pfe::LogLevel::Info,
                "[launcher] PS5FileExplorer launcher pid=%d embedded=%zu bytes",
                static_cast<int>(getpid()), module_size);

  if (module_size < 64) {
    pfe::log_line(pfe::LogLevel::Error,
                  "[launcher] embedded ShellUI module is missing");
    return 1;
  }

  pid_t shellui = -1;
  for (int attempt = 0; attempt < 40; ++attempt) {
    shellui = find_process_pid("SceShellUI");
    if (shellui > 1)
      break;
    if (attempt == 0)
      pfe::log_line(pfe::LogLevel::Info,
                    "[launcher] waiting for SceShellUI process...");
    ::usleep(250 * 1000);
  }
  if (shellui <= 1) {
    pfe::log_line(pfe::LogLevel::Error,
                  "[launcher] SceShellUI process not found");
    pfe::notify_toast("PS5FileExplorer: SceShellUI not found");
    return 1;
  }
  if (shellui == ::getpid()) {
    pfe::log_line(pfe::LogLevel::Error,
                  "[launcher] already inside SceShellUI; use "
                  "PS5FileExplorerShellUI.elf for direct injection");
    return 1;
  }

  pfe::log_line(pfe::LogLevel::Info,
                "[launcher] found SceShellUI pid=%d, injecting %zu bytes",
                static_cast<int>(shellui), module_size);

  const int injected =
      inject_elf(shellui, const_cast<unsigned char*>(pfe_shellui_elf_start));
  if (!injected) {
    pfe::log_line(pfe::LogLevel::Error,
                  "[launcher] injection into SceShellUI pid=%d failed",
                  static_cast<int>(shellui));
    pfe::notify_toast("PS5FileExplorer: injection failed (see log)");
    return 1;
  }

  pfe::log_line(pfe::LogLevel::Info,
                "[launcher] injected ShellUI module into pid=%d",
                static_cast<int>(shellui));

  if (!pfe::start_fs_service()) {
    pfe::log_line(pfe::LogLevel::Error,
                  "[launcher] filesystem service failed to start");
    pfe::notify_toast("PS5FileExplorer: service failed (see log)");
    return 1;
  }
  return 0;
}
