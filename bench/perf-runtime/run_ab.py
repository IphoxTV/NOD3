#!/usr/bin/env python3
"""Perf-runtime A/B: old vs new runtime header, interleaved.

Builds each workload twice from the same generated C: once against
the backup include dir (pre-change runtime) and once against the
repo include/ (current runtime). Runs alternate old/new with
rotating order; outputs must be identical; reports median+min.

    python3 bench/perf-runtime/run_ab.py <old-include-dir> [rounds] [task,...] [new-include-dir]

Sizes: loop 30M, fib 32, closure 10M calls, matmul 220,
csv 60 parses of 20k rows, json 60 parses of 5k objects.
CPU time (rusage), not wall: the shared VM throttles in bursts.
"""
from __future__ import annotations

import os
import pathlib
import resource
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
HERE = pathlib.Path(__file__).resolve().parent
TASKS = {"loop": 30000000, "fib": 32, "closure": 10000000,
         "matmul": 220, "csv": 60, "json": 60}


def build(task: str, tmp: pathlib.Path, old_inc: pathlib.Path,
          new_inc: pathlib.Path):
    c_src = tmp / (task + ".c")
    subprocess.run(
        [str(ROOT / "build_general" / "nod3c"), "--general",
         str(HERE / (task + ".n3")), str(c_src)],
        check=True, capture_output=True, text=True, cwd=ROOT)
    exes = {}
    for label, inc in (("old", old_inc), ("new", new_inc)):
        exe = tmp / (task + "." + label)
        subprocess.run(
            ["cc", "-O2", "-std=c11", "-Wall", "-Wextra",
             "-I" + str(inc), str(c_src), "-lm", "-ldl", "-o", str(exe)],
            check=True, capture_output=True, text=True)
        exes[label] = exe
    return exes


def main() -> int:
    old_inc = pathlib.Path(sys.argv[1]).resolve()
    rounds = int(sys.argv[2]) if len(sys.argv) > 2 else 9
    only = sys.argv[3].split(",") if len(sys.argv) > 3 else list(TASKS)
    new_inc = (pathlib.Path(sys.argv[4]).resolve()
               if len(sys.argv) > 4 else ROOT / "include")
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        for task in only:
            exes = build(task, tmp, old_inc, new_inc)
            times: dict[str, list[float]] = {"old": [], "new": []}
            outs: dict[str, str] = {}
            for rnd in range(rounds):
                order = ["old", "new"] if rnd % 2 == 0 else ["new", "old"]
                for label in order:
                    # CPU time (user+sys of children) -- the shared
                    # VM throttles wall-clock in bursts.
                    c0 = resource.getrusage(resource.RUSAGE_CHILDREN)
                    r = subprocess.run([str(exes[label]), str(TASKS[task])],
                                       capture_output=True, text=True)
                    c1 = resource.getrusage(resource.RUSAGE_CHILDREN)
                    times[label].append(
                        (c1.ru_utime + c1.ru_stime)
                        - (c0.ru_utime + c0.ru_stime))
                    assert r.returncode == 0, (task, label, r.stderr)
                    outs.setdefault(label, r.stdout)
                    assert outs[label] == r.stdout, (task, label)
            assert outs["old"] == outs["new"], (task, outs)
            om = statistics.median(times["old"]) * 1000
            nm = statistics.median(times["new"]) * 1000
            print(f"{task} N={TASKS[task]} out={outs['old'].strip()} "
                  f"old med={om:.1f}ms min={min(times['old'])*1000:.1f} | "
                  f"new med={nm:.1f}ms min={min(times['new'])*1000:.1f} | "
                  f"new/old med={nm/om:.3f} ({(1-nm/om)*100:+.1f}%)",
                  flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
