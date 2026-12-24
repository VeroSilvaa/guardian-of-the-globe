#!/usr/bin/env python3
"""Leva o controle ligado no PC para o emulador: le os eventos do Linux e os repete em um controle virtual do Android.

Uso: controle.py <adb e suas opcoes>     (o gotg.sh controle chama assim). Ctrl+C desliga o controle virtual.
"""
import fcntl, glob, json, os, struct, subprocess, sys, time

EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
BTN_SOUTH = 0x130
EVENT = struct.Struct("llHHi")


def ioctl_read(fd, number, size):
    data = bytearray(size)
    fcntl.ioctl(fd, (2 << 30) | (size << 16) | (ord("E") << 8) | number, data)
    return bytes(data)


def bits(data):
    return [i for i in range(len(data) * 8) if data[i // 8] >> (i % 8) & 1]


def find():
    for path in sorted(glob.glob("/dev/input/by-id/*-event-joystick") + glob.glob("/dev/input/by-path/*-event-joystick")):
        try:
            fd = os.open(path, os.O_RDONLY)
        except OSError:
            continue
        keys, axes = bits(ioctl_read(fd, 0x20 + EV_KEY, 96)), bits(ioctl_read(fd, 0x20 + EV_ABS, 8))
        if BTN_SOUTH in keys and 0 in axes:
            return fd, keys, axes
        os.close(fd)
    return None


def main():
    found = find()
    if not found:
        sys.exit("ERRO: nenhum controle ligado no PC (ou sem permissao para ler /dev/input)")
    fd, keys, axes = found
    bus, vendor, product, _ = struct.unpack("4H", ioctl_read(fd, 0x02, 8))
    info = []
    for code in axes:
        value, low, high, fuzz, flat, resolution = struct.unpack("6i", ioctl_read(fd, 0x40 + code, 24))
        info.append({"code": code, "info": {"value": value, "minimum": low, "maximum": high, "fuzz": fuzz, "flat": flat, "resolution": resolution}})
    android = subprocess.Popen(sys.argv[1:] + ["shell", "uinput", "-"], stdin=subprocess.PIPE)

    def send(command):
        android.stdin.write((json.dumps(command) + "\n").encode())
        android.stdin.flush()

    try:
        send({"id": 1, "command": "register", "name": "Controle do PC", "vid": vendor, "pid": product, "bus": "usb",
              "configuration": [{"type": 100, "data": [EV_KEY, EV_ABS]}, {"type": 101, "data": keys}, {"type": 103, "data": axes}], "abs_info": info})
        time.sleep(1)
        print("controle %04x:%04x ligado ao Android. Ctrl+C para desligar." % (vendor, product), flush=True)
        batch = []
        while android.poll() is None:
            data = os.read(fd, EVENT.size * 64)
            for _, _, kind, code, value in EVENT.iter_unpack(data):
                if kind in (EV_KEY, EV_ABS):
                    batch += [kind, code, value]
                elif kind == EV_SYN and code == 0 and batch:
                    send({"id": 1, "command": "inject", "events": batch + [EV_SYN, 0, 0]})
                    batch = []
        print("o Android fechou o controle virtual")
    except KeyboardInterrupt:
        pass
    except OSError as e:
        print("controle desligado:", e.strerror)
    finally:
        try:
            android.stdin.close()
        except OSError:
            pass
        android.terminate()


main()
