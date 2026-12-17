#include "ipc.hpp"

#include "logging.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <string_view>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace pfe::ipc {
namespace {

constexpr std::uint16_t kServicePort = 29471;
constexpr const char* kTokenPath = "/user/data/ps5fileexplorer/ipc.token";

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

bool read_token(std::string* token) {
  if (!token)
    return false;
  token->clear();
  const int fd = ::open(kTokenPath, O_RDONLY);
  if (fd < 0)
    return false;
  char buf[128] = {};
  const ssize_t got = ::read(fd, buf, sizeof(buf) - 1);
  ::close(fd);
  if (got <= 0)
    return false;
  std::string_view view(buf, static_cast<std::size_t>(got));
  while (!view.empty() &&
         (view.back() == '\n' || view.back() == '\r' || view.back() == ' '))
    view.remove_suffix(1);
  if (view.size() != 32)
    return false;
  for (char c : view) {
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
          (c >= 'A' && c <= 'F')))
      return false;
  }
  token->assign(view.data(), view.size());
  return true;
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

bool exchange(const std::string& command,
              const std::vector<std::string>& args, std::string* response,
              int* err_out) {
  if (err_out)
    *err_out = 0;
  if (!response)
    return false;
  response->clear();
  std::string token;
  if (!read_token(&token)) {
    PFE_LOGW("ipc: token unavailable (%s)", kTokenPath);
    if (err_out)
      *err_out = ENOENT;
    return false;
  }

  std::string request = token;
  request += ' ';
  request += command;
  for (const std::string& arg : args) {
    request += ' ';
    request += hex_encode(arg);
  }
  request += '\n';

  const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) {
    if (err_out)
      *err_out = errno;
    return false;
  }
  struct timeval tv {};
  tv.tv_sec = 30;
  tv.tv_usec = 0;
  (void)::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  (void)::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  struct sockaddr_in addr {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(kServicePort);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr),
                sizeof(addr)) != 0) {
    if (err_out)
      *err_out = errno;
    ::close(fd);
    return false;
  }
  if (!write_all(fd, request)) {
    if (err_out)
      *err_out = errno;
    ::close(fd);
    return false;
  }

  std::string data;
  char buf[4096];
  for (;;) {
    const ssize_t rc = ::recv(fd, buf, sizeof(buf), 0);
    if (rc > 0) {
      data.append(buf, static_cast<std::size_t>(rc));
      if (data.size() > 4 * 1024 * 1024)
        break;
      continue;
    }
    if (rc < 0 && errno == EINTR)
      continue;
    break;
  }
  ::close(fd);
  if (data.empty()) {
    if (err_out)
      *err_out = EIO;
    return false;
  }
  *response = std::move(data);
  return true;
}

bool parse_status(const std::string& line, bool* ok, int* err) {
  if (line == "OK" || line.rfind("OK ", 0) == 0) {
    *ok = true;
    *err = 0;
    return true;
  }
  if (line.rfind("ERR", 0) == 0) {
    *ok = false;
    *err = 0;
    std::size_t pos = 3;
    while (pos < line.size() && line[pos] == ' ')
      ++pos;
    if (pos < line.size())
      *err = std::atoi(line.c_str() + pos);
    if (*err == 0)
      *err = EIO;
    return true;
  }
  return false;
}

std::vector<std::string_view> split_lines(const std::string& text) {
  std::vector<std::string_view> lines;
  std::string_view view(text);
  std::size_t start = 0;
  while (start < view.size()) {
    const std::size_t nl = view.find('\n', start);
    if (nl == std::string_view::npos) {
      lines.push_back(view.substr(start));
      break;
    }
    std::string_view line = view.substr(start, nl - start);
    if (!line.empty() && line.back() == '\r')
      line.remove_suffix(1);
    lines.push_back(line);
    start = nl + 1;
  }
  return lines;
}

} // namespace

ListResult list_path(const std::string& path) {
  ListResult result;
  std::string response;
  int err = 0;
  if (!exchange("LIST", {path}, &response, &err)) {
    result.err = err ? err : EIO;
    return result;
  }
  const auto lines = split_lines(response);
  if (lines.empty()) {
    result.err = EIO;
    return result;
  }
  bool ok = false;
  if (!parse_status(std::string(lines[0]), &ok, &result.err)) {
    result.err = EIO;
    return result;
  }
  if (!ok)
    return result;
  result.truncated = lines[0].find("OK 1") == 0;
  for (std::size_t i = 1; i < lines.size(); ++i) {
    const std::string_view line = lines[i];
    if (line == "END")
      break;
    const std::size_t t1 = line.find('\t');
    const std::size_t t2 =
        t1 == std::string_view::npos ? std::string_view::npos
                                     : line.find('\t', t1 + 1);
    const std::size_t t3 =
        t2 == std::string_view::npos ? std::string_view::npos
                                     : line.find('\t', t2 + 1);
    if (t1 == std::string_view::npos || t2 == std::string_view::npos ||
        t3 == std::string_view::npos)
      continue;
    Entry entry;
    const std::string_view type = line.substr(0, t1);
    entry.type = type.empty() ? '?' : type[0];
    entry.size = std::strtoull(
        std::string(line.substr(t1 + 1, t2 - t1 - 1)).c_str(), nullptr, 10);
    entry.mtime = std::strtoll(
        std::string(line.substr(t2 + 1, t3 - t2 - 1)).c_str(), nullptr, 10);
    if (!hex_decode(line.substr(t3 + 1), &entry.name))
      continue;
    result.entries.push_back(std::move(entry));
  }
  result.ok = true;
  return result;
}

StatResult stat_path(const std::string& path) {
  StatResult result;
  std::string response;
  int err = 0;
  if (!exchange("STAT", {path}, &response, &err)) {
    result.err = err ? err : EIO;
    return result;
  }
  const auto lines = split_lines(response);
  if (lines.empty()) {
    result.err = EIO;
    return result;
  }
  std::string first(lines[0]);
  bool ok = false;
  if (!parse_status(first, &ok, &result.err)) {
    result.err = EIO;
    return result;
  }
  if (!ok)
    return result;
  const std::string_view payload =
      std::string_view(first).substr(3);
  const std::size_t t1 = payload.find('\t');
  const std::size_t t2 =
      t1 == std::string_view::npos ? std::string_view::npos
                                   : payload.find('\t', t1 + 1);
  if (t1 == std::string_view::npos || t2 == std::string_view::npos) {
    result.err = EIO;
    return result;
  }
  result.type = payload.substr(0, t1).empty()
                    ? '?'
                    : payload.substr(0, t1)[0];
  result.size = std::strtoull(
      std::string(payload.substr(t1 + 1, t2 - t1 - 1)).c_str(), nullptr, 10);
  result.mtime = std::strtoll(std::string(payload.substr(t2 + 1)).c_str(),
                              nullptr, 10);
  result.ok = true;
  return result;
}

namespace {

OpResult simple_op(const char* command,
                   const std::vector<std::string>& args) {
  OpResult result;
  std::string response;
  int err = 0;
  if (!exchange(command, args, &response, &err)) {
    result.err = err ? err : EIO;
    return result;
  }
  const auto lines = split_lines(response);
  if (lines.empty()) {
    result.err = EIO;
    return result;
  }
  bool ok = false;
  if (!parse_status(std::string(lines[0]), &ok, &result.err)) {
    result.err = EIO;
    return result;
  }
  result.ok = ok;
  return result;
}

} // namespace

OpResult mkdir_path(const std::string& path) {
  return simple_op("MKDIR", {path});
}

OpResult delete_path(const std::string& path) {
  return simple_op("DELETE", {path});
}

OpResult rename_path(const std::string& from, const std::string& to) {
  return simple_op("RENAME", {from, to});
}

OpResult copy_path(const std::string& from, const std::string& to) {
  return simple_op("COPY", {from, to});
}

OpResult move_path(const std::string& from, const std::string& to) {
  return simple_op("MOVE", {from, to});
}

} // namespace pfe::ipc

