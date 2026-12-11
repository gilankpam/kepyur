// The few POSIX calls wifi-sdr's core (recording.cpp) makes that MinGW lacks, for the Windows build: force-included
// into wsdrcore by native/CMakeLists.txt, so the submodule stays as it is upstream.
#pragma once
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/types.h>
#include <time.h>

// every file wifi-sdr opens is binary: O_CLOEXEC (set on all of them, meaningless here) carries O_BINARY instead,
// so a recording is never mangled by text-mode newlines
#ifndef O_CLOEXEC
#define O_CLOEXEC O_BINARY
#endif
#ifndef O_DIRECTORY
#define O_DIRECTORY 0  // opening a directory fails on Windows: the directory fsync after a rename is skipped
#endif
#define fsync _commit

static inline struct tm *gmtime_r(const time_t *t, struct tm *out) { return gmtime_s(out, t) == 0 ? out : nullptr; }

// flush-behind hints: no Windows equivalent needed, the file system cache does it
#define SYNC_FILE_RANGE_WAIT_BEFORE 1
#define SYNC_FILE_RANGE_WRITE 2
#define SYNC_FILE_RANGE_WAIT_AFTER 4
#define POSIX_FADV_DONTNEED 4
static inline int sync_file_range(int, off_t, off_t, unsigned) { return 0; }
static inline int posix_fadvise(int, off_t, off_t, int) { return 0; }
#endif
