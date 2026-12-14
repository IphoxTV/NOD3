#!/usr/bin/env python3
"""Perf4: fib / loop / closure / matmul, NOD3 vs C vs Python.

Same task, identical stdout, N from argv in all three languages (no
constant folding). Runs are interleaved round-robin with rotating
order so VM throttling / thermal drift hits every language; the
report is median + min over the rounds, process startup included.

    python3 bench/perf4/run.py [rounds] [task,task]

NOD3 programs are built once through tools/nod3.py (cached), C with
cc -O2 -std=c11. Sizes: fib(32), loop 30M, closure 10M indirect
calls, matmul 220x220 (checksum of the full product).
"""
from __future__ import annotations

import json
import pathlib
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
HERE = pathlib.Path(__file__).resolve().parent
TASKS = {"fib": 32, "loop": 30000000, "closure": 10000000, "matmul": 220}
LANGS = ["nod3", "c", "python"]


def build(task: str, tmp: pathlib.Path) -> dict[str, list[str]]:
    nod3_exe = tmp / (task + ".nod3")
    subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3.py"), "build",
         str(HERE / (task + ".n3")), "-o", str(nod3_exe)],
        check=True, capture_output=True, text=True)
    c_exe = tmp / (task + ".cbin")
    subprocess.run(
        ["cc", "-O2", "-std=c11", "-o", str(c_exe), str(HERE / (task + ".c"))],
        check=True, capture_output=True, text=True)
    return {
        "nod3": [str(nod3_exe)],
        "c": [str(c_exe)],
        "python": [sys.executable, str(HERE / (task + ".py"))],
    }


def main() -> int:
    rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 7
    only = sys.argv[2].split(",") if len(sys.argv) > 2 else list(TASKS)
    results = {}
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        for task in only:
            n = TASKS[task]
            cmds = build(task, tmp)
            times: dict[str, list[float]] = {lang: [] for lang in LANGS}
            outs: dict[str, str] = {}
            for rnd in range(rounds):
                order = LANGS[rnd % 3:] + LANGS[:rnd % 3]
                for lang in order:
                    t0 = time.perf_counter()
                    r = subprocess.run(cmds[lang] + [str(n)],
                                       capture_output=True, text=True)
                    times[lang].append(time.perf_counter() - t0)
                    assert r.returncode == 0, (task, lang, r.stderr)
                    outs.setdefault(lang, r.stdout.strip())
                    assert outs[lang] == r.stdout.strip()
            assert len(set(outs.values())) == 1, (task, outs)
            results[task] = {
                "n": n, "out": outs["nod3"],
                **{lang: {"median_ms": round(statistics.median(times[lang]) * 1000, 2),
                          "min_ms": round(min(times[lang]) * 1000, 2)}
                   for lang in LANGS},
            }
            r = results[task]
            print(f"{task} N={n} out={r['out']} "
                  f"nod3 med={r['nod3']['median_ms']}ms min={r['nod3']['min_ms']} | "
                  f"c med={r['c']['median_ms']} min={r['c']['min_ms']} | "
                  f"py med={r['python']['median_ms']} min={r['python']['min_ms']} | "
                  f"nod3/c={r['nod3']['median_ms'] / r['c']['median_ms']:.2f}x "
                  f"py/nod3={r['python']['median_ms'] / r['nod3']['median_ms']:.2f}x")
    print(json.dumps(results))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
