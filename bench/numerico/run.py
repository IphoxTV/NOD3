#!/usr/bin/env python3
"""bench/numerico - serious numeric benchmark, interleaved.

    python3 bench/numerico/run.py [--rounds 7] [--tasks a,b,...]

Same task, same input data, verified output, for six contenders:
  nod3       std/ml.n3 array pack, as shipped (threads default:
             online CPUs capped at 8, runtime AVX2/AVX-512 clones)
  nod3_1t    same with NOD3_THREADS=1 (isolates parallelism)
  numpy      numpy as shipped (system BLAS = OpenBLAS-pthread via
             libblas alternative, multi-threaded matmul)
  numpy_1t   numpy with OPENBLAS/OMP/MKL threads pinned to 1
  c_o2       plain C, gcc -O2 generic x86-64 (no -march, no
             -ffast-math), single thread, fresh output malloc/rep
  python     pure Python (lists/comprehensions/builtin sum)

Method: sizes come from argv to each contender process (no
constant folding); in-process monotonic timing (startup/import
excluded, measured separately); warmup reps untimed; rounds are
interleaved with rotating + reversing contender order (AB/BA
generalized) so VM contention hits all sides alike; reported
min + median over all reps of all rounds; loadavg recorded per
round; peak RSS per invocation via wait4 rusage.
Output verification: checksum triple (sum, row-weighted,
col-weighted; scalar tasks: the value) compared across contenders
with declared relative tolerance 1e-9 (reduction order and FMA
vs mul+add differ in last ulps). A separate small probe with
dyadic data + integer weights makes add/mul/add_row/transpose/
matmul checksums EXACT integers (scaled by 65536): those must
match bit-for-bit across contenders; sigmoid/sum/mean/std probe
tolerance 1e-12 relative. No linear solve task: std/ml.n3 has no
solve/lstsq/inv surface (and no std/numeric.n3 at bench time) -
declared in REPORT.md, not faked with a hand-rolled solver.
Writes bench/numerico/results.json and prints a markdown table.
"""
from __future__ import annotations

import argparse
import json
import os
import pathlib
import statistics
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BUILD = HERE / "build"

# task -> (reps_fast, warmup_fast, reps_python, warmup_python)
TASKS = {
    "matmul_256": (30, 3, 1, 0),
    "matmul_512": (10, 2, 1, 0),
    "add_1m": (20, 3, 3, 1),
    "mul_1m": (20, 3, 3, 1),
    "sigmoid_1m": (10, 2, 2, 1),
    "add_row_1m": (20, 3, 3, 1),
    "transpose_1024": (20, 3, 3, 1),
    "sum_4m": (20, 3, 3, 1),
    "std_4m": (10, 2, 2, 1),
    "mean_1m": (20, 3, 5, 1),
}
PROBES = ["add", "mul", "add_row", "transpose", "matmul",
          "sigmoid", "sum", "mean", "std"]
PROBE_EXACT = {"add", "mul", "add_row", "transpose", "matmul"}
CONTENDERS = ["nod3", "nod3_1t", "numpy", "numpy_1t", "c_o2",
              "python"]
TOL = 1e-9
PROBE_TOL = 1e-12


def contender_cmd(name, task, reps, warmup):
    env = dict(os.environ)
    if name == "nod3":
        cmd = [str(BUILD / "nod3_bench"), task, str(reps),
               str(warmup)]
    elif name == "nod3_1t":
        env["NOD3_THREADS"] = "1"
        cmd = [str(BUILD / "nod3_bench"), task, str(reps),
               str(warmup)]
    elif name in ("numpy", "numpy_1t"):
        if name == "numpy_1t":
            for k in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS",
                      "MKL_NUM_THREADS", "NUMEXPR_NUM_THREADS"):
                env[k] = "1"
        cmd = [sys.executable, str(HERE / "py_bench.py"), "numpy",
               task, str(reps), str(warmup)]
    elif name == "python":
        cmd = [sys.executable, str(HERE / "py_bench.py"), "python",
               task, str(reps), str(warmup)]
    elif name == "c_o2":
        cmd = [str(BUILD / "c_bench"), task, str(reps), str(warmup)]
    else:
        raise ValueError(name)
    return cmd, env


def probe_cmd(name, probe):
    cmd, env = contender_cmd(name, "probe", 0, 0)
    # replace the reps/warmup tail with the probe name
    if name in ("nod3", "nod3_1t", "c_o2"):
        cmd = cmd[:2] + [probe]
    else:
        cmd = cmd[:3] + ["probe", probe]
    return cmd, env


def run_child(cmd, env):
    """Run under rsswrap, return (stdout, wall_ms, peak_rss_kb).
    Peak RSS is the child's ru_maxrss reported by the tiny C
    wrapper (wait4 from this numpy-importing parent would inherit
    the parent's resident peak at fork and lie)."""
    t0 = time.perf_counter()
    proc = subprocess.run([str(BUILD / "rsswrap")] + cmd,
                          capture_output=True, env=env,
                          cwd=str(ROOT))
    wall = (time.perf_counter() - t0) * 1000.0
    err = proc.stderr.decode()
    rss = None
    for line in err.splitlines():
        if line.startswith("RSSWRAP_KB "):
            rss = int(line.split()[1])
    if proc.returncode != 0 or rss is None:
        raise RuntimeError(
            f"{cmd} failed rc={proc.returncode}\n{err}")
    return proc.stdout.decode(), wall, rss


def run_contender(name, task, reps, warmup):
    cmd, env = contender_cmd(name, task, reps, warmup)
    out, wall, rss = run_child(cmd, env)
    data = json.loads(out.strip().splitlines()[-1])
    assert data["task"] == task, (name, data)
    assert len(data["times_ms"]) == reps, (name, task, data)
    data["wall_ms"] = wall
    data["rss_kb"] = rss
    return data


def loadavg():
    return [float(x) for x in
            pathlib.Path("/proc/loadavg").read_text().split()[:3]]


def build_all():
    BUILD.mkdir(exist_ok=True)
    meta = {}
    t0 = time.perf_counter()
    subprocess.run([sys.executable, str(ROOT / "tools" / "nod3.py"),
                    "build", str(HERE / "nod3_bench.n3"),
                    "-o", str(BUILD / "nod3_bench")],
                   check=True, cwd=str(ROOT),
                   stdout=subprocess.DEVNULL)
    meta["nod3_build_s"] = time.perf_counter() - t0
    t0 = time.perf_counter()
    subprocess.run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                    "-o", str(BUILD / "c_bench"),
                    str(HERE / "c_bench.c"), "-lm"],
                   check=True, cwd=str(ROOT))
    meta["c_build_s"] = time.perf_counter() - t0
    subprocess.run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                    "-o", str(BUILD / "rsswrap"),
                    str(HERE / "rsswrap.c")],
                   check=True, cwd=str(ROOT))
    meta["nod3_binary_bytes"] = (BUILD / "nod3_bench").stat().st_size
    meta["c_binary_bytes"] = (BUILD / "c_bench").stat().st_size
    return meta


def environment():
    import platform

    import numpy as np

    blas = subprocess.run(
        ["readlink", "-f", "/usr/lib/x86_64-linux-gnu/libblas.so.3"],
        capture_output=True, text=True).stdout.strip()
    cpu = ""
    for line in pathlib.Path("/proc/cpuinfo").read_text().splitlines():
        if line.startswith("model name"):
            cpu = line.split(":", 1)[1].strip()
            break
    flags = ""
    for line in pathlib.Path("/proc/cpuinfo").read_text().splitlines():
        if line.startswith("flags"):
            flags = line
            break
    return {
        "cpu": cpu,
        "online_cpus": os.cpu_count(),
        "avx2": " avx2 " in flags or flags.endswith(" avx2"),
        "avx512f": "avx512f" in flags,
        "fma": " fma " in flags,
        "python": platform.python_version(),
        "numpy": np.__version__,
        "numpy_blas_lib": blas,
        "gcc": subprocess.run(["gcc", "--version"],
                              capture_output=True,
                              text=True).stdout.splitlines()[0],
        "c_flags": "gcc -O2 -std=c11 (generic x86-64, no -march, "
                   "no -ffast-math)",
        "nod3_flags": "tools/nod3.py build (default -O2); pack "
                      "runtime AVX2/AVX-512 clones + threads "
                      "(default online CPUs capped 8)",
        "julia": subprocess.run(["which", "julia"],
                                capture_output=True,
                                text=True).stdout.strip() or None,
        "std_numeric_n3_exists": (ROOT / "std" / "numeric.n3").exists(),
        "loadavg_at_start": loadavg(),
    }


def verify_probes():
    results = {}
    for probe in PROBES:
        checks = {}
        for name in CONTENDERS:
            cmd, env = probe_cmd(name, probe)
            out, _, _ = run_child(cmd, env)
            checks[name] = json.loads(
                out.strip().splitlines()[-1])["checksum"]
        ref = checks["c_o2"]
        verdict = {}
        for name, cs in checks.items():
            if probe in PROBE_EXACT:
                ok = cs == ref
                maxrel = 0.0 if ok else max(
                    abs(a - b) / max(1.0, abs(b))
                    for a, b in zip(cs, ref))
            else:
                maxrel = max(abs(a - b) / max(1e-30, abs(b))
                             for a, b in zip(cs, ref))
                ok = maxrel <= PROBE_TOL
            verdict[name] = {"ok": ok, "max_rel_diff_vs_c": maxrel}
        results[probe] = {"exact": probe in PROBE_EXACT,
                          "checksums": checks, "verdict": verdict}
        bad = [n for n, v in verdict.items() if not v["ok"]]
        print(f"probe {probe}: {'EXACT' if probe in PROBE_EXACT else 'tol'}"
              f" {'OK' if not bad else 'FAIL ' + str(bad)}",
              flush=True)
    return results


def startup():
    """Process wall for task=none (interpreter/import included for
    python/numpy), interleaved, median of 7."""
    walls = {n: [] for n in CONTENDERS}
    rss = {n: [] for n in CONTENDERS}
    for r in range(7):
        order = CONTENDERS[r % len(CONTENDERS):] + \
            CONTENDERS[:r % len(CONTENDERS)]
        if r % 2:
            order = order[::-1]
        for name in order:
            cmd, env = contender_cmd(name, "none", 0, 0)
            _, wall, peak = run_child(cmd, env)
            walls[name].append(wall)
            rss[name].append(peak)
    return {n: {"wall_ms_median": statistics.median(walls[n]),
                "wall_ms_min": min(walls[n]),
                "rss_kb_median": statistics.median(rss[n])}
            for n in CONTENDERS}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rounds", type=int, default=7)
    ap.add_argument("--tasks", default=",".join(TASKS))
    args = ap.parse_args()
    tasks = args.tasks.split(",")

    meta = build_all()
    env_info = environment()
    print(json.dumps(env_info, indent=1), flush=True)
    probes = verify_probes()
    start = startup()
    print("startup:", json.dumps(start), flush=True)

    results = {}
    for task in tasks:
        reps_f, warm_f, reps_p, warm_p = TASKS[task]
        per = {n: {"times_ms": [], "rss_kb": [], "checksums": []}
               for n in CONTENDERS}
        rounds_meta = []
        for r in range(args.rounds):
            order = CONTENDERS[r % len(CONTENDERS):] + \
                CONTENDERS[:r % len(CONTENDERS)]
            if r % 2:
                order = order[::-1]
            la_before = loadavg()
            for name in order:
                reps, warm = (reps_p, warm_p) if name == "python" \
                    else (reps_f, warm_f)
                data = run_contender(name, task, reps, warm)
                per[name]["times_ms"] += data["times_ms"]
                per[name]["rss_kb"].append(data["rss_kb"])
                per[name]["checksums"].append(data["checksum"])
            rounds_meta.append({"round": r, "order": order,
                                "loadavg_before": la_before,
                                "loadavg_after": loadavg()})
            print(f"{task} round {r} done loadavg={la_before}",
                  flush=True)
        # checksum verification across contenders (declared tol)
        ref = per["c_o2"]["checksums"][0]
        summary = {}
        for name in CONTENDERS:
            times = per[name]["times_ms"]
            cs = per[name]["checksums"][0]
            stable = all(c == cs for c in per[name]["checksums"])
            maxrel = max(abs(a - b) / max(1e-30, abs(b))
                         for a, b in zip(cs, ref))
            summary[name] = {
                "reps_total": len(times),
                "min_ms": min(times),
                "median_ms": statistics.median(times),
                "rss_kb_median": statistics.median(
                    per[name]["rss_kb"]),
                "checksum": cs,
                "checksum_stable_across_rounds": stable,
                "max_rel_diff_vs_c": maxrel,
                "checksum_ok": maxrel <= TOL,
            }
        results[task] = {"summary": summary,
                         "rounds": rounds_meta,
                         "raw": per}
        bad = [n for n, s in summary.items() if not s["checksum_ok"]]
        print(f"{task}: checksum {'OK' if not bad else 'FAIL ' + str(bad)}",
              flush=True)

    doc = {"environment": env_info, "build": meta,
           "tolerance_rel": TOL, "probe_tolerance_rel": PROBE_TOL,
           "rounds": args.rounds, "probes": probes,
           "startup": start, "tasks": results}
    (HERE / "results.json").write_text(json.dumps(doc, indent=1))

    # markdown table (median ms; min in results.json)
    print("\n| task | " + " | ".join(CONTENDERS) + " |")
    print("|---|" + "---:|" * len(CONTENDERS))
    for task in tasks:
        row = [task]
        for name in CONTENDERS:
            s = results[task]["summary"][name]
            row.append(f"{s['median_ms']:.3f} (min {s['min_ms']:.3f})")
        print("| " + " | ".join(row) + " |")


if __name__ == "__main__":
    main()
