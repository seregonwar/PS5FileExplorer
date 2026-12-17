#pragma once

#include <cstdint>

namespace pfe::elf {

// Finds the runtime virtual address (r_offset) of the GOT slot for an imported
// symbol whose dynamic symbol name contains `name_substr` in an ELF image.
bool find_import_got_slot(const char* path, const char* name_substr,
                          uint64_t* slot_vaddr_out);

// Finds the virtual address (st_value) of an exported symbol whose dynamic
// symbol name contains `name_substr` in an ELF image.
bool find_export_address(const char* path, const char* name_substr,
                         uint64_t* value_out);

} // namespace pfe::elf
