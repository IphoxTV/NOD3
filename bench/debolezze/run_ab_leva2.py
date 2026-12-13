#!/usr/bin/env python3
"""Leva2 A/B: old vs new compiler, same session, interleaved reps.

Workloads: the audit2 json_write / upper / csv_roundtrip shapes
(construction and CSV parse included, exactly as audited) plus
pure-attribution variants (leva2_json_pure, leva2_upper_pure,
leva2_parse_int) that repeat only the native-primitive operation.
Byte-identical stdout is verified on every rep; median wall time,
startup included, rotating old/new order.

Usage:
  python3 bench/debolezze/run_ab_leva2.py --old /path/old-repo \
      [--new /path/new-repo] [--reps 9] [--work /tmp/debolezze-ab2] \
      [--json results_ab_leva2.json] [workload ...]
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
AUDIT = ROOT / "bench/audit2_perf/nod3"
# name -> (source, argv template; @csv@ = generated input)
WORKLOADS = {
    "json_write": (AUDIT / "json_write.n3", []),
    "upper": (AUDIT / "upper.n3", []),
    "csv_roundtrip": (AUDIT / "csv_roundtrip.n3", ["@csv@"]),
    "leva2_json_pure": (HERE / "workloads/leva2_json_pure.n3", []),
    "leva2_upper_pure": (HERE / "workloads/leva2_upper_pure.n3", []),
    "leva2_parse_int": (HERE / "workloads/leva2_parse_int.n3", []),
}


def run(cmd, env=None, **kw):
    return subprocess.run([str(c) for c in cmd], capture_output=True,
                          text=True, env=env, **kw)


def gen_csv(work: pathlib.Path) -> pathlib.Path:
    x = 12345
    lines = ["id,name,grp,val"]
    for i in range(30000):
        x = (x * 1664525 + 1013904223) % 2147483648
        lines.append(f"{i},item-{i},{i % 50},{x % 1000}")
    path = work / "input.csv"
    path.write_text("\n".join(lines) + "\n")
    return path


def build_side(repo, work, tag, names):
    nod3c = work / f"nod3c_{tag}"
    p = run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
             "-I", repo / "include", repo / "src" / "nod3c.c",
             "-o", nod3c, "-lm", "-ldl"])
    if p.returncode != 0:
        sys.exit(f"building nod3c ({tag}) failed:\n{p.stderr}")
    env = {**os.environ, "NOD3_HOME": str(repo)}
    exes = {}
    for name in names:
        src = WORKLOADS[name][0]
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
                    default=pathlib.Path("/tmp/debolezze-ab2"))
    ap.add_argument("--json", type=pathlib.Path)
    ap.add_argument("workloads", nargs="*", default=list(WORKLOADS))
    a = ap.parse_args()
    a.work.mkdir(parents=True, exist_ok=True)
    csv_path = gen_csv(a.work)
    sides = {"old": build_side(a.old, a.work, "old", a.workloads),
             "new": build_side(a.new, a.work, "new", a.workloads)}
    results = {}
    for name in a.workloads:
        argv = [str(csv_path) if x == "@csv@" else x
                for x in WORKLOADS[name][1]]
        outs = {}
        for tag in ("old", "new"):
            p = run([sides[tag][name], *argv])
            outs[tag] = (p.returncode, p.stdout)
        if outs["old"] != outs["new"] or outs["old"][0] != 0:
            sys.exit(f"{name}: output mismatch {outs}")
        times = {"old": [], "new": []}
        for rep in range(a.reps):
            order = ("old", "new") if rep % 2 == 0 else ("new", "old")
            for tag in order:
                t0 = time.perf_counter()
                p = run([sides[tag][name], *argv])
                times[tag].append((time.perf_counter() - t0) * 1000)
                if (p.returncode, p.stdout) != outs[tag]:
                    sys.exit(f"{name} {tag}: output changed during timing")
        med = {tag: statistics.median(v) for tag, v in times.items()}
        results[name] = {"old_ms": med["old"], "new_ms": med["new"],
                         "ratio": med["new"] / med["old"],
                         "stdout": outs["old"][1].strip(),
                         "old_all": times["old"], "new_all": times["new"]}
        print(f"{name:18s} old {med['old']:8.1f} ms  new {med['new']:8.1f} ms"
              f"  ratio {med['new'] / med['old']:.3f}  "
              f"out={outs['old'][1].strip()[:70]}")
    if a.json:
        a.json.write_text(json.dumps(
            {"reps": a.reps, "load": os.getloadavg(), "results": results},
            indent=1))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
