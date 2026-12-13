#!/usr/bin/env python3
"""Thread pack speedup: same CPU-bound program, sequential vs
parallel workers, interleaved in one session so VM contention hits
both sides alike.

    python3 bench/sistema_thread/bench.py [--rounds 7] [--workers 4]

Work: 8 x fib(29) computed (a) in a plain loop and (b) through
std/thread.n3 thread_map with W workers. The program times each
side itself with monotonic() and prints both; rounds interleave
whole process runs and the reported figure is the minimum (contention
only ever adds time). Results must agree exactly or the bench fails.
"""
from __future__ import annotations

import argparse
import os
import pathlib
import statistics
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import nod3 as runner  # noqa: E402

SOURCE = """
import "std/thread.n3";
capabilities thread;
fn fib(n: int) -> int {
    if (n <= 1) { return n; }
    return fib(n - 1) + fib(n - 2);
}
fn main() -> int {
    let xs: list = [29, 29, 29, 29, 29, 29, 29, 29];
    var t0: num = monotonic();
    var seq: int = 0;
    var i: int = 0;
    while (i < len(xs)) { seq = seq + fib(xs[i]); i = i + 1; }
    var t1: num = monotonic();
    let r: map = thread_map(fn(n: int) -> int { return fib(n); },
                            xs, WORKERS);
    var t2: num = monotonic();
    var par: int = 0;
    i = 0;
    while (i < len(r["value"])) { par = par + r["value"][i]; i = i + 1; }
    print(seq, par, t1 - t0, t2 - t1);
    return 0;
}
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--rounds", type=int, default=7)
    parser.add_argument("--workers", type=int, default=4)
    args = parser.parse_args()
    if runner.ensure_compiler() != 0:
        return 2
    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = pathlib.Path(tmp_name)
        src = tmp / "parallel.n3"
        src.write_text(SOURCE.replace("WORKERS", str(args.workers)),
                       encoding="utf-8")
        generated = tmp / "parallel.c"
        proc = subprocess.run(
            [str(runner.NOD3C), "--general", str(src), str(generated)],
            capture_output=True, text=True, env=runner.ENV)
        if proc.returncode != 0:
            print(proc.stderr)
            return 1
        program = tmp / ("parallel" + runner.EXE)
        cc = runner.find_cc()
        assert cc and runner.cc_compile(cc, generated, program) == 0
        seq_times, par_times = [], []
        for _ in range(args.rounds):
            run = subprocess.run([str(program)], capture_output=True,
                                 text=True, timeout=120)
            if run.returncode != 0:
                print(run.stdout, run.stderr)
                return 1
            seq, par, t_seq, t_par = run.stdout.split()
            if seq != par:
                print(f"result mismatch: seq={seq} par={par}")
                return 1
            seq_times.append(float(t_seq))
            par_times.append(float(t_par))
            print(f"  seq {float(t_seq):.4f}s  par {float(t_par):.4f}s")
    cores = os.cpu_count()
    print(f"workers={args.workers} cpu_count={cores} "
          f"seq min {min(seq_times):.4f}s med "
          f"{statistics.median(seq_times):.4f}s | par min "
          f"{min(par_times):.4f}s med "
          f"{statistics.median(par_times):.4f}s | speedup min "
          f"{min(seq_times) / min(par_times):.2f}x med "
          f"{statistics.median(seq_times) / statistics.median(par_times):.2f}x")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
