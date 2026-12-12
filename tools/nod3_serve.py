#!/usr/bin/env python3
"""Multi-core supervisor for NOD3 web programs (SUPERARE blocco 5).

    python tools/nod3_serve.py --workers 4 -- prog.n3 [args...]
    python tools/nod3_serve.py --workers 4 --exe build_general/prog -- args

Spawns N isolated worker processes running the same program on the
same port (SO_REUSEPORT via NOD3_TCP_REUSEPORT=1, kernel load
balancing). Workers share no memory; the declared channel to each
worker is its environment: NOD3_WORKER_ID (0..N-1) and
NOD3_WORKERS (N), readable with the env capability. Anything else
(state, sessions) must go through the program's own declared
capabilities (files under roots, a database), never shared memory.

The supervisor forwards SIGINT/SIGTERM to workers and exits with
the first worker's exit code if a worker dies (fail-fast: a dead
worker is a defined failure, not a silent capacity loss).
"""
import argparse
import os
import signal
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--workers", type=int, default=1)
    ap.add_argument("--exe", help="prebuilt executable (skip build)")
    ap.add_argument("prog", nargs="?")
    ap.add_argument("args", nargs=argparse.REMAINDER)
    ns = ap.parse_args()
    if ns.workers < 1 or ns.workers > 64:
        print("nod3_serve: --workers must be 1..64", file=sys.stderr)
        return 2
    args = ns.args[1:] if ns.args[:1] == ["--"] else ns.args
    if ns.exe and ns.prog:
        # --exe EXE -- PORT: argparse puts PORT in the prog slot.
        args = [ns.prog, *args]
        ns.prog = None
    if ns.exe:
        exe = Path(ns.exe)
    elif ns.prog:
        prog = Path(ns.prog)
        build = subprocess.run(
            [sys.executable, str(ROOT / "tools" / "nod3.py"),
             "build", str(prog)],
            env={**os.environ, "NOD3_HOME": str(ROOT)})
        if build.returncode != 0:
            return build.returncode
        exe = ROOT / "build_general" / (prog.stem +
                                        (".exe" if os.name == "nt"
                                         else ""))
    else:
        print("nod3_serve: need prog.n3 or --exe", file=sys.stderr)
        return 2
    workers = []
    for i in range(ns.workers):
        env = {**os.environ,
               "NOD3_TCP_REUSEPORT": "1",
               "NOD3_WORKER_ID": str(i),
               "NOD3_WORKERS": str(ns.workers)}
        workers.append(subprocess.Popen([str(exe), *args], env=env))
    print(f"nod3_serve: {ns.workers} worker(s) pid="
          f"{[w.pid for w in workers]}", file=sys.stderr)

    def stop(signum, _frame):
        for w in workers:
            if w.poll() is None:
                w.send_signal(signum)

    signal.signal(signal.SIGINT, stop)
    signal.signal(signal.SIGTERM, stop)
    import time
    while True:
        for w in workers:
            rc = w.poll()
            if rc is not None:
                stop(signal.SIGTERM, None)
                for other in workers:
                    try:
                        other.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        other.kill()
                return rc
        time.sleep(0.1)


if __name__ == "__main__":
    raise SystemExit(main())
