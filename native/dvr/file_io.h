// A recording's files: whole reads and writes, and was it for want of room.
#pragma once
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>

namespace kp {

inline bool is_full(int error) { return error == ENOSPC || error == EDQUOT || error == EFBIG; }

// false: errno says why
inline bool write_all(int fd, const void *p, size_t n) {
  for (size_t done = 0; done < n;) {
    const ssize_t k = write(fd, static_cast<const char *>(p) + done, n - done);
    if (k < 0 && errno == EINTR) continue;
    if (k == 0) errno = EIO;
    if (k <= 0) return false;
    done += static_cast<size_t>(k);
  }
  return true;
}

// How many bytes there were: fewer than n at the file's end, or after an error.
inline size_t read_at(int fd, void *p, size_t n, uint64_t at) {
  size_t done = 0;
  while (done < n) {
    const ssize_t k = pread(fd, static_cast<char *>(p) + done, n - done, static_cast<off_t>(at + done));
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) break;
    done += static_cast<size_t>(k);
  }
  return done;
}

}  // namespace kp
