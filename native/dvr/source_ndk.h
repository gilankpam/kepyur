// A recording's pictures by the phone's own H.264 decoder (NDK MediaExtractor and MediaCodec). Android only.
#pragma once
#include "enhance.h"

namespace kp {
// Of a finished video. width, height: its pictures'; 0, and error() says why, if there is no video in it. fd: the caller's.
std::unique_ptr<FieldSource> ndk_source(int fd, int &width, int &height);
}  // namespace kp
