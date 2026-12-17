#include "hooks.hpp"
#include "logging.hpp"
#include "mono_api.hpp"
#include "rnps_hook.hpp"
#include "version.hpp"

#include <unistd.h>

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;

  pfe::log_init();
  pfe::log_line(pfe::LogLevel::Info, "PS5FileExplorer starting pid=%d",
                static_cast<int>(::getpid()));

  if (!pfe::mono::resolve_symbols()) {
    pfe::log_line(pfe::LogLevel::Error, "Mono symbol resolution failed");
    pfe::notify_toast("PS5FileExplorer: Mono symbols failed (see log)");
    return 1;
  }
  if (!pfe::mono::wait_for_root_domain(60000)) {
    pfe::log_line(pfe::LogLevel::Error,
                  "Mono runtime not initialized in this process");
    pfe::notify_toast("PS5FileExplorer: Mono runtime not ready (see log)");
    return 1;
  }
  if (!pfe::mono::initialize_runtime()) {
    pfe::log_line(pfe::LogLevel::Error, "Mono runtime init failed");
    pfe::notify_toast("PS5FileExplorer: Mono init failed (see log)");
    return 1;
  }
  if (!pfe::hooks::install_all()) {
    pfe::log_line(pfe::LogLevel::Error,
                  "PS5FileExplorer hooks failed; feature unavailable");
    pfe::notify_toast("PS5FileExplorer: hooks failed (see log)");
    return 1;
  }

  pfe::log_line(pfe::LogLevel::Info, "PS5FileExplorer hooks ready");
  if (!pfe::rnps::install())
    pfe::log_line(pfe::LogLevel::Warn,
                  "PS5FileExplorer RNPS hook pending; will retry");
  pfe::notify_toast("%s v%s - by %s", pfe::kProgramName,
                    pfe::kProgramVersion, pfe::kProgramAuthor);

  for (;;) {
    pfe::rnps::install();
    ::usleep(500 * 1000);
  }
  return 0;
}
