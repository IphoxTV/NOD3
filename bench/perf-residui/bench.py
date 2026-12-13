#!/usr/bin/env python3
"""Perf residui (task C): interleaved same-session baseline + levers.

Builds each workload once via tools/nod3.py (default -O2 + PCH + program
cache), then runs all variants round-robin with rotating order, median
of reps, stdout verified identical within each workload family.
N comes from argv of the workload programs themselves.

Also measures compile time: nod3c emit, gcc on generated C with/without
PCH (cold PCH build counted separately), program-cache hit, --opt1.

Usage: python3 bench/perf-residui/bench.py [--reps 7] [--quick]
Writes results.json next to this file.
"""
from __future__ import annotations
import argparse, json, os, statistics, subprocess, sys, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
WL = HERE / "workloads"
BUILD = HERE / "build"

FAMILIES = {
    "fib": (["fib_int", "fib_dyn"], "30"),
    "closure": (["closure_lambda", "closure_lambda_typed", "closure_direct", "closure_inline"], "3000000"),
    "matmul": (["matmul_nested", "matmul_flat_ijk", "matmul_flat_ikj",
                "matmul_flat_ikj_row"], "192"),
}
QUICK = {"fib": "26", "closure": "500000", "matmul": "96"}


def run(cmd, env=None):
    t0 = time.perf_counter()
    p = subprocess.run(cmd, capture_output=True, text=True, cwd=ROOT, env=env)
    return time.perf_counter() - t0, p


def build(name, extra=()):
    BUILD.mkdir(exist_ok=True)
    out = BUILD / (name + ("_" + "_".join(e.strip("-") for e in extra) if extra else ""))
    dt, p = run([sys.executable, "tools/nod3.py", "build", str(WL / f"{name}.n3"),
                 "-o", str(out), *extra])
    if p.returncode != 0:
        raise SystemExit(f"build {name} failed:\n{p.stdout}\n{p.stderr}")
    return out, dt


def interleaved(variants, arg, reps):
    """variants: list[(label, exe)] -> {label: {median_ms, reps_ms, stdout}}"""
    times = {label: [] for label, _ in variants}
    outs = {}
    # warmup (also stdout check)
    for label, exe in variants:
        _, p = run([str(exe), arg])
        assert p.returncode == 0, (label, p.stderr)
        outs[label] = p.stdout
    assert len(set(outs.values())) == 1, f"stdout mismatch: {outs}"
    for r in range(reps):
        order = variants[r % len(variants):] + variants[:r % len(variants)]
        for label, exe in order:
            dt, p = run([str(exe), arg])
            assert p.returncode == 0 and p.stdout == outs[label]
            times[label].append(round(dt * 1000, 2))
    return {label: {"median_ms": round(statistics.median(v), 2),
                    "min_ms": min(v), "reps_ms": v,
                    "stdout": outs[label].strip()}
            for label, v in times.items()}


def compile_times(reps):
    """Emit + gcc +/- PCH + cache hit, on fib_int (small) and a std-import
    program (idiom pulls text+list+sort: bigger generated C)."""
    res = {}
    nod3c = ROOT / "build_general" / "nod3c"
    for prog, src in [("fib_int", WL / "fib_int.n3"),
                      ("idiom_prog", HERE / "spec_programs" / "p_idiom.n3")]:
        c_out = BUILD / f"{prog}.c"
        emit = []
        for _ in range(reps):
            dt, p = run([str(nod3c), "--general", str(src), str(c_out)])
            assert p.returncode == 0, p.stderr
            emit.append(round(dt * 1000, 2))
        entry = {"generated_c_bytes": c_out.stat().st_size,
                 "nod3c_emit_median_ms": round(statistics.median(emit), 2),
                 "nod3c_emit_reps_ms": emit}
        # gcc plain (no PCH), interleaved with gcc -O1 and -O3
        variants = [("gcc_O2", ["gcc", "-O2"]), ("gcc_O1", ["gcc", "-O1"]),
                    ("gcc_O3_native", ["gcc", "-O3", "-march=native"])]
        times = {k: [] for k, _ in variants}
        for r in range(reps):
            order = variants[r % 3:] + variants[:r % 3]
            for label, cc in order:
                dt, p = run(cc + ["-std=c11", f"-I{ROOT}/include", str(c_out),
                                  "-lm", "-o", str(BUILD / f"{prog}_{label}")])
                assert p.returncode == 0, p.stderr
                times[label].append(round(dt * 1000, 2))
        for label, v in times.items():
            entry[label + "_median_ms"] = round(statistics.median(v), 2)
            entry[label + "_reps_ms"] = v
        res[prog] = entry
    # End-to-end via tools/nod3.py: cold-ish (unique copy => cache miss,
    # PCH warm), cache hit, NOD3_NO_PCH=1 miss, --opt1 miss.
    src = (HERE / "spec_programs" / "p_idiom.n3").read_text()
    e2e = {}
    for label, extra, env_extra in [
            ("build_miss_pch_warm", [], {}),
            ("build_miss_no_pch", [], {"NOD3_NO_PCH": "1"}),
            ("build_miss_opt1", ["--opt1"], {})]:
        ts = []
        for r in range(reps):
            uniq = BUILD / f"uniq_{label}_{r}.n3"
            uniq.write_text(src + f"\n# cache-buster {label} {r} {time.time_ns()}\n")
            env = {**os.environ, **env_extra}
            dt, p = run([sys.executable, "tools/nod3.py", "build", str(uniq),
                         "-o", str(BUILD / f"uniq_{label}_{r}")], env=env)
            assert p.returncode == 0, p.stderr
            ts.append(round(dt * 1000, 2))
        e2e[label] = {"median_ms": round(statistics.median(ts), 2), "reps_ms": ts}
    ts = []
    for _ in range(reps):  # same file again: program-cache hit
        dt, p = run([sys.executable, "tools/nod3.py", "build",
                     str(HERE / "spec_programs" / "p_idiom.n3"),
                     "-o", str(BUILD / "idiom_cached")])
        assert p.returncode == 0, p.stderr
        ts.append(round(dt * 1000, 2))
    e2e["build_cache_hit"] = {"median_ms": round(statistics.median(ts), 2), "reps_ms": ts}
    res["end_to_end"] = e2e
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--reps", type=int, default=7)
    ap.add_argument("--quick", action="store_true")
    ap.add_argument("--compile-only", action="store_true")
    a = ap.parse_args()
    results = {"reps": a.reps, "loadavg_start": os.getloadavg()}
    for fam, (names, arg) in ({} if a.compile_only else FAMILIES).items():
        if a.quick:
            arg = QUICK[fam]
        variants = []
        for name in names:
            exe, _ = build(name)
            variants.append((name, exe))
        # flag lever on the family's first variant: -O3 -march=native
        # recompiled from the same generated C (prototype, not a default).
        results[fam] = {"n_argv": arg, **interleaved(variants, arg, a.reps)}
        print(fam, {k: v["median_ms"] for k, v in results[fam].items()
                    if isinstance(v, dict)})
    results["compile"] = compile_times(a.reps)
    print(json.dumps(results["compile"], indent=1))
    results["loadavg_end"] = os.getloadavg()
    (HERE / "results.json").write_text(json.dumps(results, indent=1))
    print("wrote", HERE / "results.json")


if __name__ == "__main__":
    main()
