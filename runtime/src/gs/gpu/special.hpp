#pragma once
// Draw programs made for one kind of batch (PS2_GPU_SPECIAL). The draw program of gs.wgsl handles everything the console can ask of a pixel,
// and a phone's graphics chip pays for all of it at every pixel. What the shapes of a batch have in common (blending or not, the
// texture's format ...) is known before the batch is drawn, so the same program is built again with those answers fixed, in a thread of
// its own; until it is ready the general program draws the batch. The picture is the same bit for bit: only the asking goes away.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#if defined(__linux__)
#include <pthread.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#include <webgpu/webgpu.h>

#include "vkcache.hpp"

namespace ps2::gs::gpu::special {

struct Key {
    std::uint32_t known_flags = 0, flags = 0, known_modes = 0, modes = 0;
    std::uint32_t tpsm = 0xFF, cpsm = 0xFF, fpsm = 0xFF, dec = 0, kind = 0xFF;
    bool no_snapshot = false, mip = false;
    bool keeps = false;  // (card path) no shape here can lose a pixel's colour to its alpha test
    auto tie() const { return std::tie(known_flags, flags, known_modes, modes, tpsm, cpsm, fpsm, dec, kind, no_snapshot, mip, keeps); }
    bool operator<(const Key &o) const { return tie() < o.tie(); }
};

struct Program {
    Key key;
    std::atomic<WGPUComputePipeline> pipeline{nullptr};
    std::atomic<std::uint64_t> work{0};  // tiles drawn with it: the most wanted is built first
    bool asked = false;                  // of the drawing thread
    bool listed = false;                 // it came from the list
};

// The F_ bits and mode fields of gs.wgsl
inline constexpr std::uint32_t kTme = 2, kFge = 4, kAbe = 8, kFst = 16, kZmsk = 32, kAte = 64, kDate = 128, kDatm = 256, kZte = 512, kPabe = 1024,
                               kColclamp = 2048, kFba = 4096, kTcc = 8192, kBilinear = 16384, kAem = 32768;
inline constexpr std::uint32_t kFlagsUsed = kTme | kFge | kAbe | kFst | kZmsk | kAte | kDate | kDatm | kZte | kPabe | kColclamp | kFba | kTcc | kBilinear | kAem;
inline constexpr std::uint32_t kAlphaTestModes = 0x37, kDepthModes = 0x300, kBlendModes = 0xFF000, kTextureModes = 0xF300000, kScanModes = 0x30000000;
inline constexpr std::uint32_t kModesUsed = kAlphaTestModes | kDepthModes | kBlendModes | kTextureModes | kScanModes;

// What a batch's setups and shapes have in common. Answers nobody will ask for (the blend factors of a batch that does not blend) are given
// as zero, so that batches that differ only there share a program.
inline Key key_of(const std::uint32_t *setups, std::size_t count, std::size_t words, const std::uint32_t *prims, std::uint32_t shapes, std::size_t prim_words,
                  bool snapshot, bool mip) {
    Key k;
    const auto same = [&](std::size_t word) {
        std::uint32_t differ = 0;
        for (std::size_t i = 1; i < count; ++i) differ |= setups[i * words + word] ^ setups[word];
        return ~differ;
    };
    k.known_flags = same(0) & kFlagsUsed;
    k.flags = setups[0] & k.known_flags;
    k.known_modes = same(7) & kModesUsed;
    k.modes = setups[7] & k.known_modes;
    const auto off = [&](std::uint32_t flag) { return (k.known_flags & flag) && !(k.flags & flag); };
    const auto forget = [&](std::uint32_t flags, std::uint32_t modes) {
        k.known_flags |= flags, k.flags &= ~flags;
        k.known_modes |= modes, k.modes &= ~modes;
    };
    const auto only = [&](std::size_t word) { return same(word) == ~0u && setups[word] < 0xFF ? setups[word] : 0xFFu; };
    k.fpsm = only(3);
    if (off(kAbe)) forget(kPabe, kBlendModes);
    if (off(kAte)) forget(0, kAlphaTestModes);
    if (off(kDate)) forget(kDatm, 0);
    if (off(kZte)) forget(kZmsk, kDepthModes);
    if (off(kTme)) {
        forget(kFst | kTcc | kBilinear | kAem, kTextureModes);
        k.tpsm = k.cpsm = 0;
        k.dec = 1;
        snapshot = false;
    } else {
        k.tpsm = only(14);
        k.cpsm = only(16);
        const bool palette = k.tpsm == 0x13 || k.tpsm == 0x14 || k.tpsm == 0x1B || k.tpsm == 0x24 || k.tpsm == 0x2C;
        if (k.tpsm != 0xFF && !palette) k.cpsm = 0;
        std::size_t none = 0, plain = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const std::uint32_t dec = setups[i * words + 24];
            none += dec == 0xFFFFFFFFu;
            plain += dec != 0xFFFFFFFFu && (dec >> 28) == 0;
        }
        k.dec = none == count ? 1 : plain == count ? 2 : 0;
        if (mip) k.known_flags &= ~kBilinear, k.flags &= ~kBilinear;  // a mip level's own filter changes it per pixel
    }
    const std::uint32_t kind = prims[1] & 0xFFu;
    k.kind = kind <= 1 ? kind : 0xFF;
    for (std::uint32_t i = 1; i < shapes && k.kind != 0xFF; ++i)
        if ((prims[i * prim_words + 1] & 0xFFu) != kind) k.kind = 0xFF;
    k.no_snapshot = !snapshot;
    k.mip = mip;
    return k;
}

// The same for the card path's draw program (hwdraw.wgsl), which asks less: blending, depth and the frame are the card's own state there. `dec` says where the
// texels come from: 1 all from memory, 2 all from another target's picture, 3 all from the decoded textures, 4 all pictures with memory past their edge, 0 mixed (`from`: 0 memory, 1 a picture, 2 decoded, 3 a picture and memory).
inline Key card_key_of(const std::uint32_t *setups, std::size_t count, std::size_t words, const std::uint32_t *prims, std::uint32_t shapes, std::size_t prim_words, const std::vector<std::uint8_t> &from) {
    Key k = key_of(setups, count, words, prims, shapes, prim_words, false, false);
    const std::uint32_t flags = kTme | kFge | kFst | kAte | kTcc | kBilinear | kAem | kFba, modes = kAlphaTestModes | kTextureModes;
    k.known_flags &= flags, k.flags &= flags, k.known_modes &= modes, k.modes &= modes;
    if ((k.known_flags & k.flags & kAte) && (k.known_modes & 7u) == 7u && (k.modes & 7u) == 1u) k.flags &= ~kAte, k.known_modes |= kAlphaTestModes, k.modes &= ~kAlphaTestModes;  // a test that always passes
    k.fpsm = k.kind = 0xFF, k.no_snapshot = false;
    k.keeps = true;
    for (std::size_t i = 0; i < count; ++i)  // a test that is on, and on failure writes something else than the colour (AFAIL 1: the colour is always written)
        if ((setups[i * words] & kAte) && (setups[i * words + 7] & 7u) != 1u && ((setups[i * words + 7] >> 4) & 3u) != 1u) k.keeps = false;
    int only = -1;
    for (std::size_t i = 0; i < count; ++i)
        if (setups[i * words] & kTme) only = only == -1 || only == from[i] ? from[i] : 9;
    k.dec = only == 9 ? 0 : static_cast<std::uint32_t>(std::max(only, 0)) + 1;
    return k;
}

// The programs for one resolution. Never destroyed: its thread may be inside the driver when the game ends.
class Programs {
public:
    using Build = std::function<WGPUComputePipeline(const Key &)>;
    static constexpr std::size_t kMost = 128;      // programs of one run
    static constexpr std::uint64_t kWorth = 3000;  // tiles drawn before a program of its own is worth building

    // `list`: the file with the kinds the earlier runs needed (one line each); their programs are built at once, before the game asks. Empty: none.
    Programs(Build build, bool wait, std::string list) : build_(std::move(build)), list_(std::move(list)), wait_(wait) {
        if (!wait_) load();
        if (!wait_) std::thread([this] { run(); }).detach();
    }
    // The program for a batch of `tiles` tiles (drawing thread only); its pipeline is null until it is built.
    Program *find(const Key &key, std::uint32_t tiles) {
        std::unique_ptr<Program> &slot = programs_[key];
        if (!slot) slot = std::make_unique<Program>(), slot->key = key;
        Program *p = slot.get();
        const std::uint64_t work = p->work.fetch_add(tiles, std::memory_order_relaxed) + tiles;
        if (p->asked || asked_ >= kMost || (work < kWorth && !wait_)) return p;
        p->asked = true;
        ++asked_;
        if (wait_) {
            p->pipeline.store(build_(key));
            return p;
        }
        {
            std::lock_guard<std::mutex> hold(lock_);
            queue_.push_back(p);
        }
        wake_.notify_one();
        return p;
    }
    void stop() {
        {
            std::lock_guard<std::mutex> hold(lock_);
            stop_ = true;
        }
        wake_.notify_one();
    }

private:
    static constexpr const char *kLine = "1 %x %x %x %x %x %x %x %x %x %x %x\n";  // the 1: the meaning of the numbers, for a later version
    void load() {
        std::FILE *f = list_.empty() ? nullptr : std::fopen(list_.c_str(), "r");
        if (!f) return;
        char line[256];
        while (asked_ < kMost && std::fgets(line, sizeof line, f)) {
            Key k;
            unsigned snapshot = 0, mip = 0;
            if (std::sscanf(line, kLine, &k.known_flags, &k.flags, &k.known_modes, &k.modes, &k.tpsm, &k.cpsm, &k.fpsm, &k.dec, &k.kind, &snapshot, &mip) != 11) continue;
            if ((k.flags & ~k.known_flags) || (k.modes & ~k.known_modes) || k.dec > 2 || (k.kind > 1 && k.kind != 0xFF)) continue;
            k.no_snapshot = snapshot != 0, k.mip = mip != 0;
            std::unique_ptr<Program> &slot = programs_[k];
            if (slot) continue;
            slot = std::make_unique<Program>();
            slot->key = k;
            slot->asked = slot->listed = true;
            ++asked_;
            queue_.push_back(slot.get());
        }
        std::fclose(f);
        if (asked_) std::fprintf(stderr, "[gpu] %zu draw programs of earlier runs are built ahead (%s)\n", asked_, list_.c_str());
    }
    void remember(const Program &p) const {
        std::FILE *f = p.listed || list_.empty() ? nullptr : std::fopen(list_.c_str(), "a");
        if (!f) return;
        const Key &k = p.key;
        std::fprintf(f, kLine, k.known_flags, k.flags, k.known_modes, k.modes, k.tpsm, k.cpsm, k.fpsm, k.dec, k.kind, k.no_snapshot ? 1u : 0u, k.mip ? 1u : 0u);
        std::fclose(f);
    }
    void run() {
#if defined(__linux__)
        pthread_setname_np(pthread_self(), "ps2 programs");  // else it counts as the drawing thread, whose name it would inherit
        setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 10);  // the game goes first
#endif
        std::size_t made = 0;
        double spent = 0;
        for (;;) {
            Program *next;
            {
                std::unique_lock<std::mutex> hold(lock_);
                if (queue_.empty() && made) std::fprintf(stderr, "[gpu] %zu draw programs made for their batches so far, %.0f ms\n", made, spent);
                if (queue_.empty() && made) {
                    hold.unlock();
                    vkcache::save();
                    hold.lock();
                }
                wake_.wait(hold, [&] { return stop_ || !queue_.empty(); });
                if (stop_) return;
                std::size_t best = 0;
                for (std::size_t i = 1; i < queue_.size(); ++i)
                    if (queue_[i]->work.load(std::memory_order_relaxed) > queue_[best]->work.load(std::memory_order_relaxed)) best = i;
                next = queue_[best];
                queue_.erase(queue_.begin() + static_cast<std::ptrdiff_t>(best));
            }
            const auto start = std::chrono::steady_clock::now();
            next->pipeline.store(build_(next->key), std::memory_order_release);
            spent += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            ++made;
            if (next->pipeline.load(std::memory_order_relaxed)) remember(*next);
        }
    }

    Build build_;
    std::string list_;
    bool wait_;
    std::map<Key, std::unique_ptr<Program>> programs_;
    std::size_t asked_ = 0;
    std::mutex lock_;
    std::condition_variable wake_;
    std::vector<Program *> queue_;
    bool stop_ = false;
};

}  // namespace ps2::gs::gpu::special
