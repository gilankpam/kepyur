// A file that is gone when the test ends.
#pragma once
#include <sys/stat.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <vector>

#include "decoder_tests.h"

using Bytes = std::vector<uint8_t>;

struct TempFile {
  char name[32] = "/tmp/kp_mp4_XXXXXX";
  int fd;
  TempFile() : fd(mkstemp(name)) { unlink(name); }
  ~TempFile() { close(fd); }
  TempFile(const TempFile &) = delete;
  uint64_t size() const {
    struct stat st;
    fstat(fd, &st);
    return static_cast<uint64_t>(st.st_size);
  }
  Bytes read(uint64_t at, size_t n) const {
    Bytes b(n);
    const ssize_t got = pread(fd, b.data(), n, static_cast<off_t>(at));
    b.resize(got > 0 ? static_cast<size_t>(got) : 0);
    return b;
  }
  void put(const Bytes &b) {
    CHECK(ftruncate(fd, 0) == 0 && pwrite(fd, b.data(), b.size(), 0) == static_cast<ssize_t>(b.size()));
    lseek(fd, 0, SEEK_END);
  }
};
