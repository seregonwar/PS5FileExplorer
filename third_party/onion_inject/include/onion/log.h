/* Compatibility logger for vendored OnionHEN injector sources. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void pfe_c_log(int level, const char* fmt, ...);

#ifdef __cplusplus
}
#endif

#define LOG_ERROR(...) pfe_c_log(2, __VA_ARGS__)
#define LOG_WARN(...) pfe_c_log(1, __VA_ARGS__)
#define LOG_INFO(...) pfe_c_log(0, __VA_ARGS__)
#define LOG_DEBUG(...) pfe_c_log(3, __VA_ARGS__)
#define LOG_TRACE(...) pfe_c_log(3, __VA_ARGS__)

