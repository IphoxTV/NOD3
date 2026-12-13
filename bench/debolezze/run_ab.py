#!/usr/bin/env python3
"""Leva1 A/B: old vs new compiler, same session, interleaved reps.

Builds nod3c from --old and --new repo copies, compiles every
workload with both (gcc -O2, the tools/nod3.py default shape),
verifies byte-identical stdout, then times old/new interleaved
round-robin with rotating order. Median wall time, startup included.

Usage:
  python3 bench/debolezze/run_ab.py --old /path/old-repo \
      [--new /path/new-repo] [--reps 9] [--work /tmp/debolezze-ab] \
      [--json results.json] [workload ...]
"""
from __future__ import annotations

import argparse
import json
import os
import pathlib
import statistics
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
WORKLOADS = ["sort", "map", "filter", "group", "tree", "tree_plain", "task"]


def run(cmd, env=None, **kw):
    return subprocess.run([str(c) for c in cmd], capture_output=True,
                          text=True, env=env, **kw)


def build_side(repo: pathlib.Path, work: pathlib.Path, tag: str,
               names: list[str]) -> dict[str, pathlib.Path]:
    nod3c = work / f"nod3c_{tag}"
    p = run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
             "-I", repo / "include", repo / "src" / "nod3c.c",
             "-o", nod3c, "-lm", "-ldl"])
    if p.returncode != 0:
        sys.exit(f"building nod3c ({tag}) failed:\n{p.stderr}")
    env = {**os.environ, "NOD3_HOME": str(repo)}
    exes = {}
    for name in names:
        src = HERE / "workloads" / f"{name}.n3"
        gen = work / f"{name}_{tag}.c"
        exe = work / f"{name}_{tag}"
        p = run([nod3c, "--general", src, gen], env=env)
        if p.returncode != 0:
            sys.exit(f"nod3c {tag} {name} failed:\n{p.stdout}\n{p.stderr}")
        p = run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                 "-I", repo / "include", gen, "-o", exe, "-lm", "-ldl"])
        if p.returncode != 0:
            sys.exit(f"gcc {tag} {name} failed:\n{p.stderr}")
        exes[name] = exe
    return exes


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--old", required=True, type=pathlib.Path)
    ap.add_argument("--new", type=pathlib.Path, default=ROOT)
    ap.add_argument("--reps", type=int, default=9)
    ap.add_argument("--work", type=pathlib.Path,
                    default=pathlib.Path("/tmp/debolezze-ab"))
    ap.add_argument("--json", type=pathlib.Path)
    ap.add_argument("workloads", nargs="*", default=WORKLOADS)
    a = ap.parse_args()
    a.work.mkdir(parents=True, exist_ok=True)
    sides = {"old": build_side(a.old, a.work, "old", a.workloads),
             "new": build_side(a.new, a.work, "new", a.workloads)}
    results = {}
    for name in a.workloads:
        outs = {}
        for tag in ("old", "new"):
            p = run([sides[tag][name]])
            outs[tag] = (p.returncode, p.stdout)
        if outs["old"] != outs["new"] or outs["old"][0] != 0:
            sys.exit(f"{name}: output mismatch {outs}")
        times = {"old": [], "new": []}
        for rep in range(a.reps):
            order = ("old", "new") if rep % 2 == 0 else ("new", "old")
            for tag in order:
                t0 = time.perf_counter()
                p = run([sides[tag][name]])
                times[tag].append((time.perf_counter() - t0) * 1000)
                if (p.returncode, p.stdout) != outs[tag]:
                    sys.exit(f"{name} {tag}: output changed during timing")
        med = {tag: statistics.median(v) for tag, v in times.items()}
        results[name] = {"old_ms": med["old"], "new_ms": med["new"],
                         "ratio": med["new"] / med["old"],
                         "stdout": outs["old"][1].strip(),
                         "old_all": times["old"], "new_all": times["new"]}
        print(f"{name:12s} old {med['old']:8.1f} ms  new {med['new']:8.1f} ms"
              f"  ratio {med['new'] / med['old']:.3f}  out={outs['old'][1].strip()}")
    if a.json:
        a.json.write_text(json.dumps(
            {"reps": a.reps, "load": os.getloadavg(), "results": results},
            indent=1))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
