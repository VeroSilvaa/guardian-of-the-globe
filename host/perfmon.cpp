#include "perfmon.hpp"

#include "ps2/game_menu.hpp"
#include "ps2/os.hpp"
#include "ps2/system.hpp"
#include "ps2/video.hpp"

#if !defined(__linux__) && !defined(_WIN32)

namespace perfmon {
void start(const std::string &) {}
void stop() {}
bool on() { return false; }
void emulation_frame(double, double, double, double, double) {}
void device(int, int, int) {}
std::string overlay() { return {}; }
void set_portuguese(bool) {}
}

#else

#include <array>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#else
#include <dirent.h>
#include <unistd.h>
#endif
#include <filesystem>
#include <map>
#include <mutex>
#include <thread>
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
double g_sound_ms = 0, g_sound_least = 1e9, g_stretched_ms = 0, g_silent_ms = 0;  // waiting now, the least since the last report; totals since the start
std::string g_text;
ps2::game_menu::Place g_place;
std::string g_recording;  // both of the newest frame
std::thread g_thread;
std::FILE *g_file = nullptr;
std::atomic<int> g_graphics_kb{-1}, g_thermal{-1}, g_battery{-1};

// Threads by their system name (runtime/src/system.cpp kThreads, "ps2 submit", "ps2 tiles"), in the order of the CSV's columns.
enum Role { kEmulation, kVector, kVideo, kSubmit, kTiles, kOther, kSound, kRoles };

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
    if (name.find("udioTrack") != std::string::npos || name.find("AAudio") != std::string::npos || name.find("SDLAudio") != std::string::npos) return kSound;  // the device's side: the game's own sound is made by the emulation thread
    return kOther;
}

[[maybe_unused]] bool read_text(const std::string &path, char *buffer, std::size_t size) {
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

#ifdef _WIN32
// Windows: the threads of this process from a snapshot, each with its name (SetThreadDescription in system.cpp, gpu.cpp, tiles.cpp) and its
// kernel plus user time in 100 ns units. GetThreadDescription is looked up, as Windows before 10 1607 has none (all threads count as "other").
std::uint64_t ticks_of(const FILETIME &t) { return (static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime; }

Sample read_threads() {
    Sample s;
    using GetDescription = HRESULT(WINAPI *)(HANDLE, PWSTR *);
    static const auto get = reinterpret_cast<GetDescription>(reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription")));
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return s;
    THREADENTRY32 e{};
    e.dwSize = sizeof e;
    const DWORD self = GetCurrentProcessId();
    for (BOOL more = Thread32First(snap, &e); more; more = Thread32Next(snap, &e)) {
        if (e.th32OwnerProcessID != self) continue;
        const HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, e.th32ThreadID);
        if (!h) continue;
        ThreadTime t;
        FILETIME made, ended, kernel, user;
        if (GetThreadTimes(h, &made, &ended, &kernel, &user)) t.ticks = ticks_of(kernel) + ticks_of(user);
        PWSTR name = nullptr;
        if (get && SUCCEEDED(get(h, &name)) && name) {
            std::string ascii;
            for (const wchar_t *c = name; *c; ++c) ascii += *c < 128 ? static_cast<char>(*c) : '?';
            t.role = role_of(ascii);
            LocalFree(name);
        }
        CloseHandle(h);
        s.threads[static_cast<long>(e.th32ThreadID)] = t;
    }
    CloseHandle(snap);
    return s;
}

struct Memory {
    double resident = -1, pss = -1, swapped = -1, free = -1;
};

// resident: the working set; pss: the private bytes (what the program alone holds); free: the physical memory still available
void read_memory(Memory &m, bool) {
    PROCESS_MEMORY_COUNTERS_EX c{};
    c.cb = sizeof c;
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&c), sizeof c)) {
        m.resident = static_cast<double>(c.WorkingSetSize) / 1048576.0;
        m.pss = static_cast<double>(c.PrivateUsage) / 1048576.0;
    }
    MEMORYSTATUSEX all{};
    all.dwLength = sizeof all;
    if (GlobalMemoryStatusEx(&all)) m.free = static_cast<double>(all.ullAvailPhys) / 1048576.0;
}

double core_mhz(int) { return -1; }

void local_time(std::time_t t, std::tm &out) { localtime_s(&out, &t); }
#else
void local_time(std::time_t t, std::tm &out) { localtime_r(&t, &out); }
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
#endif

float percentile(std::vector<float> &sorted, double p) {
    return sorted.empty() ? 0.0f : sorted[std::min(sorted.size() - 1, static_cast<std::size_t>(p * static_cast<double>(sorted.size())))];
}

// What holds the game back in this second. Thread loads are in percent of one core.
const char *bottleneck(double speed, const double (&load)[kRoles], double gpu, bool gpu_known, double window_wait, double period, double stretched, double silent) {
    if (speed >= 98.0) return silent >= 20.0 || stretched >= 50.0 ? "som" : "nenhum";  // the game keeps its speed, but the player heard it fail
    if (gpu_known && gpu >= 85.0) return "GPU";
    int busiest = kEmulation;
    for (int r = kEmulation; r <= kTiles; ++r)
        if (load[r] > load[busiest]) busiest = r;
    if (load[busiest] >= 80.0) {
        static const char *const kNames[] = {"CPU-emulacao", "CPU-vu", "CPU-video", "CPU-envio-gpu", "CPU-tiles"};
        return kNames[busiest];
    }
    if (window_wait > period * 0.3) return !gpu_known ? "GPU-provavel" : gpu >= 60.0 ? "GPU" : "video";  // waiting for a chip that is busy most of the second
    return "misto";
}

std::atomic<bool> g_portuguese{false};

const char *in_english(const char *held) {  // the log and the CSV file keep the Portuguese words: scripts/android/relatorio_desempenho.py reads them
    static constexpr const char *kWords[][2] = {{"nenhum", "none"}, {"parado", "paused"}, {"misto", "mixed"}, {"som", "sound"}, {"GPU-provavel", "GPU, likely"}, {"CPU-emulacao", "CPU-emulation"}, {"CPU-envio-gpu", "CPU-submit"}};
    for (const auto &w : kWords)
        if (std::strcmp(held, w[0]) == 0) return w[1];
    return held;
}

// The list of the places where something held the game back: one line each in gargalos.txt, written as soon as it begins and brought up to date every second (Android ends the
// program without a word). The seconds themselves are in the perf_*.csv the line names, and the recording with the frame number is the way back to the place (--replay).
struct SlowPlace {
    static constexpr std::size_t kWidth = 720;
    static constexpr int kApart = 3;  // seconds without trouble that end one
    static constexpr int kSettle = 4;  // seconds after a quick load (a new recording) that say nothing about the place
    static constexpr int kLongest = 20;  // seconds: a longer one is cut into several, each with its state and its numbers
    static constexpr int kKeep = 3;    // seconds of trouble that make the recording worth keeping
    std::string list, csv;
    bool open = false;
    std::string running;  // the recording of the last second
    int settled = 0;
    int quiet = 0, seconds = 0, players = 0;
    long at = 0;
    std::string when, level, recording, state;  // state: the save state of the moment the place began (states/gargalos, quick_slow_save)
    std::uint64_t first = 0, last = 0;
    double least_fps = 0, sum_fps = 0, sum_pictures = 0, sum_gpu = 0, most_emulation = 0;
    int hottest = -1;
    double longest = 0;  // the longest frame
    ps2::game_menu::Place worst;  // where the players were in the slowest second, and its frame
    std::uint64_t worst_frame = 0;
    std::array<double, ps2::kGpuCounts> sum_work{};  // per picture, see gpu_counts()
    std::map<std::string, int> reasons;

    void second(const char *held, const ps2::game_menu::Place &place, const std::string &rec, double fps, double pictures, double gpu, double emulation, int thermal, double worst_ms,
                const std::array<double, ps2::kGpuCounts> &work) {
        const bool trouble = std::strcmp(held, "nenhum") != 0 && std::strcmp(held, "parado") != 0;
        if (open && (level != place.level || recording != rec)) open = false;
        if (running != rec) running = rec, settled = 0;
        if (++settled <= kSettle) return;
        if (!trouble) {
            if (open && ++quiet >= kApart) open = false;
            return;
        }
        if (open && seconds >= kLongest) open = false;
        if (!open) {
            const std::string now = running;
            const int since = settled;
            *this = SlowPlace{list, csv};
            open = true, running = now, settled = since;
            const std::time_t t = std::time(nullptr);
            std::tm local{};
            local_time(t, local);
            char text[32];
            std::strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S", &local);
            when = text, level = place.level, recording = rec;
            char file[64];
            std::strftime(file, sizeof file, "gargalo_%Y-%m-%d_%H-%M-%S", &local);
            state = std::string(file) + "_f" + std::to_string(ps2::frames_run());
            if (fps >= 57.0 || !ps2::quick_slow_save(state)) state.clear();  // a state for every place: none replaces the one before (the newest few are kept)
            first = ps2::frames_run() - std::min<std::uint64_t>(ps2::frames_run(), static_cast<std::uint64_t>(fps));
            least_fps = fps;
            std::error_code error;
            const auto size = std::filesystem::file_size(ps2::os::path(list), error);
            at = error ? 0 : static_cast<long>(size);
            if (at == 0) at = write(0, "Lugares em que o jogo foi segurado por alguma coisa. Tudo o que o jogo fez neles esta na planilha e na gravacao de cada linha.");
        }
        quiet = 0;
        if (fps < least_fps || seconds == 0) worst = place, worst_frame = ps2::frames_run();
        longest = std::max(longest, worst_ms);
        for (std::size_t i = 0; i < work.size(); ++i) sum_work[i] += work[i];
        if (++seconds == kKeep) ps2::keep_recording();
        ++reasons[held];
        players = std::max(players, place.players);
        last = ps2::frames_run();
        least_fps = std::min(least_fps, fps), sum_fps += fps, sum_pictures += pictures, sum_gpu += gpu;
        most_emulation = std::max(most_emulation, emulation), hottest = std::max(hottest, thermal);
        std::string why;
        for (const auto &[name, count] : reasons) why += (why.empty() ? "" : "+") + name + (reasons.size() > 1 ? "(" + std::to_string(count) + "s)" : "");
        char line[kWidth];
        std::snprintf(line, sizeof line, "%s | %s | %s | %d s | gargalo %s | fps %.0f (min %.0f) | imagens %.0f/s | GPU %.0f%% | emulacao ate %.0f%% | %ux | calor %d | quadros %llu a %llu | %s | %s | %s%s%s | pior quadro %.0f ms, segundo pior no quadro %llu: J1 (%.1f %.1f %.1f) forma %X, J2 (%.1f %.1f %.1f) forma %X | por imagem: %.0f desenhos, %.0f passes, lento %.0f lotes %.0f formas, gravou %.1f (%.0f mil pontos, %.1f por textura) e %.1f profundidades, leu %.1f (%.0f mil), copiou %.0f mil, %.1f texturas novas, %.1f esperas por programa",
                      when.c_str(), level.empty() ? "menu ou mapa" : level.c_str(), players == 0 ? "sem jogador" : (std::to_string(players) + (players == 1 ? " jogador" : " jogadores")).c_str(), seconds,
                      why.c_str(), sum_fps / seconds, least_fps, sum_pictures / seconds, sum_gpu / seconds, most_emulation, ps2::video_scale(), hottest, static_cast<unsigned long long>(first),
                      static_cast<unsigned long long>(last), csv.c_str(), recording.empty() ? "sem gravacao" : recording.c_str(), state.empty() ? "sem ponto" : "ponto states/gargalos/", state.c_str(), state.empty() ? "" : ".state", longest,
                      static_cast<unsigned long long>(worst_frame), worst.at[0][0], worst.at[0][1], worst.at[0][2], worst.form[0], worst.at[1][0], worst.at[1][1], worst.at[1][2], worst.form[1], sum_work[0] / seconds,
                      sum_work[1] / seconds, sum_work[2] / seconds, sum_work[3] / seconds, sum_work[4] / seconds, sum_work[5] / seconds / 1000, sum_work[7] / seconds, sum_work[6] / seconds, sum_work[8] / seconds,
                      sum_work[9] / seconds / 1000, sum_work[10] / seconds / 1000, sum_work[11] / seconds, sum_work[12] / seconds);
        write(at, line);
    }
    long write(long where, const std::string &text) const {  // a line of a fixed width, so it can be written again
        std::FILE *f = ps2::os::open(list, where ? "r+b" : "wb");
        if (!f) return 0;
        std::string line = text.substr(0, kWidth - 1);
        line.resize(kWidth - 1, ' ');
        line += '\n';
        std::fseek(f, where, SEEK_SET);
        std::fwrite(line.data(), 1, line.size(), f);
        std::fclose(f);
        return where + static_cast<long>(kWidth);
    }
};
SlowPlace g_slow;

void run() {
#ifdef _WIN32
    using SetDescription = HRESULT(WINAPI *)(HANDLE, PCWSTR);
    if (const auto set = reinterpret_cast<SetDescription>(reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription")))) set(GetCurrentThread(), L"ps2 perf");
    const double tick_ms = 1e-4;  // GetThreadTimes counts in 100 ns
#else
    pthread_setname_np(pthread_self(), "ps2 perf");
    const double tick_ms = 1000.0 / static_cast<double>(sysconf(_SC_CLK_TCK));
#endif
    const auto begin = Clock::now();
    auto last = begin;
    Sample before = read_threads();
    double gpu_before = ps2::gpu_busy_ms();
    std::uint64_t shapes_before = ps2::primitives_drawn(), interpreted_before = ps2::vu1_interpreted_calls();
    Memory memory;
    double stretched_before = 0, silent_before = 0;
    std::uint64_t pictures_before = ps2::pictures_drawn();
    auto counts_before = ps2::gpu_counts();
    for (unsigned second = 0;; ++second) {
        std::vector<Frame> frames;
        double sound = 0, sound_least = 0, stretched = 0, silent = 0;
        ps2::game_menu::Place place;
        std::string recording;
        {
            std::unique_lock<std::mutex> lock(g_mutex);
            if (g_wake.wait_for(lock, std::chrono::seconds(1), [] { return g_stop; })) return;
            frames.swap(g_frames);
            place = g_place, recording = g_recording;
            sound = g_sound_ms, sound_least = frames.empty() ? sound : g_sound_least;
            stretched = g_stretched_ms - stretched_before, silent = g_silent_ms - silent_before;
            stretched_before = g_stretched_ms, silent_before = g_silent_ms;
            g_sound_least = 1e9;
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
        const std::uint64_t pictures_now = ps2::pictures_drawn();
        const double pictures = static_cast<double>(pictures_now - pictures_before) / ms * 1000.0;
        const auto counts_now = ps2::gpu_counts();
        std::array<double, ps2::kGpuCounts> work{};  // per picture
        for (std::size_t i = 0; i < work.size(); ++i) work[i] = static_cast<double>(counts_now[i] - counts_before[i]) / std::max<double>(1.0, static_cast<double>(pictures_now - pictures_before));
        counts_before = counts_now;
        pictures_before = pictures_now;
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
        const char *held = frames.empty() ? "parado" : bottleneck(speed, load, gpu, gpu_known, window_wait / count, 1000.0 / rate, stretched, silent);
        const double mhz = core_mhz(sample.emulation_core);
        const int graphics = g_graphics_kb.load(), thermal = g_thermal.load(), battery = g_battery.load();
        const double graphics_mb = graphics < 0 ? -1.0 : graphics / 1024.0, degrees = battery < 0 ? -1.0 : battery / 10.0;
        if (g_file) {
            std::fprintf(g_file,
                         "%.1f,%llu,%.1f,%.1f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.1f,%.2f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%d,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%llu,%llu,%llu,%.0f,%d,%.1f,%s,%.0f,%.0f,%.0f,%.1f,%s,%d,%.1f",
                         std::chrono::duration<double>(now - begin).count(), static_cast<unsigned long long>(ps2::frames_run()), fps, speed, percentile(times, 0.50),
                         percentile(times, 0.95), percentile(times, 0.99), times.empty() ? 0.0f : times.back(), (total - window_wait - pace_wait) / count, window_wait / count,
                         pace_wait / count, gpu, gpu_known ? gpu * ms / 100.0 / count : -1.0, all, load[kEmulation], load[kVector], load[kVideo], load[kSubmit], load[kTiles], load[kOther] + load[kSound],
                         sample.emulation_core, mhz, memory.resident, memory.pss, graphics_mb, memory.swapped, memory.free, static_cast<unsigned long long>(faults),
                         static_cast<unsigned long long>(interpreted), static_cast<unsigned long long>(shapes), sound, thermal, degrees, held, sound_least, stretched, silent, pictures, place.level, place.players, load[kSound]);
            std::fprintf(g_file, ",%.1f,%.1f,%.1f,%X,%.1f,%.1f,%.1f,%X", place.at[0][0], place.at[0][1], place.at[0][2], place.form[0], place.at[1][0], place.at[1][1], place.at[1][2], place.form[1]);
            for (const double w : work) std::fprintf(g_file, ",%.1f", w);
            std::fprintf(g_file, "\n");
            std::fflush(g_file);
            if (second > 0) g_slow.second(held, place, recording, fps, pictures, gpu, load[kEmulation], thermal, times.empty() ? 0.0 : times.back(), work);  // (the first second is the start of the program)
        }
        char gpu_text[24] = "?";
        if (gpu_known) std::snprintf(gpu_text, sizeof gpu_text, "%.0f%%", gpu);
        char text[512];
        const bool pt = g_portuguese.load(std::memory_order_relaxed);
        std::snprintf(text, sizeof text,
                      pt ? "%.1f fps  %.0f%%  p99 %.1f ms\nimagens %.0f/s\nCPU %.0f%%  emu %.0f  vu %.0f  video %.0f\nGPU %s\nRAM %.0f MB  livre %.0f MB\nsom %.0f ms  CPU %.0f%%\nesticado %.0f  falha %.0f ms\ngargalo: %s%s"
                         : "%.1f fps  %.0f%%  p99 %.1f ms\npictures %.0f/s\nCPU %.0f%%  emu %.0f  vu %.0f  video %.0f\nGPU %s\nRAM %.0f MB  free %.0f MB\nsound %.0f ms  CPU %.0f%%\nstretched %.0f  gaps %.0f ms\nlimit: %s%s", fps, speed, percentile(times, 0.99),
                      pictures, all, load[kEmulation], load[kVector], load[kVideo] + load[kSubmit] + load[kTiles], gpu_text, memory.resident, memory.free, sound_least, load[kSound], stretched, silent, pt ? held : in_english(held), thermal >= 2 ? (pt ? "  QUENTE" : "  HOT") : "");
        {
            const std::lock_guard<std::mutex> lock(g_mutex);
            g_text = text;
        }
        std::fprintf(stderr, "[perf] %.1f fps (%.0f%%), p99 %.1f ms; CPU %.0f%% (emu %.0f, vu %.0f, video %.0f, envio %.0f, tiles %.0f); GPU %s; RAM %.0f MB, livre %.0f MB; gargalo %s; som fila %.0f a %.0f ms, esticado %.0f ms, falha %.0f ms, imagens %.0f/s\n", fps,
                     speed, percentile(times, 0.99), all, load[kEmulation], load[kVector], load[kVideo], load[kSubmit], load[kTiles], gpu_text, memory.resident, memory.free, held, sound_least, sound, stretched, silent, pictures);
    }
}

}  // namespace

bool on() { return g_on.load(std::memory_order_relaxed); }
void set_portuguese(bool on) { g_portuguese.store(on, std::memory_order_relaxed); }

void start(const std::string &folder) {
    const std::string wanted = ps2::os::env("PS2_PERF");
    if (wanted.empty() || wanted == "0" || on()) return;
    std::error_code error;
    std::filesystem::create_directories(ps2::os::path(folder), error);
    const std::time_t t = std::time(nullptr);
    std::tm local{};
    local_time(t, local);
    char name[64];
    std::strftime(name, sizeof name, "/perf_%Y-%m-%d_%H-%M-%S.csv", &local);
    g_file = ps2::os::open(folder + name, "w");
    g_slow.list = folder + "/gargalos.txt", g_slow.csv = name + 1;
    if (g_file)
        std::fprintf(g_file, "tempo_s,quadro,fps,velocidade_pct,quadro_p50_ms,quadro_p95_ms,quadro_p99_ms,quadro_max_ms,emu_trabalho_ms,espera_video_ms,folga_ms,gpu_pct,gpu_ms_quadro,"
                             "cpu_total_pct,cpu_emulacao_pct,cpu_vu_pct,cpu_video_pct,cpu_envio_pct,cpu_tiles_pct,cpu_outros_pct,nucleo_emulacao,nucleo_mhz,"
                             "ram_mb,ram_pss_mb,ram_graficos_mb,ram_swap_mb,ram_livre_mb,falhas_pagina,vu_interpretado,formas,som_fila_ms,termico,bateria_c,gargalo,som_fila_min_ms,som_esticado_ms,som_falha_ms,imagens_s,fase,jogadores,cpu_som_pct,"
                             "j1_x,j1_y,j1_z,j1_forma,j2_x,j2_y,j2_z,j2_forma,desenhos_img,passes_img,lento_lotes_img,lento_formas_img,gravou_img,gravou_px_img,gravou_z_img,gravou_textura_img,leu_img,leu_px_img,copiou_px_img,"
                             "texturas_novas_img,esperas_img\n");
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

void emulation_frame(double window_wait_ms, double pace_wait_ms, double sound_queued_ms, double stretched_ms, double silent_ms) {
    static Clock::time_point last{};  // the emulation thread's alone
    const auto now = Clock::now();
    const double total = last == Clock::time_point{} ? 0.0 : std::chrono::duration<double, std::milli>(now - last).count();
    last = now;
    if (total <= 0.0) return;
    const bool asked = [] {  // the place, once for each report
        const std::lock_guard<std::mutex> lock(g_mutex);
        return g_frames.empty();
    }();
    const ps2::game_menu::Place place = asked ? ps2::game_menu::place() : ps2::game_menu::Place();
    const std::string recording = asked ? ps2::recording_name() : std::string();
    const std::lock_guard<std::mutex> lock(g_mutex);
    if (asked) g_place = place, g_recording = recording;
    g_frames.push_back({static_cast<float>(total), static_cast<float>(window_wait_ms), static_cast<float>(pace_wait_ms)});
    g_sound_ms = sound_queued_ms;
    g_sound_least = std::min(g_sound_least, sound_queued_ms);
    g_stretched_ms = stretched_ms, g_silent_ms = silent_ms;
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
