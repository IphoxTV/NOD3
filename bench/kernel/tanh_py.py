#!/usr/bin/env python3
"""numpy tanh_1m contender, same data/protocol as tanh_bench.n3."""
import json, sys, time
import numpy as np
reps, warmup = int(sys.argv[1]), int(sys.argv[2])
idx = np.arange(1000000, dtype=np.int64)
a = ((idx % 97) / 97.0 * 4.0 - 2.0).reshape(1000, 1000)
out, times = None, []
for rep in range(warmup + reps):
    t0 = time.perf_counter()
    fresh = np.tanh(a)
    t1 = time.perf_counter()
    if rep >= warmup:
        times.append((t1 - t0) * 1000.0)
    out = fresh
print(json.dumps({"task": "tanh_1m", "times_ms": times,
                  "checksum": [float(out.sum())]}))
