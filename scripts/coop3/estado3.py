#!/usr/bin/env python3
"""Prova do terceiro jogador: altera o script de criacao dos jogadores dentro de um ponto salvo (SLUS_216.61, primeira fase).

Uso: estado3.py entrada.state saida.state
Quando o jogador 2 entra, o script cria mais um personagem igual, que obedece ao mesmo controle. Ver docs/COOP-3-jogadores.md.
Os pontos salvos contem o jogo: nunca vao para o git.
"""
import struct
import sys

RAM = 0x5C4      # onde a memoria do PS2 comeca no arquivo .state
FREE = 0x90000   # area vazia que recebe o codigo extra
SPAWNS = ((0x196E1BC, 0x196E1EC), (0x196E258, 0x196E288), (0x196E3C0, 0x196E3F0))  # cria o jogador 2 e guarda em 0x7044
STORE_P2 = 0x431C7044

state = bytearray(open(sys.argv[1], "rb").read())


def get(a):
    return struct.unpack_from("<I", state, RAM + a)[0]


def put(a, w):
    struct.pack_into("<I", state, RAM + a, w & 0xFFFFFFFF)


def jump(a, to):  # salto relativo longo, em bytes
    put(a, 0x7E000000)
    put(a + 4, to - a - 8)


if any(state[RAM + FREE:RAM + FREE + 4096]):
    sys.exit("a area livre esta em uso neste ponto salvo")
p = FREE
for first, end in SPAWNS:
    words = [get(a) for a in range(first, end, 4)]
    if words[-1] != STORE_P2:
        sys.exit(f"o script nao esta em {first:#x}: outra fase ou outra versao do disco")
    start = p
    for w in words[:-1] + words:  # o personagem extra, sem guardar, e depois o jogador 2 de sempre
        put(p, w)
        p += 4
    jump(p, end)
    p += 8
    jump(first, start)
open(sys.argv[2], "wb").write(state)
