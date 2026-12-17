#include "fs_service.hpp"

#include "logging.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace pfe {
namespace {

constexpr const char* kDataDir = "/user/data/ps5fileexplorer";
constexpr const char* kTokenFile = "/user/data/ps5fileexplorer/ipc.token";
constexpr std::uint16_t kPort = 29471;
constexpr std::size_t kMaxRequest = 8192;
constexpr std::size_t kMaxEntries = 1000;
constexpr int kMaxDepth = 64;

std::string hex_encode(std::string_view in) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.resize(in.size() * 2);
  for (std::size_t i = 0; i < in.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(in[i]);
    out[i * 2] = kHex[c >> 4];
    out[i * 2 + 1] = kHex[c & 0xf];
  }
  return out;
}

bool hex_decode(std::string_view in, std::string* out) {
  if (!out || (in.size() & 1u) != 0)
    return false;
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
      return c - 'A' + 10;
    return -1;
  };
  out->clear();
  out->reserve(in.size() / 2);
  for (std::size_t i = 0; i < in.size(); i += 2) {
    const int hi = nibble(in[i]);
    const int lo = nibble(in[i + 1]);
    if (hi < 0 || lo < 0)
      return false;
    out->push_back(static_cast<char>((hi << 4) | lo));
  }
  return true;
}

std::string generate_token() {
  unsigned char raw[16] = {};
  const int fd = ::open("/dev/urandom", O_RDONLY);
  bool have_random = false;
  if (fd >= 0) {
    have_random = ::read(fd, raw, sizeof(raw)) ==
                  static_cast<ssize_t>(sizeof(raw));
    ::close(fd);
  }
  if (!have_random) {
    struct timeval tv {};
    ::gettimeofday(&tv, nullptr);
    const std::uint64_t seed =
        (static_cast<std::uint64_t>(tv.tv_sec) << 32) ^
        static_cast<std::uint64_t>(tv.tv_usec) ^
        (static_cast<std::uint64_t>(::getpid()) << 16) ^ 0x9e3779b97f4a7c15ULL;
    std::uint64_t state = seed;
    for (unsigned char& byte : raw) {
      state ^= state >> 12;
      state ^= state << 25;
      state ^= state >> 27;
      byte = static_cast<unsigned char>(state);
    }
  }
  return hex_encode(std::string_view(
      reinterpret_cast<const char*>(raw), sizeof(raw)));
}

bool write_all(int fd, const std::string& data) {
  std::size_t written = 0;
  while (written < data.size()) {
    const ssize_t rc =
        ::send(fd, data.data() + written, data.size() - written, 0);
    if (rc <= 0) {
      if (rc < 0 && errno == EINTR)
        continue;
      return false;
    }
    written += static_cast<std::size_t>(rc);
  }
  return true;
}

bool recv_line(int fd, std::string* line) {
  if (!line)
    return false;
  line->clear();
  char buf[1024];
  while (line->size() < kMaxRequest) {
    const ssize_t rc = ::recv(fd, buf, sizeof(buf), 0);
    if (rc <= 0) {
      if (rc < 0 && errno == EINTR)
        continue;
      return !line->empty();
    }
    for (ssize_t i = 0; i < rc; ++i) {
      if (buf[i] == '\n')
        return true;
      line->push_back(buf[i]);
    }
  }
  return false;
}

bool valid_path(const std::string& path) {
  if (path.empty() || path.size() > 2048 || path[0] != '/')
    return false;
  if (path.find('\0') != std::string::npos)
    return false;
  return true;
}

bool is_protected_root(const std::string& path) {
  static const char* const kProtected[] = {
      "/", "/data", "/mnt", "/system", "/system_ex", "/system_b",
      "/user", "/app0", "/dev",
  };
  std::string trimmed = path;
  while (trimmed.size() > 1 && trimmed.back() == '/')
    trimmed.pop_back();
  for (const char* item : kProtected) {
    if (trimmed == item)
      return true;
  }
  return false;
}

char type_from_mode(mode_t mode) {
  if (S_ISDIR(mode))
    return 'D';
  if (S_ISREG(mode))
    return 'F';
  if (S_ISLNK(mode))
    return 'L';
  return 'O';
}

std::string join_path(const std::string& dir, const char* child) {
  if (dir == "/")
    return std::string("/") + child;
  if (dir.empty())
    return std::string("/") + child;
  if (dir.back() == '/')
    return dir + child;
  return dir + "/" + child;
}

int remove_recursive(const std::string& path, int depth) {
  if (depth > kMaxDepth)
    return ELOOP;
  struct stat st {};
  if (::lstat(path.c_str(), &st) != 0)
    return errno;
  if (!S_ISDIR(st.st_mode))
    return ::unlink(path.c_str()) == 0 ? 0 : errno;
  DIR* dir = ::opendir(path.c_str());
  if (!dir)
    return errno;
  int first_error = 0;
  while (const struct dirent* ent = ::readdir(dir)) {
    if (std::strcmp(ent->d_name, ".") == 0 ||
        std::strcmp(ent->d_name, "..") == 0)
      continue;
    const std::string child = join_path(path, ent->d_name);
    const int rc = remove_recursive(child, depth + 1);
    if (rc != 0 && first_error == 0)
      first_error = rc;
  }
  ::closedir(dir);
  if (first_error != 0)
    return first_error;
  return ::rmdir(path.c_str()) == 0 ? 0 : errno;
}

int copy_file_contents(const std::string& src, const std::string& dst) {
  const int in = ::open(src.c_str(), O_RDONLY);
  if (in < 0)
    return errno;
  const int out = ::open(dst.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
  if (out < 0) {
    const int err = errno;
    ::close(in);
    return err;
  }
  int result = 0;
  char buf[65536];
  for (;;) {
    const ssize_t got = ::read(in, buf, sizeof(buf));
    if (got < 0) {
      if (errno == EINTR)
        continue;
      result = errno;
      break;
    }
    if (got == 0)
      break;
    ssize_t off = 0;
    while (off < got) {
      const ssize_t wrote = ::write(out, buf + off, got - off);
      if (wrote <= 0) {
        if (wrote < 0 && errno == EINTR)
          continue;
        result = errno ? errno : EIO;
        break;
      }
      off += wrote;
    }
    if (result != 0)
      break;
  }
  ::close(in);
  if (::close(out) != 0 && result == 0)
    result = errno;
  return result;
}

int copy_recursive(const std::string& src, const std::string& dst, int depth) {
  if (depth > kMaxDepth)
    return ELOOP;
  if (dst == src || dst.rfind(src + "/", 0) == 0)
    return EINVAL;
  struct stat st {};
  if (::lstat(src.c_str(), &st) != 0)
    return errno;
  if (S_ISDIR(st.st_mode)) {
    if (::mkdir(dst.c_str(), 0777) != 0)
      return errno;
    DIR* dir = ::opendir(src.c_str());
    if (!dir)
      return errno;
    int result = 0;
    while (const struct dirent* ent = ::readdir(dir)) {
      if (std::strcmp(ent->d_name, ".") == 0 ||
          std::strcmp(ent->d_name, "..") == 0)
        continue;
      const std::string child_src = join_path(src, ent->d_name);
      const std::string child_dst = join_path(dst, ent->d_name);
      const int rc = copy_recursive(child_src, child_dst, depth + 1);
      if (rc != 0 && result == 0)
        result = rc;
    }
    ::closedir(dir);
    return result;
  }
  if (S_ISLNK(st.st_mode)) {
    char target[2048] = {};
    const ssize_t len = ::readlink(src.c_str(), target, sizeof(target) - 1);
    if (len < 0)
      return errno;
    return ::symlink(std::string(target, static_cast<std::size_t>(len)).c_str(),
                     dst.c_str()) == 0
               ? 0
               : errno;
  }
  if (S_ISREG(st.st_mode))
    return copy_file_contents(src, dst);
  return EINVAL;
}

std::string error_response(int err) {
  return "ERR " + std::to_string(err) + "\n";
}

std::string handle_list(const std::string& path) {
  DIR* dir = ::opendir(path.c_str());
  if (!dir)
    return error_response(errno);
  struct Row {
    char type;
    std::uint64_t size;
    std::int64_t mtime;
    std::string name;
  };
  std::vector<Row> rows;
  bool truncated = false;
  while (const struct dirent* ent = ::readdir(dir)) {
    if (std::strcmp(ent->d_name, ".") == 0 ||
        std::strcmp(ent->d_name, "..") == 0)
      continue;
    if (rows.size() >= kMaxEntries) {
      truncated = true;
      break;
    }
    const std::string child = join_path(path, ent->d_name);
    struct stat st {};
    if (::lstat(child.c_str(), &st) != 0)
      continue;
    Row row;
    row.type = type_from_mode(st.st_mode);
    row.size = st.st_size > 0 ? static_cast<std::uint64_t>(st.st_size) : 0;
    row.mtime = static_cast<std::int64_t>(st.st_mtime);
    row.name = ent->d_name;
    rows.emplace_back(std::move(row));
  }
  ::closedir(dir);
  std::string out = truncated ? "OK 1\n" : "OK 0\n";
  for (const Row& row : rows) {
    out += row.type;
    out += '\t';
    out += std::to_string(row.size);
    out += '\t';
    out += std::to_string(row.mtime);
    out += '\t';
    out += hex_encode(row.name);
    out += '\n';
  }
  out += "END\n";
  return out;
}

std::string handle_stat(const std::string& path) {
  struct stat st {};
  if (::stat(path.c_str(), &st) != 0)
    return error_response(errno);
  std::string out = "OK ";
  out += type_from_mode(st.st_mode);
  out += '\t';
  out += std::to_string(st.st_size > 0 ? static_cast<std::uint64_t>(st.st_size)
                                       : 0);
  out += '\t';
  out += std::to_string(static_cast<std::int64_t>(st.st_mtime));
  out += '\n';
  return out;
}

std::string dispatch(const std::string& token,
                     const std::vector<std::string>& args) {
  if (args.empty())
    return error_response(EINVAL);
  if (args[0] != "PING") {
    // Token was already verified by the caller.
  }
  const std::string& cmd = args[0];
  if (cmd == "PING")
    return "OK\n";
  if (cmd == "LIST" && args.size() == 2) {
    std::string path;
    if (!hex_decode(args[1], &path) || !valid_path(path))
      return error_response(EINVAL);
    return handle_list(path);
  }
  if (cmd == "STAT" && args.size() == 2) {
    std::string path;
    if (!hex_decode(args[1], &path) || !valid_path(path))
      return error_response(EINVAL);
    return handle_stat(path);
  }
  if (cmd == "MKDIR" && args.size() == 2) {
    std::string path;
    if (!hex_decode(args[1], &path) || !valid_path(path))
      return error_response(EINVAL);
    return ::mkdir(path.c_str(), 0777) == 0 ? "OK\n" : error_response(errno);
  }
  if (cmd == "DELETE" && args.size() == 2) {
    std::string path;
    if (!hex_decode(args[1], &path) || !valid_path(path))
      return error_response(EINVAL);
    if (is_protected_root(path))
      return error_response(EPERM);
    const int rc = remove_recursive(path, 0);
    return rc == 0 ? "OK\n" : error_response(rc);
  }
  if (cmd == "RENAME" && args.size() == 3) {
    std::string from;
    std::string to;
    if (!hex_decode(args[1], &from) || !hex_decode(args[2], &to) ||
        !valid_path(from) || !valid_path(to))
      return error_response(EINVAL);
    if (is_protected_root(from) || is_protected_root(to))
      return error_response(EPERM);
    return ::rename(from.c_str(), to.c_str()) == 0 ? "OK\n"
                                                   : error_response(errno);
  }
  if (cmd == "COPY" && args.size() == 3) {
    std::string from;
    std::string to;
    if (!hex_decode(args[1], &from) || !hex_decode(args[2], &to) ||
        !valid_path(from) || !valid_path(to))
      return error_response(EINVAL);
    if (is_protected_root(from) || is_protected_root(to))
      return error_response(EPERM);
    const int rc = copy_recursive(from, to, 0);
    return rc == 0 ? "OK\n" : error_response(rc);
  }
  if (cmd == "MOVE" && args.size() == 3) {
    std::string from;
    std::string to;
    if (!hex_decode(args[1], &from) || !hex_decode(args[2], &to) ||
        !valid_path(from) || !valid_path(to))
      return error_response(EINVAL);
    if (is_protected_root(from) || is_protected_root(to))
      return error_response(EPERM);
    if (::rename(from.c_str(), to.c_str()) == 0)
      return "OK\n";
    if (errno != EXDEV)
      return error_response(errno);
    const int rc = copy_recursive(from, to, 0);
    if (rc != 0)
      return error_response(rc);
    const int rm = remove_recursive(from, 0);
    return rm == 0 ? "OK\n" : error_response(rm);
  }
  return error_response(ENOSYS);
}

void serve_client(int fd, const std::string& expected_token) {
  struct timeval tv {};
  tv.tv_sec = 15;
  tv.tv_usec = 0;
  (void)::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  (void)::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  std::string line;
  if (!recv_line(fd, &line)) {
    write_all(fd, error_response(EINVAL));
    return;
  }
  std::vector<std::string> parts;
  std::string_view view(line);
  while (!view.empty()) {
    const std::size_t at = view.find(' ');
    if (at == std::string_view::npos) {
      parts.emplace_back(view);
      break;
    }
    if (at != 0)
      parts.emplace_back(view.substr(0, at));
    view.remove_prefix(at + 1);
    while (!view.empty() && view.front() == ' ')
      view.remove_prefix(1);
  }
  if (parts.size() < 2 || parts[0] != expected_token) {
    write_all(fd, error_response(EPERM));
    return;
  }
  std::vector<std::string> args(parts.begin() + 1, parts.end());
  const std::string response = dispatch(expected_token, args);
  write_all(fd, response);
}

bool write_token_file(const std::string& token) {
  if (::mkdir(kDataDir, 0777) != 0 && errno != EEXIST) {
    PFE_LOGE("[service] mkdir(%s) failed errno=%d", kDataDir, errno);
    return false;
  }
  const int fd = ::open(kTokenFile, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd < 0) {
    PFE_LOGE("[service] open(%s) failed errno=%d", kTokenFile, errno);
    return false;
  }
  std::string content = token;
  content += '\n';
  std::size_t written = 0;
  bool ok = true;
  while (written < content.size()) {
    const ssize_t rc = ::write(fd, content.data() + written,
                               content.size() - written);
    if (rc <= 0) {
      ok = false;
      break;
    }
    written += static_cast<std::size_t>(rc);
  }
  ::close(fd);
  if (ok)
    (void)::chmod(kTokenFile, 0666);
  return ok;
}

} // namespace

bool start_fs_service() {
  const std::string token = generate_token();
  if (!write_token_file(token)) {
    notify_toast("PS5FileExplorer: token write failed");
    return false;
  }

  const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) {
    PFE_LOGE("[service] socket failed errno=%d", errno);
    notify_toast("PS5FileExplorer: service socket failed");
    return false;
  }
  int opt = 1;
  (void)::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

  struct sockaddr_in addr {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(kPort);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) !=
      0) {
    PFE_LOGE("[service] bind 127.0.0.1:%u failed errno=%d", kPort, errno);
    ::close(fd);
    notify_toast("PS5FileExplorer: service bind failed");
    return false;
  }
  if (::listen(fd, 8) != 0) {
    PFE_LOGE("[service] listen failed errno=%d", errno);
    ::close(fd);
    return false;
  }
  PFE_LOGI("[service] filesystem service listening on 127.0.0.1:%u", kPort);

  for (;;) {
    const int client = ::accept(fd, nullptr, nullptr);
    if (client < 0) {
      if (errno == EINTR)
        continue;
      PFE_LOGE("[service] accept failed errno=%d", errno);
      ::usleep(100 * 1000);
      continue;
    }
    serve_client(client, token);
    ::close(client);
  }
  return true;
}

} // namespace pfe
