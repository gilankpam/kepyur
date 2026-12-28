// kepyur: fpvDROID's (its native/dsp/half.h, e1a1f16), what of it kepyur uses.
// fpvDROID: 16-bit floats (IEEE half precision, eight to a NEON register) on an arm64 core that has ARMv8.2's FP16
// arithmetic: what the two-antenna combiner (combine_half.h) and what feeds the decoder from it share. The values are kept as
// their bits (uint16_t), so that arrays of them can be members on any machine; only arm64 builds the code that counts
// in them.
#pragma once

#include <cstdint>
#include <cstring>

#if defined(__aarch64__)
#include <arm_neon.h>
#if defined(__linux__)
#include <sys/auxv.h>
#endif
#endif

// Functions that use the FP16 instructions are compiled for cores that have them, and only such a core runs them
// (half::cpu_has_fp16). Elsewhere than arm64 the attributes are nothing.
#if defined(__aarch64__)
#define KP_HALF_CODE __attribute__((target("arch=armv8.2-a+fp16")))
#define KP_HALF_INLINE KP_HALF_CODE inline __attribute__((always_inline))  // (into such a function, or no build)
#else
#define KP_HALF_CODE
#define KP_HALF_INLINE inline
#endif

namespace kp::half {

// Whether this core has the FP16 arithmetic, scalar and vector (the Cortex-A55, A75 and Arm's cores since; not an
// A53, A57, A72 or A73): asked of the kernel. false off arm64.
inline bool cpu_has_fp16() {
#if defined(__aarch64__) && defined(__linux__)
  constexpr unsigned long fphp = 1ul << 9, asimdhp = 1ul << 10;  // <asm/hwcap.h>: FP16, scalar and vector
  return (getauxval(AT_HWCAP) & (fphp | asimdhp)) == (fphp | asimdhp);
#elif defined(__aarch64__) && defined(__ARM_FEATURE_FP16_VECTOR_ARITHMETIC)
  return true;  // (arm64 off Linux: built for cores that have it, as for an Apple one)
#else
  return false;
#endif
}

#if defined(__aarch64__)
// a 32-bit float as a 16-bit float's bits (to the nearest: fcvt, which every arm64 core has), and back
inline uint16_t to16(float v) {
  const __fp16 h = v;
  uint16_t u;
  std::memcpy(&u, &h, sizeof u);
  return u;
}
inline float to32(uint16_t bits) {
  __fp16 h;
  std::memcpy(&h, &bits, sizeof h);
  return static_cast<float>(h);
}

KP_HALF_INLINE void store8h(uint16_t *p, float16x8_t v) { vst1q_u16(p, vreinterpretq_u16_f16(v)); }
KP_HALF_INLINE float16x8_t dup8h(float v) { return vdupq_n_f16(static_cast<float16_t>(v)); }
#endif

}  // namespace kp::half
