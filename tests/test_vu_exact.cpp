// xadd, xsub, xmul, xitof and xftoi (ps2/vu_ops.hpp) against the scalar functions of ps2/fpu.hpp, on special and random numbers, bit for bit;
// and flags() of a register in vector form against the scalar one. Usage: ps2vuexacttest [millions of rounds]
#include "ps2/vu_ops.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>

using namespace ps2;
using namespace ps2::vuops;

int main(int argc, char **argv) {
    const long rounds = (argc > 1 ? std::atol(argv[1]) : 20) * 1000000L;
    std::mt19937_64 dice(20261226);
    long wrong = 0;
    const std::uint32_t edges[] = {0u, 1u, 0x7FFFFFu, 0x800000u, 0x800001u, 0xFFFFFFu, 0x1000000u, 0x3F7FFFFFu, 0x3F800000u, 0x3F800001u, 0x4B000000u, 0x4B7FFFFFu, 0x4EFFFFFFu, 0x4F000000u, 0x7F000000u, 0x7F7FFFFFu, 0x7F800000u, 0x7F800001u, 0x7FFFFFFEu, 0x7FFFFFFFu};
    const auto one = [&](std::uint32_t near) -> std::uint32_t {
        const std::uint64_t d = dice();
        const std::uint32_t x = static_cast<std::uint32_t>(d >> 32);
        switch (d & 7u) {
        case 0: return edges[x % std::size(edges)] | (static_cast<std::uint32_t>(d) & 0x80000000u);
        case 1: return (near ^ 0x80000000u) + (x & 7u) - 3u;                     // almost cancels
        case 2: return (near ^ (x & 0x80000000u)) + (((x & 63u) - 32u) << 23);   // an exponent close by
        case 3: return (x & 0x807FFFFFu) | ((110u + ((x >> 23) & 31u)) << 23);   // ordinary numbers
        case 4: return x & 0x800FFFFFu;                                          // small integers and denormals
        default: return x;
        }
    };
    const auto check = [&](const char *name, v4u got, const std::uint32_t (&want)[4], v4u a, v4u b) {
        for (int i = 0; i < 4; ++i)
            if (got[i] != want[i] && ++wrong <= 20) std::printf("%s(%08X, %08X): %08X, not %08X\n", name, a[i], b[i], got[i], want[i]);
    };
    for (long n = 0; n < rounds; n += 4) {
        v4u a{}, b{};
        for (int i = 0; i < 4; ++i) a[i] = one(static_cast<std::uint32_t>(n)), b[i] = one(a[i]);
        std::uint32_t w[4];
        for (int i = 0; i < 4; ++i) w[i] = fp::add(a[i], b[i]);
        check("add", xadd(a, b), w, a, b);
        for (int i = 0; i < 4; ++i) w[i] = fp::sub(a[i], b[i]);
        check("sub", xsub(a, b), w, a, b);
        for (int i = 0; i < 4; ++i) w[i] = fp::mul(a[i], b[i]);
        check("mul", xmul(a, b), w, a, b);
        for (const unsigned f : {0u, 4u, 12u, 15u}) {
            for (int i = 0; i < 4; ++i) w[i] = fp::from_fixed(static_cast<std::int32_t>(a[i]), static_cast<int>(f));
            check("itof", xitof(a, f), w, a, vsplat(f));
            for (int i = 0; i < 4; ++i) w[i] = fp::to_fixed(a[i], static_cast<int>(f));
            check("ftoi", xftoi(a, f), w, a, vsplat(f));
        }
#ifdef PS2_VU0_QUICK
        // qmul and qadd: a product, and a sum of a number with a product, of operands in their range
        v4u c{}, o{}, z{};
        for (int i = 0; i < 4; ++i) {
            const auto ranged = [&](std::uint32_t x) { return !(x & 0x1F000000u) ? x & 0x80000000u : (x & 0x807FFFFFu) | ((89u + ((x >> 23) & 0xFFu) % 98u) << 23); };
            c[i] = ranged(a[i]);
            o[i] = ranged(b[i]);
            z[i] = ranged(n & 4 ? static_cast<std::uint32_t>(dice()) : a[i] + (b[i] & 0x81FFFFFFu));
        }
        Vu0Quick range;
        range.look<15>(c), range.look<15>(o), range.look<15>(z);
        if (!range.good() && ++wrong <= 20) std::printf("a number in the range is called outside\n");
        for (int i = 0; i < 4; ++i) w[i] = fp::mul(c[i], o[i]);
        check("quick mul", qmul(c, o), w, c, o);
        const v4u product = qmul(c, o);
        for (int i = 0; i < 4; ++i) w[i] = fp::add(z[i], w[i]);
        check("quick madd", qadd(z, product), w, z, product);
        for (int i = 0; i < 4; ++i) w[i] = fp::sub(c[i], z[i]);
        check("quick sub", qsub(c, z), w, c, z);
        for (int i = 0; i < 4; ++i) w[i] = fp::add(c[i], z[i]);
        check("quick add", qadd(c, z), w, c, z);
#endif
        Vu0Regs r{}, q{};
        r.status = q.status = static_cast<std::uint32_t>(n) & 0xFFFu;
        Reg128 v;
        vstore(v, b);
        const unsigned dest = static_cast<unsigned>(n >> 2) & 15u;
        flags(r, v, dest);
        flags(q, b, dest);
        if ((r.mac != q.mac || r.status != q.status) && ++wrong <= 20) std::printf("flags of dest %u: %X %X, not %X %X\n", dest, q.mac, q.status, r.mac, r.status);
    }
    std::printf("%ld rounds, %ld wrong\n", rounds, wrong);
    return wrong != 0;
}
