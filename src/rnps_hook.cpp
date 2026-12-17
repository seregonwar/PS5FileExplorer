#include "rnps_hook.hpp"

#include "logging.hpp"
#include "rnps_patch.hpp"

#include <onion/detour.h>
#include <ps5/kernel.h>

#include <cstdint>
#include <cstring>
#include <unistd.h>

namespace pfe::rnps {
namespace {

using DecryptFn = int (*)(void* buffer, uint32_t size);

DecryptFn g_orig_rnps_bundle = nullptr;
DecryptFn g_orig_native_ext = nullptr;
bool g_rnps_target_installed = false;
bool g_native_ext_target_installed = false;
bool g_logged_waiting = false;

constexpr uintptr_t kRnpsBundleDecryptOffset = 0x6f80;
constexpr uintptr_t kNativeExtDecryptOffset = 0x5e9c0;

// Both wrappers start with the same stack-frame prologue.
constexpr uint8_t kDecryptPrologue[] = {
    0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55,
    0x41, 0x54, 0x53, 0x48, 0x83, 0xec, 0x20};

void log_non_settings_bundle(const char* tag, const uint8_t* buffer,
                             uint32_t size) {
  static bool logged_rnps = false;
  static bool logged_native = false;
  bool& logged = std::strcmp(tag, "libSceRnpsBundle") == 0 ? logged_rnps
                                                           : logged_native;
  if (logged)
    return;
  logged = true;
  if (!buffer || size < 0x30)
    return;
  char magic[9] = {};
  std::memcpy(magic, buffer, 8);
  uint32_t hbc_off = 0, len_a = 0, len_b = 0, sig_off = 0;
  std::memcpy(&hbc_off, buffer + 0x1c, 4);
  std::memcpy(&len_a, buffer + 0x20, 4);
  std::memcpy(&len_b, buffer + 0x24, 4);
  std::memcpy(&sig_off, buffer + 0x28, 4);
  PFE_LOGI("rnps: %s decrypt hook hit (magic=%s size=%u hbc=0x%x len=0x%x/"
           "0x%x sig=0x%x)",
           tag, magic, size, hbc_off, len_a, len_b, sig_off);
}

void process_decrypted_buffer(const char* tag, void* buffer, uint32_t size) {
  if (!buffer || size < 0x40)
    return;
  size_t required = 0;
  const PatchResult result = patch_settings_bundle(
      static_cast<uint8_t*>(buffer), size, &required);
  switch (result) {
  case PatchResult::kPatched:
    PFE_LOGI("rnps: patched Settings bundle via %s (buffer=%p capacity=%u "
             "new_total=%zu)",
             tag, buffer, size, required);
    break;
  case PatchResult::kAlreadyPatched:
    PFE_LOGD("rnps: Settings bundle already patched via %s", tag);
    break;
  case PatchResult::kTooSmall:
    PFE_LOGE("rnps: %s buffer too small (%u < %zu) for Settings patch", tag,
             size, required);
    break;
  case PatchResult::kInvalid:
    PFE_LOGE("rnps: %s Settings bundle patch failed validation", tag);
    break;
  case PatchResult::kNotSettingsBundle:
    log_non_settings_bundle(tag, static_cast<const uint8_t*>(buffer), size);
    break;
  }
}

int decrypt_hook_rnps_bundle(void* buffer, uint32_t size) {
  const int rc = g_orig_rnps_bundle ? g_orig_rnps_bundle(buffer, size) : -1;
  if (rc == 0 && buffer)
    process_decrypted_buffer("libSceRnpsBundle", buffer, size);
  return rc;
}

int decrypt_hook_native_ext(void* buffer, uint32_t size) {
  const int rc = g_orig_native_ext ? g_orig_native_ext(buffer, size) : -1;
  if (rc == 0 && buffer)
    process_decrypted_buffer("libNativeExtensions", buffer, size);
  return rc;
}

uint32_t find_module_handle(pid_t pid, const char* base_name) {
  if (!base_name)
    return 0;
  const char* suffixes[] = {".sprx", ".prx"};
  char name[128];
  for (const char* suffix : suffixes) {
    const size_t base_len = std::strlen(base_name);
    const size_t suffix_len = std::strlen(suffix);
    if (base_len + suffix_len >= sizeof(name))
      continue;
    std::memcpy(name, base_name, base_len);
    std::memcpy(name + base_len, suffix, suffix_len + 1);
    uint32_t handle = 0;
    if (kernel_dynlib_handle(pid, name, &handle) == 0 && handle != 0)
      return handle;
  }
  return 0;
}

bool hook_module_fn(pid_t pid, const char* base_name, uintptr_t fn_offset,
                    void* hook_fn, DecryptFn* original, const char* tag,
                    bool* installed) {
  if (*installed)
    return true;
  const uint32_t handle = find_module_handle(pid, base_name);
  if (handle == 0)
    return false;
  const intptr_t base = kernel_dynlib_mapbase_addr(pid, handle);
  if (base <= 0) {
    PFE_LOGE("rnps: %s handle=0x%x mapbase failed (%ld)", tag, handle,
             static_cast<long>(base));
    return false;
  }
  const uintptr_t target = static_cast<uintptr_t>(base) + fn_offset;
  const uint8_t* code = reinterpret_cast<const uint8_t*>(target);
  if (std::memcmp(code, kDecryptPrologue, sizeof(kDecryptPrologue)) != 0) {
    PFE_LOGE("rnps: %s unexpected code at %p (base=%p): %02x %02x %02x %02x",
             tag, reinterpret_cast<void*>(target), reinterpret_cast<void*>(base),
             code[0], code[1], code[2], code[3]);
    return false;
  }
  DetourHandle detour{};
  void** original_slot = reinterpret_cast<void**>(original);
  if (!InstallDetourWithHandle(target, hook_fn, original_slot, &detour, true)) {
    PFE_LOGE("rnps: %s detour install failed at %p", tag,
             reinterpret_cast<void*>(target));
    return false;
  }
  *installed = true;
  PFE_LOGI("rnps: hooked %s decrypt wrapper at %p (base=%p offset=0x%llx)", tag,
           reinterpret_cast<void*>(target), reinterpret_cast<void*>(base),
           static_cast<unsigned long long>(fn_offset));
  return true;
}

} // namespace

bool install() {
  const pid_t pid = ::getpid();
  bool any = false;
  if (hook_module_fn(pid, "libSceRnpsBundle", kRnpsBundleDecryptOffset,
                     reinterpret_cast<void*>(&decrypt_hook_rnps_bundle),
                     &g_orig_rnps_bundle, "libSceRnpsBundle",
                     &g_rnps_target_installed)) {
    any = true;
  }
  if (hook_module_fn(pid, "libNativeExtensions", kNativeExtDecryptOffset,
                     reinterpret_cast<void*>(&decrypt_hook_native_ext),
                     &g_orig_native_ext, "libNativeExtensions",
                     &g_native_ext_target_installed)) {
    any = true;
  }
  if (!any && !g_logged_waiting) {
    g_logged_waiting = true;
    PFE_LOGW("rnps: waiting for libSceRnpsBundle/libNativeExtensions in "
             "pid=%d",
             static_cast<int>(pid));
  }
  return any;
}

bool is_installed() {
  return g_rnps_target_installed || g_native_ext_target_installed;
}

} // namespace pfe::rnps
