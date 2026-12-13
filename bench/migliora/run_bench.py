#!/usr/bin/env python3
"""Build bench_std.n3 once, time each workload (median of repeats).

    python3 bench/migliora/run_bench.py [--label before|after]

The glob fixture (4000 files, names created in reverse order so a
naive sort sees a hard input) is generated on first use under
bench/migliora/fixture_files/ and left in place; delete it freely.
"""
import argparse
import resource
import statistics
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
WORKLOADS = [
    ("words", 20000), ("ints", 20000), ("group", 120000),
    ("count", 120000), ("sort_desc", 60000), ("report", 20000),
    ("stats", 100000), ("glob", 4000), ("globmatch", 200000),
]


def fixture():
    d = HERE / "fixture_files"
    if d.is_dir() and len(list(d.iterdir())) >= 4000:
        return
    d.mkdir(exist_ok=True)
    for i in range(3999, -1, -1):
        (d / f"module_{i:05d}.n3").write_text("fn f() -> int { return 1; }\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--label", default="run")
    ap.add_argument("--repeats", type=int, default=3)
    args = ap.parse_args()
    fixture()
    exe = HERE / "bench_std_bin"
    build = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3.py"), "build",
         str(HERE / "bench_std.n3"), "-o", str(exe)],
        capture_output=True, text=True, cwd=ROOT, timeout=300)
    if build.returncode != 0:
        print(build.stdout, build.stderr)
        return 1
    print(f"# {args.label}")
    for name, n in WORKLOADS:
        times, out = [], ""
        for _ in range(args.repeats):
            r0 = resource.getrusage(resource.RUSAGE_CHILDREN)
            p = subprocess.run([str(exe), name, str(n)],
                               capture_output=True, text=True,
                               cwd=ROOT, timeout=300)
            r1 = resource.getrusage(resource.RUSAGE_CHILDREN)
            times.append((r1.ru_utime - r0.ru_utime) +
                         (r1.ru_stime - r0.ru_stime))
            out = p.stdout.strip()
            if p.returncode != 0:
                out = f"FAILED rc={p.returncode} " + \
                    (p.stderr.strip().splitlines() or [""])[0]
                break
        print(f"{name:10s} n={n:<6d} cpu_median={statistics.median(times)*1000:8.1f}ms"
              f" cpu_min={min(times)*1000:8.1f}ms  {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
