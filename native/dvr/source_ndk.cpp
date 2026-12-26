// The phone's own H.264 decoder. See source_ndk.h.
#include "source_ndk.h"

#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaFormat.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstring>

#include "log.h"

namespace kp {

namespace {

constexpr int kI420 = 19, kNv12 = 21;  // MediaCodecInfo's numbers
constexpr int kWaitUs = 10'000, kWaits = 300;                  // 3 s without a picture: it hangs

class NdkSource : public FieldSource {
public:
  NdkSource(int fd, int &width, int &height) {
    width = height = 0;
    struct stat s;
    _from = AMediaExtractor_new();
    if (fstat(fd, &s) || AMediaExtractor_setDataSourceFd(_from, fd, 0, s.st_size) != AMEDIA_OK) {
      fail("the video cannot be read");
      return;
    }
    for (size_t t = 0; t < AMediaExtractor_getTrackCount(_from) && !_codec; t++) {
      AMediaFormat *f = AMediaExtractor_getTrackFormat(_from, t);
      const char *mime = nullptr;
      if (AMediaFormat_getString(f, AMEDIAFORMAT_KEY_MIME, &mime) && !std::strncmp(mime, "video/", 6) && AMediaExtractor_selectTrack(_from, t) == AMEDIA_OK) {
        AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_WIDTH, &_w), AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_HEIGHT, &_h);
        AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_FORMAT, kNv12);
        _codec = AMediaCodec_createDecoderByType(mime);
        if (!_codec || AMediaCodec_configure(_codec, f, nullptr, nullptr, 0) != AMEDIA_OK || AMediaCodec_start(_codec) != AMEDIA_OK) fail("the video decoder did not start");
      }
      AMediaFormat_delete(f);
    }
    if (!_codec) fail("no video");
    if (!_error.empty()) return;
    look_at_format();
    width = _w, height = _h;
  }
  ~NdkSource() override {
    if (_codec) AMediaCodec_stop(_codec), AMediaCodec_delete(_codec);
    if (_from) AMediaExtractor_delete(_from);
  }

  bool go_to(uint64_t pts) override {
    if (!_codec) return false;
    _error.clear();  // (a piece that failed is tried again)
    // (from the key picture before it; what lies between is decoded and left out)
    if (AMediaExtractor_seekTo(_from, static_cast<int64_t>(pts * 100 / 9), AMEDIAEXTRACTOR_SEEK_PREVIOUS_SYNC) != AMEDIA_OK || AMediaCodec_flush(_codec) != AMEDIA_OK)
      return fail("the video cannot be read"), false;
    _first = pts, _fed = _done = false;
    return true;
  }

  bool next(std::vector<uint8_t> &nv12, uint64_t &pts) override {
    for (int waits = 0; _codec && _error.empty() && !_done;) {
      feed();
      AMediaCodecBufferInfo i;
      const ssize_t at = AMediaCodec_dequeueOutputBuffer(_codec, &i, kWaitUs);
      if (at == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
        if (++waits > kWaits) fail("the video decoder hangs");
        continue;
      }
      if (at == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) look_at_format();
      if (at == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED || at == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) continue;
      if (at < 0) return fail("the video decoder broke"), false;
      waits = 0;
      _done = i.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM;
      pts = static_cast<uint64_t>((i.presentationTimeUs * 9 + 50) / 100);  // (whole ticks, which are 11 us)
      const bool wanted = i.size > 0 && pts >= _first;
      if (wanted) copy(static_cast<size_t>(at), i, nv12);
      AMediaCodec_releaseOutputBuffer(_codec, static_cast<size_t>(at), false);
      if (wanted) return _error.empty();
    }
    return false;
  }
  std::string error() const override { return _error; }

private:
  void fail(const std::string &why) {
    if (_error.empty()) _error = why;
  }

  void feed() {
    while (!_fed) {
      const ssize_t at = AMediaCodec_dequeueInputBuffer(_codec, 0);
      if (at < 0) return;
      size_t room = 0;
      uint8_t *to = AMediaCodec_getInputBuffer(_codec, static_cast<size_t>(at), &room);
      const ssize_t n = to ? AMediaExtractor_readSampleData(_from, to, room) : -1;
      _fed = n < 0;
      const auto time = _fed ? 0 : static_cast<uint64_t>(AMediaExtractor_getSampleTime(_from));
      if (AMediaCodec_queueInputBuffer(_codec, static_cast<size_t>(at), 0, _fed ? 0 : static_cast<size_t>(n), time, _fed ? AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM : 0) != AMEDIA_OK)
        return fail("the video decoder broke");
      if (!_fed) AMediaExtractor_advance(_from);
    }
  }

  // Where a picture's bytes are: the first of each plane, and from one to the next, across and down. Phones pad as they
  // like, and not all by the format's stride and slice height: most say it in "image-data" (MediaImage2 of Android's
  // media/hardware/VideoAPI.h: six numbers, then five a plane).
  struct Plane {
    int32_t at, across, down;
  };
  void look_at_format() {
    AMediaFormat *f = AMediaCodec_getOutputFormat(_codec);
    if (!f) return;
    int32_t v = 0, l = 0, t = 0, r = 0, b = 0;
    const auto get = [&](const char *key, int32_t otherwise) { return AMediaFormat_getInt32(f, key, &v) ? v : otherwise; };
    const int32_t stride = std::max(get(AMEDIAFORMAT_KEY_STRIDE, _w), _w), rows = std::max(get(AMEDIAFORMAT_KEY_SLICE_HEIGHT, _h), _h);
    _colour = get(AMEDIAFORMAT_KEY_COLOR_FORMAT, kNv12);
    void *data = nullptr;
    size_t size = 0;
    int32_t image[6 + 3 * 5];
    if (AMediaFormat_getBuffer(f, "image-data", &data, &size) && size >= sizeof image && (std::memcpy(image, data, sizeof image), image[0] == 1 && image[1] == 3 && image[4] == 8 && image[5] == 8)) {
      for (int p = 0; p < 3; p++) _planes[p] = {image[6 + 5 * p], image[7 + 5 * p], image[8 + 5 * p]};
      _known = image[9] == 1 && image[14] == 2 && image[15] == 2 && image[19] == 2 && image[20] == 2;
    } else {
      _known = _colour == kNv12 || _colour == kI420;
      const int32_t half = stride / 2, uv = stride * rows;
      _planes[0] = {0, 1, stride};
      _planes[1] = _colour == kNv12 ? Plane{uv, 2, stride} : Plane{uv, 1, half};
      _planes[2] = _colour == kNv12 ? Plane{uv + 1, 2, stride} : Plane{uv + half * (rows / 2), 1, half};
    }
    if (AMediaFormat_getRect(f, "crop", &l, &t, &r, &b)) _left = std::max(l, 0) & ~1, _top = std::max(t, 0) & ~1;
    if (!_told) {
      char *name = nullptr;
      AMediaCodec_getName(_codec, &name);
      KP_LOGI("enhancing: %s, %dx%d", name ? name : "?", _w, _h);
      if (name) AMediaCodec_releaseName(_codec, name);
    }
    _told = true;
    AMediaFormat_delete(f);
  }

  void copy(size_t at, const AMediaCodecBufferInfo &i, std::vector<uint8_t> &nv12) {
    size_t room = 0;
    const uint8_t *p = AMediaCodec_getOutputBuffer(_codec, at, &room);
    if (!_known) return fail("pictures of an unknown kind: " + std::to_string(_colour));
    nv12.resize(static_cast<size_t>(_w * _h * 3 / 2));
    uint8_t *o = nv12.data();
    for (int n = 0; n < 3; n++) {
      const Plane &q = _planes[n];
      const int s = n ? 2 : 1, w = _w / s, h = _h / s, step = n ? 2 : 1;
      const int64_t first = int64_t{i.offset} + q.at + int64_t{_top / s} * q.down + int64_t{_left / s} * q.across;
      if (!p || first < 0 || q.across < 1 || q.down < 1 || first + int64_t{h - 1} * q.down + int64_t{w - 1} * q.across >= static_cast<int64_t>(room)) return fail("a picture that is not whole");
      for (int y = 0; y < h; y++) {
        const uint8_t *from = p + first + int64_t{y} * q.down;
        uint8_t *to = o + (n ? _w * _h + n - 1 : 0) + y * _w;
        if (!n && q.across == 1) std::memcpy(to, from, static_cast<size_t>(w));
        else
          for (int x = 0; x < w; x++) to[x * step] = from[x * q.across];
      }
    }
  }

  AMediaExtractor *_from = nullptr;
  AMediaCodec *_codec = nullptr;
  int32_t _w = 0, _h = 0, _left = 0, _top = 0, _colour = 0;
  Plane _planes[3] = {};
  bool _known = false;
  uint64_t _first = 0;
  bool _fed = false, _done = false, _told = false;
  std::string _error;
};

}  // namespace

std::unique_ptr<FieldSource> ndk_source(int fd, int &width, int &height) { return std::make_unique<NdkSource>(fd, width, height); }

}  // namespace kp
