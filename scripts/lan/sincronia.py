"""Sincronia do LAN numa partida de verdade: host e cliente andam, batem e apanham (comandos sorteados com semente fixa), e os dois lados anotam a
cada 5 quadros todos os personagens, inimigos e objetos da fase e os dados dos jogadores (PS2_DIARY). No fim compara os diarios registro a registro,
as imagens e o estado completo da maquina. Nada de Saves e tocado (os pontos salvos so sao lidos).
Uso: python scripts/lan/sincronia.py [caso ...]"""
import hashlib, os, random, re, shutil, struct, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

RAIZ = Path(__file__).resolve().parents[2]
EXE, ISO = RAIZ / "build/native-ben10/ps2run", next((RAIZ / "game").glob("*.iso"))
P = RAIZ / "games/ben10/states/coop3"
COOP3 = {"chefe": "1"}  # o LAN e so para 2: o coop de 3 fica desligado, menos neste ponto salvo, que foi feito com ele
# nome: (ponto salvo, quadros, ambiente so do cliente)
CASOS = {
    "luta": (P / "luta.state", 1800, {}),
    "chefe": (P / "chefe3.state", 1800, {}),
    "coop": (P / "coop.state", 1800, {}),
    "diferentes": (P / "luta.state", 1800, {"PS2_SCALE": "2", "PS2_LANGUAGE": "en"}),  # o cliente com outra resolucao e outro idioma
    "rede_ruim": (P / "luta.state", 1500, {"PS2_LAN_LOSS": "10", "PS2_LAN_JITTER": "20"}),
    "controle": (P / "luta.state", 1500, {"PS2_LAN_WRONG": "+600"}),  # um comando errado de proposito: tem de aparecer e ser corrigido
}
# roteiros: (quadro depois do comeco, comando, valor, duracao). A carta de Sumo esta logo a direita do jogador 1 em carta2.state
ENTRA = [(60, "start", None, 4), (140, "cross", None, 4), (200, "cross", None, 4)]  # Start entra e abre a pausa; X a fecha
FECHA = [(q, "cross", None, 4) for q in (400, 440)]  # o aviso da carta
ROTEIROS = {
    "carta_host": ([(30, "lx", 255, 45), (200, "cross", None, 4), (240, "cross", None, 4), (560, "lx", 255, 40)],
                   [(q + 260, o, v, n) for q, o, v, n in ENTRA]),  # o host pega antes de o jogador 2 entrar
    "carta_cliente": (FECHA, ENTRA + [(500, "lx", 255, 60)]),  # o jogador 2 aparece em cima da carta e a pega
    "queda": (FECHA + [(500, "lx", 0, 70)], ENTRA + [(560, "lx", 255, 40), (640, "square", None, 6)]),  # o host cai e volta; o cliente continua jogando
}
DEPOIS = [(q + 700, o, v, n) for q, o, v, n in ENTRA]
PULA = [(150, "cross", None, 4), (190, "start", None, 4), (230, "cross", None, 4)]
CENAS = {  # a cena do chefe que se levanta: ate ao fim, o host aperta X e Start, o cliente aperta X e Start
    "cena": ([(1000, "lx", 0, 40)], DEPOIS),
    "cena_host_pula": (PULA + [(1000, "lx", 0, 40)], DEPOIS),
    "cena_cliente_pula": ([(1000, "lx", 0, 40)], PULA + DEPOIS),
}
CASOS.update({n: (P / "carta2.state", 800, {}) for n in ROTEIROS})
CASOS.update({n: (P / "cena1.state", 1150, {}) for n in CENAS})
CASOS["poder"] = (P / "vermelho.state", 3600, {})  # o Poder Atomico (dano em dobro por um tempo) ja pego
BOLA, TRI = [(320, "circle", None, 6)], [(514, "triangle", None, 6)]
PERTO = ENTRA + [(265, "ly", 0, 22)]  # o cliente entra e vai ate junto do icone (de longe, a bola e so a esquiva dele)
ERRADO = [(q, b, None, 6) for q, b in ((470, "square"), (490, "cross"), (514, "triangle"), (530, "circle"))]
EVENTOS = {  # o chefe caido espera a bola; quem a aperta primeiro faz o evento sozinho (depois vem o triangulo), o outro so assiste
    "evento_host": (BOLA + TRI, PERTO),
    "evento_cliente": ([], PERTO + BOLA + TRI),
    "evento_host_atrapalha": (BOLA + ERRADO, PERTO + BOLA[:0] + TRI),  # o host erra e o cliente aperta certo: tem de falhar
    "evento_cliente_atrapalha": (BOLA + TRI, PERTO + ERRADO),  # o cliente aperta tudo: nao pode mudar nada
    "evento_host_ajuda": (TRI, PERTO + BOLA),  # o cliente comeca e nao termina, o host aperta por ele: tem de falhar
    "evento_juntos": (BOLA + TRI, PERTO + BOLA + TRI),
}
ACERTA = {"evento_host": 1, "evento_cliente": 1, "evento_host_atrapalha": 0, "evento_cliente_atrapalha": 1, "evento_host_ajuda": 0, "evento_juntos": 1}
CASOS.update({n: (P / "evento.state", 1300, {}) for n in EVENTOS})
CASOS["monstro"] = (P / "monstro.state", 2400, {})  # a entrada do chefe e a luta desde a barra cheia
ROTEIROS.update(CENAS)
ROTEIROS.update(EVENTOS)
CASOS["salvar"] = (P / "final.state", 3700, {})  # a cena do fim da fase e o save no cartao: vai para o do host, e o do cliente fica como estava
PULO = [("lx", 230, 0, 85), ("ly", 0, 0, 85), ("cross", None, 8, 8), ("cross", None, 25, 8)]  # da plataforma do ponto salvo ate o item
pulo = lambda q: [(q + d, o, v, n) for o, v, d, n in PULO]
ITENS = {
    "item_host": (pulo(60) + [(300, "cross", None, 4), (340, "cross", None, 4)], [(q + 400, o, v, n) for q, o, v, n in ENTRA]),
    "item_cliente": ([(420, "cross", None, 4), (460, "cross", None, 4)],
                     ENTRA + [(250, "ly", 0, 18)] + [(q, o, 215 if o == "lx" else v, n) for q, o, v, n in pulo(268)] + [(430, "lx", 190, 30), (430, "ly", 0, 30)]),  # um passo antes (o Ben pula mais curto que o alien do host), e da beirada ate o item
    "rocha": ([(330, "lx", 255, 60), (345, "cross", None, 8), (362, "cross", None, 8)], ENTRA + [(330, "lx", 255, 60), (350, "cross", None, 8), (367, "cross", None, 8)]),  # o cliente entra com a pedra caindo; os dois pulam nela
}
CASOS.update({n: (P / "especial.state", 800, {}) for n in ITENS if n.startswith("item")})
CASOS["rocha"] = (P / "rocha.state", 800, {})
ROTEIROS.update(ITENS)
M = RAIZ / "games/ben10/states/minipc"  # as fases do save nativo do MINI-PC: Grand Canyon, Area 51, Mesa Verde, Cratera do Meteoro e Represa Hoover
FASES = ["canyon", "area51", "mesa", "cratera", "hoover"]
CASOS.update({n: (M / f"{n}.state", 1800, {}) for n in FASES})
# do mapa: o cliente aperta de tudo (nao pode mudar nada), o host escolhe o Grand Canyon, a fase carrega nos dois e o cliente entra
CASOS["mapa"] = (M / "mapa.state", 2400, {})
ROTEIROS["mapa"] = ([(60, "right", None, 4), (180, "cross", None, 4), (260, "cross", None, 4), (340, "cross", None, 4), (560, "cross", None, 4), (660, "cross", None, 4), (2100, "lx", 255, 60)],
                    [(20, "left", None, 4), (100, "up", None, 4), (130, "cross", None, 4), (150, "triangle", None, 4), (1500, "start", None, 4), (1600, "cross", None, 4), (1660, "cross", None, 4), (2000, "lx", 0, 60)])
# troca de fase: com os dois jogando, o host volta ao mapa e escolhe outra vez; o cliente nao aperta mais nada e tem de estar na fase nova
CASOS["troca"] = (M / "canyon.state", 2600, {})
ROTEIROS["troca"] = ([(400, "start", None, 4), (450, "down", None, 4), (480, "down", None, 4), (520, "cross", None, 4), (620, "cross", None, 4)]
                     + [(q, "cross", None, 4) for q in range(900, 1900, 90)] + [(2400, "lx", 255, 60)], ENTRA)
VOLTA = [(q, o, v, n) for q, o, v, n in ROTEIROS["troca"][0]]
CASOS["troca_saiu"] = (M / "canyon.state", 3300, {})  # o cliente sai pela pausa (Tirar Jogador 2) antes: nao pode voltar sozinho na fase nova
ROTEIROS["troca_saiu"] = ([(q + 700, o, v, n) for q, o, v, n in VOLTA], ENTRA + [(300, "start", None, 4), (350, "up", None, 4), (390, "cross", None, 4)])
CARTOES = {"salvar": (P / "final.ps2", P / "outro.ps2"), "troca": (M / "ben10_mini.ps2", P / "outro.ps2"), "troca_saiu": (M / "ben10_mini.ps2", P / "outro.ps2")}


def espera_sala(log, limite=40):  # no Linux um IP sem ninguem recusa na hora: o cliente so abre depois de a sala estar aberta
    fim = time.time() + limite
    while time.time() < fim and "the room is open" not in log.read_text(errors="replace"):
        time.sleep(0.1)


def barra(arquivo):
    """Quantos pontos da barra de vida do chefe (embaixo da tela) estao cheios, numa foto; None sem a barra."""
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", b := arquivo.read_bytes())
    w, h, o, melhor = int(m[1]), int(m[2]), m.end(), 0
    for y in range(h * 87 // 100, h * 98 // 100):
        l = b[o + 3 * w * y : o + 3 * w * (y + 1)]
        melhor = max(melhor, sum(1 for x in range(w // 6, w * 5 // 6) if l[3 * x] > 130 and l[3 * x + 1] < 190 and l[3 * x + 2] < 20))
    return melhor if melhor > 8 else None


BOTOES = {0x1: "select", 0x8: "start", 0x10: "up", 0x20: "right", 0x40: "down", 0x80: "left", 0x100: "l2", 0x200: "r2", 0x400: "l1", 0x800: "r1", 0x1000: "triangle", 0x2000: "circle", 0x4000: "cross", 0x8000: "square"}


def gravado(arquivo, de, ate, soma=0):
    """Os comandos do jogador 1 numa gravacao do jogo (.inputs), do quadro `de` ao `ate`, como --press e --axis, `soma` quadros depois."""
    linhas = [l.split() for l in arquivo.read_text().splitlines() if l.startswith("p1 ")]
    l, abertos = [], {}
    for q, bits, eixos in [(int(x[1]), int(x[2], 16), [int(v) for v in x[3:7]]) for x in linhas] + [(ate, 0, [128, 127, 128, 127])]:
        agora = {**{n: None for b, n in BOTOES.items() if bits & b}, **{n: v for n, v in zip(("rx", "ry", "lx", "ly"), eixos) if v not in (127, 128)}}
        q = min(q, ate)
        for n, (ini, v) in list(abertos.items()):
            if n not in agora or agora[n] != v:
                del abertos[n]
                if ini >= de and q > ini:
                    l += ["--press", f"{ini + soma}:{n}:{q - ini}"] if v is None else ["--axis", f"{ini + soma}:{n}:{v}:{q - ini}"]
        for n, v in agora.items():
            abertos.setdefault(n, (q, v))
    return l


def roteiro(c0, passos):
    return [x for q, o, v, n in passos for x in (["--press", f"{c0 + q}:{o}:{n}"] if v is None else ["--axis", f"{c0 + q}:{o}:{v}:{n}"])]


def joga(c0, fim, semente, cliente):
    r, l = random.Random(semente), []
    if cliente:
        l += ["--press", f"{c0 + 60}:start:4", "--press", f"{c0 + 140}:cross:4", "--press", f"{c0 + 200}:cross:4"]
    q = c0 + 260
    while q < fim:
        n = r.randint(25, 70)  # um rumo, e golpes enquanto anda
        l += ["--axis", f"{q}:lx:{r.choice([0, 40, 128, 216, 255])}:{n}", "--axis", f"{q}:ly:{r.choice([0, 0, 40, 128, 216, 255])}:{n}"]
        for g in range(q, q + n, 14):
            l += ["--press", f"{g}:{r.choices(['square', 'triangle', 'cross', 'circle', 'r1', 'l1'], [9, 5, 3, 1, 1, 1])[0]}:5"]
        q += n
    return l


def le(arquivo):
    d = struct.unpack(f"<{arquivo.stat().st_size // 4}I", arquivo.read_bytes()[: arquivo.stat().st_size // 4 * 4])
    i, blocos = 0, {}
    while i + 6 <= len(d) and d[i] == 0x52414944:
        quadro, n, js = d[i + 1], d[i + 2], d[i + 3 : i + 6]
        i += 6
        objetos = {d[k]: d[k + 1 : k + 9] for k in range(i, i + 9 * n, 9)}
        i += 9 * n
        jogadores = {}
        while i < len(d) and d[i] != 0x52414944:
            jogadores[js.index(d[i])] = d[i + 1 : i + 577]
            i += 577
        blocos[quadro] = (objetos, jogadores)  # um quadro repetido (estado reenviado): vale o ultimo
    return blocos


def sem_video(e):  # o estado sem a secao da placa de video, que muda com a resolucao
    gs, gif = e.rfind(b"gs\0\0\0\0\0\0", 0x2000000, 0x2100000), e.rfind(b"gif\0\0\0\0\0")
    assert 0 < gs < gif
    return e[:gs] + e[gif:]


def caso(nome, porta):
    ponto, quadros, so_cliente = CASOS[nome]
    pasta = Path(tempfile.gettempdir()) / "gotg_lan" / ("sinc_" + nome)
    pasta.mkdir(parents=True, exist_ok=True)
    for f in pasta.glob("*/*.ppm"):
        f.unlink()
    r = subprocess.run([EXE, "--disc", ISO, "--game-dir", RAIZ / "games/ben10", "--load-state", ponto, "--frames", "1"], capture_output=True, text=True, errors="replace", timeout=60)
    c0 = int(re.search(r"loaded frame (\d+)", r.stderr).group(1))
    fim, procs, t = c0 + quadros, [], time.time()
    for lado in ("host", "cliente"):
        cli = lado == "cliente"
        (pasta / lado).mkdir(exist_ok=True)
        for f in (pasta / f"{lado}.ps2", pasta / f"{lado}.diario", pasta / f"{lado}.state"):
            f.unlink(missing_ok=True)
        if nome in CARTOES:
            shutil.copy(CARTOES[nome][cli], pasta / f"{lado}.ps2")
        amb = {**os.environ, "PS2_COOP3": COOP3.get(nome, "0"), "PS2_LANGUAGE": "pt", "PS2_GPU_BACKEND": "vulkan", "PS2_LAN_PORT": str(porta), "PS2_LAN": "join:127.0.0.1" if cli else "host",
               "PS2_DIARY": str(pasta / f"{lado}.diario"), **(so_cliente if cli else {})}
        if "PS2_LAN_WRONG" in amb:
            amb["PS2_LAN_WRONG"] = str(c0 + int(amb["PS2_LAN_WRONG"]))
        args = [EXE, "--disc", ISO, "--game-dir", RAIZ / "games/ben10", "--memcard", pasta / f"{lado}.ps2", "--quick-dir", pasta / lado, "--frames", fim + (30 if cli else 1),  # (o host acaba primeiro: sem o cliente ele voltaria ao comeco e gravaria por cima do diario)
               
                "--frame-every", 40 if nome in ROTEIROS or nome in ("monstro", "hoover") else 200, "--frames-dir", pasta / lado, "--save-state", f"{fim - 10}:{pasta / (lado + '.state')}"]
        if not cli:
            args += ["--load-state", ponto]
        args += (gravado(P / "final.inputs", c0 + 1, fim) if not cli else []) if nome == "salvar" else roteiro(c0, ROTEIROS[nome][cli]) if nome in ROTEIROS else joga(c0, fim - 30, 7 if cli else 3, cli)
        procs.append(subprocess.Popen([str(a) for a in args], env=amb, stdout=subprocess.DEVNULL, stderr=open(pasta / f"{lado}.log", "wb")))
        if not cli:
            espera_sala(pasta / "host.log")
    try:
        procs[0].wait(max(1, 110 - (time.time() - t)))
        time.sleep(1)
    except subprocess.TimeoutExpired:
        pass
    for p in procs:
        p.kill()
        p.wait()
    h, c = le(pasta / "host.diario"), le(pasta / "cliente.diario")
    log = (pasta / "host.log").read_text(errors="replace")
    comuns = [q for q in sorted(h) if q in c and q > c0 + 5]
    ruins = [q for q in comuns if h[q] != c[q]]
    registros = sum(len(h[q][0]) for q in comuns)
    vistos = {(k, o[1]) for q in comuns for k, o in h[q][0].items()}
    sumiram = {k for q, z in zip(comuns, comuns[1:]) for k in h[q][0] if k not in h[z][0]}
    com2 = sum(1 for q in comuns if 1 in h[q][1])
    imgs = sorted(f.name for f in (pasta / "host").glob("*.ppm") if (pasta / "cliente" / f.name).exists() and int(re.search(r"(\d+)\.ppm", f.name).group(1)) > c0 + 5)
    im_iguais = sum((pasta / "host" / n).read_bytes() == (pasta / "cliente" / n).read_bytes() for n in imgs)
    ests = [pasta / f"{l}.state" for l in ("host", "cliente")]
    if all(e.exists() for e in ests):
        a, b = (e.read_bytes() for e in ests)
        if nome == "diferentes":
            a, b = sem_video(a), sem_video(b)
        estado = "igual" if a == b else "DIFERENTE"
    else:
        estado = "FALTA"
    difs = log.count("[lan] DIFFERENT")
    ok = len(comuns) > quadros // 5 * 0.9 and not ruins and not difs and com2 > (-1 if nome == "salvar" else 0 if nome in CENAS or nome in ("mapa", "troca", "troca_saiu") or nome in ITENS else len(comuns) // 2) and estado == "igual" and (im_iguais == len(imgs) or nome == "diferentes")
    if nome in EVENTOS or nome in ("chefe", "monstro", "hoover"):
        bh, bc = ([barra(pasta / l / f) for f in imgs] for l in ("host", "cliente"))
        ok = ok and bh == bc and any(bh)
        if nome in ACERTA:  # um evento feito ate o fim tira um pedaco da barra
            certo = 200 < max(x or 0 for x in bh[-6:]) < 280
            ok = ok and certo == bool(ACERTA[nome])
            estado += f"; evento {'acertado' if certo else 'falhou'}"
        estado += f"; barra do chefe {'igual' if bh == bc else 'DIFERENTE'} em {sum(x is not None for x in bh)} fotos: {' '.join('-' if x is None else str(x) for x in bh)}"
    if nome in ROTEIROS and nome not in EVENTOS:  # quem devia andar andou? (uma pausa aberta deixaria tudo igual sem provar nada)
        quem = 1 if nome in ("carta_cliente", "item_cliente") else 0
        lugar = [struct.unpack("<f", struct.pack("<I", h[q][1][quem][0x50 // 4]))[0] for q in comuns if q >= c0 + (20 if nome in ("carta_host", "item_host") else 250 if nome == "item_cliente" else 290) and quem in h[q][1]]
        andou = max(lugar) - min(lugar) if lugar else 0
        ok = ok and andou > 2
        estado += f"; jogador {quem + 1} andou {andou:.1f}"
    if nome.startswith("item"):  # o Aumento de Cristal Crono estava la no comeco e nao esta no fim
        real = lambda w: struct.unpack("<f", struct.pack("<I", w))[0]
        la = [{k for k, o in h[q][0].items() if abs(real(o[3]) - 249.3) < 0.1 and abs(real(o[5]) + 17.7) < 0.1} for q in (comuns[0], comuns[-1])]
        ok = ok and len(la[0]) > len(la[1])  # pela posicao: depois de uma derrota a fase volta com outros numeros
        estado += f"; item {'pego' if len(la[0]) > len(la[1]) else 'NAO pego'} ({len(la[0])} -> {len(la[1])})"
    if nome == "salvar":  # o cliente ve o video do fim da fase, e nao o "Aguarde"
        filme = "a film begins" in log and "the film is over" in log
        ok = ok and filme
        estado += f"; video {'visto pelos dois' if filme else 'NAO reconhecido'}"
    if nome.startswith("troca"):
        la = 1 in h[comuns[-1]][1]
        ok = ok and la == (nome == "troca")
        estado += f"; jogador 2 na fase nova: {'sim' if la else 'nao'}"
    if nome in CARTOES:
        novo, dele = ((pasta / f"{l}.ps2").read_bytes() != CARTOES[nome][i].read_bytes() for i, l in enumerate(("host", "cliente")))
        ok = ok and novo and not dele
        estado += f"; cartao do host {'gravado' if novo else 'NAO gravado'}, o do cliente {'MUDOU' if dele else 'intacto'}"
    if nome == "queda" or nome in CENAS:  # a volta de uma queda nao e o menu: o cliente nao pode ver "Aguarde" nem perder os botoes
        ok = ok and log.count("the host's menus") == 1
    if nome == "controle":
        ok = 1 <= difs <= 2 and 0 < len(ruins) < 60 and ruins[-1] < fim - 300 and estado == "igual"  # o diario ve, e o estado reenviado corrige
    return ok, (f"{nome}: {len(comuns)} momentos, {registros} registros de {len(vistos)} objetos ({len(sumiram)} sumiram: mortos, quebrados ou coletados), jogador 2 em "
                f"{com2}; momentos diferentes {len(ruins)}{' desde ' + str(ruins[0]) if ruins else ''}; soma: {difs} alarmes; imagens iguais {im_iguais}/{len(imgs)}; "
                f"estado final {estado}; {time.time() - t:.0f} s")


if __name__ == "__main__":
    nomes = sys.argv[1:] or list(CASOS)
    with ThreadPoolExecutor(min(len(nomes), 3)) as ex:
        res = list(ex.map(caso, nomes, range(9500, 9500 + len(nomes))))
    for ok, texto in res:
        print("OK   " if ok else "FALHA", texto)
    sys.exit(0 if all(r[0] for r in res) else 1)
