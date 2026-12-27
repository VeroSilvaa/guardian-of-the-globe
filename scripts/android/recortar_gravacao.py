#!/usr/bin/env python3
"""recortar_gravacao.py partida.inputs ponto.state saida.inputs: a gravação de uma partida a partir de um ponto salvo no meio dela.
Repita com --load-state ponto.state --memcard <cópia de ponto.state.ps2> --replay saida.inputs --replay-continue.
O quadro é lido de dentro do ponto: o do nome (..._f37820.state) pode estar um atrás, e aí a repetição não começa.
As somas de verificação saem da gravação: cada uma depende de todas as anteriores, desde o quadro 0, e nunca conferem a partir do meio."""
import os, re, struct, sys
run, state, out = sys.argv[1:4]
named = int(re.search(r'_f0*(\d+)\.state$', state).group(1))
after_memory = (32 << 20) + (16 << 10)  # a memória do PS2 e a rápida; o número do quadro vem logo depois (machine_state em system.cpp)
with open(state, 'rb') as f:
    f.seek(after_memory)
    near = f.read(4096)
found = [n for n in range(named, named + 8) if struct.pack('<Q', n) in near]
if len(found) != 1: sys.exit(f'o quadro do ponto não foi achado perto de {named}: {found}')
first = found[0]
head, held, rest = [], {}, []
for line in open(run, encoding='utf-8', errors='replace'):
    part = line.split()
    if part and part[0] == 'h': continue
    if len(part) > 1 and re.fullmatch(r'p\d|e|c', part[0]) and part[1].isdigit():
        if int(part[1]) > first: rest.append(line)
        elif part[0].startswith('p'): held[part[0]] = f'{part[0]} {first + 1} ' + ' '.join(part[2:]) + '\n'
    elif rest: rest.append(line)
    elif part and part[0] == 'start': head.append(f'start state {os.path.basename(state)} frame {first}\n')
    elif part and part[0] == 'card': head.append('card state\n')
    else: head.append(line)
open(out, 'w', encoding='utf-8').writelines(head + list(held.values()) + rest)
