// The phone's own H.264 encoder (NDK MediaCodec). Android only.
#pragma once
#include "recorder.h"

namespace kp {
std::unique_ptr<VideoEncoder> ndk_encoder();
}
