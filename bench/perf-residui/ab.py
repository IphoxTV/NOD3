#!/usr/bin/env python3
"""A/B interleaved: ab.py <arg> <reps> label=exe [label=exe...]
Rotating order, stdout+rc must match across variants. Prints median/min ms."""
import statistics, subprocess, sys, time, os
arg, reps = sys.argv[1], int(sys.argv[2])
variants = [(s.split("=",1)[0], s.split("=",1)[1]) for s in sys.argv[3:]]
times = {k: [] for k,_ in variants}; outs = {}
for label, exe in variants:  # warmup
    p = subprocess.run([exe, arg], capture_output=True, text=True)
    outs[label] = (p.returncode, p.stdout, p.stderr)
assert len(set(outs.values())) == 1, f"mismatch {outs}"
print("load", [round(x,2) for x in os.getloadavg()], "out", outs[variants[0][0]][1].strip())
for r in range(reps):
    order = variants[r % len(variants):] + variants[:r % len(variants)]
    for label, exe in order:
        t0 = time.perf_counter()
        p = subprocess.run([exe, arg], capture_output=True, text=True)
        dt = (time.perf_counter()-t0)*1000
        assert (p.returncode, p.stdout, p.stderr) == outs[label]
        times[label].append(round(dt,2))
for label,_ in variants:
    v = times[label]
    print(f"{label}: median={statistics.median(v):.2f} min={min(v):.2f} reps={v}")
