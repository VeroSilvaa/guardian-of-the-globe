// The NEON versions of the vector unit helpers (ps2/vu_ops.hpp, ps2/vu.hpp) against the plain rules, on every 32-bit input. No game
// needed; ARM only. Build with the NDK and run on the phone or with qemu-aarch64:
//   aarch64-linux-android29-clang++ -O2 -std=gnu++20 -static -ffp-contract=off -Iruntime/include tests/test_vu_neon.cpp -o vuneon
//   ./vuneon <part> <parts>      (parts: how many runs share the inputs; run them side by side)
#include "ps2/vu_ops.hpp"

#include <cstdio>
#include <cstdlib>
#include <random>

using namespace ps2;
using namespace ps2::vuops;

static bool same(v4u a, v4u b) { return !__builtin_reduce_or(a ^ b); }

int main(int argc, char **argv) {
    const std::uint64_t part = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 0, parts = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 1;
    const std::uint64_t all = 1ull << 30;
    for (std::uint64_t i = all * part / parts; i < all * (part + 1) / parts; ++i) {
        const std::uint32_t n = static_cast<std::uint32_t>(i) * 4u;
        v4u x{n, n + 1u, n + 2u, n + 3u};
        __asm__("" : "+w"(x));
        bool good = same(vfix(x), vfix_generic(x));
        for (int f : {0, 4, 12, 15}) good = good && same(vftoi(x, f), vftoi_generic(x, f));
        if (!good) return std::printf("FAIL: vfix or vftoi at %08X\n", n), 1;
    }
    static const std::uint32_t edges[] = {0, 0x80000000, 1, 0x807FFFFF, 0x00800000, 0x80800000, 0x3F800000, 0xBF800000, 0x7F7FFFFF, 0xFF7FFFFF,
                                          0x7F800000, 0xFF800000, 0x7FFFFFFF, 0xFFFFFFFF, 0x7FC00000, 0x7FFFFFFE};
    std::mt19937 rng(static_cast<unsigned>(part) + 7u);
    for (int i = 0; i < 6000000; ++i) {
        Reg128 s{};
        for (auto &w : s.w) w = (rng() & 1) ? rng() : edges[rng() % 16];
        const std::uint32_t w = (rng() & 1) ? rng() : (rng() & 1) ? s.w[rng() % 3] : edges[rng() % 16];
        const unsigned dest = rng() & 15u;
        Vu0Regs a{}, b{};
        a.status = b.status = rng() & 0xFFFu;
        a.clip = b.clip = rng() & 0xFFFFFFu;
        v4u v;
        std::memcpy(&v, &s, 16);
        flags(a, s, dest);
        flags(b, v, dest);
        const unsigned tops = (s.w[0] >> 31) | (s.w[1] >> 31) << 1 | (s.w[2] >> 31) << 2 | (s.w[3] >> 31) << 3;
        if (a.mac != b.mac || a.status != b.status || clip_value(a, s, w) != vclip_value(b, s, w) || vu::v4::tops((__typeof__(vu::v4::splat(0)))v) != tops)
            return std::printf("FAIL: flags %08X %08X %08X %08X w %08X dest %X\n", s.w[0], s.w[1], s.w[2], s.w[3], w, dest), 1;
    }
    std::puts("PASS");
}
