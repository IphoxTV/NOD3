#!/usr/bin/env python3
"""Python-pure and numpy contenders for bench/numerico.

    python3 py_bench.py <python|numpy> <task> <reps> <warmup>
    python3 py_bench.py <python|numpy> probe <task>
    python3 py_bench.py <python|numpy> none 0 0

Prints one JSON line, same protocol as nod3_bench.n3 / c_bench.c.
Data formulas identical across contenders (see nod3_bench.n3):
A[i]=(i%97)/97, B[i]=A[i]*0.5+0.25, sigmoid X[i]=A[i]*4-2,
checksum weights w[j]=(j%97)/97.
Python-pure representation: flat list of floats for elementwise /
reduction tasks, list-of-row-lists for matmul / add_row / transpose
(the idiomatic shape for each). Idiomatic fast pure Python:
comprehensions, builtin sum(), ikj matmul with local references,
zip transpose. No array('d'), no tricks.
numpy: float64 C-contiguous, fresh output array per rep (its
semantics, same as NOD3 handles). Threading is whatever the
environment says: run.py runs it both as shipped and with
OPENBLAS_NUM_THREADS=1 etc.
"""
from __future__ import annotations

import json
import math
import sys
import time

SHAPES = {
    "matmul_256": (256, 256),
    "matmul_512": (512, 512),
    "add_1m": (1000, 1000),
    "mul_1m": (1000, 1000),
    "sigmoid_1m": (1000, 1000),
    "add_row_1m": (1000, 1000),
    "transpose_1024": (1024, 1024),
    "sum_4m": (2000, 2000),
    "std_4m": (2000, 2000),
    "mean_1m": (1000, 1000),
}
SCALAR = {"sum_4m", "std_4m", "mean_1m"}


def emit(task, times, checksum):
    print(json.dumps({"task": task, "times_ms": times,
                      "checksum": checksum}))


# ---------------- numpy ----------------

def np_run(task, reps, warmup):
    import numpy as np

    rows, cols = SHAPES[task]
    idx = np.arange(rows * cols, dtype=np.int64)
    a = ((idx % 97) / 97.0).reshape(rows, cols)
    b = None
    if task in ("matmul_256", "matmul_512", "add_1m", "mul_1m"):
        b = a * 0.5 + 0.25
    elif task == "add_row_1m":
        b = (a[0] * 0.5 + 0.25).reshape(1, cols)
    elif task == "sigmoid_1m":
        a = a * 4.0 - 2.0

    def once():
        if task.startswith("matmul"):
            return a @ b
        if task == "add_1m":
            return a + b
        if task == "mul_1m":
            return a * b
        if task == "add_row_1m":
            return a + b
        if task == "sigmoid_1m":
            return 1.0 / (1.0 + np.exp(-a))
        if task == "transpose_1024":
            return np.ascontiguousarray(a.T)
        if task == "sum_4m":
            return float(a.sum())
        if task == "mean_1m":
            return float(a.mean())
        if task == "std_4m":
            return float(a.std())  # population, ddof=0
        raise ValueError(task)

    out = None
    times = []
    for rep in range(warmup + reps):
        t0 = time.perf_counter()
        fresh = once()
        t1 = time.perf_counter()
        if rep >= warmup:
            times.append((t1 - t0) * 1000.0)
        out = fresh
    if task in SCALAR:
        emit(task, times, [out])
        return
    wr = (np.arange(rows) % 97) / 97.0
    wc = (np.arange(cols) % 97) / 97.0
    emit(task, times, [float(out.sum()),
                       float(wr @ out.sum(axis=1)),
                       float(wc @ out.sum(axis=0))])


def np_probe(task):
    import numpy as np

    def mat(r, c, which):
        idx = np.arange(r * c, dtype=np.int64)
        if which == 0:
            v = ((idx * 37) % 251) / 256.0
        else:
            v = ((idx * 91 + 13) % 241) / 256.0
        return v.reshape(r, c)

    if task in ("sum", "mean", "std"):
        a = mat(37, 53, 0)
        v = {"sum": a.sum, "mean": a.mean, "std": a.std}[task]()
        emit("probe_" + task, [], [float(v)])
        return
    a = mat(37, 53, 0)
    if task == "add":
        out = a + mat(37, 53, 1)
    elif task == "mul":
        out = a * mat(37, 53, 1)
    elif task == "add_row":
        out = a + mat(1, 53, 1)
    elif task == "transpose":
        out = np.ascontiguousarray(a.T)
    elif task == "sigmoid":
        out = 1.0 / (1.0 + np.exp(-a))
    elif task == "matmul":
        out = a @ mat(53, 29, 1)
    else:
        raise ValueError(task)
    scale = 1.0 if task == "sigmoid" else 65536.0
    wr = np.arange(1, out.shape[0] + 1, dtype=np.float64)
    wc = np.arange(1, out.shape[1] + 1, dtype=np.float64)
    emit("probe_" + task, [], [float(out.sum() * scale),
                               float(wr @ out.sum(axis=1) * scale),
                               float(wc @ out.sum(axis=0) * scale)])


# ---------------- pure python ----------------

def py_flat(n):
    return [(i % 97) / 97.0 for i in range(n)]


def py_rows(flat, rows, cols):
    return [flat[i * cols:(i + 1) * cols] for i in range(rows)]


def py_checksum_flat(flat, rows, cols):
    wr = [(i % 97) / 97.0 for i in range(rows)]
    wc = [(j % 97) / 97.0 for j in range(cols)]
    rw = 0.0
    for i in range(rows):
        rw += wr[i] * sum(flat[i * cols:(i + 1) * cols])
    cw = 0.0
    for j in range(cols):
        cw += wc[j] * sum(flat[j::cols])
    return [sum(flat), rw, cw]


def py_run(task, reps, warmup):
    rows, cols = SHAPES[task]
    n = rows * cols
    a = py_flat(n)
    b = None
    a_rows = None
    if task in ("add_1m", "mul_1m"):
        b = [x * 0.5 + 0.25 for x in a]
    elif task == "sigmoid_1m":
        a = [x * 4.0 - 2.0 for x in a]
    elif task.startswith("matmul") or task in ("add_row_1m",
                                                "transpose_1024"):
        a_rows = py_rows(a, rows, cols)
        if task.startswith("matmul"):
            b = py_rows([x * 0.5 + 0.25 for x in a], rows, cols)
        elif task == "add_row_1m":
            b = [x * 0.5 + 0.25 for x in a[:cols]]

    def once():
        if task.startswith("matmul"):
            nn = rows
            out = [[0.0] * nn for _ in range(nn)]
            for i in range(nn):
                oi = out[i]
                ai = a_rows[i]
                for k in range(nn):
                    aik = ai[k]
                    bk = b[k]
                    for j in range(nn):
                        oi[j] += aik * bk[j]
            return out
        if task == "add_1m":
            return [x + y for x, y in zip(a, b)]
        if task == "mul_1m":
            return [x * y for x, y in zip(a, b)]
        if task == "add_row_1m":
            return [[x + y for x, y in zip(row, b)]
                    for row in a_rows]
        if task == "sigmoid_1m":
            exp = math.exp
            return [1.0 / (1.0 + exp(-x)) if x >= 0
                    else exp(x) / (1.0 + exp(x)) for x in a]
        if task == "transpose_1024":
            return [list(col) for col in zip(*a_rows)]
        if task == "sum_4m":
            return sum(a)
        if task == "mean_1m":
            return sum(a) / n
        if task == "std_4m":
            m = sum(a) / n
            return math.sqrt(
                sum((x - m) * (x - m) for x in a) / n)
        raise ValueError(task)

    out = None
    times = []
    for rep in range(warmup + reps):
        t0 = time.perf_counter()
        fresh = once()
        t1 = time.perf_counter()
        if rep >= warmup:
            times.append((t1 - t0) * 1000.0)
        out = fresh
    if task in SCALAR:
        emit(task, times, [out])
        return
    if isinstance(out[0], list):
        flat = [x for row in out for x in row]
        orows, ocols = len(out), len(out[0])
    else:
        flat, orows, ocols = out, rows, cols
    emit(task, times, py_checksum_flat(flat, orows, ocols))


def py_probe(task):
    def mat(r, c, which):
        flat = []
        for idx in range(r * c):
            if which == 0:
                flat.append(((idx * 37) % 251) / 256.0)
            else:
                flat.append(((idx * 91 + 13) % 241) / 256.0)
        return py_rows(flat, r, c)

    if task in ("sum", "mean", "std"):
        a = [x for row in mat(37, 53, 0) for x in row]
        if task == "sum":
            v = sum(a)
        elif task == "mean":
            v = sum(a) / len(a)
        else:
            m = sum(a) / len(a)
            v = math.sqrt(sum((x - m) * (x - m) for x in a)
                          / len(a))
        emit("probe_" + task, [], [v])
        return
    a = mat(37, 53, 0)
    if task in ("add", "mul"):
        b = mat(37, 53, 1)
        if task == "add":
            out = [[x + y for x, y in zip(ra, rb)]
                   for ra, rb in zip(a, b)]
        else:
            out = [[x * y for x, y in zip(ra, rb)]
                   for ra, rb in zip(a, b)]
    elif task == "add_row":
        brow = mat(1, 53, 1)[0]
        out = [[x + y for x, y in zip(row, brow)] for row in a]
    elif task == "transpose":
        out = [list(col) for col in zip(*a)]
    elif task == "sigmoid":
        out = [[1.0 / (1.0 + math.exp(-x)) for x in row]
               for row in a]
    elif task == "matmul":
        b = mat(53, 29, 1)
        out = [[0.0] * 29 for _ in range(37)]
        for i in range(37):
            for k in range(53):
                aik = a[i][k]
                for j in range(29):
                    out[i][j] += aik * b[k][j]
    else:
        raise ValueError(task)
    scale = 1.0 if task == "sigmoid" else 65536.0
    orows, ocols = len(out), len(out[0])
    total = sum(sum(row) for row in out) * scale
    rw = sum((i + 1) * sum(out[i]) for i in range(orows)) * scale
    cw = sum((j + 1) * sum(out[i][j] for i in range(orows))
             for j in range(ocols)) * scale
    emit("probe_" + task, [], [total, rw, cw])


def main():
    mode, task = sys.argv[1], sys.argv[2]
    if task == "none":
        if mode == "numpy":
            import numpy  # noqa: F401  (startup includes import)
        emit("none", [], [])
        return
    if task == "probe":
        (np_probe if mode == "numpy" else py_probe)(sys.argv[3])
        return
    reps, warmup = int(sys.argv[3]), int(sys.argv[4])
    (np_run if mode == "numpy" else py_run)(task, reps, warmup)


if __name__ == "__main__":
    main()
