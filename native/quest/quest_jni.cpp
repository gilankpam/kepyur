// The Quest's scene for com.kepyur.app.QuestXr: one thread makes the XrScreen and runs its frames;
// it tells QuestActivity when the layers' surfaces are there (onXrSurfaces), when the menu is asked
// for (onXrMenu), what the hands did to the strip (onXrStrip, onXrSpots, onXrOpacity, onXrLook, onXrRatio) and when the session is over (onXrEnded).
#include <android/log.h>
#include <jni.h>

#include <atomic>
#include <mutex>
#include <thread>

#include "quest/xr_screen.hpp"

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "kepyur", __VA_ARGS__)

void kepyur_layer_screen(float ms);   // kepyur_jni.cpp: the picture layer's "screen" latency stage

namespace {
JavaVM* g_vm = nullptr;
jobject g_activity = nullptr;   // global ref, the XR thread's
std::thread g_thread;
std::atomic<bool> g_stop{false}, g_passthrough{false};
std::mutex g_m;                            // g_screen and the view it is given
quest::XrScreen* g_screen = nullptr;       // while the XR thread runs it
bool g_view_pt = false;
float g_view_opacity = 1;
int g_fps = 0;
quest::StripIn g_strip{776, false, 0};     // room and opacity: the screen's own
bool g_menu_open = false;
quest::Spots g_spots;                      // where the screen was left, for the next start

template <class... A> void call(JNIEnv* env, const char* name, const char* sig, A... a) {
    jclass c = env->GetObjectClass(g_activity);
    jmethodID m = env->GetMethodID(c, name, sig);
    if (m) env->CallVoidMethod(g_activity, m, a...);
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); }
    env->DeleteLocalRef(c);
}

void call_spots(JNIEnv* env, const quest::Spots& s) {
    const float v[8] = {s.head.yaw, s.head.pitch, s.head.dist, s.head.size, s.room.yaw, s.room.pitch, s.room.dist, s.room.size};
    jfloatArray a = env->NewFloatArray(8);
    env->SetFloatArrayRegion(a, 0, 8, v);
    call(env, "onXrSpots", "(Z[F)V", jboolean(s.follow), a);
    env->DeleteLocalRef(a);
}

void run() {
    JNIEnv* env = nullptr;
    if (g_vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
    {
        quest::XrScreen screen;   // destroyed while still attached
        if (screen.init(g_vm, g_activity)) {
            {
                std::lock_guard<std::mutex> l(g_m);
                screen.set_view(g_view_pt, g_view_opacity);
                screen.set_spots(g_spots);
                screen.set_strip(g_strip);
                screen.set_menu_open(g_menu_open);
                screen.follow_video(g_fps);
                g_passthrough = screen.passthrough_available();
                g_screen = &screen;
            }
            call(env, "onXrSurfaces", "(Landroid/view/Surface;Landroid/view/Surface;)V", screen.picture_surface(),
                 screen.overlay_surface());
            quest::StripOut strip;   // as last told
            while (!g_stop && screen.frame()) {
                kepyur_layer_screen(screen.screen_ms());
                if (screen.take_menu()) call(env, "onXrMenu", "()V");
                if (quest::Spots s; screen.take_spots(s)) call_spots(env, s);
                if (const int pct = screen.take_opacity(); pct >= 0) call(env, "onXrOpacity", "(I)V", jint(pct));
                if (int i, to; screen.take_look(i, to)) call(env, "onXrLook", "(II)V", jint(i), jint(to));
                if (const int wide = screen.take_wide(); wide >= 0) call(env, "onXrRatio", "(Z)V", jboolean(wide));
                if (const int side = screen.take_hud(); side >= 0) call(env, "onXrHud", "(I)V", jint(side));
                if (const quest::StripOut s = screen.strip(); s.shown != strip.shown || s.zone != strip.zone ||
                    s.sliders != strip.sliders) {
                    strip = s;
                    call(env, "onXrStrip", "(ZIZ)V", jboolean(s.shown), jint(s.zone), jboolean(s.sliders));
                }
                if (const quest::StripOut s = screen.strip(); quest::hud_held(s.zone))
                    call(env, "onXrCarry", "(FF)V", jfloat(s.x), jfloat(s.y));
            }
            std::lock_guard<std::mutex> l(g_m);
            g_screen = nullptr;
        } else {
            LOG("xr: no scene on this headset");
        }
    }
    if (!g_stop) call(env, "onXrEnded", "()V");   // over by itself: the activity goes
    env->DeleteGlobalRef(g_activity);
    g_activity = nullptr;
    g_vm->DetachCurrentThread();
}
}  // namespace

extern "C" {

JNIEXPORT jboolean JNICALL Java_com_kepyur_app_QuestXr_start(JNIEnv* env, jclass, jobject activity, jboolean follow,
                                                                 jfloatArray spots) {
    if (g_thread.joinable()) return JNI_FALSE;
    float v[8];
    env->GetFloatArrayRegion(spots, 0, 8, v);
    if (env->ExceptionCheck()) return JNI_FALSE;
    g_spots = {bool(follow), {v[0], v[1], v[2], v[3]}, {v[4], v[5], v[6], v[7]}};
    env->GetJavaVM(&g_vm);
    g_activity = env->NewGlobalRef(activity);
    g_stop = false;
    g_thread = std::thread(run);
    return JNI_TRUE;
}

JNIEXPORT void JNICALL Java_com_kepyur_app_QuestXr_stop(JNIEnv*, jclass) {
    g_stop = true;
    if (g_thread.joinable()) g_thread.join();
}

JNIEXPORT void JNICALL Java_com_kepyur_app_QuestXr_setView(JNIEnv*, jclass, jboolean passthrough, jfloat opacity) {
    std::lock_guard<std::mutex> l(g_m);
    g_view_pt = passthrough;
    g_view_opacity = opacity;
    if (g_screen) g_screen->set_view(passthrough, opacity);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_QuestXr_setStrip(JNIEnv*, jclass, jfloat y, jfloat l_, jfloat t, jfloat r, jfloat b,
                                                            jboolean video, jint brightness, jint contrast, jint saturation, jboolean wide) {
    std::lock_guard<std::mutex> l(g_m);
    g_strip = {y, false, 0, {l_, t, r, b}, bool(video), {brightness, contrast, saturation}, bool(wide)};
    if (g_screen) g_screen->set_strip(g_strip);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_QuestXr_setMenuOpen(JNIEnv*, jclass, jboolean open) {
    std::lock_guard<std::mutex> l(g_m);
    g_menu_open = open;
    if (g_screen) g_screen->set_menu_open(open);
}

JNIEXPORT void JNICALL Java_com_kepyur_app_QuestXr_followVideo(JNIEnv*, jclass, jint fps) {
    std::lock_guard<std::mutex> l(g_m);
    g_fps = fps;
    if (g_screen) g_screen->follow_video(fps);
}

JNIEXPORT jboolean JNICALL Java_com_kepyur_app_QuestXr_passthroughAvailable(JNIEnv*, jclass) { return g_passthrough; }

}  // extern "C"
