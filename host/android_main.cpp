// The entry point on Android. SDL's Java activity (android/app/.../GameActivity.java) loads libmain.so and calls SDL_main on its own
// thread; the options come as the usual command line and the PS2_* switches as environment variables that Java sets first.
#include "android_host.hpp"
#include "perfmon.hpp"

#include "ps2/os.hpp"

#include <SDL.h>
#include <SDL_main.h>
#include <android/log.h>
#include <jni.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>

int ps2run_main(int argc, char **argv);  // host/main.cpp

namespace {

constexpr char kTag[] = "GuardianGlobe";

// buttons in the low 16 bits (the order of Button in host/window.cpp), then left x, left y, right x, right y
constexpr std::uint64_t kTouchIdle = 0x808080800000ull;
std::atomic<std::uint64_t> g_touch{kTouchIdle};

// An app has no terminal: what the runner prints goes to logcat, one line at a time. The log file next to the saves is made as usual
// (LogTee in host/main.cpp passes everything on to this pipe).
void send_output_to_logcat() {
    int ends[2];
    if (pipe(ends) != 0) return;
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    dup2(ends[1], 1);
    dup2(ends[1], 2);
    close(ends[1]);
    std::thread([in = ends[0]] {
        std::string line;
        char buffer[2048];
        for (ssize_t n; (n = read(in, buffer, sizeof buffer)) > 0;)
            for (ssize_t i = 0; i < n; ++i) {
                if (buffer[i] != '\n') {
                    line += buffer[i];
                    if (line.size() < 1000) continue;
                }
                const bool bad = line.rfind("[crash]", 0) == 0 || line.rfind("[ee] halted", 0) == 0;
                if (!line.empty()) __android_log_write(bad ? ANDROID_LOG_ERROR : ANDROID_LOG_INFO, kTag, line.c_str());
                line.clear();
            }
    }).detach();
}

void default_env(const char *name, const char *value) {
    if (ps2::os::env(name).empty()) ps2::os::set_env(name, value);
}

std::mutex g_note_lock;
std::string g_note;

// calls a method of the game's activity with what `call` gives it
template <typename F>
void with_activity(const char *method, const char *signature, F call) {
    auto *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !activity) return;
    jclass type = env->GetObjectClass(activity);
    if (const jmethodID id = env->GetMethodID(type, method, signature)) call(env, activity, id);
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
    env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
}

constexpr char kTouch[] = "controles_na_tela", kMeter[] = "medidor";  // Options.java

bool choice(const char *name) {
    bool on = true;
    with_activity("choice", "(Ljava/lang/String;)Z", [&](JNIEnv *env, jobject activity, jmethodID id) {
        jstring text = env->NewStringUTF(name);
        on = env->CallBooleanMethod(activity, id, text);
        env->DeleteLocalRef(text);
    });
    return on;
}

void choose(const char *name, bool on) {
    with_activity("choose", "(Ljava/lang/String;Z)V", [&](JNIEnv *env, jobject activity, jmethodID id) {
        jstring text = env->NewStringUTF(name);
        env->CallVoidMethod(activity, id, text, static_cast<jboolean>(on));
        env->DeleteLocalRef(text);
    });
}

}  // namespace

namespace android_host {

bool touch_controls() { return choice(kTouch); }
bool meter() { return choice(kMeter); }
void set_touch_controls(bool on) { choose(kTouch, on); }
void set_meter(bool on) { choose(kMeter, on); }

void menu_shown(bool on) {
    with_activity("menuShown", "(Z)V", [&](JNIEnv *env, jobject activity, jmethodID id) { env->CallVoidMethod(activity, id, static_cast<jboolean>(on)); });
}

void keep_wifi(bool on) {
    with_activity("keepWifi", "(Z)V", [&](JNIEnv *env, jobject activity, jmethodID id) { env->CallVoidMethod(activity, id, static_cast<jboolean>(on)); });
}

void look_for_update(bool portuguese) {
    with_activity("update", "(Z)V", [&](JNIEnv *env, jobject activity, jmethodID id) { env->CallVoidMethod(activity, id, static_cast<jboolean>(portuguese)); });
}

bool take_note(std::string &text) {
    std::lock_guard<std::mutex> hold(g_note_lock);
    if (g_note.empty()) return false;
    text.swap(g_note);
    g_note.clear();
    return true;
}

void read_touch_pad(std::uint16_t &pressed, std::uint8_t &lx, std::uint8_t &ly, std::uint8_t &rx, std::uint8_t &ry) {
    const std::uint64_t now = g_touch.load(std::memory_order_relaxed);
    pressed |= static_cast<std::uint16_t>(now);
    const auto take = [now](std::uint8_t &axis, int shift) {
        if (axis == 0x80) axis = static_cast<std::uint8_t>(now >> shift);
    };
    take(lx, 16);
    take(ly, 24);
    take(rx, 32);
    take(ry, 40);
}

void finish_activity() {
    with_activity("finish", "()V", [](JNIEnv *env, jobject activity, jmethodID id) { env->CallVoidMethod(activity, id); });
    usleep(300 * 1000);  // the system takes the screen away first
}

}  // namespace android_host

extern "C" JNIEXPORT void JNICALL Java_io_github_gotg_android_GameActivity_nativePad(JNIEnv *, jclass, jint buttons, jint lx, jint ly, jint rx, jint ry) {
    const auto axis = [](jint v) { return static_cast<std::uint64_t>(static_cast<std::uint8_t>(v)); };
    g_touch.store(static_cast<std::uint64_t>(static_cast<std::uint16_t>(buttons)) | axis(lx) << 16 | axis(ly) << 24 | axis(rx) << 32 | axis(ry) << 40, std::memory_order_relaxed);
}

extern "C" JNIEXPORT jboolean JNICALL Java_io_github_gotg_android_GameActivity_nativeMenuOpen(JNIEnv *, jclass) { return android_host::menu_is_open() ? JNI_TRUE : JNI_FALSE; }

extern "C" JNIEXPORT void JNICALL Java_io_github_gotg_android_GameActivity_nativeNote(JNIEnv *env, jclass, jstring text) {
    const char *utf = env->GetStringUTFChars(text, nullptr);
    if (!utf) return;
    {
        std::lock_guard<std::mutex> hold(g_note_lock);
        g_note = utf;
    }
    env->ReleaseStringUTFChars(text, utf);
}

extern "C" JNIEXPORT jstring JNICALL Java_io_github_gotg_android_GameActivity_nativePerfText(JNIEnv *env, jclass) { return env->NewStringUTF(perfmon::overlay().c_str()); }

extern "C" JNIEXPORT void JNICALL Java_io_github_gotg_android_GameActivity_nativeDevice(JNIEnv *, jclass, jint graphics_kb, jint thermal, jint battery) {
    perfmon::device(graphics_kb, thermal, battery);
}

extern "C" SDLMAIN_DECLSPEC int SDL_main(int argc, char *argv[]) {
    send_output_to_logcat();
    // No C++ compiler on the device: code the build does not know cannot be translated while the game runs. It is written down instead
    // (--misses, the vu0 and vu1 folders) and scripts/android/gotg.sh sincronizar takes it into the next build.
    default_env("PS2_EE_LIVE", "0");
    default_env("PS2_VU_LIVE", "0");
    // The phone's own triangle hardware draws the picture (hwdraw.cpp): on a Mali-G57 more than twice as fast as the compute program, which
    // stays the way of the PC. PS2_GPU_HW=0 goes back to it.
    default_env("PS2_GPU_HW", "1");
    default_env("PS2_GPU_HW_INDEP_MAX", "all");
    default_env("PS2_GPU_HW_SWITCH_MIN", "0");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "1");  // a finger works the quick menu
    return ps2run_main(argc, argv);
}
