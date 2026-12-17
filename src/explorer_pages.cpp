#include "explorer_pages.hpp"

#include "ipc.hpp"
#include "logging.hpp"
#include "navigation.hpp"
#include "paths.hpp"
#include "resources.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

namespace pfe::pages {
namespace {

constexpr const char* kNodePrefix = "id_fileexplorer_node_";
constexpr const char* kFilePrefix = "id_fileexplorer_file_";
constexpr const char* kCopyPrefix = "id_fileexplorer_copy_";
constexpr const char* kCutPrefix = "id_fileexplorer_cut_";
constexpr const char* kDeletePrefix = "id_fileexplorer_delete_";
constexpr const char* kPastePrefix = "id_fileexplorer_paste_";

constexpr const char* kRelativeNodePrefix =
    "DebugSettings/data/fileexplorer_node_";

constexpr std::size_t kMaxDisplayEntries = 160;

std::map<std::uint64_t, std::string> g_node_paths;
std::map<std::string, std::uint64_t> g_path_tokens;
std::uint64_t g_next_node_token = 1;

std::map<std::uint64_t, std::string> g_action_paths;
std::map<std::string, std::uint64_t> g_action_tokens;
std::uint64_t g_next_action_token = 1;

struct Clipboard {
  bool active = false;
  bool move = false;
  std::string path;
} g_clipboard;

std::string basename_of(const std::string& path) {
  if (path.empty() || path == "/")
    return "/";
  std::string trimmed = path;
  while (trimmed.size() > 1 && trimmed.back() == '/')
    trimmed.pop_back();
  const std::size_t slash = trimmed.find_last_of('/');
  if (slash == std::string::npos)
    return trimmed;
  return trimmed.substr(slash + 1);
}

std::string parent_of(const std::string& path) {
  if (path.empty() || path == "/")
    return "/";
  std::string trimmed = path;
  while (trimmed.size() > 1 && trimmed.back() == '/')
    trimmed.pop_back();
  const std::size_t slash = trimmed.find_last_of('/');
  if (slash == std::string::npos || slash == 0)
    return "/";
  return trimmed.substr(0, slash);
}

std::string join_child(const std::string& dir, const std::string& child) {
  if (dir.empty() || dir == "/")
    return "/" + child;
  if (dir.back() == '/')
    return dir + child;
  return dir + "/" + child;
}

std::uint64_t token_for_node(const std::string& path) {
  const auto found = g_path_tokens.find(path);
  if (found != g_path_tokens.end())
    return found->second;
  const std::uint64_t token = g_next_node_token++;
  g_path_tokens.emplace(path, token);
  g_node_paths.emplace(token, path);
  return token;
}

std::uint64_t token_for_action(const std::string& path) {
  const auto found = g_action_tokens.find(path);
  if (found != g_action_tokens.end())
    return found->second;
  const std::uint64_t token = g_next_action_token++;
  g_action_tokens.emplace(path, token);
  g_action_paths.emplace(token, path);
  return token;
}

std::string node_resource(const std::string& resource_prefix,
                          std::uint64_t token) {
  return resource_prefix + std::to_string(token) + ".xml";
}

std::string relative_node_resource(std::uint64_t token) {
  return std::string(kRelativeNodePrefix) + std::to_string(token) + ".xml";
}

std::string format_time(std::int64_t mtime) {
  if (mtime <= 0)
    return "-";
  std::time_t t = static_cast<std::time_t>(mtime);
  struct tm tm_value {};
  if (!::localtime_r(&t, &tm_value))
    return "-";
  char buf[32] = {};
  if (std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm_value) == 0)
    return "-";
  return buf;
}

const char* type_name(char type) {
  switch (type) {
  case 'D':
    return "Folder";
  case 'F':
    return "File";
  case 'L':
    return "Symlink";
  default:
    return "Other";
  }
}

void append_label(std::string& out, std::string_view id,
                  std::string_view title) {
  out += "  <label id=\"";
  out += xml_escape(id);
  out += "\" title=\"";
  out += xml_escape(title);
  out += "\" style=\"left\"/>\n";
}

void append_link(std::string& out, std::string_view id,
                 std::string_view title, std::string_view file,
                 std::string_view second_title = {}) {
  out += "  <link id=\"";
  out += xml_escape(id);
  out += "\" title=\"";
  out += xml_escape(title);
  out += "\" file=\"";
  out += xml_escape(file);
  out += "\"";
  if (!second_title.empty()) {
    out += " second_title=\"";
    out += xml_escape(second_title);
    out += "\"";
  }
  out += "/>\n";
}

void append_button(std::string& out, std::string_view id,
                   std::string_view title, std::string_view second_title = {},
                   std::string_view confirm = {},
                   std::string_view confirm_phrase = {}) {
  out += "  <button id=\"";
  out += xml_escape(id);
  out += "\" title=\"";
  out += xml_escape(title);
  out += "\"";
  if (!second_title.empty()) {
    out += " second_title=\"";
    out += xml_escape(second_title);
    out += "\"";
  }
  if (!confirm.empty()) {
    out += " confirm=\"";
    out += xml_escape(confirm);
    out += "\"";
  }
  if (!confirm_phrase.empty()) {
    out += " confirm_phrase=\"";
    out += xml_escape(confirm_phrase);
    out += "\"";
  }
  out += "/>\n";
}

std::string page_begin(std::string_view id, std::string_view title) {
  std::string out;
  out.reserve(2048);
  out += "<?xml version=\"1.0\" encoding=\"UTF-8\" ?>\n";
  out += "<system_settings version=\"1.0\" plugin=\"debug_settings_plugin\">\n";
  out += "  <setting_list id=\"";
  out += xml_escape(id);
  out += "\" title=\"";
  out += xml_escape(title);
  out += "\" restorable=\"false\">\n";
  return out;
}

std::string page_end(std::string out) {
  out += "  </setting_list>\n";
  out += "</system_settings>\n";
  return out;
}

std::string message_page(std::string_view id, std::string_view title,
                         std::string_view message) {
  std::string out = page_begin(id, title);
  append_label(out, "id_fileexplorer_message", message);
  return page_end(std::move(out));
}

std::string build_root_xml() {
  std::string out = page_begin("id_fileexplorer", "File Explorer");
  append_label(out, "id_fileexplorer_hint",
               "Browse the whole system and external storage.");
  const std::pair<const char*, const char*> quick[] = {
      {"/data", "Internal storage (/data)"},
      {"/mnt", "External storage (/mnt)"},
      {"/", "System root (/)"},
      {"/system_ex", "System (/system_ex)"},
  };
  for (const auto& item : quick) {
    const std::uint64_t token = token_for_node(item.first);
    append_link(out, std::string(kNodePrefix) + std::to_string(token),
                item.second,
                node_resource(kExplorerNodeResourcePrefix, token),
                item.first);
  }
  append_label(out, "id_fileexplorer_note",
               "Copy, cut, paste and delete are available from each file or "
               "folder actions page.");
  append_link(out, "id_fileexplorer_debug_settings", "Debug Settings",
              "DebugSettings/data/fileexplorer_debug_settings.xml",
              "Stock Debug Settings pages");
  return page_end(std::move(out));
}

std::string build_node_xml(std::uint64_t token) {
  const auto found = g_node_paths.find(token);
  if (found == g_node_paths.end()) {
    return message_page("id_fileexplorer_missing", "File Explorer",
                        "This folder is no longer available.");
  }
  const std::string path = found->second;
  const std::string page_id = std::string(kNodePrefix) + std::to_string(token);
  std::string out = page_begin(page_id, path);

  const ipc::ListResult listing = ipc::list_path(path);
  if (!listing.ok) {
    append_label(out, "id_fileexplorer_error",
                 "Cannot read this folder (errno " +
                     std::to_string(listing.err) +
                     "). Make sure PS5FileExplorer is running.");
    return page_end(std::move(out));
  }

  const std::string parent = parent_of(path);
  if (path != "/") {
    const std::uint64_t parent_token = token_for_node(parent);
    append_link(out, std::string(kNodePrefix) + std::to_string(parent_token),
                "..", node_resource(kExplorerNodeResourcePrefix, parent_token),
                "Parent folder");
    const std::uint64_t actions_token = token_for_action(path);
    append_link(out, std::string(kFilePrefix) + std::to_string(actions_token),
                "Folder actions",
                node_resource(kExplorerFileResourcePrefix, actions_token),
                "Copy, cut or delete this folder");
  }

  if (g_clipboard.active) {
    const std::string action = g_clipboard.move ? "Move" : "Copy";
    append_button(out, std::string(kPastePrefix) + std::to_string(token),
                  "Paste here",
                  action + " " + basename_of(g_clipboard.path) + " into " + path,
                  "Paste " + basename_of(g_clipboard.path) + " here?",
                  "Paste,Cancel");
  }

  std::vector<ipc::Entry> entries = listing.entries;
  std::sort(entries.begin(), entries.end(),
            [](const ipc::Entry& a, const ipc::Entry& b) {
              const bool ad = a.type == 'D';
              const bool bd = b.type == 'D';
              if (ad != bd)
                return ad;
              return icase_less(a.name, b.name);
            });

  std::size_t kept = 0;
  bool truncated = listing.truncated;
  for (const ipc::Entry& entry : entries) {
    if (kept >= kMaxDisplayEntries) {
      truncated = true;
      break;
    }
    const std::string child = join_child(path, entry.name);
    if (entry.type == 'D') {
      const std::uint64_t child_token = token_for_node(child);
      append_link(out, std::string(kNodePrefix) + std::to_string(child_token),
                  entry.name + "/",
                  node_resource(kExplorerNodeResourcePrefix, child_token),
                  "Folder");
    } else {
      const std::uint64_t action_token = token_for_action(child);
      std::string detail;
      if (entry.type == 'L')
        detail = "Symlink";
      else if (entry.type == 'F')
        detail = format_byte_size(entry.size) + " | " +
                 format_time(entry.mtime);
      else
        detail = "Special file";
      append_link(out, std::string(kFilePrefix) + std::to_string(action_token),
                  entry.name,
                  node_resource(kExplorerFileResourcePrefix, action_token),
                  detail);
    }
    ++kept;
  }

  if (kept == 0)
    append_label(out, "id_fileexplorer_empty", "This folder is empty.");
  else if (truncated)
    append_label(out, "id_fileexplorer_truncated",
                 "Listing truncated; open a subfolder to see more.");
  return page_end(std::move(out));
}

std::string build_file_xml(std::uint64_t token) {
  const auto found = g_action_paths.find(token);
  if (found == g_action_paths.end()) {
    return message_page("id_fileexplorer_missing", "File Explorer",
                        "This item is no longer available.");
  }
  const std::string path = found->second;
  const std::string name = basename_of(path);
  const std::string page_id = std::string(kFilePrefix) + std::to_string(token);
  std::string out = page_begin(page_id, name);

  const ipc::StatResult info = ipc::stat_path(path);
  append_label(out, "id_fileexplorer_path", path);
  if (info.ok) {
    append_label(out, "id_fileexplorer_info",
                 std::string(type_name(info.type)) + " | " +
                     format_byte_size(info.size) + " | " +
                     format_time(info.mtime));
  }

  const std::string parent = parent_of(path);
  const std::uint64_t parent_token = token_for_node(parent);
  append_link(out, std::string(kNodePrefix) + std::to_string(parent_token),
              "..", node_resource(kExplorerNodeResourcePrefix, parent_token),
              "Parent folder");

  if (info.ok && info.type == 'D' && path != "/") {
    const std::uint64_t dir_token = token_for_node(path);
    append_link(out, std::string(kNodePrefix) + std::to_string(dir_token),
                "Open folder",
                node_resource(kExplorerNodeResourcePrefix, dir_token),
                "Browse this folder");
  }

  append_button(out, std::string(kCopyPrefix) + std::to_string(token), "Copy",
                "Mark for copy");
  append_button(out, std::string(kCutPrefix) + std::to_string(token), "Cut",
                "Mark for move");
  if (path != "/" && path != "/data" && path != "/mnt" &&
      path != "/system" && path != "/system_ex" && path != "/system_b" &&
      path != "/user") {
    append_button(out, std::string(kDeletePrefix) + std::to_string(token),
                  "Delete", "Delete permanently", "Delete " + name + "?",
                  "Delete,Cancel");
  } else {
    append_label(out, "id_fileexplorer_protected",
                 "This top-level folder is protected from deletion.");
  }
  return page_end(std::move(out));
}

bool parse_token_resource(const std::string& resource_name,
                          const std::string& prefix, std::uint64_t* token_out) {
  constexpr std::string_view suffix = ".xml";
  if (resource_name.rfind(prefix, 0) != 0)
    return false;
  if (resource_name.size() <= prefix.size() + suffix.size())
    return false;
  if (resource_name.compare(resource_name.size() - suffix.size(), suffix.size(),
                            suffix) != 0)
    return false;
  const std::string digits =
      resource_name.substr(prefix.size(), resource_name.size() - prefix.size() -
                                                suffix.size());
  return parse_u64(digits, token_out) && *token_out != 0;
}

bool parse_id_token(const std::string& element_id, const char* prefix,
                    std::uint64_t* token_out) {
  const std::string_view view(element_id);
  const std::string_view p(prefix);
  if (view.rfind(p, 0) != 0)
    return false;
  return parse_u64(view.substr(p.size()), token_out) && *token_out != 0;
}

bool refresh_node(std::uint64_t node_token) {
  const std::string resource = relative_node_resource(node_token);
  return navigation::push_resource(resource.c_str());
}

} // namespace

bool route_resource(const std::string& resource_name, std::string* xml_out) {
  if (!xml_out)
    return false;
  if (resource_name == kExplorerRootResource) {
    *xml_out = build_root_xml();
    PFE_LOGD("pages: served File Explorer root page");
    return true;
  }
  std::uint64_t token = 0;
  if (parse_token_resource(resource_name, kExplorerNodeResourcePrefix,
                           &token)) {
    *xml_out = build_node_xml(token);
    PFE_LOGD("pages: served File Explorer node page token=%llu",
             static_cast<unsigned long long>(token));
    return true;
  }
  if (parse_token_resource(resource_name, kExplorerFileResourcePrefix,
                           &token)) {
    *xml_out = build_file_xml(token);
    PFE_LOGD("pages: served File Explorer action page token=%llu",
             static_cast<unsigned long long>(token));
    return true;
  }
  return false;
}

bool handle_press(const std::string& element_id) {
  std::uint64_t token = 0;

  if (parse_id_token(element_id, kCopyPrefix, &token)) {
    const auto found = g_action_paths.find(token);
    if (found == g_action_paths.end())
      return true;
    g_clipboard = {true, false, found->second};
    PFE_LOGI("explorer: copied %s", found->second.c_str());
    notify_toast("File Explorer: copied %s",
                 basename_of(found->second).c_str());
    return true;
  }

  if (parse_id_token(element_id, kCutPrefix, &token)) {
    const auto found = g_action_paths.find(token);
    if (found == g_action_paths.end())
      return true;
    g_clipboard = {true, true, found->second};
    PFE_LOGI("explorer: cut %s", found->second.c_str());
    notify_toast("File Explorer: cut %s",
                 basename_of(found->second).c_str());
    return true;
  }

  if (parse_id_token(element_id, kDeletePrefix, &token)) {
    const auto found = g_action_paths.find(token);
    if (found == g_action_paths.end())
      return true;
    const std::string path = found->second;
    const ipc::OpResult result = ipc::delete_path(path);
    if (result.ok) {
      PFE_LOGI("explorer: deleted %s", path.c_str());
      notify_toast("File Explorer: deleted %s",
                   basename_of(path).c_str());
      g_action_tokens.erase(path);
      g_action_paths.erase(token);
      const std::uint64_t parent_token = token_for_node(parent_of(path));
      refresh_node(parent_token);
    } else {
      PFE_LOGE("explorer: delete %s failed errno=%d", path.c_str(),
               result.err);
      notify_toast("File Explorer: delete failed (%d)", result.err);
    }
    return true;
  }

  if (parse_id_token(element_id, kPastePrefix, &token)) {
    const auto found = g_node_paths.find(token);
    if (found == g_node_paths.end())
      return true;
    const std::string& dir = found->second;
    if (!g_clipboard.active) {
      notify_toast("File Explorer: clipboard is empty");
      return true;
    }
    const std::string source = g_clipboard.path;
    const std::string dest = join_child(dir, basename_of(source));
    if (dest == source) {
      notify_toast("File Explorer: source and destination are the same");
      return true;
    }
    const ipc::OpResult result = g_clipboard.move ? ipc::move_path(source, dest)
                                                  : ipc::copy_path(source, dest);
    if (result.ok) {
      PFE_LOGI("explorer: %s %s -> %s",
               g_clipboard.move ? "moved" : "copied", source.c_str(),
               dest.c_str());
      notify_toast("File Explorer: %s %s",
                   g_clipboard.move ? "moved" : "copied",
                   basename_of(dest).c_str());
      if (g_clipboard.move)
        g_clipboard = {};
      refresh_node(token);
    } else {
      PFE_LOGE("explorer: paste %s -> %s failed errno=%d", source.c_str(),
               dest.c_str(), result.err);
      notify_toast("File Explorer: paste failed (%d)", result.err);
    }
    return true;
  }

  return false;
}

} // namespace pfe::pages
