#!/usr/bin/env python3
"""Waiting loops in the translator's output: the turns that cannot change anything are skipped at once.

A waiting loop reads memory until an interrupt or another processor changes it (Ben 10 spends a third of its processor
time in one: a flag and a frame counter). The translator writes a statement in front of the branch back that leaves the
budget as the remaining turns would (recomp/codegen.cpp, wait_skip). With made-up programs (no game data):

  * the statement is written for such loops and for nothing else: a store, a register that one turn hands to the next, a
    base register the loop writes, a label inside; PS2_EE_WAIT_SKIP=0 never writes it;
  * the loop runs the same with and without it: the same preempt() calls with the same registers and budget, for many
    budgets, with a preempt() that changes the memory now and then, and with an address outside plain memory.
"""
from pathlib import Path
import argparse
import os
import shutil
import struct
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--recompiler', type=Path, default=root / 'build/tools/eerecomp')
args = parser.parse_args()
compiler = shutil.which('clang++')
BASE = 0x100000

NOP = 0
JR_RA = 0x03E00008
V0, V1 = 2, 3
def addiu(rt, rs, imm): return 0x24000000 | rs << 21 | rt << 16 | imm & 0xFFFF
def bne(rs, rt, off): return 0x14000000 | rs << 21 | rt << 16 | off & 0xFFFF
def beq(rs, rt, off): return 0x10000000 | rs << 21 | rt << 16 | off & 0xFFFF
def lw(rt, base, off=0): return 0x8C000000 | base << 21 | rt << 16 | off & 0xFFFF
def sw(rt, base, off=0): return 0xAC000000 | base << 21 | rt << 16 | off & 0xFFFF
def andi(rt, rs, imm): return 0x30000000 | rs << 21 | rt << 16 | imm
def slt(rd, rs, rt): return rs << 21 | rt << 16 | rd << 11 | 0x2A
A0, T0 = 4, 8
END = [JR_RA, NOP]

def elf(words):
    data = bytearray(0x100 + 4 * len(words))
    data[:7] = b'\x7fELF\x01\x01\x01'
    struct.pack_into('<HHIIIIIHHHHHH', data, 16, 2, 8, 1, BASE, 52, 0, 0, 52, 32, 1, 40, 0, 0)
    struct.pack_into('<8I', data, 52, 1, 0x100, BASE, 0, 4 * len(words), 4 * len(words), 5, 4)
    struct.pack_into(f'<{len(words)}I', data, 0x100, *words)
    return bytes(data)

def translate(work, name, words, env=None):
    (work / f'{name}.elf').write_bytes(elf(words))
    out = work / f'{name}-out'
    result = subprocess.run([str(args.recompiler.resolve()), str(work / f'{name}.elf'), '--out', str(out)], capture_output=True, text=True,
                            env={**os.environ, **(env or {})})
    assert result.returncode == 0, result.stderr
    return out, '\n'.join(unit.read_text() for unit in sorted(out.glob('*unit*.cpp')))

def skips(text): return text.count('c.budget %= ')

# the loop of the game: while (!(flag & 16) ... && counter < limit)
GAME = [lw(V0, A0, 8), andi(V0, V0, 16), beq(V0, 0, 5), NOP, lw(V0, A0, 12), slt(V0, V0, V1), bne(V0, 0, -7), NOP] + END
cases = [
    ('a flag and a counter', GAME, 1),
    ('one load', [lw(V0, A0), beq(V0, 0, -2), NOP] + END, 1),
    ('a load in the delay slot', [NOP, bne(V0, V1, -2), lw(T0, A0)] + END, 1),
    ('a store in the loop', [lw(V0, A0), sw(V0, A0, 4), beq(V0, 0, -3), NOP] + END, 0),
    ('a counter in the loop', [lw(V0, A0), addiu(V1, V1, 1), beq(V0, 0, -3), NOP] + END, 0),
    ('a counter in the delay slot', [lw(V0, A0), beq(V0, 0, -2), addiu(V1, V1, 1)] + END, 0),
    ('the branch reads the value of the turn before', [bne(V0, 0, 5), NOP, lw(V0, A0), beq(0, 0, -4), NOP] + END, 0),
    ('the load overwrites its base', [lw(A0, A0), beq(A0, 0, -2), NOP] + END, 0),
    ('no load', [andi(V0, V1, 1), beq(V0, 0, -2), NOP] + END, 0),
    ('a label inside the loop', [lw(V0, A0), NOP, beq(V0, 0, -3), NOP, beq(V1, 0, -4), NOP] + END, 0),
]

HARNESS = r'''
#include "units.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
namespace ps2 {
std::uint8_t g_ram[kRamSize], g_spr[kScratchpadSize];
static std::uint64_t g_seed = 1;
static std::uint64_t next() { g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull; return g_seed >> 33; }
static std::uint64_t g_hash = 1469598103934665603ull, g_calls = 0;
static void mix(std::uint64_t v) { g_hash = (g_hash ^ v) * 1099511628211ull; }
bool preempt(Cpu &c) {
    ++g_calls;
    mix(c.r[2].d[0]); mix(static_cast<std::uint32_t>(c.budget));
    if (next() % 4 == 0) { const std::uint32_t v = next() % 3 ? 16u : 0u; std::memcpy(PS2_RAM + 0x2008, &v, 4); }
    { const std::uint32_t v = static_cast<std::uint32_t>(next() % 12); std::memcpy(PS2_RAM + 0x200C, &v, 4); }
    const std::uint64_t kind = next() % 4;
    c.budget = static_cast<std::int32_t>(kind == 0 ? next() % 8 : kind == 1 ? next() % 40 : next() % 30000);
    return next() % 5 == 0;
}
void bad_entry(Cpu &, std::uint32_t) { std::abort(); }
std::uint32_t slow_ld32(std::uint32_t a) { mix(a); return next() % 50 ? 16u : 0u; }  // a hardware register: every read counts
}
static ps2::Cpu g_cpu;
int main() {
    using namespace ps2;
    Cpu &c = g_cpu;
    for (int trial = 0; trial < 6000; ++trial) {
        c.r[4].sd[0] = trial % 7 == 0 ? 0x10002000 : 0x2000;
        c.r[3].sd[0] = static_cast<std::int32_t>(1 + next() % 11);
        c.r[2].sd[0] = 0;
        { const std::uint32_t flag = next() % 8 ? 16u : 0u, count = static_cast<std::uint32_t>(next() % 4); std::memcpy(PS2_RAM + 0x2008, &flag, 4); std::memcpy(PS2_RAM + 0x200C, &count, 4); }
        c.budget = static_cast<std::int32_t>(next() % 3 == 0 ? -static_cast<std::int64_t>(next() % 20) : static_cast<std::int64_t>(next() % 40000));
        c.pc = 0;
        for (int round = 0;; ++round) {
            gen::unit_0000(c, 1u, 0u);
            if (!(c.pc & kUnwind)) break;
        }
        mix(c.r[2].d[0]); mix(c.r[2].d[1]); mix(static_cast<std::uint32_t>(c.budget)); mix(c.pc);
    }
    std::printf("%016llx %llu\n", static_cast<unsigned long long>(g_hash), static_cast<unsigned long long>(g_calls));
}
'''

def run_loop(work, name, out):
    (out / 'harness.cpp').write_text(HARNESS)
    exe = work / f'{name}-run'
    result = subprocess.run([compiler, '-std=gnu++20', '-O2', '-I' + str(root / 'runtime/include'), '-I' + str(out), str(out / 'unit_0000.cpp'),
                             str(out / 'harness.cpp'), '-o', str(exe)], capture_output=True, text=True)
    if result.returncode:
        return None, [line for line in result.stderr.splitlines() if 'error' in line][:3]
    return subprocess.run([str(exe)], capture_output=True, text=True, timeout=600).stdout.strip(), []

with tempfile.TemporaryDirectory(prefix='ps2-wait-test-') as temp:
    work = Path(temp)
    problems = []
    for number, (name, words, expected) in enumerate(cases):
        _, text = translate(work, f'case{number}', words)
        if skips(text) != expected:
            problems.append(f'{name}: {skips(text)} skip lines written, expected {expected}')
        _, text = translate(work, f'off{number}', words, env={'PS2_EE_WAIT_SKIP': '0'})
        if skips(text):
            problems.append(f'{name}: PS2_EE_WAIT_SKIP=0 still writes the skip line')

    if compiler:
        new, _ = translate(work, 'run-new', GAME)
        old, _ = translate(work, 'run-old', GAME, env={'PS2_EE_WAIT_SKIP': '0'})
        got, errors_new = run_loop(work, 'new', new)
        want, errors_old = run_loop(work, 'old', old)
        problems += [f'does not compile: {e}' for e in errors_new + errors_old]
        print(f'with the skip {got}, without {want} (hash of every preempt call and every end, number of calls)')
        if got is not None and int(got.split()[1]) < 1000:
            problems.append('the loop hardly waited: the comparison proves nothing')
        if got is None or got != want:
            problems.append('the loop runs differently with the skip')

for problem in problems:
    print('FAIL', problem)
print('ok' if not problems else f'FAILED: {len(problems)}', '' if compiler else '(no clang++ on the PATH: the run checks were skipped)')
raise SystemExit(1 if problems else 0)
