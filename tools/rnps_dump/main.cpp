/*
 * RnpsDump - decrypts the PS5 RNPS Settings bundle (NPXS40008) to /data so the
 * React Native/Hermes bundle can be analysed offline.
 *
 * The decryption ioctl /dev/rnps 0xC0105203 is performed by the kernel/manager
 * on behalf of this payload process (same technique used by decrypt_rnps).
 */
#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

extern "C" int sceKernelSendNotificationRequest(int32_t, void*, size_t,
                                                 int32_t);

namespace {

constexpr const char* kInput =
    "/system_ex/rnps/apps/NPXS40008/application.ps.bundle";
constexpr const char* kOutDir = "/data/rnps_dump";
constexpr const char* kOutput = "/data/rnps_dump/NPXS40008.dec";
constexpr const char* kLogPath = "/data/rnps_dump/rnps_dump.log";

struct IoctlArgs {
  void* buffer;
  int size;
  int error;
};

struct NotificationRequest {
  int32_t type;
  int32_t req_id;
  int32_t priority;
  int32_t msg_id;
  int32_t target_id;
  int32_t user_id;
  int32_t unk1;
  int32_t unk2;
  int32_t app_id;
  int32_t error_num;
  int32_t unk3;
  char use_icon_image_uri;
  char message[1024];
  char uri[1024];
  char unkstr[1024];
  char pad[3];
};
static_assert(sizeof(NotificationRequest) == 0xC30, "notification ABI");

void toast(const char* fmt, ...) {
  NotificationRequest req{};
  req.type = 0;
  req.target_id = -1;
  req.use_icon_image_uri = 1;
  std::strncpy(req.uri, "cxml://psnotification/tex_icon_system",
               sizeof(req.uri) - 1);
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(req.message, sizeof(req.message), fmt, ap);
  va_end(ap);
  (void)sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

void log_line(const char* fmt, ...) {
  const int fd = ::open(kLogPath, O_WRONLY | O_CREAT | O_APPEND, 0666);
  if (fd < 0)
    return;
  char msg[1024];
  va_list ap;
  va_start(ap, fmt);
  const int n = std::vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);
  if (n > 0) {
    const size_t len = static_cast<size_t>(n) < sizeof(msg)
                           ? static_cast<size_t>(n)
                           : sizeof(msg) - 1;
    (void)::write(fd, msg, len);
    (void)::write(fd, "\n", 1);
  }
  ::close(fd);
}

bool write_all(int fd, const void* data, size_t size) {
  const char* p = static_cast<const char*>(data);
  size_t done = 0;
  while (done < size) {
    const ssize_t rc = ::write(fd, p + done, size - done);
    if (rc <= 0) {
      if (rc < 0 && errno == EINTR)
        continue;
      return false;
    }
    done += static_cast<size_t>(rc);
  }
  return true;
}

int dump_bundle() {
  const int in = ::open(kInput, O_RDONLY);
  if (in < 0) {
    const int err = errno;
    log_line("open input failed errno=%d", err);
    return err ? err : 1;
  }
  struct stat st{};
  if (::fstat(in, &st) != 0 || st.st_size <= 0) {
    const int err = errno ? errno : EINVAL;
    ::close(in);
    log_line("fstat failed errno=%d", err);
    return err;
  }
  const size_t size = static_cast<size_t>(st.st_size);
  unsigned char* buffer = static_cast<unsigned char*>(std::malloc(size));
  if (!buffer) {
    ::close(in);
    log_line("malloc(%zu) failed", size);
    return ENOMEM;
  }
  size_t got_total = 0;
  while (got_total < size) {
    const ssize_t rc = ::read(in, buffer + got_total, size - got_total);
    if (rc <= 0) {
      if (rc < 0 && errno == EINTR)
        continue;
      break;
    }
    got_total += static_cast<size_t>(rc);
  }
  ::close(in);
  if (got_total != size) {
    std::free(buffer);
    log_line("short read %zu/%zu", got_total, size);
    return EIO;
  }
  log_line("read %zu bytes, calling /dev/rnps ioctl 0xC0105203", size);

  const int rnps = ::open("/dev/rnps", O_RDWR);
  if (rnps < 0) {
    const int err = errno;
    std::free(buffer);
    log_line("open /dev/rnps failed errno=%d", err);
    return err ? err : ENOENT;
  }
  IoctlArgs args{};
  args.buffer = buffer;
  args.size = static_cast<int>(size);
  args.error = 0x800F1225;
  errno = 0;
  const int ioctl_rc = ::ioctl(rnps, 0xC0105203UL, &args);
  const int ioctl_errno = errno;
  ::close(rnps);
  log_line("ioctl rc=%d errno=%d args.error=0x%08x", ioctl_rc, ioctl_errno,
           static_cast<unsigned>(args.error));
  if (ioctl_rc < 0 || args.error != 0) {
    std::free(buffer);
    return ioctl_errno ? ioctl_errno : EIO;
  }

  log_line("decrypted head: %02x %02x %02x %02x %02x %02x %02x %02x "
           "%02x %02x %02x %02x %02x %02x %02x %02x",
           buffer[0], buffer[1], buffer[2], buffer[3], buffer[4], buffer[5],
           buffer[6], buffer[7], buffer[8], buffer[9], buffer[10], buffer[11],
           buffer[12], buffer[13], buffer[14], buffer[15]);

  const int out = ::open(kOutput, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (out < 0) {
    const int err = errno;
    std::free(buffer);
    log_line("open output failed errno=%d", err);
    return err ? err : EIO;
  }
  const bool ok = write_all(out, buffer, size);
  const int close_err = ok ? 0 : errno;
  ::close(out);
  std::free(buffer);
  if (!ok) {
    log_line("write output failed errno=%d", close_err);
    return close_err ? close_err : EIO;
  }
  log_line("wrote %zu bytes to %s", size, kOutput);
  return 0;
}

} // namespace

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  (void)::mkdir(kOutDir, 0777);
  log_line("RnpsDump starting pid=%d", static_cast<int>(::getpid()));
  toast("RnpsDump: decrypting NPXS40008...");
  const int rc = dump_bundle();
  if (rc == 0) {
    toast("RnpsDump: saved /data/rnps_dump/NPXS40008.dec");
  } else {
    toast("RnpsDump: failed errno=%d (see log)", rc);
  }
  return rc == 0 ? 0 : 1;
}
