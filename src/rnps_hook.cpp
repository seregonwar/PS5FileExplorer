#include "rnps_hook.hpp"

#include "elf_symbols.hpp"
#include "logging.hpp"
#include "rnps_patch.hpp"

#include <ps5/kernel.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

extern "C" int sceKernelMprotect(void* addr, size_t len, int prot);
extern "C" int kernel_dynlib_path(pid_t pid, uint32_t handle, char* path,
                                  size_t path_size);

namespace pfe::rnps {
namespace {

// libSceRnpsBundle export `t8toeP54Mx8` imported by libNativeExtensions as
// `t8toeP54Mx8#J#K`. Signature:
//   int verify_decrypt(void* bundle, uint32_t size, uint32_t* out_offset,
//                      uint32_t* out_size, void* options, void* ctx);
using RnpsVerifyDecryptFn = int (*)(void* buffer, uint32_t size,
                                    uint32_t* out_offset, uint32_t* out_size,
                                    void* options, void* context);

constexpr uintptr_t kNativeExtGotSlotOffset = 0x980b8;
constexpr uintptr_t kRnpsVerifyDecryptOffset = 0x14d0;

const char* const kNativeExtPaths[] = {
    "/system_ex/common_ex/lib/libNativeExtensions.sprx",
    "/system/common_ex/lib/libNativeExtensions.sprx",
};
const char* const kRnpsBundlePaths[] = {
    "/system_ex/common_ex/lib/libSceRnpsBundle.sprx",
    "/system/common_ex/lib/libSceRnpsBundle.sprx",
};

RnpsVerifyDecryptFn g_orig_verify_decrypt = nullptr;
bool g_installed = false;
bool g_logged_waiting = false;
bool g_logged_non_settings = false;

void log_non_settings_bundle(const uint8_t* buffer, uint32_t size) {
  if (g_logged_non_settings)
    return;
  g_logged_non_settings = true;
  if (!buffer || size < 0x30)
    return;
  char magic[9] = {};
  std::memcpy(magic, buffer, 8);
  uint32_t hbc_off = 0, len_a = 0, len_b = 0, sig_off = 0;
  std::memcpy(&hbc_off, buffer + 0x1c, 4);
  std::memcpy(&len_a, buffer + 0x20, 4);
  std::memcpy(&len_b, buffer + 0x24, 4);
  std::memcpy(&sig_off, buffer + 0x28, 4);
  PFE_LOGI("rnps: decrypt hook hit (magic=%s size=%u hbc=0x%x len=0x%x/0x%x "
           "sig=0x%x)",
           magic, size, hbc_off, len_a, len_b, sig_off);
}

void process_decrypted_buffer(void* buffer, uint32_t size) {
  if (!buffer || size < 0x40)
    return;
  size_t required = 0;
  const PatchResult result = patch_settings_bundle(
      static_cast<uint8_t*>(buffer), size, &required);
  switch (result) {
  case PatchResult::kPatched:
    PFE_LOGI("rnps: patched Settings bundle (capacity=%u new_total=%zu)",
             size, required);
    break;
  case PatchResult::kAlreadyPatched:
    PFE_LOGD("rnps: Settings bundle already patched");
    break;
  case PatchResult::kTooSmall:
    PFE_LOGE("rnps: decrypt buffer too small (%u < %zu) for Settings patch",
             size, required);
    break;
  case PatchResult::kInvalid:
    PFE_LOGE("rnps: Settings bundle patch failed validation");
    break;
  case PatchResult::kNotSettingsBundle:
    log_non_settings_bundle(static_cast<const uint8_t*>(buffer), size);
    break;
  }
}

int rnps_verify_decrypt_hook(void* buffer, uint32_t size,
                             uint32_t* out_offset, uint32_t* out_size,
                             void* options, void* context) {
  if (!g_orig_verify_decrypt)
    return -1;
  const int rc = g_orig_verify_decrypt(buffer, size, out_offset, out_size,
                                       options, context);
  if (rc == 0 && buffer)
    process_decrypted_buffer(buffer, size);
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

template <size_t N>
bool resolve_import_slot(const char* const (&paths)[N], const char* symbol,
                         uint64_t* slot_vaddr) {
  for (const char* path : paths) {
    if (pfe::elf::find_import_got_slot(path, symbol, slot_vaddr))
      return true;
  }
  return false;
}

template <size_t N>
bool resolve_export_value(const char* const (&paths)[N], const char* symbol,
                          uint64_t* export_value) {
  for (const char* path : paths) {
    if (pfe::elf::find_export_address(path, symbol, export_value))
      return true;
  }
  return false;
}

bool make_page_writable(pid_t pid, uintptr_t address) {
  const uintptr_t page = address & ~static_cast<uintptr_t>(0xfff);
  const int rw = PROT_READ | PROT_WRITE;
  // The GOT normally lives in a writable LOAD segment; if RELRO made the page
  // read-only, restore write access through the normal mprotect path first.
  const int user_rc =
      sceKernelMprotect(reinterpret_cast<void*>(page), 0x1000, rw);
  if (user_rc >= 0)
    return true;
  const int kernel_rc =
      kernel_mprotect(pid, static_cast<intptr_t>(page), 0x1000, rw);
  if (kernel_rc != 0) {
    PFE_LOGE("rnps: mprotect(%p, RW) failed user=%d kernel=%d",
             reinterpret_cast<void*>(page), user_rc, kernel_rc);
    return false;
  }
  return true;
}

} // namespace

bool install() {
  if (g_installed)
    return true;
  const pid_t pid = ::getpid();

  const uint32_t native_handle = find_module_handle(pid, "libNativeExtensions");
  const uint32_t rnps_handle = find_module_handle(pid, "libSceRnpsBundle");
  if (native_handle == 0 || rnps_handle == 0) {
    if (!g_logged_waiting) {
      g_logged_waiting = true;
      PFE_LOGW("rnps: waiting for libNativeExtensions/libSceRnpsBundle in "
               "pid=%d (native=%u rnps=%u)",
               static_cast<int>(pid), native_handle, rnps_handle);
    }
    return false;
  }

  const intptr_t native_base = kernel_dynlib_mapbase_addr(pid, native_handle);
  const intptr_t rnps_base = kernel_dynlib_mapbase_addr(pid, rnps_handle);
  if (native_base <= 0 || rnps_base <= 0) {
    PFE_LOGE("rnps: mapbase failed (native=%ld rnps=%ld)",
             static_cast<long>(native_base), static_cast<long>(rnps_base));
    return false;
  }

  // Resolve the import GOT slot offset and export function offset from the
  // actual firmware ELF files on disk. This keeps the hook independent of
  // firmware build layout changes.
  //
  // In the SceShellUI sandbox the modules live under a randomized root prefix
  // (shown as /BPULg0aJGU/... in crash reports), so ask the kernel for the
  // module's own path first.
  char native_path[1024] = {};
  char rnps_path[1024] = {};
  const bool native_path_ok =
      kernel_dynlib_path(pid, native_handle, native_path,
                         sizeof(native_path)) == 0 &&
      native_path[0] != '\0';
  const bool rnps_path_ok =
      kernel_dynlib_path(pid, rnps_handle, rnps_path, sizeof(rnps_path)) ==
          0 &&
      rnps_path[0] != '\0';
  if (!native_path_ok)
    native_path[0] = '\0';
  if (!rnps_path_ok)
    rnps_path[0] = '\0';
  PFE_LOGI("rnps: module paths: native=%s rnps=%s",
           native_path[0] ? native_path : "(unknown)",
           rnps_path[0] ? rnps_path : "(unknown)");

  uint64_t slot_vaddr = 0;
  uint64_t verify_vaddr = 0;
  bool slot_from_file =
      native_path[0] &&
      pfe::elf::find_import_got_slot(native_path, "t8toeP54Mx8", &slot_vaddr);
  if (!slot_from_file)
    slot_from_file = resolve_import_slot(kNativeExtPaths, "t8toeP54Mx8",
                                          &slot_vaddr);
  bool export_from_file =
      rnps_path[0] &&
      pfe::elf::find_export_address(rnps_path, "t8toeP54Mx8", &verify_vaddr);
  if (!export_from_file)
    export_from_file = resolve_export_value(kRnpsBundlePaths, "t8toeP54Mx8",
                                            &verify_vaddr);

  if (!slot_from_file) {
    slot_vaddr = kNativeExtGotSlotOffset;
    PFE_LOGW("rnps: GOT slot lookup from firmware failed (errno=%d); using "
             "0x%llx",
             errno, static_cast<unsigned long long>(slot_vaddr));
  }
  if (!export_from_file) {
    verify_vaddr = kRnpsVerifyDecryptOffset;
    PFE_LOGW("rnps: export lookup from firmware failed (errno=%d); using "
             "0x%llx",
             errno, static_cast<unsigned long long>(verify_vaddr));
  }
  const uintptr_t verify_addr =
      static_cast<uintptr_t>(rnps_base) + static_cast<uintptr_t>(verify_vaddr);

  // Patch the writable GOT slot used by libNativeExtensions for the
  // `t8toeP54Mx8#J#K` import. Never read or write PS5 execute-only code pages;
  // the slot lives in the module's RW data segment.
  const uintptr_t slot_addr =
      static_cast<uintptr_t>(native_base) + static_cast<uintptr_t>(slot_vaddr);

  if (!make_page_writable(pid, slot_addr))
    return false;

  void* old_slot = nullptr;
  std::memcpy(&old_slot, reinterpret_cast<const void*>(slot_addr),
              sizeof(old_slot));

  g_orig_verify_decrypt =
      reinterpret_cast<RnpsVerifyDecryptFn>(verify_addr);
  const uint64_t hook_addr =
      static_cast<uint64_t>(reinterpret_cast<uintptr_t>(
          &rnps_verify_decrypt_hook));
  __atomic_store_n(reinterpret_cast<uint64_t*>(slot_addr), hook_addr,
                   __ATOMIC_RELEASE);
  g_installed = true;

  PFE_LOGI("rnps: hooked libNativeExtensions t8toeP54Mx8 GOT slot %p "
           "(old=%p hook=%p orig=%p native_base=%p rnps_base=%p "
           "slot_va=0x%llx export_va=0x%llx file_slot=%d file_export=%d)",
           reinterpret_cast<void*>(slot_addr), old_slot,
           reinterpret_cast<void*>(hook_addr),
           reinterpret_cast<void*>(verify_addr),
           reinterpret_cast<void*>(native_base),
           reinterpret_cast<void*>(rnps_base),
           static_cast<unsigned long long>(slot_vaddr),
           static_cast<unsigned long long>(verify_vaddr), slot_from_file,
           export_from_file);
  return true;
}

bool is_installed() { return g_installed; }

} // namespace pfe::rnps
