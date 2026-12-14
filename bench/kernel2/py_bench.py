#!/usr/bin/env python3
"""numpy contender for bench/kernel2. Usage: py_bench.py mm|addop n reps.
BLAS thread count comes from OPENBLAS_NUM_THREADS/OMP_NUM_THREADS env
set by run.py; which BLAS is linked is reported by run.py."""
import json
import sys
import time

import numpy as np

mode, n, reps = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
N = n * n if mode == "mm" else n
a = (np.arange(N) % 97) / 97.0
b = a * 0.5 + 0.25
if mode == "mm":
    a = a.reshape(n, n)
    b = b.reshape(n, n)
times = []
o = None
for r in range(-1, reps):
    t0 = time.perf_counter()
    o = a @ b if mode == "mm" else a + b
    t1 = time.perf_counter()
    if r >= 0:
        times.append((t1 - t0) * 1e3)
times.sort()
print(json.dumps({"mode": mode, "n": n, "min": round(times[0], 4),
                  "med": round(times[len(times) // 2], 4),
                  "bad": 0, "cs": float(o.sum())}))
