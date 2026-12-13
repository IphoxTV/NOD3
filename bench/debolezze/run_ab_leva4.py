#!/usr/bin/env python3
"""Leva4 A/B: compiler peak RSS + wall time, old vs new nod3c.

Workloads are compiler inputs (the compiler is what is measured):
8000 statements (the audit2_sec shape), the 801-function large
program, a 23-module std import graph, gestionale, hello.
Peak RSS via bench/audit2_perf/rss_launch.c (a fork from this
Python runner would inherit its RSS into ru_maxrss). Old/new
interleaved round-robin with rotating order; generated C must be
byte-identical on every rep.

Usage:
  python3 bench/debolezze/run_ab_leva4.py \
      --old-binary ~/workspace/nod3/backup-debolezze-leva4/nod3c-old \
      [--reps 9] [--json results_ab_leva4.json]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import pathlib
import statistics
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
STD_MODS = ["idiom", "json", "csv", "cli", "text", "list", "sort",
            "math", "data", "format", "encoding", "datetime", "hash",
            "regex", "schema", "path", "fs", "bytes", "exact", "kit",
            "uncertain", "zone", "event"]


def workloads(work: pathlib.Path) -> dict[str, pathlib.Path]:
    (work / "stmt8000.n3").write_text(
        "fn main(){" + "print(1);" * 8000 + "}")
    n = 800
    lines = [f"fn f{i}(x: int) -> int {{ let a: int = x + {i}; "
             f"return a * 2 - {i}; }}" for i in range(n)]
    lines.append("fn main() -> int { var s: int = 0;")
    lines += [f"s = s + f{i}(1);" for i in range(n)]
    lines.append("print(s); return 0; }")
    (work / "large801.n3").write_text("\n".join(lines))
    (work / "stdgraph.n3").write_text(
        "".join(f'import "std/{m}.n3";\n' for m in STD_MODS)
        + "fn main() -> int { print(1); return 0; }\n")
    return {
        "hello": ROOT / "bench/audit2_perf/nod3/hello.n3",
        "gestionale": HERE / "workloads/gestionale.n3",
        "large801": work / "large801.n3",
        "stdgraph": work / "stdgraph.n3",
        "stmt8000": work / "stmt8000.n3",
    }


def measure(launcher, nod3c, src, out, env):
    r, w = os.pipe()

    def pre():
        os.dup2(w, 3)

    p = subprocess.run([str(launcher), str(nod3c), "--general",
                        str(src), str(out)], preexec_fn=pre,
                       capture_output=True, text=True, env=env,
                       close_fds=False)
    os.close(w)
    data = b""
    while True:
        chunk = os.read(r, 200)
        if not chunk:
            break
        data += chunk
    os.close(r)
    wall, kib, rc = data.decode().split()
    if int(rc) != 0:
        sys.exit(f"compile failed rc={rc}: {p.stdout} {p.stderr}")
    digest = hashlib.sha256(out.read_bytes()).hexdigest()
    return float(wall) * 1000.0, int(kib) / 1024.0, digest


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--old-binary", required=True)
    ap.add_argument("--reps", type=int, default=9)
    ap.add_argument("--json", default=str(HERE / "results_ab_leva4.json"))
    args = ap.parse_args()
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    with tempfile.TemporaryDirectory(prefix="leva4-ab-") as td:
        work = pathlib.Path(td)
        launcher = work / "rss_launch"
        subprocess.run(["gcc", "-O2", "-o", str(launcher),
                        str(ROOT / "bench/audit2_perf/rss_launch.c")],
                       check=True)
        new = work / "nod3c_new"
        subprocess.run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                        "-Werror", "-I", str(ROOT / "include"),
                        str(ROOT / "src/nod3c.c"), "-o", str(new), "-lm"],
                       check=True)
        sides = {"old": pathlib.Path(args.old_binary).expanduser(),
                 "new": new}
        results = {}
        for name, src in workloads(work).items():
            samples = {"old": [], "new": []}
            digests = set()
            for rep in range(args.reps):
                order = ["old", "new"] if rep % 2 == 0 else ["new", "old"]
                for side in order:
                    ms, mib, digest = measure(
                        launcher, sides[side], src,
                        work / f"{name}_{side}.c", env)
                    samples[side].append((ms, mib))
                    digests.add(digest)
            if len(digests) != 1:
                sys.exit(f"{name}: generated C differs old vs new")
            row = {}
            for side in ("old", "new"):
                row[side] = {
                    "ms_median": statistics.median(s[0] for s in samples[side]),
                    "mib_median": statistics.median(s[1] for s in samples[side]),
                    "samples": samples[side],
                }
            row["gen_sha256"] = digests.pop()
            results[name] = row
            print(f"{name:12s} old {row['old']['ms_median']:7.1f} ms "
                  f"{row['old']['mib_median']:7.1f} MiB | "
                  f"new {row['new']['ms_median']:7.1f} ms "
                  f"{row['new']['mib_median']:7.1f} MiB | "
                  f"rss ratio {row['new']['mib_median']/row['old']['mib_median']:.3f} "
                  f"time ratio {row['new']['ms_median']/row['old']['ms_median']:.3f}")
        pathlib.Path(args.json).write_text(json.dumps(results, indent=1))
        print("wrote", args.json)
    return 0


if __name__ == "__main__":
    sys.exit(main())
