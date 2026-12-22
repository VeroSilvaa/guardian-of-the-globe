#include "perfmon.hpp"

#include "ps2/os.hpp"
#include "ps2/system.hpp"

#ifndef __linux__

namespace perfmon {
void start(const std::string &) {}
void stop() {}
bool on() { return false; }
void emulation_frame(double, double, double) {}
void device(int, int, int) {}
std::string overlay() { return {}; }
}

#else

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <filesystem>
#include <map>
#include <mutex>
#include <thread>
#include <unistd.h>
#include <vector>

namespace perfmon {
namespace {

using Clock = std::chrono::steady_clock;

struct Frame {
    float total, window_wait, pace_wait;
};

std::atomic<bool> g_on{false};
std::mutex g_mutex;  // the frames of the current second, the text and the stop flag
std::condition_variable g_wake;
bool g_stop = false;
std::vector<Frame> g_frames;
double g_sound_ms = 0;
std::string g_text;
std::thread g_thread;
std::FILE *g_file = nullptr;
std::atomic<int> g_graphics_kb{-1}, g_thermal{-1}, g_battery{-1};

// Threads by their system name (runtime/src/system.cpp kThreads, "ps2 submit", "ps2 tiles"), in the order of the CSV's columns.
enum Role { kEmulation, kVector, kVideo, kSubmit, kTiles, kOther, kRoles };

struct ThreadTime {
    int role = kOther;
    std::uint64_t ticks = 0;
};

int role_of(const std::string &name) {
    if (name == "ps2 emulation") return kEmulation;
    if (name == "ps2 vu1") return kVector;
    if (name == "ps2 gpu") return kVideo;
    if (name == "ps2 submit") return kSubmit;
    if (name == "ps2 tiles") return kTiles;
    return kOther;
}

bool read_text(const std::string &path, char *buffer, std::size_t size) {
    std::FILE *f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    const std::size_t n = std::fread(buffer, 1, size - 1, f);
    buffer[n] = 0;
    std::fclose(f);
    return n > 0;
}

struct Sample {
    std::map<long, ThreadTime> threads;
    int emulation_core = -1;
    std::uint64_t major_faults = 0;
};

// /proc/self/task/<tid>/stat: "tid (name) state ..."; the fields are counted from the last ')', as a name may hold anything
Sample read_threads() {
    Sample s;
    DIR *dir = opendir("/proc/self/task");
    if (!dir) return s;
    while (const dirent *entry = readdir(dir)) {
        const long tid = std::strtol(entry->d_name, nullptr, 10);
        if (tid <= 0) continue;
        char text[1024];
        if (!read_text(std::string("/proc/self/task/") + entry->d_name + "/stat", text, sizeof text)) continue;
        char *open = std::strchr(text, '('), *close = std::strrchr(text, ')');
        if (!open || !close) continue;
        ThreadTime t;
        t.role = role_of(std::string(open + 1, close));
        std::uint64_t field[64] = {};
        int n = 3;  // the first field after the name is number 3 (the state, a letter)
        for (char *at = std::strtok(close + 1, " "); at && n < 64; at = std::strtok(nullptr, " "), ++n) field[n] = std::strtoull(at, nullptr, 10);
        t.ticks = field[14] + field[15];
        s.major_faults += field[12];
        if (t.role == kEmulation) s.emulation_core = static_cast<int>(field[39]);
        s.threads[tid] = t;
    }
    closedir(dir);
    return s;
}

double value_of(const char *text, const char *key) {  // "Pss:   1234 kB" -> MB, -1 when it is not there
    const char *at = std::strstr(text, key);
    return at ? std::strtod(at + std::strlen(key), nullptr) / 1024.0 : -1.0;
}

struct Memory {
    double resident = -1, pss = -1, swapped = -1, free = -1;
};

void read_memory(Memory &m, bool full) {
    char text[4096];
    if (read_text("/proc/self/status", text, sizeof text)) {
        m.resident = value_of(text, "VmRSS:");
        m.swapped = value_of(text, "VmSwap:");
    }
    if (read_text("/proc/meminfo", text, sizeof text)) m.free = value_of(text, "MemAvailable:");
    // the kernel walks every page for this one (tens of milliseconds on a phone): only now and then
    if (full && read_text("/proc/self/smaps_rollup", text, sizeof text)) m.pss = value_of(text, "\nPss:");
}

double core_mhz(int core) {
    char text[64];
    if (core < 0 || !read_text("/sys/devices/system/cpu/cpu" + std::to_string(core) + "/cpufreq/scaling_cur_freq", text, sizeof text)) return -1;
    return std::strtod(text, nullptr) / 1000.0;
}

float percentile(std::vector<float> &sorted, double p) {
    return sorted.empty() ? 0.0f : sorted[std::min(sorted.size() - 1, static_cast<std::size_t>(p * static_cast<double>(sorted.size())))];
}

// What holds the game back in this second. Thread loads are in percent of one core.
const char *bottleneck(double speed, const double (&load)[kRoles], double gpu, bool gpu_known, double window_wait, double period) {
    if (speed >= 98.0) return "nenhum";
    if (gpu_known && gpu >= 85.0) return "GPU";
    int busiest = kEmulation;
    for (int r = kEmulation; r <= kTiles; ++r)
        if (load[r] > load[busiest]) busiest = r;
    if (load[busiest] >= 80.0) {
        static const char *const kNames[] = {"CPU-emulacao", "CPU-vu", "CPU-video", "CPU-envio-gpu", "CPU-tiles"};
        return kNames[busiest];
    }
    if (window_wait > period * 0.3) return gpu_known ? "video" : "GPU-provavel";
    return "misto";
}

void run() {
    pthread_setname_np(pthread_self(), "ps2 perf");
    const double tick_ms = 1000.0 / static_cast<double>(sysconf(_SC_CLK_TCK));
    const auto begin = Clock::now();
    auto last = begin;
    Sample before = read_threads();
    double gpu_before = ps2::gpu_busy_ms();
    std::uint64_t shapes_before = ps2::primitives_drawn(), interpreted_before = ps2::vu1_interpreted_calls();
    Memory memory;
    for (unsigned second = 0;; ++second) {
        std::vector<Frame> frames;
        double sound = 0;
        {
            std::unique_lock<std::mutex> lock(g_mutex);
            if (g_wake.wait_for(lock, std::chrono::seconds(1), [] { return g_stop; })) return;
            frames.swap(g_frames);
            sound = g_sound_ms;
        }
        const auto now = Clock::now();
        const double ms = std::chrono::duration<double, std::milli>(now - last).count();
        last = now;
        const Sample sample = read_threads();
        double load[kRoles] = {}, all = 0;
        for (const auto &[tid, t] : sample.threads) {
            const auto was = before.threads.find(tid);
            const double used = static_cast<double>(t.ticks - (was == before.threads.end() ? 0 : std::min(t.ticks, was->second.ticks))) * tick_ms / ms * 100.0;
            load[t.role] += used;
            all += used;
        }
        const std::uint64_t faults = sample.major_faults - std::min(sample.major_faults, before.major_faults);
        before = sample;
        read_memory(memory, second % 5 == 0);
        const double gpu_now = ps2::gpu_busy_ms();
        const bool gpu_known = gpu_now > 0.0;  // no timestamps on this chip: 0 for ever
        const double gpu = gpu_known ? std::clamp((gpu_now - gpu_before) / ms * 100.0, 0.0, 100.0) : -1.0;
        gpu_before = gpu_now;
        const std::uint64_t shapes_now = ps2::primitives_drawn(), interpreted_now = ps2::vu1_interpreted_calls();
        const std::uint64_t shapes = shapes_now - shapes_before, interpreted = interpreted_now - interpreted_before;
        shapes_before = shapes_now;
        interpreted_before = interpreted_now;

        const double count = std::max<double>(1.0, static_cast<double>(frames.size()));
        double window_wait = 0, pace_wait = 0, total = 0;
        std::vector<float> times;
        for (const Frame &f : frames) {
            window_wait += f.window_wait;
            pace_wait += f.pace_wait;
            total += f.total;
            times.push_back(f.total);
        }
        std::sort(times.begin(), times.end());
        const double rate = ps2::g_options.pal ? 50.0 : 60.0, fps = static_cast<double>(frames.size()) / ms * 1000.0, speed = fps / rate * 100.0;
        const char *held = frames.empty() ? "parado" : bottleneck(speed, load, gpu, gpu_known, window_wait / count, 1000.0 / rate);
        const double mhz = core_mhz(sample.emulation_core);
        const int graphics = g_graphics_kb.load(), thermal = g_thermal.load(), battery = g_battery.load();
        const double graphics_mb = graphics < 0 ? -1.0 : graphics / 1024.0, degrees = battery < 0 ? -1.0 : battery / 10.0;
        if (g_file) {
            std::fprintf(g_file,
                         "%.1f,%llu,%.1f,%.1f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.1f,%.2f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%d,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%llu,%llu,%llu,%.0f,%d,%.1f,%s\n",
                         std::chrono::duration<double>(now - begin).count(), static_cast<unsigned long long>(ps2::frames_run()), fps, speed, percentile(times, 0.50),
                         percentile(times, 0.95), percentile(times, 0.99), times.empty() ? 0.0f : times.back(), (total - window_wait - pace_wait) / count, window_wait / count,
                         pace_wait / count, gpu, gpu_known ? gpu * ms / 100.0 / count : -1.0, all, load[kEmulation], load[kVector], load[kVideo], load[kSubmit], load[kTiles], load[kOther],
                         sample.emulation_core, mhz, memory.resident, memory.pss, graphics_mb, memory.swapped, memory.free, static_cast<unsigned long long>(faults),
                         static_cast<unsigned long long>(interpreted), static_cast<unsigned long long>(shapes), sound, thermal, degrees, held);
            std::fflush(g_file);
        }
        char gpu_text[24] = "s/dado";
        if (gpu_known) std::snprintf(gpu_text, sizeof gpu_text, "%.0f%%", gpu);
        char text[512];
        std::snprintf(text, sizeof text,
                      "%.1f fps  %.0f%%  p99 %.1f ms\nCPU %.0f%%  emu %.0f  vu %.0f  video %.0f\nGPU %s\nRAM %.0f MB  livre %.0f MB\ngargalo: %s%s", fps, speed, percentile(times, 0.99),
                      all, load[kEmulation], load[kVector], load[kVideo] + load[kSubmit] + load[kTiles], gpu_text, memory.resident, memory.free, held, thermal >= 2 ? "  QUENTE" : "");
        {
            const std::lock_guard<std::mutex> lock(g_mutex);
            g_text = text;
        }
        std::fprintf(stderr, "[perf] %.1f fps (%.0f%%), p99 %.1f ms; CPU %.0f%% (emu %.0f, vu %.0f, video %.0f, envio %.0f, tiles %.0f); GPU %s; RAM %.0f MB, livre %.0f MB; gargalo %s\n", fps,
                     speed, percentile(times, 0.99), all, load[kEmulation], load[kVector], load[kVideo], load[kSubmit], load[kTiles], gpu_text, memory.resident, memory.free, held);
    }
}

}  // namespace

bool on() { return g_on.load(std::memory_order_relaxed); }

void start(const std::string &folder) {
    const std::string wanted = ps2::os::env("PS2_PERF");
    if (wanted.empty() || wanted == "0" || on()) return;
    std::error_code error;
    std::filesystem::create_directories(ps2::os::path(folder), error);
    const std::time_t t = std::time(nullptr);
    std::tm local{};
    localtime_r(&t, &local);
    char name[64];
    std::strftime(name, sizeof name, "/perf_%Y-%m-%d_%H-%M-%S.csv", &local);
    g_file = ps2::os::open(folder + name, "w");
    if (g_file)
        std::fprintf(g_file, "tempo_s,quadro,fps,velocidade_pct,quadro_p50_ms,quadro_p95_ms,quadro_p99_ms,quadro_max_ms,emu_trabalho_ms,espera_video_ms,folga_ms,gpu_pct,gpu_ms_quadro,"
                             "cpu_total_pct,cpu_emulacao_pct,cpu_vu_pct,cpu_video_pct,cpu_envio_pct,cpu_tiles_pct,cpu_outros_pct,nucleo_emulacao,nucleo_mhz,"
                             "ram_mb,ram_pss_mb,ram_graficos_mb,ram_swap_mb,ram_livre_mb,falhas_pagina,vu_interpretado,formas,som_fila_ms,termico,bateria_c,gargalo\n");
    std::fprintf(stderr, "[perf] CPU, GPU e RAM a cada segundo%s%s\n", g_file ? " em " : " (sem arquivo: nao foi possivel criar)", g_file ? (folder + name).c_str() : "");
    g_on.store(true);
    g_thread = std::thread(run);
}

void stop() {
    if (!on()) return;
    g_on.store(false);
    {
        const std::lock_guard<std::mutex> lock(g_mutex);
        g_stop = true;
    }
    g_wake.notify_all();
    if (g_thread.joinable()) g_thread.join();
    if (g_file) std::fclose(g_file);
    g_file = nullptr;
}

void emulation_frame(double window_wait_ms, double pace_wait_ms, double sound_queued_ms) {
    static Clock::time_point last{};  // the emulation thread's alone
    const auto now = Clock::now();
    const double total = last == Clock::time_point{} ? 0.0 : std::chrono::duration<double, std::milli>(now - last).count();
    last = now;
    if (total <= 0.0) return;
    const std::lock_guard<std::mutex> lock(g_mutex);
    g_frames.push_back({static_cast<float>(total), static_cast<float>(window_wait_ms), static_cast<float>(pace_wait_ms)});
    g_sound_ms = sound_queued_ms;
}

void device(int graphics_kb, int thermal, int battery_decidegrees) {
    g_graphics_kb.store(graphics_kb);
    g_thermal.store(thermal);
    g_battery.store(battery_decidegrees);
}

std::string overlay() {
    const std::lock_guard<std::mutex> lock(g_mutex);
    return g_text;
}

}  // namespace perfmon

#endif
