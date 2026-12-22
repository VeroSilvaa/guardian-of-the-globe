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

}  // namespace

namespace android_host {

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
    auto *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !activity) return;
    jclass type = env->GetObjectClass(activity);
    if (const jmethodID finish = env->GetMethodID(type, "finish", "()V")) env->CallVoidMethod(activity, finish);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
    usleep(300 * 1000);  // the system takes the screen away first
}

}  // namespace android_host

extern "C" JNIEXPORT void JNICALL Java_io_github_gotg_android_GameActivity_nativePad(JNIEnv *, jclass, jint buttons, jint lx, jint ly, jint rx, jint ry) {
    const auto axis = [](jint v) { return static_cast<std::uint64_t>(static_cast<std::uint8_t>(v)); };
    g_touch.store(static_cast<std::uint64_t>(static_cast<std::uint16_t>(buttons)) | axis(lx) << 16 | axis(ly) << 24 | axis(rx) << 32 | axis(ry) << 40, std::memory_order_relaxed);
}

extern "C" JNIEXPORT jboolean JNICALL Java_io_github_gotg_android_GameActivity_nativeMenuOpen(JNIEnv *, jclass) { return android_host::menu_is_open() ? JNI_TRUE : JNI_FALSE; }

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
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "1");  // a finger works the quick menu
    return ps2run_main(argc, argv);
}
