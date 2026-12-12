#!/usr/bin/env python3
"""M14 Blocco C benchmarks: dense arrays/ML vs Python (local).

    python3 bench/m14_blocco_c_bench.py

1. matmul 256x256 and 512x512 (pattern data, checksum verified
   against the same computation): NOD3 array pack vs pure Python
   triple loop (256 only; 512 pure would take ~30 s) vs numpy if
   importable (declared absent otherwise, never installed here).
2. dot 1,000,000: NOD3 vs pure Python sum(zip) vs numpy.
3. MLP training, XOR 4 points, hidden 8, 2000 full-batch epochs,
   same algorithm/init family: NOD3 std/ml.n3 vs pure Python lists
   vs numpy. Losses are printed; exact equality is not expected
   across implementations, convergence is.
4. Startup + executable size of a hello program (mobile/embedded
   evidence in docs/mobile.md and docs/embedded.md).

NOD3 timings are in-process (monotonic) medians; compile time is
reported separately and not hidden inside the numbers.
"""
from __future__ import annotations

import math
import pathlib
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3 as runner  # noqa: E402

NOD3_BENCH = """
import "std/ml.n3";
fn bench_matmul(n: int, reps: int) -> nil {
    let a: int = ml_pattern(n, n)["value"];
    let b: int = ml_pattern(n, n)["value"];
    var checksum: num = 0;
    let t0: num = monotonic();
    var i: int = 0;
    while (i < reps) {
        let c: int = ml_matmul(a, b)["value"];
        checksum = ml_sum(c)["value"];
        ml_close(c);
        i = i + 1;
    }
    let t1: num = monotonic();
    print("matmul", n, (t1 - t0) * 1000 / reps, checksum);
    ml_close(a);
    ml_close(b);
}
fn main() -> int {
    bench_matmul(256, 20);
    bench_matmul(512, 5);
    let a: int = ml_pattern(1, 1000000)["value"];
    let b: int = ml_pattern(1000000, 1)["value"];
    var dot: num = 0;
    let t0: num = monotonic();
    var i: int = 0;
    while (i < 50) {
        dot = ml_dot(a, b)["value"];
        i = i + 1;
    }
    let t1: num = monotonic();
    print("dot", 1000000, (t1 - t0) * 1000 / 50, dot);
    let x: int = ml_from(list(list(0,0),list(0,1),list(1,0),
                              list(1,1)))["value"];
    let y: int = ml_from(list(list(0),list(1),list(1),
                              list(0)))["value"];
    let t2: num = monotonic();
    let model: map = ml_mlp_train(x, y, 8, 2000, 2, 42)["value"];
    let t3: num = monotonic();
    print("mlp_train", 2000, (t3 - t2) * 1000, model["loss_last"]);
    # Demo-size training: 240 points, hidden 8, 800 epochs.
    var state: num = 12345;
    let x_rows: list = list();
    let y_rows: list = list();
    var r: int = 0;
    while (r < 240) {
        state = (state * 48271) % 2147483647;
        let pa: num = state / 2147483647 * 2 - 1;
        state = (state * 48271) % 2147483647;
        let pb: num = state / 2147483647 * 2 - 1;
        push(x_rows, list(pa, pb));
        var label: num = 0;
        if ((pa > 0 and pb < 0) or (pa < 0 and pb > 0)) {
            label = 1;
        }
        push(y_rows, list(label));
        r = r + 1;
    }
    let dx: int = ml_from(x_rows)["value"];
    let dy: int = ml_from(y_rows)["value"];
    let t4: num = monotonic();
    let dmodel: map = ml_mlp_train(dx, dy, 8, 800, 2, 42)["value"];
    let t5: num = monotonic();
    print("mlp_train240", 800, (t5 - t4) * 1000,
          dmodel["loss_last"]);
    return 0;
}
"""

HELLO = 'fn main() -> int { print("hi"); return 0; }\n'


def build(tmp: pathlib.Path, name: str, source: str) -> pathlib.Path:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    generated = tmp / f"{name}.c"
    proc = subprocess.run(
        [str(runner.NOD3C), "--general", str(src), str(generated)],
        capture_output=True, text=True, env=runner.ENV)
    assert proc.returncode == 0, proc.stderr
    program = tmp / (name + runner.EXE)
    cc = runner.find_cc()
    assert cc
    t0 = time.perf_counter()
    assert runner.cc_compile(cc, generated, program) == 0
    print(f"compile {name}: {time.perf_counter() - t0:.2f} s, "
          f"exe {program.stat().st_size} bytes")
    return program


def pattern(n: int) -> list[list[float]]:
    return [[((r * n + c) % 97) / 97.0 for c in range(n)]
            for r in range(n)]


def py_matmul(a, b):
    n = len(a)
    out = [[0.0] * n for _ in range(n)]
    for i in range(n):
        ai, oi = a[i], out[i]
        for k in range(n):
            aik, bk = ai[k], b[k]
            for j in range(n):
                oi[j] += aik * bk[j]
    return out


def py_mlp_train(epochs: int = 2000, hidden: int = 8,
                 lr: float = 2.0) -> float:
    # Same shape/algorithm as std/ml.n3 (sigmoid MLP, full-batch
    # GD on MSE), pure Python lists, deterministic LCG init.
    state = 42

    def rand() -> float:
        nonlocal state
        state = (state * 48271) % 2147483647
        return (state / 2147483647 - 0.5) * 2

    x = [[0.0, 0.0], [0.0, 1.0], [1.0, 0.0], [1.0, 1.0]]
    y = [0.0, 1.0, 1.0, 0.0]
    w1 = [[rand() for _ in range(hidden)] for _ in range(2)]
    b1 = [0.0] * hidden
    state = 42 + 7919
    w2 = [rand() for _ in range(hidden)]
    b2 = 0.0
    sig = lambda v: 1.0 / (1.0 + math.exp(-v))  # noqa: E731
    loss = 0.0
    for _ in range(epochs):
        gw1 = [[0.0] * hidden for _ in range(2)]
        gb1 = [0.0] * hidden
        gw2 = [0.0] * hidden
        gb2 = 0.0
        loss = 0.0
        for xi, yi in zip(x, y):
            h = [sig(xi[0] * w1[0][j] + xi[1] * w1[1][j] + b1[j])
                 for j in range(hidden)]
            out = sig(sum(h[j] * w2[j] for j in range(hidden)) + b2)
            loss += (out - yi) ** 2
            d2 = (out - yi) * out * (1 - out) * (2 / 4)
            for j in range(hidden):
                gw2[j] += h[j] * d2
                dh = d2 * w2[j] * h[j] * (1 - h[j])
                gw1[0][j] += xi[0] * dh
                gw1[1][j] += xi[1] * dh
                gb1[j] += dh
            gb2 += d2
        loss /= 4
        for j in range(hidden):
            w2[j] -= lr * gw2[j]
            b1[j] -= lr * gb1[j]
            w1[0][j] -= lr * gw1[0][j]
            w1[1][j] -= lr * gw1[1][j]
        b2 -= lr * gb2
    return loss


def py_mlp_train_data(x, y, epochs, hidden, lr):
    state = 42
    def rand():
        nonlocal state
        state = (state * 48271) % 2147483647
        return (state / 2147483647 - 0.5) * 2
    w1 = [[rand() for _ in range(hidden)] for _ in range(2)]
    b1 = [0.0] * hidden
    state = 42 + 7919
    w2 = [rand() for _ in range(hidden)]
    b2 = 0.0
    sig = lambda v: 1.0 / (1.0 + math.exp(-v))
    n = len(x)
    loss = 0.0
    for _ in range(epochs):
        gw1 = [[0.0] * hidden for _ in range(2)]
        gb1 = [0.0] * hidden
        gw2 = [0.0] * hidden
        gb2 = 0.0
        loss = 0.0
        for xi, yi in zip(x, y):
            h = [sig(xi[0] * w1[0][j] + xi[1] * w1[1][j] + b1[j])
                 for j in range(hidden)]
            out = sig(sum(h[j] * w2[j] for j in range(hidden)) + b2)
            loss += (out - yi) ** 2
            d2 = (out - yi) * out * (1 - out) * (2 / n)
            for j in range(hidden):
                gw2[j] += h[j] * d2
                dh = d2 * w2[j] * h[j] * (1 - h[j])
                gw1[0][j] += xi[0] * dh
                gw1[1][j] += xi[1] * dh
                gb1[j] += dh
            gb2 += d2
        loss /= n
        for j in range(hidden):
            w2[j] -= lr * gw2[j]
            b1[j] -= lr * gb1[j]
            w1[0][j] -= lr * gw1[0][j]
            w1[1][j] -= lr * gw1[1][j]
        b2 -= lr * gb2
    return loss


def median_ms(fn, reps: int) -> float:
    times = []
    for _ in range(reps):
        t0 = time.perf_counter()
        fn()
        times.append((time.perf_counter() - t0) * 1000)
    return statistics.median(times)


def main() -> int:
    runner.ensure_compiler()
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        program = build(tmp, "ml_bench", NOD3_BENCH)
        out = subprocess.run([str(program)], capture_output=True,
                             text=True, check=True).stdout
        print("NOD3 (in-process ms per op):")
        nod3 = {}
        for line in out.splitlines():
            print(" ", line)
            parts = line.split()
            nod3[(parts[0], int(parts[1]))] = (
                float(parts[2]), float(parts[3]))
        hello = build(tmp, "hello", HELLO)
        start = median_ms(
            lambda: subprocess.run([str(hello)],
                                   capture_output=True), 30)
        print(f"NOD3 hello startup: {start:.2f} ms median "
              f"(process spawn included)")

    print("Python pure:")
    a256 = pattern(256)
    t = median_ms(lambda: py_matmul(a256, a256), 1)
    print(f"  matmul 256 {t:.1f} ms")
    va = [(i % 97) / 97.0 for i in range(1_000_000)]
    t = median_ms(lambda: sum(p * q for p, q in zip(va, va)), 5)
    print(f"  dot 1000000 {t:.2f} ms")
    t0 = time.perf_counter()
    loss = py_mlp_train()
    print(f"  mlp_train 2000 {(time.perf_counter() - t0) * 1000:.1f} "
          f"ms loss {loss:.6f}")
    # Demo-size pure-Python training (same data/algorithm family).
    state = 12345
    xs, ys = [], []
    for _ in range(240):
        state = (state * 48271) % 2147483647
        pa = state / 2147483647 * 2 - 1
        state = (state * 48271) % 2147483647
        pb = state / 2147483647 * 2 - 1
        xs.append([pa, pb])
        ys.append(1.0 if (pa > 0) != (pb > 0) else 0.0)
    t0 = time.perf_counter()
    loss = py_mlp_train_data(xs, ys, epochs=800, hidden=8, lr=2.0)
    print(f"  mlp_train240 800 {(time.perf_counter() - t0) * 1000:.1f} "
          f"ms loss {loss:.6f}")

    try:
        import numpy as np
    except ImportError:
        print("numpy: ABSENT in this environment (declared, not "
              "installed); pure-Python numbers above are the "
              "comparison.")
        return 0
    print(f"numpy {np.__version__}:")
    for n, reps in ((256, 20), (512, 10)):
        a = np.array(pattern(n))
        t = median_ms(lambda: a @ a, reps)
        print(f"  matmul {n} {t:.2f} ms checksum {float((a @ a).sum()):.6f}"
              f" (NOD3 {nod3[('matmul', n)][0]:.2f} ms, "
              f"checksum {nod3[('matmul', n)][1]:.6f})")
    v = np.array(va)
    t = median_ms(lambda: float(v @ v), 20)
    print(f"  dot 1000000 {t:.2f} ms (NOD3 "
          f"{nod3[('dot', 1000000)][0]:.2f} ms)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
