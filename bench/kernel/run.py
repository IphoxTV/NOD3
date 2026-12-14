#!/usr/bin/env python3
"""bench/kernel - A/B interleaved for the numeric kernel work
(elementwise fused finite check, vector exp sigmoid/tanh,
staged transpose) in include/nod3_pack_array.h.

    python3 bench/kernel/run.py --before-bin <nod3_bench built
        with the previous header> [--before-tanh-bin <...>]
        [--rounds 7]

Same task, same data, verified checksum, reusing the
bench/numerico contenders (nod3_bench.n3 / c_bench.c /
py_bench.py numpy) plus bench/kernel tanh contenders.
Contenders per task: nod3_before_1t (if --before-bin),
nod3_after_1t, nod3_after (default threads), c_o2 (plain C
-O2 generic, 1 thread), numpy_1t. Rounds are interleaved with
rotating + reversing contender order so VM contention hits all
sides; reported min + median over all reps. Checksums must
agree within 1e-9 relative (sigmoid/tanh bits changed by the
declared exp polynomial; add/mul/add_row/transpose checksums
must match before/after exactly as printed).
Writes bench/kernel/results.json, prints a markdown table.
Build artifacts go to bench/kernel/build/ (gitignored)."""
from __future__ import annotations
import argparse, json, os, pathlib, statistics, subprocess, sys

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
NUM = ROOT / "bench" / "numerico"
BUILD = HERE / "build"
TASKS = {  # task -> (reps, warmup)
    "add_1m": (20, 3), "mul_1m": (20, 3),
    "sigmoid_1m": (10, 2), "tanh_1m": (10, 2),
    "add_row_1m": (20, 3), "transpose_1024": (20, 3),
}
EXACT = {"add_1m", "mul_1m", "add_row_1m", "transpose_1024"}


def build(before_bin, before_tanh_bin):
    BUILD.mkdir(exist_ok=True)
    subprocess.run([sys.executable, str(ROOT / "tools" / "nod3.py"),
                    "build", str(NUM / "nod3_bench.n3"),
                    "-o", str(BUILD / "nod3_bench_after")],
                   check=True, cwd=str(ROOT),
                   stdout=subprocess.DEVNULL)
    subprocess.run([sys.executable, str(ROOT / "tools" / "nod3.py"),
                    "build", str(HERE / "tanh_bench.n3"),
                    "-o", str(BUILD / "tanh_after")],
                   check=True, cwd=str(ROOT),
                   stdout=subprocess.DEVNULL)
    for src, out in [(NUM / "c_bench.c", "c_bench"),
                     (HERE / "tanh_c.c", "tanh_c")]:
        subprocess.run(["gcc", "-O2", "-std=c11", "-Wall",
                        "-Wextra", "-o", str(BUILD / out),
                        str(src), "-lm"], check=True, cwd=str(ROOT))
    bins = {"after": BUILD / "nod3_bench_after",
            "after_tanh": BUILD / "tanh_after",
            "c": BUILD / "c_bench", "c_tanh": BUILD / "tanh_c",
            "before": pathlib.Path(before_bin) if before_bin else None,
            "before_tanh": (pathlib.Path(before_tanh_bin)
                            if before_tanh_bin else None)}
    return bins


def contender_cmd(name, task, reps, warmup, bins):
    env = dict(os.environ)
    if task == "tanh_1m":
        if name == "nod3_before_1t":
            if not bins["before_tanh"]:
                return None, None
            env["NOD3_THREADS"] = "1"
            return [str(bins["before_tanh"]), str(reps),
                    str(warmup)], env
        if name in ("nod3_after_1t", "nod3_after"):
            if name.endswith("_1t"):
                env["NOD3_THREADS"] = "1"
            return [str(bins["after_tanh"]), str(reps),
                    str(warmup)], env
        if name == "c_o2":
            return [str(bins["c_tanh"]), str(reps),
                    str(warmup)], env
        for k in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS",
                  "MKL_NUM_THREADS"):
            env[k] = "1"
        return [sys.executable, str(HERE / "tanh_py.py"),
                str(reps), str(warmup)], env
    if name == "nod3_before_1t":
        if not bins["before"]:
            return None, None
        env["NOD3_THREADS"] = "1"
        return [str(bins["before"]), task, str(reps),
                str(warmup)], env
    if name in ("nod3_after_1t", "nod3_after"):
        if name.endswith("_1t"):
            env["NOD3_THREADS"] = "1"
        return [str(bins["after"]), task, str(reps),
                str(warmup)], env
    if name == "c_o2":
        return [str(bins["c"]), task, str(reps), str(warmup)], env
    for k in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS",
              "MKL_NUM_THREADS", "NUMEXPR_NUM_THREADS"):
        env[k] = "1"
    return [sys.executable, str(NUM / "py_bench.py"), "numpy",
            task, str(reps), str(warmup)], env


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--before-bin")
    ap.add_argument("--before-tanh-bin")
    ap.add_argument("--rounds", type=int, default=7)
    args = ap.parse_args()
    bins = build(args.before_bin, args.before_tanh_bin)
    contenders = ["nod3_before_1t", "nod3_after_1t", "nod3_after",
                  "c_o2", "numpy_1t"]
    results = {"rounds": args.rounds,
               "loadavg_start": list(os.getloadavg()),
               "tasks": {}}
    for task, (reps, warmup) in TASKS.items():
        times = {c: [] for c in contenders}
        checks = {}
        for rnd in range(args.rounds):
            order = contenders[rnd % len(contenders):] + \
                contenders[:rnd % len(contenders)]
            if rnd % 2:
                order = order[::-1]
            for name in order:
                cmd, env = contender_cmd(name, task, reps,
                                         warmup, bins)
                if cmd is None:
                    continue
                out = subprocess.run(cmd, capture_output=True,
                                     env=env, cwd=str(ROOT),
                                     check=True)
                data = json.loads(
                    out.stdout.decode().strip().splitlines()[-1])
                assert len(data["times_ms"]) == reps, (name, task)
                times[name] += data["times_ms"]
                checks[name] = data["checksum"]
        # checksum verification
        ref = checks.get("nod3_after_1t") or checks["c_o2"]
        verdict = {}
        for name, cs in checks.items():
            maxrel = max(abs(a - b) / max(1.0, abs(b))
                         for a, b in zip(cs, ref))
            verdict[name] = {"checksum": cs,
                             "max_rel_diff": maxrel,
                             "ok": maxrel <= 1e-9}
            assert verdict[name]["ok"], (task, name, cs, ref)
        if task in EXACT and "nod3_before_1t" in checks:
            assert checks["nod3_before_1t"] == \
                checks["nod3_after_1t"], (task, "before!=after")
            verdict["before_after_exact"] = True
        summary = {}
        for name in contenders:
            if times[name]:
                summary[name] = {
                    "min_ms": min(times[name]),
                    "median_ms": statistics.median(times[name]),
                    "n": len(times[name])}
        results["tasks"][task] = {"summary": summary,
                                  "checks": verdict}
        print(task, {k: (round(v["min_ms"], 3),
                         round(v["median_ms"], 3))
                     for k, v in summary.items()})
    results["loadavg_end"] = list(os.getloadavg())
    (HERE / "results.json").write_text(
        json.dumps(results, indent=1))
    print("\n| task | " + " | ".join(contenders) + " |")
    print("|---|" + "---:|" * len(contenders))
    for task in TASKS:
        row = []
        for name in contenders:
            s = results["tasks"][task]["summary"].get(name)
            row.append(f"{s['median_ms']:.3f} ({s['min_ms']:.3f})"
                       if s else "-")
        print(f"| {task} | " + " | ".join(row) + " |")


if __name__ == "__main__":
    main()
