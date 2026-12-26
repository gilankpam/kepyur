#include "snapshot.h"

namespace kp {

std::vector<uint8_t> shrink_rgba(const uint8_t *src, int w, int h, int dw, int dh) {
  std::vector<uint8_t> out;
  out.reserve(static_cast<size_t>(dw) * dh * 4);
  for (int y = 0; y < dh; y++) {
    const int y0 = y * h / dh, y1 = (y + 1) * h / dh;
    for (int x = 0; x < dw; x++) {
      const int x0 = x * w / dw, x1 = (x + 1) * w / dw;
      const int n = (x1 - x0) * (y1 - y0);
      int sum[3] = {n / 2, n / 2, n / 2};
      for (int j = y0; j < y1; j++) {
        const uint8_t *p = src + 4 * (static_cast<size_t>(j) * w + x0);
        for (int i = x0; i < x1; i++, p += 4)
          for (int c = 0; c < 3; c++) sum[c] += p[c];
      }
      for (const int s : sum) out.push_back(static_cast<uint8_t>(s / n));
      out.push_back(255);
    }
  }
  return out;
}

}  // namespace kp
