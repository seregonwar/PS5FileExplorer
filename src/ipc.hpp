#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pfe::ipc {

struct Entry {
  char type = '?'; // D directory, F regular file, L symlink, O other
  std::uint64_t size = 0;
  std::int64_t mtime = 0;
  std::string name;
};

struct ListResult {
  bool ok = false;
  int err = 0;
  bool truncated = false;
  std::vector<Entry> entries;
};

struct StatResult {
  bool ok = false;
  int err = 0;
  char type = '?';
  std::uint64_t size = 0;
  std::int64_t mtime = 0;
};

struct OpResult {
  bool ok = false;
  int err = 0;
};

ListResult list_path(const std::string& path);
StatResult stat_path(const std::string& path);
OpResult mkdir_path(const std::string& path);
OpResult delete_path(const std::string& path);
OpResult rename_path(const std::string& from, const std::string& to);
OpResult copy_path(const std::string& from, const std::string& to);
OpResult move_path(const std::string& from, const std::string& to);

} // namespace pfe::ipc
