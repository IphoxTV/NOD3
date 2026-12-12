#!/usr/bin/env python3
"""Leva1 deterministic physical parallelism bench (local Linux).

    python3 bench/leve/parallel_bench.py [--threads 1,2,4] [--runs 3]

Builds ONE NOD3 program using std/ml.n3 (array pack) and runs it once
per NOD3_THREADS value (the pre-leva1 pack ignores the variable, so the
same harness measures before/after). Timings are in-process minima per
op over reps (monotonic; min, not mean, because this VM is
shared/throttled and contention only ever adds time), allocation of the fresh result handle included because
that is the pack semantics; numpy equivalents allocate too. Checksums
are printed so a faster-but-different result is visible, not hidden.
numpy is compared when importable (never installed here): BLAS thread
count follows the same list via OPENBLAS/OMP/MKL env vars; numpy
elementwise/reduction ops are single-threaded in numpy itself.
"""
from __future__ import annotations

import argparse
import os
import pathlib
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import nod3 as runner  # noqa: E402

NOD3_BENCH = r"""
import "std/ml.n3";
fn bench_matmul(n: int, reps: int) -> nil {
    let a: int = ml_pattern(n, n)["value"];
    let b: int = ml_pattern(n, n)["value"];
    var last: int = ml_matmul(a, b)["value"];
    var best: num = 1e30;
    var i: int = 0;
    while (i < reps) {
        ml_close(last);
        let t0: num = monotonic();
        last = ml_matmul(a, b)["value"];
        let ms: num = (monotonic() - t0) * 1000;
        if (ms < best) { best = ms; }
        i = i + 1;
    }
    let ms: num = best;
    print("matmul", n, ms, ml_sum(last)["value"]);
    ml_close(last);
    ml_close(a); ml_close(b);
}
fn bench_binop(op: str, rows: int, cols: int, reps: int) -> nil {
    let a: int = ml_pattern(rows, cols)["value"];
    let b: int = ml_pattern(rows, cols)["value"];
    var last: int = try_arr_op(op, a, b, 0)["value"];
    var best: num = 1e30;
    var i: int = 0;
    while (i < reps) {
        ml_close(last);
        let t0: num = monotonic();
        last = try_arr_op(op, a, b, 0)["value"];
        let ms: num = (monotonic() - t0) * 1000;
        if (ms < best) { best = ms; }
        i = i + 1;
    }
    let ms: num = best;
    print(op, rows * cols, ms, ml_sum(last)["value"]);
    ml_close(last);
    ml_close(a); ml_close(b);
}
fn bench_unop(op: str, rows: int, cols: int, reps: int) -> nil {
    let a: int = ml_pattern(rows, cols)["value"];
    var last: int = try_arr_op(op, a, nil, 1.5)["value"];
    var best: num = 1e30;
    var i: int = 0;
    while (i < reps) {
        ml_close(last);
        let t0: num = monotonic();
        last = try_arr_op(op, a, nil, 1.5)["value"];
        let ms: num = (monotonic() - t0) * 1000;
        if (ms < best) { best = ms; }
        i = i + 1;
    }
    let ms: num = best;
    print(op, rows * cols, ms, ml_sum(last)["value"]);
    ml_close(last);
    ml_close(a);
}
fn main() -> int {
    bench_matmul(64, 200);
    bench_matmul(128, 100);
    bench_matmul(256, 15);
    bench_matmul(512, 6);
    bench_matmul(768, 3);
    bench_binop("add", 10, 100, 2000);
    bench_binop("add", 100, 100, 2000);
    bench_binop("add", 100, 1000, 500);
    bench_binop("add", 2000, 1000, 30);
    bench_binop("mul", 2000, 1000, 30);
    bench_unop("scale", 2000, 1000, 30);
    bench_unop("sigmoid", 2000, 1000, 6);
    bench_unop("transpose", 2000, 1000, 20);
    bench_unop("colsum", 2000, 1000, 30);
    bench_unop("rowsum", 2000, 1000, 30);
    bench_unop("softmax_rows", 2000, 1000, 6);
    let a: int = ml_pattern(1, 2000000)["value"];
    let b: int = ml_pattern(2000000, 1)["value"];
    var dot: num = 0;
    var best: num = 1e30;
    var i: int = 0;
    while (i < 50) {
        let t0: num = monotonic();
        dot = ml_dot(a, b)["value"];
        let ms: num = (monotonic() - t0) * 1000;
        if (ms < best) { best = ms; }
        i = i + 1;
    }
    print("dot", 2000000, best, dot);
    ml_close(b);
    var s: num = 0;
    best = 1e30;
    i = 0;
    while (i < 50) {
        let t1: num = monotonic();
        s = ml_sum(a)["value"];
        let ms: num = (monotonic() - t1) * 1000;
        if (ms < best) { best = ms; }
        i = i + 1;
    }
    print("sum", 2000000, best, s);
    var sd: num = 0;
    best = 1e30;
    i = 0;
    while (i < 20) {
        let t2: num = monotonic();
        sd = ml_std(a)["value"];
        let ms: num = (monotonic() - t2) * 1000;
        if (ms < best) { best = ms; }
        i = i + 1;
    }
    print("std", 2000000, best, sd);
    ml_close(a);
    return 0;
}
"""


def build(tmp: pathlib.Path) -> pathlib.Path:
    src = tmp / "parallel_bench.n3"
    src.write_text(NOD3_BENCH, encoding="utf-8")
    generated = tmp / "parallel_bench.c"
    proc = subprocess.run(
        [str(runner.NOD3C), "--general", str(src), str(generated)],
        capture_output=True, text=True, env=runner.ENV)
    assert proc.returncode == 0, proc.stderr
    program = tmp / ("parallel_bench" + runner.EXE)
    cc = runner.find_cc()
    assert cc
    t0 = time.perf_counter()
    assert runner.cc_compile(cc, generated, program) == 0
    print(f"compile: {time.perf_counter() - t0:.2f} s, "
          f"exe {program.stat().st_size} bytes, cc={cc[0]} -O2 generic")
    return program


def run_once(program: pathlib.Path, threads: int,
             simd: str) -> dict[tuple[str, int], tuple[float, str]]:
    env = {**os.environ, "NOD3_THREADS": str(threads),
           "NOD3_SIMD": simd}
    out = subprocess.run([str(program)], capture_output=True,
                         text=True, check=True, env=env,
                         timeout=300).stdout
    result = {}
    for line in out.splitlines():
        op, size, ms, checksum = line.split()
        result[(op, int(size))] = (float(ms), checksum)
    return result


def numpy_bench(threads_list: list[int]) -> None:
    try:
        import numpy as np
    except ImportError:
        print("numpy: ABSENT (declared, not installed)")
        return

    def pattern(rows: int, cols: int):
        idx = np.arange(rows * cols, dtype=np.int64)
        return ((idx % 97) / 97.0).reshape(rows, cols)

    def median_ms(fn, reps: int) -> float:
        times = []
        for _ in range(reps):
            t0 = time.perf_counter()
            fn()
            times.append((time.perf_counter() - t0) * 1000)
        return statistics.median(times)

    print(f"numpy {np.__version__} (BLAS threads set by env of this "
          f"process; elementwise/reductions single-thread in numpy):")
    for n, reps in ((256, 20), (512, 10), (768, 5)):
        a = pattern(n, n)
        print(f"  matmul {n}: {median_ms(lambda: a @ a, reps):.3f} ms "
              f"checksum {float((a @ a).sum()):.10g}")
    a = pattern(2000, 1000)
    b = pattern(2000, 1000)
    print(f"  add 2000000: {median_ms(lambda: a + b, 30):.3f} ms")
    print(f"  mul 2000000: {median_ms(lambda: a * b, 30):.3f} ms")
    print(f"  scale 2000000: {median_ms(lambda: a * 1.5, 30):.3f} ms")
    print(f"  sigmoid 2000000: "
          f"{median_ms(lambda: 1 / (1 + np.exp(-a)), 10):.3f} ms")
    print(f"  transpose+copy 2000000: "
          f"{median_ms(lambda: np.ascontiguousarray(a.T), 20):.3f} ms")
    print(f"  colsum 2000000: {median_ms(lambda: a.sum(axis=0), 30):.3f} ms")
    print(f"  rowsum 2000000: {median_ms(lambda: a.sum(axis=1), 30):.3f} ms")
    v = pattern(1, 2000000).ravel()
    print(f"  dot 2000000: {median_ms(lambda: float(v @ v), 50):.3f} ms "
          f"value {float(v @ v):.10g}")
    print(f"  sum 2000000: {median_ms(lambda: float(v.sum()), 50):.3f} ms "
          f"value {float(v.sum()):.10g}")
    print(f"  std 2000000: {median_ms(lambda: float(v.std()), 20):.3f} ms")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--threads", default="1,2,4")
    ap.add_argument("--simd", default="avx512",
                    help="comma list, crossed with --threads")
    ap.add_argument("--runs", type=int, default=3,
                    help="interleaved rounds; min is reported")
    ap.add_argument("--numpy", action="store_true",
                    help="also run numpy in this process (set "
                         "OPENBLAS_NUM_THREADS etc. before launch)")
    args = ap.parse_args()
    configs = [(int(t), simd) for simd in args.simd.split(",")
               for t in args.threads.split(",")]
    print(f"nproc={os.cpu_count()} configs={configs} "
          f"rounds={args.runs} (interleaved, min of min-of-reps; "
          f"shared VM, contention only adds time)")
    if runner.ensure_compiler() != 0:
        return 2
    results: dict[tuple[int, str], dict] = {c: {} for c in configs}
    with tempfile.TemporaryDirectory(prefix="nod3_leve_bench_") as td:
        program = build(pathlib.Path(td))
        for _ in range(args.runs):
            for config in configs:
                got = run_once(program, *config)
                for key, (ms, checksum) in got.items():
                    prev = results[config].get(key)
                    if prev and prev[1] != checksum:
                        print(f"  !! checksum drift {config} {key}")
                    if prev is None or ms < prev[0]:
                        results[config][key] = (ms, checksum)
    base = results[configs[0]]
    header = f"{'op':14} {'size':>8} " + " ".join(
        f"{'T' + str(t) + '/' + simd:>11}" for t, simd in configs)
    if len(configs) > 1:
        header += f" {'speedup':>8}"
    print(header + "  checksum(first config)")
    for key in base:
        row = f"{key[0]:14} {key[1]:>8} " + " ".join(
            f"{results[c][key][0]:>10.3f}m" for c in configs)
        if len(configs) > 1:
            speedup = base[key][0] / results[configs[-1]][key][0]
            row += f" {speedup:>7.2f}x"
        same = all(results[c][key][1] == base[key][1]
                   for c in configs)
        row += f"  {base[key][1]}{' ==all' if same else ' !!DIFFERS'}"
        print(row)
    if args.numpy:
        numpy_bench([t for t, _ in configs])
    return 0


if __name__ == "__main__":
    sys.exit(main())
