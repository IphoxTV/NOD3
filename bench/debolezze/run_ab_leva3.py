#!/usr/bin/env python3
"""Leva 3 A/B: C compiler optimisation level for generated programs.

For each workload the generated C is produced once by nod3c, then
compiled interleaved (rotating order) with gcc/clang at -O1 and -O2
(plus optional PCH arms for hello/rows), timing compile and run
separately. Stdout must be byte-identical across every arm/rep.
Medians reported; raw reps in results_ab_leva3.json.

    python3 bench/debolezze/run_ab_leva3.py [--reps 7] [--pch]
"""
from __future__ import annotations

import argparse
import json
import os
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
COMPILE_WORKLOADS = {
    "hello": ROOT / "bench/audit2_perf/nod3/hello.n3",
    "hello_std": ROOT / "bench/audit2_perf/nod3/hello_std.n3",
    "rows": ROOT / "bench/audit2_perf/nod3/rows_filter_sort.n3",
    "gestionale": HERE / "workloads/gestionale.n3",
}
RUNTIME_WORKLOADS = {
    "loop": HERE / "workloads/loop.n3",
    "fib": HERE / "workloads/fib.n3",
    "sort": HERE / "workloads/sort.n3",
    "json": ROOT / "bench/audit2_perf/nod3/json_write.n3",
    "tree": HERE / "workloads/tree.n3",
    "upper": ROOT / "bench/audit2_perf/nod3/upper.n3",
}
ARMS = [("gcc", "-O1"), ("gcc", "-O2"), ("clang", "-O1"), ("clang", "-O2")]


def timed(cmd: list[str]) -> tuple[float, subprocess.CompletedProcess]:
    t0 = time.perf_counter()
    proc = subprocess.run(cmd, capture_output=True)
    return (time.perf_counter() - t0) * 1000, proc


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--reps", type=int, default=7)
    ap.add_argument("--pch", action="store_true",
                    help="also probe clang/gcc PCH compile arms")
    ap.add_argument("--runner", action="store_true",
                    help="end-to-end runner build A/B: PCH warm vs "
                         "NOD3_NO_PCH=1 (the pre-leva3 behaviour)")
    args = ap.parse_args()
    nod3c = ROOT / "build_general/nod3c"
    if not nod3c.exists():
        print("build nod3c first (make)", file=sys.stderr)
        return 2
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    work = Path(tempfile.mkdtemp(prefix="leva3-"))
    results: dict = {"reps": args.reps, "compile": {}, "runtime": {},
                     "pch": {}}
    print(f"scratch {work} load {os.getloadavg()}")

    def generate(name: str, src: Path) -> Path:
        gen = work / f"{name}.c"
        proc = subprocess.run([str(nod3c), "--general", str(src), str(gen)],
                              env=env, capture_output=True, text=True)
        if proc.returncode != 0:
            raise SystemExit(f"nod3c failed for {name}: {proc.stderr}")
        return gen

    def compile_cmd(cc: str, opt: str, gen: Path, exe: Path,
                    extra: list[str] | None = None) -> list[str]:
        return [cc, opt, "-std=c11", "-Wall", "-Wextra",
                *(extra or []), f"-I{ROOT / 'include'}", str(gen),
                "-o", str(exe), "-lm"]

    # ---- compile time + exe size (interleaved, rotating) ----
    for name, src in COMPILE_WORKLOADS.items():
        gen = generate(name, src)
        times: dict[str, list[float]] = {f"{c}{o}": [] for c, o in ARMS}
        sizes: dict[str, int] = {}
        outputs: set[bytes] = set()
        for rep in range(args.reps):
            order = ARMS[rep % len(ARMS):] + ARMS[:rep % len(ARMS)]
            for cc, opt in order:
                exe = work / f"{name}-{cc}{opt}"
                ms, proc = timed(compile_cmd(cc, opt, gen, exe))
                if proc.returncode != 0:
                    raise SystemExit(f"{cc} {opt} {name}: "
                                     f"{proc.stderr.decode()[:400]}")
                times[f"{cc}{opt}"].append(ms)
                sizes[f"{cc}{opt}"] = exe.stat().st_size
                run = subprocess.run([str(exe)], capture_output=True)
                outputs.add(run.stdout)
        assert len(outputs) == 1, f"{name}: stdout differs across arms"
        med = {k: round(statistics.median(v), 1) for k, v in times.items()}
        results["compile"][name] = {"gen_bytes": gen.stat().st_size,
                                    "median_ms": med, "exe_bytes": sizes,
                                    "reps_ms": times}
        print(f"compile {name:12s} gen={gen.stat().st_size:7d}B " +
              " ".join(f"{k}={med[k]:.0f}ms/{sizes[k]}B" for k in med))

    # ---- PCH probe: build PCH once, then per-compile with it ----
    if args.pch:
        for name in ("hello", "rows"):
            gen = work / f"{name}.c"
            for cc in ("clang", "gcc"):
                pchdir = work / f"pch-{cc}"
                pchdir.mkdir(exist_ok=True)
                if cc == "clang":
                    pch = pchdir / "runtime.pch"
                    build = [cc, "-O1", "-std=c11", "-Wall", "-Wextra",
                             f"-I{ROOT / 'include'}", "-x", "c-header",
                             str(ROOT / "include/nod3_general_runtime.h"),
                             "-o", str(pch)]
                    extra = ["-include-pch", str(pch)]
                else:
                    # GCC finds <header>.gch in -I dirs before the header.
                    pch = pchdir / "nod3_general_runtime.h.gch"
                    build = [cc, "-O1", "-std=c11", "-Wall", "-Wextra",
                             f"-I{ROOT / 'include'}", "-x", "c-header",
                             str(ROOT / "include/nod3_general_runtime.h"),
                             "-o", str(pch)]
                    extra = [f"-I{pchdir}"]
                build_ms, proc = timed(build)
                if proc.returncode != 0:
                    print(f"pch {cc} {name}: build failed "
                          f"{proc.stderr.decode()[:200]}")
                    continue
                times = []
                for rep in range(args.reps):
                    exe = work / f"{name}-{cc}-pch"
                    ms, proc = timed(compile_cmd(cc, "-O1", gen, exe, extra))
                    if proc.returncode != 0:
                        raise SystemExit(f"pch compile {cc} {name}: "
                                         f"{proc.stderr.decode()[:400]}")
                    times.append(ms)
                med = round(statistics.median(times), 1)
                results["pch"][f"{name}-{cc}"] = {
                    "pch_build_ms": round(build_ms, 1),
                    "pch_bytes": pch.stat().st_size,
                    "compile_median_ms": med, "reps_ms": times}
                print(f"pch {name:12s} {cc}: build={build_ms:.0f}ms "
                      f"pch={pch.stat().st_size}B compile-O1={med:.0f}ms")

    # ---- runtime (binaries built once per arm, runs interleaved) ----
    for name, src in RUNTIME_WORKLOADS.items():
        gen = generate(name, src)
        exes = {}
        for cc, opt in ARMS:
            exe = work / f"rt-{name}-{cc}{opt}"
            proc = subprocess.run(compile_cmd(cc, opt, gen, exe),
                                  capture_output=True)
            if proc.returncode != 0:
                raise SystemExit(f"{cc} {opt} {name}: "
                                 f"{proc.stderr.decode()[:400]}")
            exes[f"{cc}{opt}"] = exe
        times = {k: [] for k in exes}
        outputs = set()
        for rep in range(args.reps):
            keys = list(exes)
            order = keys[rep % len(keys):] + keys[:rep % len(keys)]
            for k in order:
                ms, proc = timed([str(exes[k])])
                if proc.returncode != 0:
                    raise SystemExit(f"run {name} {k} rc={proc.returncode}")
                times[k].append(ms)
                outputs.add(proc.stdout)
        assert len(outputs) == 1, f"{name}: stdout differs across arms"
        med = {k: round(statistics.median(v), 1) for k, v in times.items()}
        results["runtime"][name] = {"median_ms": med, "reps_ms": times}
        print(f"runtime {name:12s} " +
              " ".join(f"{k}={med[k]:.0f}ms" for k in med))

    # ---- end-to-end runner: build --no-cache, PCH warm vs off ----
    if args.runner:
        results["runner"] = {}
        for name, src in COMPILE_WORKLOADS.items():
            for cc in ("gcc", "clang"):
                times = {"pch": [], "nopch": []}
                for rep in range(args.reps):
                    order = ["pch", "nopch"] if rep % 2 == 0 \
                        else ["nopch", "pch"]
                    for arm in order:
                        env2 = {**os.environ, "CC": cc}
                        if arm == "nopch":
                            env2["NOD3_NO_PCH"] = "1"
                        t0 = time.perf_counter()
                        proc = subprocess.run(
                            [sys.executable, str(ROOT / "tools/nod3.py"),
                             "build", "--no-cache", str(src), "-o",
                             str(work / f"runner-{name}-{cc}")],
                            env=env2, capture_output=True)
                        ms = (time.perf_counter() - t0) * 1000
                        if proc.returncode != 0:
                            raise SystemExit(
                                f"runner {name} {cc} {arm}: "
                                f"{proc.stderr.decode()[:300]}")
                        times[arm].append(ms)
                med = {k: round(statistics.median(v), 1)
                       for k, v in times.items()}
                results["runner"][f"{name}-{cc}"] = {
                    "median_ms": med, "reps_ms": times}
                print(f"runner {name:12s} {cc}: pch={med['pch']:.0f}ms "
                      f"nopch={med['nopch']:.0f}ms")

    out = HERE / "results_ab_leva3.json"
    out.write_text(json.dumps(results, indent=1))
    print(f"wrote {out} load {os.getloadavg()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
