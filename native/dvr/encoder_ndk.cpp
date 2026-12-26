// The phone's own H.264 encoder. See encoder_ndk.h.
#include "encoder_ndk.h"

#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <deque>

#include "log.h"

namespace kp {

namespace {

// (MediaCodecInfo's and MediaFormat's numbers, which the NDK has no names for)
constexpr int kNv12 = 21, kVbr = 1, kHigh = 8, kLevel31 = 512, kKeyFlag = 1, kLimited = 2, kPalColours = 2, kNtscColours = 4, kSmpte170 = 3;

class NdkEncoder : public VideoEncoder {
public:
  ~NdkEncoder() override {
    if (!_codec) return;
    AMediaCodec_stop(_codec);
    AMediaCodec_delete(_codec);
  }

  bool start(int w, int h, int fps, int bits) override {
    _w = static_cast<size_t>(w), _h = static_cast<size_t>(h);
    // High for its better picture at the same size; without, where a phone refuses (every one has Baseline)
    if (!configure(fps, bits, true) && !configure(fps, bits, false)) return false;
    _stride = _w, _rows = _h;
    if (AMediaFormat *f = AMediaCodec_getInputFormat(_codec)) {
      int32_t v = 0;
      if (AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_STRIDE, &v) && v >= w) _stride = static_cast<size_t>(v);
      if (AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_SLICE_HEIGHT, &v) && v >= h) _rows = static_cast<size_t>(v);
      AMediaFormat_delete(f);
    }
    char *name = nullptr;
    AMediaCodec_getName(_codec, &name);
    KP_LOGI("recording: %s, %dx%d at %d/s, %.1f Mbit/s, rows of %zu, %zu of them", name ? name : "?", w, h, fps, bits / 1e6, _stride, _rows);
    if (name) AMediaCodec_releaseName(_codec, name);
    return true;
  }

  bool put(const uint8_t *nv12, uint64_t pts) override {
    size_t room = 0;
    uint8_t *to = input(room);
    const size_t need = _stride * _rows + _stride * (_h / 2 - 1) + _w;
    if (!to || room < need) return false;
    for (size_t y = 0; y < _h; y++) std::memcpy(to + y * _stride, nv12 + y * _w, _w);
    for (size_t y = 0; y < _h / 2; y++) std::memcpy(to + (_rows + y) * _stride, nv12 + (_h + y) * _w, _w);
    // (its clock is in us; back to the same tick of ours: a tick is 11 us)
    return AMediaCodec_queueInputBuffer(_codec, static_cast<size_t>(_index), 0, std::min(room, _stride * _rows * 3 / 2), (pts * 100 + 8) / 9, 0) == AMEDIA_OK;
  }

  bool take(Encoded &out, bool wait) override {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);  // (an encoder that hangs does not hold the file)
    while (_ready.empty() && !_done && fetch(wait ? 20'000 : 0) | (wait && std::chrono::steady_clock::now() < until)) {}
    if (_ready.empty()) return false;
    out = std::move(_ready.front());
    _ready.pop_front();
    return true;
  }

  void end() override {
    size_t room;
    if (!_codec || !input(room) || AMediaCodec_queueInputBuffer(_codec, static_cast<size_t>(_index), 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != AMEDIA_OK) _done = true;
  }

private:
  bool configure(int fps, int bits, bool high) {
    if (_codec) AMediaCodec_delete(_codec);
    _codec = AMediaCodec_createEncoderByType("video/avc");
    if (!_codec) return false;
    AMediaFormat *f = AMediaFormat_new();
    const auto set = [&](const char *key, int v) { AMediaFormat_setInt32(f, key, v); };
    AMediaFormat_setString(f, AMEDIAFORMAT_KEY_MIME, "video/avc");
    set(AMEDIAFORMAT_KEY_WIDTH, static_cast<int>(_w)), set(AMEDIAFORMAT_KEY_HEIGHT, static_cast<int>(_h));
    set(AMEDIAFORMAT_KEY_COLOR_FORMAT, kNv12);
    set(AMEDIAFORMAT_KEY_FRAME_RATE, fps), set(AMEDIAFORMAT_KEY_BIT_RATE, bits), set(AMEDIAFORMAT_KEY_BITRATE_MODE, kVbr);
    set(AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, 1), set("max-bframes", 0);  // (the file wants them in the order they are shown)
    set(AMEDIAFORMAT_KEY_COLOR_RANGE, kLimited), set(AMEDIAFORMAT_KEY_COLOR_TRANSFER, kSmpte170);
    set(AMEDIAFORMAT_KEY_COLOR_STANDARD, _h == 576 ? kPalColours : kNtscColours);
    // As coarse as it takes: without this Android holds every encoder to a quality of its own, whatever the size, and analog
    // noise is what that costs most on (a weak take at 5 Mbit/s came out at 19 on a Dimensity 9400).
    for (const char *key : {"video-qp-max", "video-qp-i-max", "video-qp-p-max"}) set(key, 51);
    if (high) set(AMEDIAFORMAT_KEY_PROFILE, kHigh), set(AMEDIAFORMAT_KEY_LEVEL, kLevel31);  // (3.1: 720 x 576 at 66/s)
    const media_status_t a = AMediaCodec_configure(_codec, f, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE);
    AMediaFormat_delete(f);
    const media_status_t b = a == AMEDIA_OK ? AMediaCodec_start(_codec) : a;
    if (b != AMEDIA_OK) KP_LOGI("recording: the encoder refused %s (%d)", high ? "High profile" : "its own profile", b);
    return b == AMEDIA_OK;
  }

  // An empty input buffer, _index its number. While there is none, what it has encoded is taken from it, which it may
  // be waiting for.
  uint8_t *input(size_t &room) {
    for (int k = 0; k < 100; k++) {  // 2 s
      _index = AMediaCodec_dequeueInputBuffer(_codec, 20'000);
      if (_index >= 0) return AMediaCodec_getInputBuffer(_codec, static_cast<size_t>(_index), &room);
      if (_index != AMEDIACODEC_INFO_TRY_AGAIN_LATER) break;
      while (fetch(0)) {}
    }
    return nullptr;
  }

  // One thing it has for us. false: nothing.
  bool fetch(int64_t us) {
    AMediaCodecBufferInfo i;
    const ssize_t at = AMediaCodec_dequeueOutputBuffer(_codec, &i, us);
    if (at == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED || at == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) return true;
    if (at == AMEDIACODEC_INFO_TRY_AGAIN_LATER) return false;
    if (at < 0) return _done = true, false;
    size_t room = 0;
    const uint8_t *p = AMediaCodec_getOutputBuffer(_codec, static_cast<size_t>(at), &room);
    if (p && i.size > 0) {
      Encoded e;
      e.data.assign(p + i.offset, p + i.offset + i.size);
      e.config = i.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG, e.key = i.flags & kKeyFlag;
      e.pts = static_cast<uint64_t>((i.presentationTimeUs * 9 + 50) / 100);
      _ready.push_back(std::move(e));
    }
    if (i.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) _done = true;
    AMediaCodec_releaseOutputBuffer(_codec, static_cast<size_t>(at), false);
    return true;
  }

  AMediaCodec *_codec = nullptr;
  size_t _w = 0, _h = 0, _stride = 0, _rows = 0;
  ssize_t _index = -1;
  bool _done = false;
  std::deque<Encoded> _ready;
};

}  // namespace

std::unique_ptr<VideoEncoder> ndk_encoder() { return std::make_unique<NdkEncoder>(); }

}  // namespace kp
