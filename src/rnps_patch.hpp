#pragma once

#include <cstddef>
#include <cstdint>

namespace pfe::rnps {

enum class PatchResult {
  kPatched,
  kAlreadyPatched,
  kNotSettingsBundle,
  kInvalid,
  kTooSmall,
};

// Patches a decrypted in-memory NPXS40008 (rnps-settings) RNPS bundle so the
// React Native Settings app exposes a top-level File Explorer item that opens
// the Debug Settings native page. The buffer capacity is the amount of memory
// available after the RNPS bundle data (usually the original encrypted file
// size, which leaves enough room for the +136 byte HBC growth and trailer).
PatchResult patch_settings_bundle(uint8_t* bundle, size_t capacity,
                                  size_t* required_out = nullptr);

// Expected sizes for diagnostics/tests.
constexpr uint32_t kSettingsOldHbcLength = 0x4ba2c0u;
constexpr uint32_t kSettingsNewHbcLength = 0x4ba348u;
constexpr uint32_t kSettingsHbcOffset = 0xb30u;
constexpr uint32_t kSettingsOldSignatureOffset = 0x4badf0u;
constexpr uint32_t kSettingsNewSignatureOffset = 0x4bae78u;
constexpr uint32_t kSettingsSignatureSize = 0x180u;
constexpr size_t kSettingsNewBundleSize = 0x4baff8u;

} // namespace pfe::rnps
