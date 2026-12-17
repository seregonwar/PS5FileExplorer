#include "elf_symbols.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#if !defined(_WIN32)
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace pfe::elf {
namespace {

constexpr uint8_t kElfClass64 = 2;
constexpr uint8_t kElfDataLittle = 1;
constexpr uint32_t kPtLoad = 1;
constexpr uint32_t kPtDynamic = 2;

constexpr int64_t kDtNull = 0;
constexpr int64_t kDtPltrelsz = 2;
constexpr int64_t kDtHash = 4;
constexpr int64_t kDtStrtab = 5;
constexpr int64_t kDtSymtab = 6;
constexpr int64_t kDtRela = 7;
constexpr int64_t kDtRelasz = 8;
constexpr int64_t kDtRelaent = 9;
constexpr int64_t kDtStrsz = 10;
constexpr int64_t kDtSyment = 11;
constexpr int64_t kDtRel = 17;
constexpr int64_t kDtRelsz = 18;
constexpr int64_t kDtRelent = 19;
constexpr int64_t kDtPltrel = 20;
constexpr int64_t kDtJmprel = 23;

constexpr uint32_t kRx86_64GlobDat = 6;
constexpr uint32_t kRx86_64JumpSlot = 7;

struct LoadSegment {
  uint64_t offset;
  uint64_t vaddr;
  uint64_t filesz;
};

uint16_t read_u16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) |
         (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t read_u32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t read_u64(const uint8_t* p) {
  return static_cast<uint64_t>(p[0]) |
         (static_cast<uint64_t>(p[1]) << 8) |
         (static_cast<uint64_t>(p[2]) << 16) |
         (static_cast<uint64_t>(p[3]) << 24) |
         (static_cast<uint64_t>(p[4]) << 32) |
         (static_cast<uint64_t>(p[5]) << 40) |
         (static_cast<uint64_t>(p[6]) << 48) |
         (static_cast<uint64_t>(p[7]) << 56);
}

bool read_file(const char* path, std::vector<uint8_t>* out) {
  if (!path || !out)
    return false;
#if defined(_WIN32)
  std::FILE* file = std::fopen(path, "rb");
  if (!file)
    return false;
  if (std::fseek(file, 0, SEEK_END) != 0) {
    std::fclose(file);
    return false;
  }
  const long length = std::ftell(file);
  if (length <= 0) {
    std::fclose(file);
    return false;
  }
  if (std::fseek(file, 0, SEEK_SET) != 0) {
    std::fclose(file);
    return false;
  }
  out->resize(static_cast<size_t>(length));
  const size_t got = std::fread(out->data(), 1, out->size(), file);
  std::fclose(file);
  if (got != out->size()) {
    out->clear();
    return false;
  }
  return true;
#else
  const int fd = ::open(path, O_RDONLY);
  if (fd < 0)
    return false;
  struct stat st {};
  if (::fstat(fd, &st) != 0 || st.st_size <= 0) {
    ::close(fd);
    return false;
  }
  const size_t length = static_cast<size_t>(st.st_size);
  out->resize(length);
  size_t done = 0;
  while (done < length) {
    const ssize_t rc = ::read(fd, out->data() + done, length - done);
    if (rc < 0) {
      if (errno == EINTR)
        continue;
      ::close(fd);
      out->clear();
      return false;
    }
    if (rc == 0)
      break;
    done += static_cast<size_t>(rc);
  }
  ::close(fd);
  if (done != length) {
    out->clear();
    return false;
  }
  return true;
#endif
}

struct ElfFile {
  const uint8_t* data = nullptr;
  size_t size = 0;
  std::vector<LoadSegment> loads;

  uint32_t dynamic_offset = 0;
  uint32_t dynamic_size = 0;

  bool initialize(const std::vector<uint8_t>& bytes) {
    data = bytes.data();
    size = bytes.size();
    if (size < 64 || data[0] != 0x7f || data[1] != 'E' ||
        data[2] != 'L' || data[3] != 'F' || data[4] != kElfClass64 ||
        data[5] != kElfDataLittle)
      return false;
    const uint64_t phoff = read_u64(data + 32);
    const uint16_t phentsize = read_u16(data + 54);
    const uint16_t phnum = read_u16(data + 56);
    if (phentsize < 56 || phnum == 0)
      return false;
    if (phoff > size || static_cast<uint64_t>(phentsize) * phnum >
                            size - phoff)
      return false;
    for (uint16_t i = 0; i < phnum; ++i) {
      const uint8_t* ph = data + phoff + static_cast<size_t>(i) * phentsize;
      const uint32_t type = read_u32(ph);
      const uint64_t offset = read_u64(ph + 8);
      const uint64_t vaddr = read_u64(ph + 16);
      const uint64_t filesz = read_u64(ph + 32);
      if (type == kPtLoad) {
        if (offset > size || filesz > size - offset)
          return false;
        loads.push_back({offset, vaddr, filesz});
      } else if (type == kPtDynamic) {
        if (offset > size || filesz > size - offset)
          return false;
        dynamic_offset = static_cast<uint32_t>(offset);
        dynamic_size = static_cast<uint32_t>(filesz);
      }
    }
    return !loads.empty() && dynamic_size >= 16;
  }

  bool vaddr_to_offset(uint64_t vaddr, uint64_t length,
                       uint64_t* offset_out) const {
    for (const LoadSegment& seg : loads) {
      if (vaddr >= seg.vaddr && vaddr - seg.vaddr <= seg.filesz &&
          length <= seg.filesz - (vaddr - seg.vaddr)) {
        *offset_out = seg.offset + (vaddr - seg.vaddr);
        return true;
      }
    }
    return false;
  }
};

struct DynamicInfo {
  uint64_t symtab = 0;
  uint64_t strtab = 0;
  uint64_t strsz = 0;
  uint64_t syment = 24;
  uint64_t rela = 0;
  uint64_t relasz = 0;
  uint64_t relaent = 24;
  uint64_t rel = 0;
  uint64_t relsz = 0;
  uint64_t relent = 16;
  uint64_t jmprel = 0;
  uint64_t pltrelsz = 0;
  uint64_t pltrel = 0;
  uint64_t hash = 0;
  bool has_symtab = false;
  bool has_strtab = false;
  bool has_hash = false;

  bool parse(const ElfFile& elf) {
    const size_t end =
        static_cast<size_t>(elf.dynamic_offset) + elf.dynamic_size;
    for (size_t off = elf.dynamic_offset; off + 16 <= end; off += 16) {
      const int64_t tag = static_cast<int64_t>(read_u64(elf.data + off));
      const uint64_t val = read_u64(elf.data + off + 8);
      if (tag == kDtNull)
        break;
      switch (tag) {
      case kDtSymtab:
        symtab = val;
        has_symtab = true;
        break;
      case kDtStrtab:
        strtab = val;
        has_strtab = true;
        break;
      case kDtStrsz:
        strsz = val;
        break;
      case kDtSyment:
        syment = val;
        break;
      case kDtRela:
        rela = val;
        break;
      case kDtRelasz:
        relasz = val;
        break;
      case kDtRelaent:
        relaent = val;
        break;
      case kDtRel:
        rel = val;
        break;
      case kDtRelsz:
        relsz = val;
        break;
      case kDtRelent:
        relent = val;
        break;
      case kDtJmprel:
        jmprel = val;
        break;
      case kDtPltrelsz:
        pltrelsz = val;
        break;
      case kDtPltrel:
        pltrel = val;
        break;
      case kDtHash:
        hash = val;
        has_hash = true;
        break;
      default:
        break;
      }
    }
    return has_symtab && has_strtab && strsz != 0 && syment == 24;
  }
};

struct Symbol {
  uint32_t name_offset = 0;
  uint32_t shndx = 0;
  uint64_t value = 0;
  uint64_t size = 0;
  uint8_t info = 0;
};

bool read_symbol(const ElfFile& elf, const DynamicInfo& dyn,
                 uint64_t symtab_off, uint32_t index, Symbol* out) {
  const uint64_t off = symtab_off + static_cast<uint64_t>(index) * 24;
  if (off > elf.size || 24 > elf.size - off)
    return false;
  const uint8_t* p = elf.data + off;
  out->name_offset = read_u32(p);
  out->info = p[4];
  out->shndx = read_u16(p + 6);
  out->value = read_u64(p + 8);
  out->size = read_u64(p + 16);
  return out->name_offset < dyn.strsz;
}

bool symbol_name_matches(const ElfFile& elf, const DynamicInfo& dyn,
                         uint64_t strtab_off, uint32_t name_offset,
                         const char* needle) {
  if (!needle || !*needle)
    return false;
  if (name_offset >= dyn.strsz)
    return false;
  const uint64_t start = strtab_off + name_offset;
  if (start >= elf.size)
    return false;
  const uint64_t max_len =
      dyn.strsz - name_offset < elf.size - start
          ? dyn.strsz - name_offset
          : static_cast<uint64_t>(elf.size - start);
  const void* nul = std::memchr(elf.data + start, 0,
                                static_cast<size_t>(max_len));
  if (!nul)
    return false;
  const size_t len =
      static_cast<const uint8_t*>(nul) - (elf.data + start);
  const size_t needle_len = std::strlen(needle);
  if (needle_len > len)
    return false;
  const uint8_t* begin = elf.data + start;
  for (size_t i = 0; i + needle_len <= len; ++i) {
    if (std::memcmp(begin + i, needle, needle_len) == 0)
      return true;
  }
  return false;
}

uint32_t symbol_count(const ElfFile& elf, const DynamicInfo& dyn,
                      uint64_t symtab_off) {
  if (dyn.has_hash) {
    uint64_t hash_off = 0;
    if (elf.vaddr_to_offset(dyn.hash, 8, &hash_off)) {
      const uint32_t nchain = read_u32(elf.data + hash_off + 4);
      if (nchain != 0 && nchain < 1000000)
        return nchain;
    }
  }
  const uint64_t available = (elf.size - symtab_off) / 24;
  return available > 1000000 ? 1000000 : static_cast<uint32_t>(available);
}

template <typename Fn>
bool for_each_import_relocation(const ElfFile& elf, const DynamicInfo& dyn,
                                uint64_t symtab_off, uint64_t strtab_off,
                                Fn&& fn) {
  auto scan = [&](uint64_t table_va, uint64_t table_size, uint64_t entry_size,
                  bool is_rela) -> bool {
    if (table_va == 0 || table_size == 0 || entry_size < 16)
      return false;
    uint64_t table_off = 0;
    if (!elf.vaddr_to_offset(table_va, table_size, &table_off))
      return false;
    const uint64_t count = table_size / entry_size;
    for (uint64_t i = 0; i < count; ++i) {
      const uint8_t* rel = elf.data + table_off + i * entry_size;
      const uint64_t r_offset = read_u64(rel);
      const uint64_t r_info = read_u64(rel + 8);
      const uint32_t type = static_cast<uint32_t>(r_info & 0xffffffffULL);
      const uint32_t sym_index = static_cast<uint32_t>(r_info >> 32);
      if (type != kRx86_64JumpSlot && type != kRx86_64GlobDat)
        continue;
      if (sym_index == 0)
        continue;
      Symbol sym{};
      if (!read_symbol(elf, dyn, symtab_off, sym_index, &sym))
        continue;
      if (fn(sym, r_offset, type, is_rela))
        return true;
    }
    return false;
  };

  if (dyn.jmprel != 0 && dyn.pltrelsz != 0) {
    const uint64_t ent = dyn.pltrel == 7 ? 24 : 16;
    if (scan(dyn.jmprel, dyn.pltrelsz, ent, dyn.pltrel == 7))
      return true;
  }
  if (dyn.rela != 0 && dyn.relasz != 0) {
    const uint64_t ent = dyn.relaent >= 24 ? dyn.relaent : 24;
    if (scan(dyn.rela, dyn.relasz, ent, true))
      return true;
  }
  if (dyn.rel != 0 && dyn.relsz != 0) {
    const uint64_t ent = dyn.relent >= 16 ? dyn.relent : 16;
    if (scan(dyn.rel, dyn.relsz, ent, false))
      return true;
  }
  return false;
}

bool load_elf(const char* path, std::vector<uint8_t>* bytes, ElfFile* elf,
              DynamicInfo* dyn, uint64_t* symtab_off_out,
              uint64_t* strtab_off_out) {
  if (!read_file(path, bytes) || !elf->initialize(*bytes) || !dyn->parse(*elf))
    return false;
  uint64_t symtab_off = 0, strtab_off = 0;
  if (!elf->vaddr_to_offset(dyn->symtab, 24, &symtab_off))
    return false;
  if (!elf->vaddr_to_offset(dyn->strtab, dyn->strsz, &strtab_off))
    return false;
  *symtab_off_out = symtab_off;
  *strtab_off_out = strtab_off;
  return true;
}

} // namespace

bool find_import_got_slot(const char* path, const char* name_substr,
                          uint64_t* slot_vaddr_out) {
  if (!slot_vaddr_out)
    return false;
  std::vector<uint8_t> bytes;
  ElfFile elf{};
  DynamicInfo dyn{};
  uint64_t symtab_off = 0, strtab_off = 0;
  if (!load_elf(path, &bytes, &elf, &dyn, &symtab_off, &strtab_off))
    return false;
  uint64_t found = 0;
  const bool ok = for_each_import_relocation(
      elf, dyn, symtab_off, strtab_off,
      [&](const Symbol& sym, uint64_t r_offset, uint32_t, bool) {
        if (!symbol_name_matches(elf, dyn, strtab_off, sym.name_offset,
                                 name_substr))
          return false;
        found = r_offset;
        return true;
      });
  if (!ok)
    return false;
  *slot_vaddr_out = found;
  return true;
}

bool find_export_address(const char* path, const char* name_substr,
                         uint64_t* value_out) {
  if (!value_out)
    return false;
  std::vector<uint8_t> bytes;
  ElfFile elf{};
  DynamicInfo dyn{};
  uint64_t symtab_off = 0, strtab_off = 0;
  if (!load_elf(path, &bytes, &elf, &dyn, &symtab_off, &strtab_off))
    return false;
  const uint32_t count = symbol_count(elf, dyn, symtab_off);
  for (uint32_t i = 0; i < count; ++i) {
    Symbol sym{};
    if (!read_symbol(elf, dyn, symtab_off, i, &sym))
      break;
    if (sym.shndx == 0 || sym.value == 0)
      continue;
    if (!symbol_name_matches(elf, dyn, strtab_off, sym.name_offset,
                             name_substr))
      continue;
    *value_out = sym.value;
    return true;
  }
  return false;
}

} // namespace pfe::elf
