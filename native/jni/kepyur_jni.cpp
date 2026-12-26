// kepyur JNI: the Kotlin app's view of the radio (com.kepyur.app.Native).
// Frames go straight to the video Surface on a render thread (latest frame wins, the DSP thread never waits).
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "encoder_ndk.h"
#include "enhance.h"
#include "front_buffer.h"
#include "log.h"
#include "pending_picture.h"
#include "quest/refresh_rate.hpp"
#include "radio.h"
#include "source_ndk.h"
#include "usbmode.h"

using namespace kp;

namespace {

// ---- log file ----
std::mutex g_log_m;
FILE *g_log = nullptr;
void file_sink(LogLevel l, const char *line) {
  std::lock_guard<std::mutex> lk(g_log_m);
  if (!g_log) return;
  timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  tm t;
  localtime_r(&ts.tv_sec, &t);
  static const char tag[] = {'D', 'I', 'W', 'E'};
  std::fprintf(g_log, "%02d:%02d:%02d.%03ld %c %s\n", t.tm_hour, t.tm_min, t.tm_sec, ts.tv_nsec / 1000000,
               tag[static_cast<int>(l)], line);
  std::fflush(g_log);
}

// ---- video output ----
// Straight into the display's buffer where the window asks for it and the phone can (front_buffer.h), else a CPU
// copy into the window's queue.
class Renderer {
public:
  Renderer() : _th([this] { loop(); }) {}
  ~Renderer() {
    {
      std::lock_guard<std::mutex> l(_m);
      _stop = true;
    }
    _cv.notify_all();
    _th.join();
    if (_win) ANativeWindow_release(_win);
  }
  // ms from post() to the frame being in the screen's queue (front buffer: drawn), smoothed (Radio::note_display)
  float display_ms() const { return _display_ms; }
  // ms from drawn to lit (Radio::note_screen): with front-buffer drawing half a refresh, the mean wait for the
  // display's scan to pass a line; a Quest layer: as its scene has it (XrScreen::screen_ms); 0 through the phone
  // compositor's queue (not known)
  float screen_ms() const { return _screen_ms; }
  // front-buffer drawing is on: a strip posted is a strip on the screen (Radio::set_strips)
  bool front_on() const { return _front_on; }
  void set_refresh(float hz) { _hz = hz; }
  void set_layer_screen(float ms) { _layer_ms = ms; }
  // The window is a Quest layer, which takes strips too (Native.setLayerStrips): each is posted as it comes, the
  // whole picture with it. The layer's queue keeps the newest: 485 posts a second at 120 Hz never waited over
  // 0.7 ms for a buffer (Quest 3S, 2026-12-03). Not for the phone compositor's queue, which shows them in turn.
  void set_layer_strips(bool on) { _layer_strips = on; }
  bool layer_strips() const { return _layer_strips; }
  void set_window(ANativeWindow *w, bool front) {
    {
      std::lock_guard<std::mutex> l(_m);
      if (_win) ANativeWindow_release(_win);
      _win = w;
      _front = front;
      _win_new = true;
    }
    _cv.notify_one();
  }
  // DSP thread: copy and go (of a strip, Frame::y0, y1, its lines only)
  void post(const Frame &f) {
    {
      std::lock_guard<std::mutex> l(_m);
      if (!_pending.have()) _t_post = std::chrono::steady_clock::now();  // (a frame replaced before it was shown: the older one's time)
      _pending.put(f);
    }
    _cv.notify_one();
  }

private:
  void loop() {
    std::vector<uint8_t> px;  // RGBX, the whole picture
    int w = 0, h = 0, y0 = 0, y1 = 0, geom_w = 0, geom_h = 0;
    ANativeWindow *win = nullptr;  // the render thread's own reference
    FrontBuffer fb;
    for (;;) {
      std::chrono::steady_clock::time_point t_post;
      bool got, again = false;
      {
        std::unique_lock<std::mutex> l(_m);
        _cv.wait(l, [&] { return _pending.have() || _stop || _win_new; });
        if (_stop) break;
        if (_win_new) {
          _win_new = false;
          fb.down();  // before the window is let go: its EGL surface holds it
          if (win) ANativeWindow_release(win);
          win = _win;
          geom_w = geom_h = 0;
          again = !px.empty();  // a new or resized window is black: the last picture, as after a loss no other may come
          if (win) {
            ANativeWindow_acquire(win);
            if (_front) fb.up(win);
          }
          _front_on = fb.on();
        }
        got = _pending.have();
        if (got) {
          t_post = _t_post;
          _pending.take(px, w, h, y0, y1);
        }
      }
      if (!(got || again) || !win) continue;
      if (again) y0 = 0, y1 = h;
      bool shown = false;
      if (fb.on()) {
        shown = fb.draw(px.data(), w, h, y0, y1);
        if (!shown) _front_on = false;
        if (fb.swaps_lost()) _front_on = fb.up(win);  // a fresh surface, the compositor taking its buffer at every refresh
      } else {
        if (geom_w != w || geom_h != h) {
          ANativeWindow_setBuffersGeometry(win, w, h, WINDOW_FORMAT_RGBX_8888);
          geom_w = w;
          geom_h = h;
        }
        ANativeWindow_Buffer buf;
        if (ANativeWindow_lock(win, &buf, nullptr) == 0) {
          const int rows = std::min(h, buf.height), cols = std::min(w, buf.width);
          for (int y = 0; y < rows; y++)
            std::memcpy(static_cast<uint32_t *>(buf.bits) + static_cast<size_t>(y) * buf.stride,
                        px.data() + static_cast<size_t>(y) * w * 4, static_cast<size_t>(cols) * 4);
          ANativeWindow_unlockAndPost(win);
          shown = true;
        }
      }
      const float hz = _hz;
      _screen_ms = fb.on() && hz > 0 ? 500.f / hz : _layer_ms.load();
      if (shown && got) {
        const float ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t_post).count();
        _display_ms = _display_ms + 0.1f * (ms - _display_ms);
      }
    }
    fb.down();
    if (win) ANativeWindow_release(win);
  }
  std::mutex _m;
  std::condition_variable _cv;
  ANativeWindow *_win = nullptr;  // under _m: the window last given, and whether to draw into its front buffer
  bool _front = false, _win_new = false;
  std::atomic<float> _hz{0};  // the display's refresh rate
  std::atomic<float> _layer_ms{0};  // set_layer_screen (the Quest's alone)
  std::atomic<bool> _layer_strips{false};  // set_layer_strips
  PendingPicture _pending;  // under _m
  std::atomic<bool> _front_on{false};
  bool _stop = false;
  std::chrono::steady_clock::time_point _t_post;  // under _m: when the frame in _pending came
  std::atomic<float> _display_ms{0}, _screen_ms{0};
  std::thread _th;
};

std::unique_ptr<Renderer> g_render;
std::atomic<bool> g_strips{true};  // Native.setStrips (Settings' Low latency)
std::unique_ptr<Radio> g_radio;
std::mutex g_api;  // serialises open/close against the other calls

// ---- recording (Native.dvrStart). Beside the radio, not in it: an adapter pulled out does not touch it ----
struct Dvr {
  int fd[3] = {-1, -1, -1};  // the video (a copy of the app's), the index, the notes
  std::unique_ptr<Recorder> recorder;
  ~Dvr() {
    recorder.reset();
    for (const int f : fd)
      if (f >= 0) close(f);
  }
};
std::mutex g_dvr_m;  // the pointer alone: the decode thread takes it for each frame
std::shared_ptr<Dvr> g_dvr;
std::shared_ptr<Dvr> dvr() {
  std::lock_guard<std::mutex> l(g_dvr_m);
  return g_dvr;
}
jstring to_json(JNIEnv *env, const RecordStatus &s) {
  char b[256];
  std::snprintf(b, sizeof b, "{\"on\":%s,\"seconds\":%.2f,\"dropped\":%d,\"end\":\"%s\"}", s.on ? "true" : "false", s.seconds, s.dropped, s.end.c_str());
  return env->NewStringUTF(b);
}
int dvr_file(JNIEnv *env, jstring dir, const char *name, int flags) {
  const char *d = env->GetStringUTFChars(dir, nullptr);
  const int fd = open((std::string(d) + "/" + name).c_str(), O_RDWR | O_CLOEXEC | flags, 0600);
  env->ReleaseStringUTFChars(dir, d);
  return fd;
}

// ---- the enhanced version of a recording (Native.enhanceOpen) ----
struct Enhancing {
  int fd[4] = {-1, -1, -1, -1};  // the recording (a copy of the app's), its notes, the enhanced video (a copy), its index
  std::unique_ptr<Enhance> work;
  ~Enhancing() {
    work.reset();
    for (const int f : fd)
      if (f >= 0) close(f);
  }
};
std::mutex g_enhancing_m;  // the pointer alone
std::shared_ptr<Enhancing> g_enhancing;
std::shared_ptr<Enhancing> enhancing() {
  std::lock_guard<std::mutex> l(g_enhancing_m);
  return g_enhancing;
}
}  // namespace

// The Quest's XR thread, each frame (quest_jni.cpp): the "screen" stage of its picture layer.
void kepyur_layer_screen(float ms) {
  if (g_render) g_render->set_layer_screen(ms);
}

extern "C" {

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_init(JNIEnv *env, jclass, jstring log_path) {
  std::lock_guard<std::mutex> l(g_api);
  const char *p = env->GetStringUTFChars(log_path, nullptr);
  {
    std::lock_guard<std::mutex> lk(g_log_m);
    if (!g_log) {
      // the file only ever grew: over 4 MB (a watch writes about 0.25 MB an hour) it becomes the one older file
      // shortcut: the size is looked at when the app starts only, look while it runs if one run can write MBs
      struct stat st;
      if (stat(p, &st) == 0 && st.st_size > (4 << 20)) std::rename(p, (std::string(p) + ".1").c_str());
      g_log = std::fopen(p, "a");
    }
  }
  env->ReleaseStringUTFChars(log_path, p);
  set_log_sink(file_sink);
  if (!g_render) g_render = std::make_unique<Renderer>();
  if (!g_radio)
    g_radio = std::make_unique<Radio>([](const Frame &f) {
      g_render->post(f);
      g_radio->set_strips(g_strips && (g_render->front_on() || g_render->layer_strips()));
      g_radio->note_display(g_render->display_ms());
      g_radio->note_screen(g_render->screen_ms());
    }, [](const Frame &f) {
      if (const auto d = dvr()) d->recorder->push(f);
    });
  char day[16];  // the file's lines carry the time only: the date once per start, to find a flight afterwards
  const time_t now = time(nullptr);
  tm t;
  localtime_r(&now, &t);
  strftime(day, sizeof day, "%Y-%m-%d", &t);
  KP_LOGI("kepyur native ready, %s", day);
}

JNIEXPORT jstring JNICALL Java_com_kepyur_app_Native_usb3Switch(JNIEnv *env, jclass, jint fd) {
  std::string detail;
  const auto r = wsdr::request_usb3_fd(fd, &detail);
  std::string out = wsdr::usb3_switch_name(r);
  if (!detail.empty()) out += ": " + detail;
  KP_LOGI("usb3 switch: %s", out.c_str());
  return env->NewStringUTF(out.c_str());
}

JNIEXPORT jstring JNICALL Java_com_kepyur_app_Native_open(JNIEnv *env, jclass, jint fd) {
  std::lock_guard<std::mutex> l(g_api);
  try {
    g_radio->open(fd);
    return env->NewStringUTF("");
  } catch (const std::exception &e) {
    KP_LOGE("open failed: %s", e.what());
    return env->NewStringUTF(e.what()[0] ? e.what() : "open failed");
  }
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_close(JNIEnv *, jclass) {
  std::lock_guard<std::mutex> l(g_api);
  if (g_radio) g_radio->close();
}

JNIEXPORT jboolean JNICALL Java_com_kepyur_app_Native_superspeed(JNIEnv *, jclass) {
  return g_radio && g_radio->superspeed();
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_scan(JNIEnv *, jclass, jdouble prefer_hz) {
  std::lock_guard<std::mutex> l(g_api);
  if (g_radio && g_radio->is_open()) g_radio->scan(prefer_hz);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_survey(JNIEnv *, jclass, jboolean low_band) {
  std::lock_guard<std::mutex> l(g_api);
  if (g_radio && g_radio->is_open()) g_radio->survey(low_band);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_stopScan(JNIEnv *, jclass) {
  std::lock_guard<std::mutex> l(g_api);
  if (g_radio && g_radio->is_open()) g_radio->stop_scan();
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_watch(JNIEnv *, jclass, jdouble hz) {
  std::lock_guard<std::mutex> l(g_api);
  if (g_radio && g_radio->is_open()) g_radio->watch(hz);
}

// The standard 5.8 GHz channels, for tuning to one by name: [{"name":"R1","mhz":5658}, ...]
JNIEXPORT jstring JNICALL Java_com_kepyur_app_Native_channels(JNIEnv *env, jclass) {
  std::string o = "[";
  for (const auto &c : fpv_channels())
    o += std::string(o.size() > 1 ? "," : "") + "{\"name\":\"" + c.name + "\",\"mhz\":" + std::to_string(static_cast<int>(c.mhz)) + "}";
  return env->NewStringUTF((o + "]").c_str());
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_streamTest(JNIEnv *, jclass, jint rate_sel, jdouble seconds) {
  std::lock_guard<std::mutex> l(g_api);
  if (g_radio && g_radio->is_open()) g_radio->stream_test(rate_sel, seconds);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_setWatchRate(JNIEnv *, jclass, jint rate_sel) {
  if (g_radio) g_radio->set_watch_rate(rate_sel);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_setGain(JNIEnv *, jclass, jdouble db) {
  if (g_radio) g_radio->set_gain(db);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_setStabilize(JNIEnv *, jclass, jboolean on) {
  if (g_radio) g_radio->set_stabilize(on);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_setRidge(JNIEnv *, jclass, jboolean on) {
  if (g_radio) g_radio->set_ridge(on);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_setLook(JNIEnv *, jclass, jint brightness, jint contrast, jint saturation) {
  if (g_radio) g_radio->set_look(brightness, contrast, saturation);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_setDiversity(JNIEnv *, jclass, jint mode) {  // Native.DIV_*
  if (g_radio) g_radio->set_diversity(mode == 2 ? kp::Diversity::Best : mode == 1 ? kp::Diversity::Combine : kp::Diversity::One);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_record(JNIEnv *env, jclass, jdouble seconds, jstring prefix) {
  const char *p = env->GetStringUTFChars(prefix, nullptr);
  if (g_radio) g_radio->record(seconds, p);
  env->ReleaseStringUTFChars(prefix, p);
}

JNIEXPORT jstring JNICALL Java_com_kepyur_app_Native_status(JNIEnv *env, jclass) {
  const std::string s = g_radio ? g_radio->status_json() : std::string("{\"open\":false}");
  return env->NewStringUTF(s.c_str());
}

// The band picture lo..hi MHz (radio.h spectrum_json), "{}" when the radio is not open.
JNIEXPORT jstring JNICALL Java_com_kepyur_app_Native_spectrum(JNIEnv *env, jclass, jdouble lo_mhz, jdouble hi_mhz) {
  const std::string s = g_radio && g_radio->is_open() ? g_radio->spectrum_json(lo_mhz * 1e6, hi_mhz * 1e6) : std::string("{}");
  return env->NewStringUTF(s.c_str());
}

// A listed pilot's picture by its number (radio.h snapshot); null when it is gone or the radio is not open.
JNIEXPORT jbyteArray JNICALL Java_com_kepyur_app_Native_snapshot(JNIEnv *env, jclass, jlong id) {
  if (!g_radio || !g_radio->is_open()) return nullptr;
  const std::vector<uint8_t> px = g_radio->snapshot(static_cast<uint64_t>(id));
  if (px.empty()) return nullptr;
  jbyteArray out = env->NewByteArray(jsize(px.size()));
  if (out) env->SetByteArrayRegion(out, 0, jsize(px.size()), reinterpret_cast<const jbyte *>(px.data()));
  return out;
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_setSurface(JNIEnv *env, jclass, jobject surface, jboolean front) {
  if (!g_render) return;
  g_render->set_window(surface ? ANativeWindow_fromSurface(env, surface) : nullptr, front);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_setStrips(JNIEnv *, jclass, jboolean on) { g_strips = on; }

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_setRest(JNIEnv *, jclass, jboolean on) {
  if (g_radio) g_radio->set_rest(on);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_setBlindSpotRepair(JNIEnv *, jclass, jboolean on) {
  if (g_radio) g_radio->set_blind_spot_repair(on);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_setLayerStrips(JNIEnv *, jclass, jboolean on) {
  if (g_render) g_render->set_layer_strips(on);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_setRefresh(JNIEnv *, jclass, jfloat hz) {
  if (g_render) g_render->set_refresh(hz);
}

// The phone's refresh as the Quest's (quest/refresh_rate.hpp), on the UI thread's status poll.
JNIEXPORT jfloat JNICALL Java_com_kepyur_app_Native_refreshFor(JNIEnv *env, jclass, jfloatArray rates, jint fps) {
  static quest::RefreshHold hold;  // the UI thread's alone
  std::vector<float> r(env->GetArrayLength(rates));
  env->GetFloatArrayRegion(rates, 0, jsize(r.size()), r.data());
  const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  return hold.next(quest::refresh_for(r, fps), now);
}

JNIEXPORT jstring JNICALL Java_com_kepyur_app_Native_dvrStart(JNIEnv *env, jclass, jint fd, jstring dir, jint mbit, jboolean wide) {
  std::lock_guard<std::mutex> l(g_api);
  if (!g_radio) return env->NewStringUTF("not ready");
  if (dvr()) return env->NewStringUTF("already recording");
  auto d = std::make_shared<Dvr>();
  d->fd[0] = fcntl(fd, F_DUPFD_CLOEXEC, 0);
  d->fd[1] = dvr_file(env, dir, "index", O_CREAT | O_TRUNC), d->fd[2] = dvr_file(env, dir, "notes", O_CREAT | O_TRUNC);
  for (const int f : d->fd)
    if (f < 0) return env->NewStringUTF(std::strerror(errno));
  d->recorder = std::make_unique<Recorder>(ndk_encoder(), d->fd[0], d->fd[1], d->fd[2], RecordOpts{.mbit = mbit, .wide = wide != 0});
  g_radio->set_notes(true);
  KP_LOGI("recording: started, %d Mbit/s%s", mbit, wide ? ", 16:9" : "");
  std::lock_guard<std::mutex> k(g_dvr_m);
  g_dvr = std::move(d);
  return env->NewStringUTF("");
}

JNIEXPORT jstring JNICALL Java_com_kepyur_app_Native_dvrStatus(JNIEnv *env, jclass) {
  const auto d = dvr();
  return to_json(env, d ? d->recorder->status() : RecordStatus{});
}

JNIEXPORT jstring JNICALL Java_com_kepyur_app_Native_dvrStop(JNIEnv *env, jclass) {
  std::shared_ptr<Dvr> d;
  {
    std::lock_guard<std::mutex> l(g_dvr_m);
    d.swap(g_dvr);
  }
  if (!d) return to_json(env, {});
  g_radio->set_notes(false);
  const RecordStatus s = d->recorder->stop();
  KP_LOGI("recording: %.1f s, %d fields, %d dropped%s%s", s.seconds, s.fields, s.dropped, s.end.empty() ? "" : ", ended: ", s.end.c_str());
  return to_json(env, s);
}

JNIEXPORT jdouble JNICALL Java_com_kepyur_app_Native_dvrFinish(JNIEnv *env, jclass, jint fd, jstring dir) {
  const int index = dvr_file(env, dir, "index", 0);
  const double s = finish_killed(fd, index);
  if (index >= 0) close(index);
  KP_LOGI("recording: one that was cut off: %s, %.1f s", s > 0 ? "finished" : s < 0 ? "could not be finished" : "nothing of it to keep", s);
  return s;
}

JNIEXPORT jstring JNICALL Java_com_kepyur_app_Native_enhanceOpen(JNIEnv *env, jclass, jint video, jint out, jstring dir, jboolean wide, jint mbit, jint threads, jboolean crashed) {
  if (enhancing()) return env->NewStringUTF("already enhancing");
  auto e = std::make_shared<Enhancing>();
  e->fd[0] = fcntl(video, F_DUPFD_CLOEXEC, 0), e->fd[2] = fcntl(out, F_DUPFD_CLOEXEC, 0);
  e->fd[1] = dvr_file(env, dir, "notes", 0), e->fd[3] = dvr_file(env, dir, "enhanced.index", O_CREAT);
  for (const int f : e->fd)
    if (f < 0) return env->NewStringUTF(std::strerror(errno));
  int w = 0, h = 0;
  auto source = ndk_source(e->fd[0], w, h);
  if (!w) return env->NewStringUTF(source->error().c_str());
  const char *d = env->GetStringUTFChars(dir, nullptr);
  const std::string state = std::string(d) + "/enhanced.state";
  env->ReleaseStringUTFChars(dir, d);
  e->work = std::make_unique<Enhance>(std::move(source), ndk_encoder, Enhance::Files{e->fd[1], e->fd[2], e->fd[3], state, crashed != 0}, shape_of(w, h, wide != 0), h == 576 ? 50 : 60, mbit * 1'000'000, threads);
  std::lock_guard<std::mutex> k(g_enhancing_m);
  g_enhancing = std::move(e);
  return env->NewStringUTF("");
}

JNIEXPORT jstring JNICALL Java_com_kepyur_app_Native_enhancePiece(JNIEnv *env, jclass) {
  const auto e = enhancing();
  Enhance::Step s;
  if (e) s = e->work->piece();
  else s.why = "not open";
  static constexpr const char *kWhat[] = {"more", "done", "stopped", "failed"};
  if (!s.why.empty()) KP_LOGI("enhancing: %s after %d of %d: %s", kWhat[s.what], s.done, s.pieces, s.why.c_str());
  if (s.what == Enhance::Step::kDone) KP_LOGI("enhancing: done, %.1f s", s.seconds);
  std::string why;
  for (const char c : s.why)
    if (c != '"' && c != '\\' && c >= ' ') why += c;
  char b[256];
  std::snprintf(b, sizeof b, "{\"what\":\"%s\",\"done\":%d,\"pieces\":%d,\"seconds\":%.2f,\"why\":\"%.120s\"}", kWhat[s.what], s.done, s.pieces, s.seconds, why.c_str());
  return env->NewStringUTF(b);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_enhanceStop(JNIEnv *, jclass) {
  if (const auto e = enhancing()) e->work->stop();
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_enhanceClose(JNIEnv *, jclass) {
  std::shared_ptr<Enhancing> e;  // (outlives the lock, and goes when the piece in hand, if there is one, is done with it)
  std::lock_guard<std::mutex> l(g_enhancing_m);
  e.swap(g_enhancing);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_Native_log(JNIEnv *env, jclass, jstring msg) {
  const char *p = env->GetStringUTFChars(msg, nullptr);
  KP_LOGI("app: %s", p);
  env->ReleaseStringUTFChars(msg, p);
}

}  // extern "C"
