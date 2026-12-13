#!/usr/bin/env python3
"""Blocco D registry bench: selective install vs full audit.

    python3 bench/blocco_d_eco_perf/registry_bench.py [--packages 60]

Builds a signed Ed25519 registry of N synthetic packages (~16 KiB
module each), serves it read-only over HTTP on loopback, and times
(interleaved, best-round minimum):
- search with key (signed index only, no archive download)
- install one package over HTTP, fresh project+cache each rep
  (selective: exactly the chosen closure is downloaded/verified)
- registry verify over HTTP (full audit: every archive)
- the same install/verify against the local directory
Publish cost is reported too (registry add re-verifies the whole
registry before re-signing - the declared price of never blessing
a tampered index; it grows with registry size).
Byte counts (index, all archives, chosen archive) are printed so
the time attribution is checkable, not just asserted.
"""
from __future__ import annotations

import argparse
import json
import os
import pathlib
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
PKG = ROOT / "tools" / "nod3pkg.py"
CREDENTIAL = "bench-credential"


def run(cmd, env=None, cwd=None):
    return subprocess.run([str(c) for c in cmd], capture_output=True,
                          text=True, env=env, cwd=cwd, timeout=600)


def timed(fn, reps):
    ts = []
    for _ in range(reps):
        t0 = time.perf_counter()
        proc = fn()
        ts.append((time.perf_counter() - t0) * 1e3)
        if proc.returncode != 0:
            raise SystemExit(f"command failed:\n{proc.stdout}"
                             f"{proc.stderr}")
    return min(ts), statistics.median(ts)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--packages", type=int, default=60)
    ap.add_argument("--rounds", type=int, default=3)
    args = ap.parse_args()
    n = args.packages
    print(f"load={os.getloadavg()} packages={n}")
    with tempfile.TemporaryDirectory(prefix="nod3_regbench_") as td:
        base = pathlib.Path(td)
        registry = base / "reg"
        key = base / "reg.key"
        proc = run([sys.executable, PKG, "registry", "init", registry,
                    "--key", key, "--signing", "ed25519",
                    "--name", "bench"])
        assert proc.returncode == 0, proc.stderr
        pub = pathlib.Path(str(key) + ".pub")
        padding = "# " + "x" * 120 + "\n"
        publish_times = []
        for i in range(n):
            src = base / f"src{i}"
            src.mkdir()
            (src / "nod3-package.json").write_text(json.dumps({
                "name": f"lib{i:02d}", "version": "1.0.0",
                "entry": "main.n3", "description": f"bench lib {i}",
                "dependencies": {}, "files": ["main.n3"]}))
            (src / "main.n3").write_text(
                padding * 130
                + f"fn lib{i}_value() -> int {{ return {i}; }}\n")
            t0 = time.perf_counter()
            proc = run([sys.executable, PKG, "registry", "add", src,
                        "--registry", registry, "--key", key])
            publish_times.append((time.perf_counter() - t0) * 1e3)
            assert proc.returncode == 0, proc.stderr
        index_bytes = (registry / "index.json").stat().st_size
        archives = sorted(registry.glob("*.nod3pkg"))
        total_bytes = sum(a.stat().st_size for a in archives)
        chosen_bytes = (registry / "lib00-1.0.0.nod3pkg").stat() \
            .st_size
        print(f"index={index_bytes} B archives={len(archives)} "
              f"total={total_bytes} B chosen={chosen_bytes} B")
        print(f"publish: first={publish_times[0]:.0f} ms "
              f"last={publish_times[-1]:.0f} ms "
              f"total={sum(publish_times) / 1e3:.1f} s "
              f"(add re-verifies the whole registry)")

        env = {**os.environ, "NOD3PKG_TOKEN": CREDENTIAL}
        server = subprocess.Popen(
            [sys.executable, str(PKG), "registry", "serve",
             "--registry", str(registry), "--key", str(pub),
             "--port", "0", "--quiet", "--json"],
            text=True, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, env=env)
        try:
            info = json.loads(server.stdout.readline())
            url = info["serving"]
            counter = [0]

            def fresh_install(remote: bool):
                counter[0] += 1
                project = base / f"proj{counter[0]}"
                project.mkdir()
                cache = base / f"cache{counter[0]}"
                return run(
                    [sys.executable, PKG, "registry", "install",
                     "lib00", "--registry",
                     url if remote else registry,
                     "--key", pub, "--project", project,
                     "--cache", cache], env=env)

            contenders = [
                ("search http (index only)",
                 lambda: run([sys.executable, PKG, "registry",
                              "search", "--registry", url,
                              "--key", pub], env=env)),
                ("install 1 http (selective)",
                 lambda: fresh_install(True)),
                ("verify http (full audit)",
                 lambda: run([sys.executable, PKG, "registry",
                              "verify", "--registry", url,
                              "--key", pub], env=env)),
                ("install 1 local (selective)",
                 lambda: fresh_install(False)),
                ("verify local (full audit)",
                 lambda: run([sys.executable, PKG, "registry",
                              "verify", "--registry", registry,
                              "--key", pub], env=env)),
            ]
            best = {}
            for _ in range(args.rounds):
                for label, fn in contenders:
                    res = timed(fn, reps=3)
                    if label not in best or res[0] < best[label][0]:
                        best[label] = res
            for label, _fn in contenders:
                mn, med = best[label]
                print(f"  {label:32s} min={mn:9.1f} ms "
                      f"med={med:9.1f} ms")
        finally:
            server.terminate()
            server.wait(timeout=10)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
