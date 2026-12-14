#!/usr/bin/env python3
"""numpy contender for bench/plan/run.py.

    python3 bench/plan/py_bench.py <rows> <cols> <reps> <warmup>

Same data and math as plan_bench.n3:
    out = tanh(clip(2*x + y, -1, 1)) * 3 - 0.5
written as one numpy expression, which materializes a temporary
array per operation (that is the point of the comparison).
Input construction and the checksum run are outside the timed
loop; import/startup is excluded by in-process timing, exactly
like the NOD3 contenders. Prints:
    result numpy <elapsed_ms> <reps> <checksum> <sink> 0
"""
from __future__ import annotations

import sys
import time

import numpy as np


def main() -> int:
    rows, cols, reps, warmup = (int(a) for a in sys.argv[1:5])
    n = rows * cols
    idx = np.arange(n, dtype=np.float64)
    x = (idx % 97) / 97 * 2 - 1
    col = np.arange(cols, dtype=np.float64)
    y = np.tile((col % 89) / 89 - 0.5, rows)

    def rep():
        return np.tanh(np.clip(2 * x + y, -1, 1)) * 3 - 0.5

    checksum = float(np.sum(rep()))
    sink = 0.0
    for _ in range(warmup):
        sink += float(rep()[0])
    t0 = time.perf_counter()
    for _ in range(reps):
        out = rep()
        sink += float(out[0]) + float(out[-1])
    elapsed_ms = (time.perf_counter() - t0) * 1000
    print(f"result numpy {elapsed_ms:.6f} {reps} "
          f"{checksum:.15g} {sink:.15g} 0")
    return 0


if __name__ == "__main__":
    sys.exit(main())
