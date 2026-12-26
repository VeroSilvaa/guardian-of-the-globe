"""Testa o LAN com duas instancias do jogo neste PC (127.0.0.1), sem janela: host e cliente jogam por controles virtuais e as somas de
verificacao dos dois lados tem de bater. Os casos rodam ate 3 por vez (com 10 jogos abertos a placa integrada perde o dispositivo), cada um na sua porta e na sua pasta; nada de Saves e tocado.
Uso: python scripts/lan/teste.py [caso ...]"""
import os, re, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

RAIZ = Path(__file__).resolve().parents[2]
EXE = RAIZ / "build/native-ben10/ps2run"
ISO = next((RAIZ / "game").glob("*.iso"))
PONTOS = RAIZ / "games/ben10/states/coop3"
# nome: (ponto salvo do host, quadros, ambiente do host, ambiente do cliente, o cliente sai no quadro N)
CASOS = {
    "limpo": ("usuario.state", 1500, {}, {}, 0),
    "luta": ("luta.state", 1200, {}, {}, 0),
    "ruim": ("usuario.state", 900, *[{"PS2_LAN_LOSS": "15", "PS2_LAN_LAG": "15", "PS2_LAN_JITTER": "25"}] * 2, 0),
    "saida": ("usuario.state", 900, {}, {}, 750),  # o cliente fecha: o host volta ao ponto de antes
    "divergencia": ("usuario.state", 1400, {}, {"PS2_LAN_BREAK": "+400"}, 0),  # estragada de proposito: tem de ser vista e corrigida
    "host_sai": ("usuario.state", 700, {}, {}, 0),  # o cliente volta ao jogo dele
    "volta": ("usuario.state", 2500, *[{"PS2_LAN_AUTO": "1"}] * 2, 300),  # o cliente fecha, o host volta ao comeco e outro entra
}
BOTOES = ["square", "cross", "left", "square", "right", "r1", "up", "square", "down", "cross"]


def espera_sala(log, limite=40):  # no Linux um IP sem ninguem recusa na hora: o cliente so abre depois de a sala estar aberta
    fim = time.time() + limite
    while time.time() < fim and "the room is open" not in log.read_text(errors="replace"):
        time.sleep(0.1)


def inicio(ponto):  # o quadro em que o ponto salvo comeca, lido pelo proprio jogo
    r = subprocess.run([EXE, "--disc", ISO, "--game-dir", RAIZ / "games/ben10", "--load-state", PONTOS / ponto, "--frames", "1"], capture_output=True, text=True, errors="replace", timeout=60)
    return int(re.search(r"loaded frame (\d+)", r.stderr).group(1))


def aperta(comeco, fim, passo, entra):
    lista = []
    if entra:  # Start entra na fase e abre a pausa; X a fecha
        lista += ["--press", f"{comeco + 120}:start:4", "--press", f"{comeco + 200}:cross:4", "--press", f"{comeco + 260}:cross:4"]
    for i, q in enumerate(range(comeco + 320, fim, passo)):
        lista += ["--press", f"{q}:{BOTOES[(i * (3 if entra else 1)) % len(BOTOES)]}:{passo // 2}"]
    return lista


def caso(copia, porta):
    nome = copia.split('#')[0]  # host_sai#2: o mesmo caso mais uma vez
    ponto, quadros, amb_h, amb_c, sai = CASOS[nome]
    pasta = Path(tempfile.gettempdir()) / "gotg_lan" / copia
    pasta.mkdir(parents=True, exist_ok=True)
    c0 = inicio(ponto)
    fim = c0 + quadros
    base = {**os.environ, "PS2_COOP3": "0", "PS2_LAN_PORT": str(porta), "PS2_GPU_BACKEND": "vulkan"}
    comum = ["--disc", ISO, "--game-dir", RAIZ / "games/ben10"]
    procs, logs = [], []

    def abre(lado):
        cartao = pasta / f"{lado}.ps2"
        cartao.unlink(missing_ok=True)
        host = lado == "host"
        amb = {**base, "PS2_LAN": "host" if host else "join:127.0.0.1", **(amb_h if host else amb_c)}
        args = [EXE, *comum, "--memcard", cartao, "--quick-dir", pasta / lado, "--frames", str(fim if host or not sai else c0 + sai)]
        if host:
            args += ["--load-state", PONTOS / ponto, "--rtc", "1700000000"]
        args += aperta(c0, fim, 40 if host else 34, not host)
        log = pasta / f"{lado}.log"
        logs.append(log)
        if nome == "host_sai" and not host:
            args[args.index("--frames") + 1] = "10000000"
        for k, v in amb.items():
            if k == "PS2_LAN_BREAK":
                amb[k] = str(c0 + int(v))
        procs.append(subprocess.Popen([str(a) for a in args], env=amb, stdout=subprocess.DEVNULL, stderr=open(log, "wb")))
    t = time.time()
    abre("host")
    espera_sala(logs[0])
    abre("cliente")
    if nome == "volta":
        procs[1].wait(60)
        sai = 0  # o segundo cliente vai ate o fim
        abre("cliente2")
    if nome == "host_sai":  # sozinho de novo, tem de continuar rodando
        procs[0].wait(60)
        limite = time.time() + 30
        while time.time() < limite and "back in this machine's own game" not in logs[1].read_text(errors="replace"):
            time.sleep(0.2)
        print(f"{copia}: o cliente voltou ao jogo dele {time.time() - limite + 30:.1f} s depois de o host fechar")
        time.sleep(2)
        vivo = procs[1].poll() is None
        procs[1].kill()
    for p in procs:
        try:
            p.wait(max(1, 150 - (time.time() - t)))
        except subprocess.TimeoutExpired:
            p.kill()
            print(f"{nome}: parou por tempo")
    h, c = (l.read_text(errors="replace") for l in logs[:2])
    iguais = [int(x) for x in re.findall(r"same game on both sides up to (\d+)", h)]
    difs = re.findall(r"\[lan\] DIFFERENT.*", h)
    em_passo = "in step from" in c
    ate = max(iguais, default=0) - c0
    alvo = (sai or quadros) - 750
    ok = em_passo and not difs and ate >= min(alvo, 600)
    if nome == "divergencia":
        ok = len(difs) == 1 and ate >= 900 and c.count("in step from") == 2
    elif nome == "host_sai":
        ok = em_passo and not difs and vivo and "back in this machine's own game" in c and "halted" not in c
    elif nome == "volta":
        ok = not difs and "is gone" in h and "back in this machine's own game" in h and "in step from" in logs[2].read_text(errors="replace") and h.count("goes out") >= 2 and ate >= 1200
    elif sai:
        ok = ok and "is gone" in h and "back in this machine's own game" in h and "frame limit" in h
    return copia, ok, f"iguais por {ate} quadros, {len(difs)} diferencas, {time.time() - t:.0f} s, registros em {pasta}", difs[:1]


if __name__ == "__main__":
    nomes = sys.argv[1:] or list(CASOS)
    with ThreadPoolExecutor(min(len(nomes), 3)) as ex:
        res = list(ex.map(caso, nomes, range(9200, 9200 + len(nomes))))
    for nome, ok, texto, difs in res:
        print(f"{'OK   ' if ok else 'FALHA'} {nome}: {texto}", *difs, sep="\n      " if difs else "")
    sys.exit(0 if all(r[1] for r in res) else 1)
