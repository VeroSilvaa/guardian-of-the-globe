#!/usr/bin/env python3
"""Desmontador dos scripts do jogo (SLUS_216.61), a partir de um ponto salvo. O interpretador fica em 0x193BA8 e a tabela de instrucoes em 0x23E7D0.

Uso: desmonta.py ponto.state inicio [fim ou +palavras]
     desmonta.py ponto.state --usa 7044      (quem le ou grava uma variavel)
Instrucao: byte alto a operacao, depois A, B e C. rN: registrador; as variaveis sao 1xxx (do proprio personagem), 5xxx (do personagem apontado),
6xxx (do script), 7xxx (globais: G + 0x1004 + 4*xxx, G no ponteiro 0x222594).
"""
import struct
import sys

RAM = 0x5C4  # onde a memoria do PS2 comeca no arquivo .state
ALU = {0x00: "+", 0x01: "-", 0x02: "*", 0x03: "/", 0x04: "rsub", 0x05: "rdiv", 0x06: "&", 0x07: "|", 0x08: "^", 0x09: "||", 0x0B: "+.", 0x0C: "-.", 0x0D: "*.",
       0x0E: "/.", 0x0F: "rsub.", 0x10: "rdiv.", 0x12: "<<", 0x13: ">>", 0x14: ">>>", 0x20: "&&", 0x23: "%", 0x24: "r%", 0x25: "mod.", 0x26: "rmod."}
CMP = ["==", "!=", ">=", "<=", ">", "<"]


def s8(v): return v - 256 if v > 127 else v
def s16(v): return v - 65536 if v > 32767 else v
def s32(v): return v - (1 << 32) if v >> 31 else v


def number(v):
    f = struct.unpack("<f", struct.pack("<I", v))[0]
    e = v >> 23 & 255
    return f"{f:g}f" if 0x60 < e < 0xA0 else f"{s32(v)}" if v < 65536 or s32(v) > -65536 and v >> 31 else f"0x{v:X}"


class Memory:
    def __init__(self, path):
        self.b = open(path, "rb").read()

    def w(self, a): return struct.unpack_from("<I", self.b, RAM + a)[0]

    def text(self, a):
        if not 0x100000 <= a < 0x2000000: return None
        t = self.b[RAM + a:RAM + a + 48].split(b"\0")[0]
        return t.decode() if len(t) > 2 and all(32 <= c < 127 for c in t) else None


def one(m, a):
    """(texto, palavras, destino de salto ou None)"""
    w = m.w(a)
    n = m.w(a + 4)
    o, A, B, C = w >> 24, w >> 16 & 255, w >> 8 & 255, w & 255
    ra, rb, rc = f"r{A:02X}", f"r{B:02X}", f"r{C:02X}"
    var = f"[{w & 0xFFFF:04X}]"
    def num(v):
        t = m.text(v)
        return f'"{t}"@{v:X}' if t else number(v)
    def near(x): return a + 8 + (s32(x) >> 2 << 2)
    if o in ALU: return f"{ra} = {rb} {ALU[o]} {rc}", 1, None
    if o - 0x28 in ALU and o < 0x50: return f"{ra} = {rb} {ALU[o - 0x28]} {C / 8 if ALU[o - 0x28][-1] == '.' else s8(C)}", 1, None
    if o - 0x50 in ALU: return f"{ra} = {rb} {ALU[o - 0x50]} {num(n)}", 2, None
    if o in (0x63, 0x64): return f"{ra} = {s8(C)} {'<<' if o == 0x63 else '>>'} {rb}", 1, None
    if o in (0x0A, 0x32, 0x39): return f"{ra} = {rc if o == 0x0A else s8(C) if o == 0x32 else C / 8}", 1, None
    if o == 0x5A: return f"{ra} = {num(n)}", 2, None
    if o == 0x7C: return f"{ra} = {num(n)}; {rb} = {num(m.w(a + 8))}", 3, None
    if o == 0x7D: return f"{ra} = {num(n)}; {rb} = {num(m.w(a + 8))}; {rc} = {num(m.w(a + 12))}", 4, None
    if o in (0x85, 0x86, 0x87): return "; ".join(f"{r} = 0" for r in (ra, rb, rc)[:o - 0x84]), 1, None
    if o == 0x7B: return f"{ra}.. = {rb}.. x{C}", 1, None
    if o in (0x8B, 0x8C, 0x8D, 0x8E): return f"{ra} {'+-'[(o - 0x8B) % 2]}= 1{'.' if o > 0x8C else ''}", 1, None
    if o == 0x8F: return f"{ra} = !{rc}", 1, None
    if o in (0x91, 0x92): return f"{ra} = {'float' if o == 0x91 else 'int'}({rc})", 1, None
    if o in (0x77, 0x7F, 0x6A): return f"{ra}v = {rb}v {({0x77: '+', 0x7F: '-', 0x6A: '*'})[o]} {rc}", 1, None
    if o == 0x6B: return f"{ra}v = {rb}v * {num(n)}", 2, None
    if o == 0x6C: return f"{ra}v = {rb}v * {C / 8}", 1, None
    if o == 0x42: return f"{ra} = {var}" + (f" de {ra}" if B >> 4 in (5, 15) else ""), 1, None
    if o == 0x43: return f"{var} = {ra}", 1, None
    if o == 0x44: return f"{var} = {s8(A)}", 1, None
    if o == 0x45: return f"{var} = {A / 8}", 1, None
    if o == 0x46: return f"{var} = {num(n)}", 2, None
    if o == 0x27: return f"alvo = {rc if A else 'nulo?'}  ({A})", 1, None
    if o == 0x11: return f"parte {A}, {C} palavras", 1, None
    if o in (0x21, 0x49, 0x71): return f"{ra} = &{rb if o == 0x21 else var if o == 0x49 else num(n)} (B={B >> 4:X})", 2 if o == 0x71 else 1, None
    if o in (0x15, 0x3D, 0x65): return f"{ra} = {rb}[{rc if o == 0x15 else s8(C) if o == 0x3D else num(n)}]", 2 if o == 0x65 else 1, None
    if o in (0x16, 0x17, 0x18, 0x19): return f"{rb}[{rc}] = {[ra, s8(A), A / 8, num(n)][o - 0x16]}", 2 if o == 0x19 else 1, None
    if o in (0x3E, 0x3F, 0x40, 0x41): return f"{rb}[{s8(C)}] = {[ra, s8(A), A / 8, num(n)][o - 0x3E]}", 2 if o == 0x41 else 1, None
    if o in (0x66, 0x67, 0x68): return f"{rb}[{num(n)}] = {[ra, s8(A), A / 8][o - 0x66]}", 2, None
    if o == 0x69: return f"{rb}[{num(n)}] = {num(m.w(a + 8))}", 3, None
    if o in (0x22, 0x4A, 0x72): return f"{ra} = lista({rc if o == 0x22 else C if o == 0x4A else hex(n)})", 2 if o == 0x72 else 1, None
    if 0x96 <= o <= 0xB9:
        k = o - 0x96
        f = "." if k >= 18 else ""
        g = k % 18 // 6
        return f"{ra} = {rb} {CMP[k % 6]}{f} {rc if g == 0 else num(n) if g == 2 else C / 8 if f else s8(C)}", 2 if g == 2 else 1, None
    if 0xC8 <= o <= 0xD7 or 0xE0 <= o <= 0xEF:
        k = o & 0x1F if o >= 0xE0 else o - 0xC8
        f = "." if o >= 0xE0 else ""
        c = (CMP + ["||", "&&"])[k % 8]
        to = near(n)
        return f"se {'nao ' if k % 8 > 5 else ''}({rb} {c}{f} {rc if k < 8 else C / 8 if f else s8(C)}) -> {to:X}", 2, to
    if 0xD8 <= o <= 0xDD or 0xF0 <= o <= 0xF7:
        to = a + 12 + (s32(m.w(a + 8)) >> 2 << 2)
        c = (CMP + ["||", "&&"])[o & 7]
        return f"se {'nao ' if o & 7 > 5 else ''}({rb} {c}{'.' if o >= 0xF0 else ''} {num(n)}) -> {to:X}", 3, to
    if o in (0x78, 0x79, 0x7A):
        to = a + 4 + 4 * s16(w & 0xFFFF)
        return ("" if o == 0x78 else f"se {ra} " if o == 0x79 else f"se !{ra} ") + f"-> {to:X}", 1, to
    if o in (0x7E, 0x95): return f"chama script {near(n):X}", 2, None
    if o in (0x80, 0x81, 0x93, 0x94): return f"{rb if o in (0x80, 0x93) else ra} = F{n:06X}(r{0:02X}..)" + (" espera" if o > 0x90 else ""), 2, None
    if o == 0x82: return f"janela A+{4 * 0 + A * 256:X} B+{B * 256:X} C+{C * 256:X}", 1, None
    if o == 0x83:
        k, p, t = B, a + 16, [f"{n}..{m.w(a + 8)}"]
        for i in range(k): t.append(f"{num(m.w(p))}->{p + 8 + (s32(m.w(p + 4)) >> 2 << 2):X}"); p += 8
        return f"caso {ra} de " + ", ".join(t) + f", senao -> {a + 16 + (s32(m.w(a + 12)) >> 2 << 2):X}", (p - a) // 4, None
    if o == 0x84:
        k = m.w(a + 8) - n + 1
        if 0 < k < 512:
            t = [f"{n + i}->{a + 16 + 4 * i + 4 + (s32(m.w(a + 16 + 4 * i)) >> 2 << 2):X}" for i in range(k)]
            return f"tabela {ra} " + ", ".join(t) + f", senao -> {a + 16 + (s32(m.w(a + 12)) >> 2 << 2):X}", 4 + k, None
    if o == 0x88: return "volta", 1, None
    if o == 0x89: return "termina?", 1, None
    if o in (0x8A, 0x90): return "fim da funcao", 1, None
    if o == 0x6F: return f"dorme {n & 0xFFFF}", 2, None
    if o == 0x47: return f"dorme {C}", 1, None
    if o == 0x1F: return f"dorme {rc}", 1, None
    if o == 0xFF: return "PARADO", 1, None
    return f"?? {w:08X}" + (f" {m.text(w)!r}" if m.text(w) else ""), 1, None


def main():
    m = Memory(sys.argv[1])
    if sys.argv[2] == "--usa":
        v = int(sys.argv[3], 16)
        for a in range(0x100000, 0x1FF0000, 4):
            w = m.w(a)
            if w & 0xFFFF == v and w >> 24 in (0x42, 0x43, 0x44, 0x45, 0x46, 0x49): print(f"{a:X}  {one(m, a)[0]}")
        return
    a = int(sys.argv[2], 16)
    end = a + 4 * int(sys.argv[3][1:]) if sys.argv[3][0] == "+" else int(sys.argv[3], 16)
    while a < end:
        t, n, _ = one(m, a)
        print(f"{a:X}  {t}")
        a += 4 * n


if __name__ == "__main__":
    main()
