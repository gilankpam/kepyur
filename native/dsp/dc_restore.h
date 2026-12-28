// kepyur: the adapter's DC filter undone (DcRestore): fpvDROID's, from the copy that layered/module.cmake builds.
#pragma once
#define kp fpvdroid
#include "fpvdroid/dsp/dc_restore.h"
#undef kp

namespace kp {
using fpvdroid::DcRestore;
}
