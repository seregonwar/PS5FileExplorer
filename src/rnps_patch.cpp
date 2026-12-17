#include "rnps_patch.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace pfe::rnps {
namespace {

constexpr uint32_t kHeaderSize = 128;
constexpr uint32_t kFuncHeaderSize = 16;
constexpr uint32_t kFunctionCount = 26852;
constexpr uint32_t kOldStringKindCount = 3;
constexpr uint32_t kIdentifierCount = 19957;
constexpr uint32_t kOldStringCount = 36487;
constexpr uint32_t kOverflowStringCount = 66;
constexpr uint32_t kOldStringStorageSize = 0xfd828;
constexpr uint32_t kBigIntCount = 0;
constexpr uint32_t kBigIntStorageSize = 0;
constexpr uint32_t kRegExpCount = 70;
constexpr uint32_t kRegExpStorageSize = 0x173b;
constexpr uint32_t kArrayBufferSize = 0x1949;
constexpr uint32_t kObjKeyBufferSize = 0x4b19;
constexpr uint32_t kObjValueBufferSize = 0xd880;
constexpr uint32_t kCjsModuleCount = 0;
constexpr uint32_t kFunctionSourceCount = 1629;
constexpr uint32_t kOldDebugInfoOffset = 0x4ba298;
constexpr uint32_t kOldInstOffset = 0x1b3148;

constexpr uint32_t kAddedStringStorageSize = 40;
constexpr uint32_t kAddedStringCount = 3;
constexpr uint32_t kPrefixShift = 56;
constexpr uint32_t kBytecodeGrow = 77;
constexpr uint32_t kAlignmentPad = 3;
constexpr uint32_t kBytecodeShiftAfter = kPrefixShift + kBytecodeGrow; // 133
constexpr uint32_t kInfoShift = kBytecodeShiftAfter + kAlignmentPad;     // 136
constexpr uint32_t kInstTailShift = kBytecodeGrow + kAlignmentPad;       // 80

constexpr uint32_t kTargetFunction = 6486;
constexpr uint32_t kTargetFunctionOldOffset = 0x2715fau;
constexpr uint32_t kTargetFunctionOldSize = 657;
constexpr uint32_t kTargetFunctionNewSize = 734;
constexpr uint32_t kArrayLengthPatchOffset = 64;
constexpr uint8_t kOldArrayLength = 0x0d;
constexpr uint8_t kNewArrayLength = 0x0e;
constexpr uint32_t kInsertOffset = 647;
constexpr uint32_t kTailSize = 10;
constexpr uint32_t kBytecodeEndOld = 0x4b53b4;

constexpr uint8_t kRnpsMagic[8] = {'R', 'N', 'P', 'S', 'H', 'E', 'D', 'R'};
constexpr uint8_t kHbcMagic[8] = {0xc6, 0x1f, 0xbc, 0x03,
                                  0xc1, 0x03, 0x19, 0x1f};
constexpr uint8_t kSourceHash[20] = {
    0x4f, 0x1a, 0xe4, 0xb6, 0x78, 0x6c, 0xc9, 0x66, 0x46, 0xe1,
    0x4e, 0xec, 0x92, 0x3d, 0x09, 0xc3, 0xc0, 0x31, 0xe9, 0x80};

// New Hermes bytecode appended before the final `PutById ... 'default'` and
// `Ret` of module 495. It constructs the 14th top-level Settings item:
//   {itemId:'id_fileexplorer', label:'File Explorer',
//    testID:'fileexplorer', icon:'storage',
//    target:{type:'screen', screen:screenNames.DebugSettingsScreen}}
// and stores it at array index 13.
constexpr uint8_t kNewItemCode[] = {
    0x03, 0x01, 0x03, 0x08, 0x71, 0x0a, 0xd8, 0x00, 0x3d, 0x08, 0x0a,
    0xc9, 0x35, 0x0a, 0x04, 0x03, 0xd9, 0x00, 0x35, 0x0a, 0x0a, 0x00,
    0x92, 0x64, 0x3d, 0x08, 0x0a, 0xd8, 0x03, 0x09, 0x71, 0x0a, 0x87,
    0x8e, 0x3e, 0x09, 0x0a, 0x9f, 0x00, 0x71, 0x0a, 0x88, 0x8e, 0x3e,
    0x09, 0x0a, 0xa4, 0x00, 0x71, 0x0a, 0x89, 0x8e, 0x3e, 0x09, 0x0a,
    0xeb, 0x00, 0x71, 0x0a, 0x63, 0x44, 0x3e, 0x09, 0x0a, 0x93, 0x00,
    0x3e, 0x09, 0x08, 0xea, 0x00, 0x6c, 0x03, 0x0d, 0x44, 0x01, 0x09};
static_assert(sizeof(kNewItemCode) == kBytecodeGrow,
              "new Settings item bytecode must add 77 bytes");

uint32_t read_u32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

void write_u32(uint8_t* p, uint32_t value) {
  p[0] = static_cast<uint8_t>(value & 0xff);
  p[1] = static_cast<uint8_t>((value >> 8) & 0xff);
  p[2] = static_cast<uint8_t>((value >> 16) & 0xff);
  p[3] = static_cast<uint8_t>((value >> 24) & 0xff);
}

uint32_t align4(uint32_t value) { return (value + 3u) & ~3u; }

struct Sha1 {
  uint32_t h[5];
  uint64_t bits;
  uint8_t block[64];
  uint32_t used;

  Sha1() { reset(); }

  void reset() {
    h[0] = 0x67452301u;
    h[1] = 0xefcdab89u;
    h[2] = 0x98badcfeu;
    h[3] = 0x10325476u;
    h[4] = 0xc3d2e1f0u;
    bits = 0;
    used = 0;
  }

  static uint32_t rol(uint32_t v, uint32_t n) {
    return (v << n) | (v >> (32 - n));
  }

  void transform(const uint8_t* p) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) {
      w[i] = (static_cast<uint32_t>(p[i * 4]) << 24) |
             (static_cast<uint32_t>(p[i * 4 + 1]) << 16) |
             (static_cast<uint32_t>(p[i * 4 + 2]) << 8) |
             static_cast<uint32_t>(p[i * 4 + 3]);
    }
    for (int i = 16; i < 80; ++i)
      w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
      uint32_t f = 0, k = 0;
      if (i < 20) {
        f = (b & c) | ((~b) & d);
        k = 0x5a827999u;
      } else if (i < 40) {
        f = b ^ c ^ d;
        k = 0x6ed9eba1u;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x8f1bbcdcu;
      } else {
        f = b ^ c ^ d;
        k = 0xca62c1d6u;
      }
      const uint32_t temp = rol(a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = rol(b, 30);
      b = a;
      a = temp;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
  }

  void update(const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
      block[used++] = data[i];
      if (used == 64) {
        transform(block);
        bits += 512;
        used = 0;
      }
    }
  }

  void finish(uint8_t out[20]) {
    const uint64_t total_bits = bits + static_cast<uint64_t>(used) * 8;
    block[used++] = 0x80;
    if (used > 56) {
      while (used < 64)
        block[used++] = 0;
      transform(block);
      used = 0;
    }
    while (used < 56)
      block[used++] = 0;
    for (int i = 7; i >= 0; --i)
      block[56 + (7 - i)] = static_cast<uint8_t>((total_bits >> (i * 8)) & 0xff);
    transform(block);
    for (int i = 0; i < 5; ++i) {
      out[i * 4] = static_cast<uint8_t>((h[i] >> 24) & 0xff);
      out[i * 4 + 1] = static_cast<uint8_t>((h[i] >> 16) & 0xff);
      out[i * 4 + 2] = static_cast<uint8_t>((h[i] >> 8) & 0xff);
      out[i * 4 + 3] = static_cast<uint8_t>(h[i] & 0xff);
    }
  }
};

struct LargeFunctionRecord {
  uint32_t old_abs;
  uint32_t old_offset;
  uint32_t old_size;
};

bool build_patched_hbc(const uint8_t* src, uint8_t* dst) {
  if (std::memcmp(src, kHbcMagic, sizeof(kHbcMagic)) != 0 ||
      read_u32(src + 8) != 89 ||
      std::memcmp(src + 12, kSourceHash, sizeof(kSourceHash)) != 0 ||
      read_u32(src + 32) != kSettingsOldHbcLength ||
      read_u32(src + 40) != kFunctionCount ||
      read_u32(src + 44) != kOldStringKindCount ||
      read_u32(src + 48) != kIdentifierCount ||
      read_u32(src + 52) != kOldStringCount ||
      read_u32(src + 56) != kOverflowStringCount ||
      read_u32(src + 60) != kOldStringStorageSize ||
      read_u32(src + 64) != kBigIntCount ||
      read_u32(src + 68) != kBigIntStorageSize ||
      read_u32(src + 72) != kRegExpCount ||
      read_u32(src + 76) != kRegExpStorageSize ||
      read_u32(src + 80) != kArrayBufferSize ||
      read_u32(src + 84) != kObjKeyBufferSize ||
      read_u32(src + 88) != kObjValueBufferSize ||
      read_u32(src + 96) != kCjsModuleCount ||
      read_u32(src + 100) != kFunctionSourceCount ||
      read_u32(src + 104) != kOldDebugInfoOffset) {
    return false;
  }

  const uint32_t old_func_headers_off = kHeaderSize;
  uint32_t off = old_func_headers_off + kFunctionCount * kFuncHeaderSize;
  off = align4(off);
  const uint32_t old_string_kinds_off = off;
  off = align4(off + kOldStringKindCount * 4u);
  const uint32_t old_ident_hashes_off = off;
  off = align4(off + kIdentifierCount * 4u);
  const uint32_t old_string_table_off = off;
  off = align4(off + kOldStringCount * 4u);
  const uint32_t old_overflow_table_off = off;
  off = align4(off + kOverflowStringCount * 8u);
  const uint32_t old_string_storage_off = off;
  off = align4(off + kOldStringStorageSize);
  const uint32_t old_array_buffer_off = off;
  off = align4(off + kArrayBufferSize);
  const uint32_t old_obj_key_buffer_off = off;
  off = align4(off + kObjKeyBufferSize);
  const uint32_t old_obj_value_buffer_off = off;
  off = align4(off + kObjValueBufferSize);
  const uint32_t old_regexp_table_off = off;
  off = align4(off + kRegExpCount * 8u);
  const uint32_t old_regexp_storage_off = off;
  off = align4(off + kRegExpStorageSize);
  off = align4(off + kCjsModuleCount * 8u);
  if (off != kOldInstOffset)
    return false;

  const uint32_t old_inst_len =
      kSettingsOldHbcLength - kOldInstOffset;
  const uint8_t* old_inst = src + kOldInstOffset;

  // Gather function header metadata, validate bytecode layout, and locate the
  // two overflowed (large-header) functions.
  uint32_t bytecode_end = 0;
  uint32_t func6486_offset = 0;
  uint32_t func6486_size = 0;
  LargeFunctionRecord large[2] = {};
  uint32_t large_count = 0;

  for (uint32_t i = 0; i < kFunctionCount; ++i) {
    const uint8_t* fh = src + old_func_headers_off + i * kFuncHeaderSize;
    const uint32_t w0 = read_u32(fh);
    const uint32_t w1 = read_u32(fh + 4);
    const uint32_t w2 = read_u32(fh + 8);
    const uint32_t flags = read_u32(fh + 12) >> 24;
    const bool overflowed = ((flags >> 5) & 1u) != 0;
    uint32_t actual_offset = 0;
    uint32_t actual_size = 0;
    if (overflowed) {
      const uint64_t old_abs =
          (static_cast<uint64_t>(w2 & 0x1ffffffu) << 16) |
          static_cast<uint64_t>(w0 & 0xffffu);
      if (old_abs + 32u > kSettingsOldHbcLength || large_count >= 2)
        return false;
      actual_offset = read_u32(src + old_abs);
      actual_size = read_u32(src + old_abs + 8);
      if (read_u32(src + old_abs + 16) != old_abs)
        return false;
      large[large_count++] = {static_cast<uint32_t>(old_abs),
                              actual_offset, actual_size};
    } else {
      actual_offset = w0 & 0x1ffffffu;
      actual_size = w1 & 0x7fffu;
    }
    if (actual_offset + actual_size > kSettingsOldHbcLength ||
        actual_offset + actual_size > kSettingsOldHbcLength - 20u)
      return false;
    if (actual_offset + actual_size > bytecode_end)
      bytecode_end = actual_offset + actual_size;
    if (i == kTargetFunction) {
      func6486_offset = actual_offset;
      func6486_size = actual_size;
      if (overflowed)
        return false;
    }
  }
  if (large_count != 2 || bytecode_end != kBytecodeEndOld ||
      func6486_offset != kTargetFunctionOldOffset ||
      func6486_size != kTargetFunctionOldSize)
    return false;

  const uint8_t* old_bc =
      old_inst + (kTargetFunctionOldOffset - kOldInstOffset);
  if (old_bc[kArrayLengthPatchOffset] != kOldArrayLength)
    return false;

  const uint32_t new_hbc_len = kSettingsNewHbcLength;
  std::memset(dst, 0, new_hbc_len);

  // Header
  std::memcpy(dst, src, kHeaderSize);
  write_u32(dst + 32, new_hbc_len);
  write_u32(dst + 44, kOldStringKindCount + 1u);
  write_u32(dst + 52, kOldStringCount + kAddedStringCount);
  write_u32(dst + 60, kOldStringStorageSize + kAddedStringStorageSize);
  write_u32(dst + 104, kOldDebugInfoOffset + kInfoShift);

  // New section offsets after inserting string kinds/table/storage entries.
  off = align4(kHeaderSize + kFunctionCount * kFuncHeaderSize);
  const uint32_t new_string_kinds_off = off;
  off = align4(off + (kOldStringKindCount + 1u) * 4u);
  const uint32_t new_ident_hashes_off = off;
  off = align4(off + kIdentifierCount * 4u);
  const uint32_t new_string_table_off = off;
  off = align4(off + (kOldStringCount + kAddedStringCount) * 4u);
  const uint32_t new_overflow_table_off = off;
  off = align4(off + kOverflowStringCount * 8u);
  const uint32_t new_string_storage_off = off;
  off = align4(off + kOldStringStorageSize + kAddedStringStorageSize);
  const uint32_t new_array_buffer_off = off;
  off = align4(off + kArrayBufferSize);
  const uint32_t new_obj_key_buffer_off = off;
  off = align4(off + kObjKeyBufferSize);
  const uint32_t new_obj_value_buffer_off = off;
  off = align4(off + kObjValueBufferSize);
  const uint32_t new_regexp_table_off = off;
  off = align4(off + kRegExpCount * 8u);
  const uint32_t new_regexp_storage_off = off;
  off = align4(off + kRegExpStorageSize);
  off = align4(off + kCjsModuleCount * 8u);
  const uint32_t new_inst_offset = off;
  if (new_inst_offset != kOldInstOffset + kPrefixShift)
    return false;

  // Function headers (bit-packed, 16 bytes each).
  for (uint32_t i = 0; i < kFunctionCount; ++i) {
    const uint8_t* old_fh =
        src + old_func_headers_off + i * kFuncHeaderSize;
    uint8_t* new_fh =
        dst + kHeaderSize + i * kFuncHeaderSize;
    std::memcpy(new_fh, old_fh, kFuncHeaderSize);
    uint32_t w0 = read_u32(new_fh);
    uint32_t w1 = read_u32(new_fh + 4);
    uint32_t w2 = read_u32(new_fh + 8);
    const uint32_t flags = read_u32(new_fh + 12) >> 24;
    const bool overflowed = ((flags >> 5) & 1u) != 0;
    if (overflowed) {
      const uint64_t old_abs =
          (static_cast<uint64_t>(w2 & 0x1ffffffu) << 16) |
          static_cast<uint64_t>(w0 & 0xffffu);
      const uint64_t new_abs = old_abs + kInfoShift;
      w0 = (w0 & 0xfe000000u) | static_cast<uint32_t>(new_abs & 0xffffu);
      w2 = (w2 & 0xfe000000u) |
           static_cast<uint32_t>((new_abs >> 16) & 0x1ffffffu);
    } else {
      const uint32_t old_func_offset = w0 & 0x1ffffffu;
      uint32_t new_func_offset = old_func_offset + kPrefixShift;
      if (old_func_offset > kTargetFunctionOldOffset)
        new_func_offset += kBytecodeGrow;
      const uint32_t old_info = w2 & 0x1ffffffu;
      w0 = (w0 & 0xfe000000u) | (new_func_offset & 0x1ffffffu);
      w2 = (w2 & 0xfe000000u) |
           ((old_info + kInfoShift) & 0x1ffffffu);
    }
    if (i == kTargetFunction)
      w1 = (w1 & 0xffff8000u) | kTargetFunctionNewSize;
    write_u32(new_fh, w0);
    write_u32(new_fh + 4, w1);
    write_u32(new_fh + 8, w2);
  }

  // String kinds: existing entries plus a new run of three String entries.
  std::memcpy(dst + new_string_kinds_off, src + old_string_kinds_off,
              kOldStringKindCount * 4u);
  write_u32(dst + new_string_kinds_off + kOldStringKindCount * 4u,
            kAddedStringCount);

  std::memcpy(dst + new_ident_hashes_off, src + old_ident_hashes_off,
              kIdentifierCount * 4u);

  // String table and storage: append the three menu strings.
  std::memcpy(dst + new_string_table_off, src + old_string_table_off,
              kOldStringCount * 4u);
  constexpr char kStrItemId[] = "id_fileexplorer";
  constexpr char kStrLabel[] = "File Explorer";
  constexpr char kStrTestId[] = "fileexplorer";
  const uint32_t str0_off = kOldStringStorageSize;
  const uint32_t str1_off = str0_off + sizeof(kStrItemId) - 1;
  const uint32_t str2_off = str1_off + sizeof(kStrLabel) - 1;
  auto string_entry = [](uint32_t offset, uint32_t length) -> uint32_t {
    return (offset << 1) | (length << 24);
  };
  write_u32(dst + new_string_table_off + kOldStringCount * 4u,
            string_entry(str0_off, sizeof(kStrItemId) - 1));
  write_u32(dst + new_string_table_off + (kOldStringCount + 1u) * 4u,
            string_entry(str1_off, sizeof(kStrLabel) - 1));
  write_u32(dst + new_string_table_off + (kOldStringCount + 2u) * 4u,
            string_entry(str2_off, sizeof(kStrTestId) - 1));

  std::memcpy(dst + new_overflow_table_off, src + old_overflow_table_off,
              kOverflowStringCount * 8u);
  std::memcpy(dst + new_string_storage_off, src + old_string_storage_off,
              kOldStringStorageSize);
  std::memcpy(dst + new_string_storage_off + str0_off, kStrItemId,
              sizeof(kStrItemId) - 1);
  std::memcpy(dst + new_string_storage_off + str1_off, kStrLabel,
              sizeof(kStrLabel) - 1);
  std::memcpy(dst + new_string_storage_off + str2_off, kStrTestId,
              sizeof(kStrTestId) - 1);

  std::memcpy(dst + new_array_buffer_off, src + old_array_buffer_off,
              kArrayBufferSize);
  std::memcpy(dst + new_obj_key_buffer_off, src + old_obj_key_buffer_off,
              kObjKeyBufferSize);
  std::memcpy(dst + new_obj_value_buffer_off, src + old_obj_value_buffer_off,
              kObjValueBufferSize);
  std::memcpy(dst + new_regexp_table_off, src + old_regexp_table_off,
              kRegExpCount * 8u);
  std::memcpy(dst + new_regexp_storage_off, src + old_regexp_storage_off,
              kRegExpStorageSize);

  // Bytecode / info / debug tail.
  uint8_t* new_inst = dst + new_inst_offset;
  const uint32_t func_start_rel = kTargetFunctionOldOffset - kOldInstOffset;
  const uint32_t old_func_end_rel = func_start_rel + kTargetFunctionOldSize;
  const uint32_t bytecode_end_rel = kBytecodeEndOld - kOldInstOffset;
  if (old_func_end_rel > bytecode_end_rel ||
      bytecode_end_rel > old_inst_len)
    return false;

  std::memcpy(new_inst, old_inst, func_start_rel);
  uint8_t* new_bc = new_inst + func_start_rel;
  std::memcpy(new_bc, old_bc, kArrayLengthPatchOffset);
  new_bc[kArrayLengthPatchOffset] = kNewArrayLength;
  const uint32_t body_len =
      kTargetFunctionOldSize - kTailSize -
      (kArrayLengthPatchOffset + 1u);
  std::memcpy(new_bc + kArrayLengthPatchOffset + 1u,
              old_bc + kArrayLengthPatchOffset + 1u, body_len);
  std::memcpy(new_bc + kInsertOffset, kNewItemCode, sizeof(kNewItemCode));
  std::memcpy(new_bc + kInsertOffset + sizeof(kNewItemCode),
              old_bc + kTargetFunctionOldSize - kTailSize, kTailSize);

  const uint32_t remaining = bytecode_end_rel - old_func_end_rel;
  std::memcpy(new_bc + kTargetFunctionNewSize,
              old_inst + old_func_end_rel, remaining);
  const uint32_t new_tail_rel = bytecode_end_rel + kInstTailShift;
  const uint32_t old_tail_len = old_inst_len - bytecode_end_rel;
  if (new_inst_offset + new_tail_rel + old_tail_len != new_hbc_len)
    return false;
  std::memcpy(new_inst + new_tail_rel, old_inst + bytecode_end_rel,
              old_tail_len);

  // Update the two overflowed function headers stored in the info tail.
  for (uint32_t i = 0; i < large_count; ++i) {
    const uint32_t old_abs = large[i].old_abs;
    const uint32_t new_abs = old_abs + kInfoShift;
    if (new_abs + 32u > new_hbc_len ||
        read_u32(dst + new_abs) != large[i].old_offset ||
        read_u32(dst + new_abs + 16) != old_abs)
      return false;
    uint32_t new_func_offset = large[i].old_offset + kPrefixShift;
    if (large[i].old_offset > kTargetFunctionOldOffset)
      new_func_offset += kBytecodeGrow;
    write_u32(dst + new_abs, new_func_offset);
    write_u32(dst + new_abs + 16, new_abs);
  }

  // Recompute the Hermes bytecode SHA-1 footer (last 20 bytes).
  Sha1 sha1;
  sha1.update(dst, new_hbc_len - 20u);
  sha1.finish(dst + new_hbc_len - 20u);
  return true;
}

} // namespace

PatchResult patch_settings_bundle(uint8_t* bundle, size_t capacity,
                                  size_t* required_out) {
  if (required_out)
    *required_out = kSettingsNewBundleSize;
  if (!bundle || capacity < kHeaderSize)
    return PatchResult::kInvalid;
  if (std::memcmp(bundle, kRnpsMagic, sizeof(kRnpsMagic)) != 0)
    return PatchResult::kNotSettingsBundle;

  const uint32_t hbc_offset = read_u32(bundle + 0x1c);
  if (hbc_offset != kSettingsHbcOffset)
    return PatchResult::kNotSettingsBundle;
  if (capacity < static_cast<size_t>(hbc_offset) + kHeaderSize)
    return PatchResult::kInvalid;

  const uint32_t hbc_len_a = read_u32(bundle + 0x20);
  const uint32_t hbc_len_b = read_u32(bundle + 0x24);
  const uint32_t sig_offset = read_u32(bundle + 0x28);
  if (hbc_len_a == kSettingsNewHbcLength &&
      hbc_len_b == kSettingsNewHbcLength &&
      sig_offset == kSettingsNewSignatureOffset) {
    return PatchResult::kAlreadyPatched;
  }
  if (hbc_len_a != kSettingsOldHbcLength ||
      hbc_len_b != kSettingsOldHbcLength ||
      sig_offset != kSettingsOldSignatureOffset)
    return PatchResult::kNotSettingsBundle;
  if (capacity < kSettingsHbcOffset + kSettingsOldHbcLength)
    return PatchResult::kInvalid;

  const uint8_t* hbc = bundle + hbc_offset;
  if (std::memcmp(hbc, kHbcMagic, sizeof(kHbcMagic)) != 0 ||
      read_u32(hbc + 8) != 89 ||
      std::memcmp(hbc + 12, kSourceHash, sizeof(kSourceHash)) != 0)
    return PatchResult::kNotSettingsBundle;

  if (capacity < kSettingsNewBundleSize)
    return PatchResult::kTooSmall;

  uint8_t* new_hbc =
      static_cast<uint8_t*>(std::malloc(kSettingsNewHbcLength));
  if (!new_hbc)
    return PatchResult::kInvalid;
  if (!build_patched_hbc(hbc, new_hbc)) {
    std::free(new_hbc);
    return PatchResult::kInvalid;
  }

  std::memmove(bundle + kSettingsNewSignatureOffset,
               bundle + kSettingsOldSignatureOffset,
               kSettingsSignatureSize);
  std::memcpy(bundle + hbc_offset, new_hbc, kSettingsNewHbcLength);
  std::free(new_hbc);

  write_u32(bundle + 0x20, kSettingsNewHbcLength);
  write_u32(bundle + 0x24, kSettingsNewHbcLength);
  write_u32(bundle + 0x28, kSettingsNewSignatureOffset);
  return PatchResult::kPatched;
}

} // namespace pfe::rnps
