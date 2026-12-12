#!/usr/bin/env python3
import argparse
import fnmatch
import json
import os
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path


def elenca(dir_, pattern, min_size, recursive=False):
    base = Path(dir_)
    percorsi = base.rglob("*") if recursive else base.iterdir()
    out = []
    for p in percorsi:
        if p.is_file() and fnmatch.fnmatch(p.name, pattern):
            st = p.stat()
            if st.st_size >= min_size:
                nome = str(p.relative_to(base)) if recursive else p.name
                out.append({"name": nome, "size": st.st_size,
                            "mtime": int(st.st_mtime)})
    return sorted(out, key=lambda f: f["name"])


def dir_default(d):
    return d or os.environ.get("ROTATORE_DIR") or "."


def cmd_scan(a):
    if a.min_size < 0:
        print('errore: min-size non valido')
        return 2
    try:
        files = elenca(dir_default(a.dir), a.pattern, a.min_size, a.recursive)
    except OSError as e:
        print(f"errore: scan {dir_default(a.dir)}: {e.strerror}")
        return 2
    if a.json:
        print(json.dumps(files, separators=(",", ":")))
        return 0
    totale = 0
    for f in files:
        totale += f["size"]
        iso = datetime.fromtimestamp(
            f["mtime"], timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
        print(f["name"], f["size"], iso)
    print("totale", len(files), "file", totale, "byte")
    return 0


def cmd_prune(a):
    if a.keep < 0:
        print('errore: keep non valido')
        return 2
    d = dir_default(a.dir)
    try:
        files = elenca(d, a.pattern, 0)
    except OSError as e:
        print(f"errore: prune {d}: {e.strerror}")
        return 2
    files.sort(key=lambda f: (-f["mtime"], f["name"]))
    cancellati = 0
    for f in files[a.keep:]:
        if a.yes:
            try:
                (Path(d) / f["name"]).unlink()
            except OSError as e:
                print(f"errore: rimozione {f['name']}: {e.strerror}")
                return 1
            print("cancellato", f["name"])
        else:
            print("cancella", f["name"])
        cancellati += 1
    print("tenuti", len(files) - cancellati, "cancellati", cancellati)
    return 0


def cmd_run(a):
    if a.lock:
        try:
            fd = os.open(a.lock, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
            os.close(fd)
        except FileExistsError:
            print(f"errore: lock {a.lock}: lock_already_held")
            return 1
    ultimo = 1
    for i in range(1, a.retries + 1):
        try:
            r = subprocess.run(a.cmd, capture_output=True, text=True,
                               timeout=a.timeout / 1000)
        except (OSError, subprocess.TimeoutExpired) as e:
            print("tentativo", i, "errore", type(e).__name__)
            ultimo = 1
            continue
        if r.stdout.strip():
            print(r.stdout.strip())
        ultimo = r.returncode
        print("tentativo", i, "exit", ultimo)
        if ultimo == 0:
            return 0
    return ultimo if 0 < ultimo <= 255 else 1


def main():
    p = argparse.ArgumentParser(prog="rotatore")
    sub = p.add_subparsers(dest="comando")
    s = sub.add_parser("scan")
    s.add_argument("--dir")
    s.add_argument("--pattern", default="*")
    s.add_argument("--min-size", type=int, default=0)
    s.add_argument("--json", action="store_true")
    s.add_argument("--recursive", action="store_true")
    s.set_defaults(fn=cmd_scan)
    s = sub.add_parser("prune")
    s.add_argument("--dir")
    s.add_argument("--pattern", default="*")
    s.add_argument("--keep", type=int, required=True)
    s.add_argument("--yes", action="store_true")
    s.set_defaults(fn=cmd_prune)
    s = sub.add_parser("run")
    s.add_argument("--timeout", type=int, default=10000)
    s.add_argument("--retries", type=int, default=1)
    s.add_argument("--lock")
    s.add_argument("cmd", nargs=argparse.REMAINDER)
    s.set_defaults(fn=cmd_run)
    sub.add_parser("aiuto")
    a = p.parse_args()
    if a.comando in (None, "aiuto"):
        p.print_help()
        return 0
    if a.comando == "run":
        a.cmd = [c for c in a.cmd if c != "--"] if a.cmd[:1] == ["--"] \
            else a.cmd
        if not a.cmd:
            print("errore: manca il comando dopo --")
            return 2
    return a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
