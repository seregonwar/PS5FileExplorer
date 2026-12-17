#pragma once

#include <cstdarg>

namespace pfe {

enum class LogLevel : int {
  Info = 0,
  Warn = 1,
  Error = 2,
  Debug = 3,
};

void log_init();
void log_line(LogLevel level, const char* fmt, ...);
void notify_toast(const char* fmt, ...);

} // namespace pfe

#define PFE_LOGI(...) ::pfe::log_line(::pfe::LogLevel::Info, __VA_ARGS__)
#define PFE_LOGW(...) ::pfe::log_line(::pfe::LogLevel::Warn, __VA_ARGS__)
#define PFE_LOGE(...) ::pfe::log_line(::pfe::LogLevel::Error, __VA_ARGS__)
#define PFE_LOGD(...) ::pfe::log_line(::pfe::LogLevel::Debug, __VA_ARGS__)

// Compatibility aliases for the third_party/onion_detour logging macros.
#define PKP_LOGI(...) PFE_LOGI(__VA_ARGS__)
#define PKP_LOGW(...) PFE_LOGW(__VA_ARGS__)
#define PKP_LOGE(...) PFE_LOGE(__VA_ARGS__)
#define PKP_LOGD(...) PFE_LOGD(__VA_ARGS__)
