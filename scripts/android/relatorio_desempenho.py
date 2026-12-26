#!/usr/bin/env python3
"""relatorio_desempenho.py perf_*.csv [...]: resume as medições de CPU, GPU e RAM do jogo e diz o que segura a velocidade.

Com dois arquivos ou mais, compara cada um com o primeiro (antes e depois de uma otimização).
"""
import collections
import csv
import os
import sys

ADVICE = {
    'nenhum': 'O jogo mantém a velocidade. Meça a folga com: gotg.sh sem-limite',
    'GPU': 'A placa de vídeo é o limite: use resolução 1x e o visual Native. PS2_TILE=16 e PS2_GPU_STRIPS=2 mudam a forma de desenhar; compare.',
    'GPU-provavel': 'O desenho atrasa e este aparelho não informa o tempo da GPU. Teste resolução 1x; se melhorar, é a GPU.',
    'video': 'O desenho atrasa sem lotar a GPU nem um núcleo: em emulador, confira -gpu host. Teste PS2_GPU_SUBMIT_THREAD=0 e 1.',
    'CPU-emulacao': 'O processador principal do PS2 é o limite. Veja as funções com: gotg.sh perfil. Jogue mais e sincronize, para não restar código sem tradução.',
    'CPU-vu': 'A unidade vetorial é o limite. Se "programas interpretados" não for zero, rode: gotg.sh sincronizar',
    'CPU-video': 'A preparação do desenho lota um núcleo. Resolução maior não é o problema; veja as funções com: gotg.sh perfil',
    'CPU-envio-gpu': 'O envio de comandos à GPU lota um núcleo. Teste PS2_GPU_SUBMIT_THREAD=0.',
    'CPU-tiles': 'A divisão da tela em blocos lota um núcleo. Teste PS2_TILE=16.',
    'misto': 'Nenhum componente está lotado sozinho: provável troca de núcleos, processador em frequência baixa ou aquecimento.',
    'som': 'O jogo mantém a velocidade, mas a fila de som esvaziou: um quadro longo ou o núcleo do som ocupado. Veja quadro_max_ms no mesmo segundo do CSV.',
}


def load(path):
    with open(path, newline='') as f:
        rows = []
        for row in csv.DictReader(f):
            try:
                rows.append({k: v if k in ('gargalo', 'fase') else float(v) for k, v in row.items()})
            except (TypeError, ValueError):
                pass  # a última linha pode ter sido cortada
    # os primeiros segundos compilam os programas de desenho; "parado" é o menu ou a pausa
    return [r for r in rows if r['tempo_s'] > 5 and r['gargalo'] != 'parado' and r['fps'] > 0]


def mean(rows, name):
    values = [r[name] for r in rows if r[name] >= 0]
    return sum(values) / len(values) if values else None


def summary(rows):
    keys = ['fps', 'velocidade_pct', 'quadro_p99_ms', 'emu_trabalho_ms', 'espera_video_ms', 'folga_ms', 'gpu_pct', 'gpu_ms_quadro', 'cpu_total_pct', 'cpu_emulacao_pct', 'cpu_vu_pct',
            'cpu_video_pct', 'cpu_envio_pct', 'cpu_tiles_pct', 'cpu_outros_pct', 'nucleo_mhz', 'ram_mb', 'ram_pss_mb', 'ram_graficos_mb', 'ram_swap_mb', 'ram_livre_mb', 'vu_interpretado']
    out = {k: mean(rows, k) for k in keys}
    out['pior_fps'] = min(r['fps'] for r in rows)
    out['quadro_max_ms'] = max(r['quadro_max_ms'] for r in rows)
    out['ram_pico'] = max(r['ram_mb'] for r in rows)
    out['falhas'] = sum(r['falhas_pagina'] for r in rows)
    out['bateria'] = max(r['bateria_c'] for r in rows)
    out['termico'] = max(r['termico'] for r in rows)
    out['gargalos'] = collections.Counter(r['gargalo'] for r in rows)
    out['segundos'] = len(rows)
    third = max(1, len(rows) // 3)
    out['ram_sobe'] = mean(rows[-third:], 'ram_mb') - mean(rows[:third], 'ram_mb')
    return out


def show(value, unit='', digits=0):
    return 'sem dado' if value is None or value < 0 else f'{value:.{digits}f}{unit}'


def report(path, rows):
    s = summary(rows)
    print(f'\n{os.path.basename(path)}  ({s["segundos"]} segundos de jogo)')
    print(f'  Velocidade   {show(s["velocidade_pct"], "%")} do normal, {show(s["fps"], " fps", 1)} em média, pior segundo {s["pior_fps"]:.1f} fps')
    print(f'  Quadros      p99 {show(s["quadro_p99_ms"], " ms", 1)}, o mais longo {s["quadro_max_ms"]:.0f} ms')
    print(f'               emulação {show(s["emu_trabalho_ms"], " ms", 1)} + espera do vídeo {show(s["espera_video_ms"], " ms", 1)} + folga {show(s["folga_ms"], " ms", 1)}')
    print(f'  CPU          {show(s["cpu_total_pct"], "%")} (100% = um núcleo): emulação {show(s["cpu_emulacao_pct"], "%")}, VU {show(s["cpu_vu_pct"], "%")}, vídeo {show(s["cpu_video_pct"], "%")}, '
          f'envio {show(s["cpu_envio_pct"], "%")}, blocos {show(s["cpu_tiles_pct"], "%")}, outros {show(s["cpu_outros_pct"], "%")}')
    print(f'               núcleo da emulação a {show(s["nucleo_mhz"], " MHz")}; programas de VU interpretados por segundo: {show(s["vu_interpretado"])}')
    print(f'  GPU          {show(s["gpu_pct"], "%")} ocupada, {show(s["gpu_ms_quadro"], " ms", 1)} por quadro')
    print(f'  RAM          {show(s["ram_mb"], " MB")} em média, pico {s["ram_pico"]:.0f} MB; gráficos {show(s["ram_graficos_mb"], " MB")}; troca {show(s["ram_swap_mb"], " MB")}; livre no sistema {show(s["ram_livre_mb"], " MB")}')
    sound = [r for r in rows if 'som_falha_ms' in r]
    if sound:
        print(f'  Som          fila mínima {min(r["som_fila_min_ms"] for r in sound):.0f} ms; falhou em {sum(r["som_falha_ms"] >= 20 for r in sound)} s, esticado em {sum(r["som_esticado_ms"] >= 50 for r in sound)} s'
              + (f'; CPU {sum(r["cpu_som_pct"] for r in sound) / len(sound):.0f}%' if 'cpu_som_pct' in sound[0] else ''))
    if s['bateria'] >= 0:
        print(f'  Temperatura  bateria até {s["bateria"]:.0f} °C, nível térmico {show(s["termico"])} de 6')

    print('\n  O que segura o jogo:')
    for name, count in s['gargalos'].most_common(3):
        print(f'   {count * 100 // s["segundos"]:3d}% do tempo  {name}: {ADVICE.get(name, "")}')
    if s['segundos'] >= 60 and s['ram_sobe'] > 40:
        print(f'   A RAM subiu {s["ram_sobe"]:.0f} MB do começo ao fim: se continuar subindo na mesma cena, há vazamento (gotg.sh memoria)')
    if s['ram_livre_mb'] is not None and s['ram_livre_mb'] < 300:
        print('   Pouca RAM livre no sistema: o Android pode fechar o jogo. Feche outros apps ou dê mais memória ao emulador')
    if s['falhas'] > s['segundos'] * 50:
        print('   Muitas leituras de página no disco: falta memória ou a ISO está em armazenamento lento')
    if s['termico'] >= 2:
        print('   O aparelho esquentou e reduziu a velocidade: compare só medições feitas com ele frio')
    return s


def compare(first, second):
    print('\n  Comparado ao primeiro arquivo:')
    for name, key, unit, better_up in (('Velocidade', 'velocidade_pct', '%', True), ('Emulação por quadro', 'emu_trabalho_ms', ' ms', False), ('GPU por quadro', 'gpu_ms_quadro', ' ms', False),
                                       ('CPU total', 'cpu_total_pct', '%', False), ('p99 dos quadros', 'quadro_p99_ms', ' ms', False), ('RAM', 'ram_mb', ' MB', False)):
        a, b = first[key], second[key]
        if a is None or b is None or a <= 0:
            continue
        change = (b - a) / a * 100
        word = 'igual' if abs(change) < 2 else 'melhor' if (change > 0) == better_up else 'pior'
        print(f'   {name:20s} {a:.1f} -> {b:.1f}{unit}  ({change:+.0f}%, {word})')


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    first = None
    for path in sys.argv[1:]:
        rows = load(path)
        if not rows:
            print(f'{path}: medição curta demais, jogue pelo menos 10 segundos')
            continue
        s = report(path, rows)
        if first is None:
            first = s
        else:
            compare(first, s)


main()
