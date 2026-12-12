#!/usr/bin/env python3
import fnmatch
import json
import os
import subprocess
import sys
import threading
import time
from pathlib import Path


def istantanea(dir_, pattern):
    snap = {}
    for p in Path(dir_).rglob("*"):
        if p.is_file() and fnmatch.fnmatch(p.name, pattern):
            snap[str(p.relative_to(dir_))] = int(p.stat().st_mtime)
    return snap


def main():
    if len(sys.argv) < 2:
        print("uso: guardiano config.json")
        return 2
    try:
        cfg = json.loads(Path(sys.argv[1]).read_text())
    except (OSError, ValueError) as e:
        print("errore: config", e)
        return 2
    dir_ = cfg.get("dir", ".")
    pattern = cfg.get("pattern", "*")
    cmd = cfg.get("cmd", ["true"])
    cicli = cfg.get("cicli", 1)
    intervallo = cfg.get("intervallo_ms", 0) / 1000
    timeout = cfg.get("timeout_ms", 10000) / 1000
    stato_path = cfg.get("stato", "guardiano_stato.json")

    try:
        fd = os.open(stato_path + ".lock",
                     os.O_CREAT | os.O_EXCL | os.O_WRONLY)
    except FileExistsError:
        print("errore: gia in esecuzione lock_already_held")
        return 1

    prima = {}
    try:
        prima = json.loads(Path(stato_path).read_text())["snapshot"]
    except (OSError, ValueError, KeyError):
        pass

    stop = threading.Event()
    tick = [0]

    def heartbeat():
        while not stop.is_set():
            tick[0] += 1
            stop.wait(max(intervallo / 2, 0.001))

    t = threading.Thread(target=heartbeat, daemon=True)
    t.start()
    ultimo_exit = 0
    try:
        for ciclo in range(1, cicli + 1):
            dopo = istantanea(dir_, pattern)
            diff = sorted(k for k in set(prima) | set(dopo)
                          if prima.get(k) != dopo.get(k))
            if not diff:
                print("ciclo", ciclo, "invariato")
            else:
                r = subprocess.run(cmd, capture_output=True, text=True,
                                   timeout=timeout)
                if r.stdout.strip():
                    print(r.stdout.strip())
                ultimo_exit = r.returncode
                print("ciclo", ciclo, "cambiati", ",".join(diff),
                      "exit", ultimo_exit)
                prima = dopo
                stato = {"snapshot": prima, "ultimo_ciclo": ciclo,
                         "ultimo_exit": ultimo_exit}
                tmp = stato_path + ".tmp"
                Path(tmp).write_text(json.dumps(
                    stato, separators=(",", ":")) + "\n")
                os.replace(tmp, stato_path)
            if ciclo < cicli and intervallo:
                time.sleep(intervallo)
    finally:
        stop.set()
        os.close(fd)
        os.unlink(stato_path + ".lock")
    print("tick", tick[0])
    return ultimo_exit


if __name__ == "__main__":
    sys.exit(main())
