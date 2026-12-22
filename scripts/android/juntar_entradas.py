#!/usr/bin/env python3
"""juntar_entradas.py entries.txt misses.txt: acrescenta à tradução os endereços que o jogo procurou no aparelho e não achou."""
import os
import sys


def token(text):
    name, _, at = text.rpartition(':')
    return (name + ':' if name else '') + '%x' % int(at, 16)


def tokens(path):
    out = set()
    if os.path.exists(path):
        with open(path) as f:
            for word in f.read().split():
                try:
                    out.add(token(word))
                except ValueError:
                    print(f'ignorado: {word!r}')  # uma linha cortada no meio por uma queda
    return out


def main():
    entries, misses = sys.argv[1:3]
    new = sorted(tokens(misses) - tokens(entries))
    with open(entries, 'a') as f:
        f.writelines(t + '\n' for t in new)
    print(f'{len(new)} pontos novos de código')


main()
