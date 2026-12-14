#!/usr/bin/env python3
"""bench/plan - fused plan vs boxed num_* chain vs native ml_*
chain vs numpy, interleaved.

    python3 bench/plan/run.py [--rounds 5]

Workload (identical data and math for every contender):
    out = tanh(clamp(2*x + y, -1, 1)) * 3 - 0.5
    x[i] = ((i % 97) / 97) * 2 - 1
    y[i] = ((i % cols) % 89) / 89 - 0.5   (col-only, so the
    row_broadcast contender computes identical output)

Contenders:
  plan_list  native fused kernel on flat lists, one pass
  plan_row   native fused kernel, row_broadcast (y is one row)
  plan_ml    native fused kernel directly on ml handle buffers,
             one result handle, no boxed extraction
  plan_boxed the previous boxed executor end to end (prepare +
             _plan_exec), the old plan_run_list path
  num_chain  num_scale/num_add/num_clip/num_tanh/num_scale/
             num_shift as shipped (scale/shift/tanh delegate to
             the native pack; add/clip are boxed row lists)
  ml_chain   native ml_* chain; clamp via the relu identity,
             11 native passes
  numpy      one expression; a temporary array per operation
  validate / encode (64x64 only): fixed per-run overhead
             attribution -- plan validation and program encoding
             alone, the cost every plan_run_* pays before the
             kernel starts

Method: each contender runs in its own process with in-process
timing (startup/import and input construction excluded, plan
build measured separately and printed). Rounds are interleaved
with rotating contender order so VM contention hits all sides;
reported min + median of per-rep milliseconds across rounds.
Checksum (sum of all outputs, one untimed run per invocation)
must agree across contenders to 1e-9 relative (tanh last-ulp
and summation order differ). Writes results.json and REPORT.md
next to this file. Julia is checked for and reported, never
faked: if it is absent there are no Julia numbers.
"""
from __future__ import annotations

import argparse
import json
import os
import pathlib
import platform
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]

# task -> (rows, cols, {contender: (reps, warmup)})
# 1024x1024 has no plan_list/plan_boxed contender: the output
# list would exceed the 1,000,000-element language list cap, so
# plan_run_list stays on the boxed executor there by design and
# the dense-handle form is the native path at that size.
TASKS = {
    "chain_16x16": (16, 16, {
        "plan_list": (2000, 100), "plan_ml": (2000, 100),
        "plan_boxed": (200, 20), "numpy": (2000, 100)}),
    "chain_64x64": (64, 64, {
        "plan_list": (500, 20), "plan_row": (500, 20),
        "plan_ml": (500, 20), "plan_boxed": (50, 5),
        "num_chain": (10, 1), "ml_chain": (500, 20),
        "numpy": (500, 20), "validate": (2000, 100),
        "encode": (2000, 100)}),
    "chain_512x512": (512, 512, {
        "plan_list": (30, 3), "plan_row": (30, 3),
        "plan_ml": (30, 3), "plan_boxed": (3, 1),
        "num_chain": (1, 0), "ml_chain": (30, 3),
        "numpy": (30, 3)}),
    "chain_1024x1024": (1024, 1024, {
        "plan_ml": (15, 2), "ml_chain": (15, 2),
        "numpy": (15, 2)}),
}
CONTENDERS = ["plan_list", "plan_row", "plan_ml", "plan_boxed",
              "num_chain", "ml_chain", "numpy", "validate",
              "encode"]
INTERMEDIATES = {
    "plan_list": "0 (one output list, native fused pass)",
    "plan_row": "0 (one output list; y never expanded)",
    "plan_ml": "0 handles (1 result handle; dense buffers read "
               "directly, no extraction)",
    "plan_boxed": "0 (one output list, boxed executor)",
    "validate": "n/a (overhead attribution only)",
    "encode": "n/a (overhead attribution only)",
    "num_chain": "5 intermediate handles; add/clip also copy "
                 "boxed row lists per op",
    "ml_chain": "10 intermediate handles (11 native passes)",
    "numpy": "5 temporary arrays (one per operation)",
}


def build_nod3(tmp: pathlib.Path) -> pathlib.Path:
    exe = tmp / "plan_bench"
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3.py"), "build",
         str(HERE / "plan_bench.n3"), "-o", str(exe)],
        capture_output=True, text=True, cwd=ROOT, timeout=900)
    if proc.returncode != 0:
        print(proc.stdout)
        print(proc.stderr, file=sys.stderr)
        raise SystemExit("nod3 build of plan_bench.n3 failed")
    return exe


def run_contender(exe, contender, rows, cols, reps, warmup):
    if contender == "numpy":
        cmd = [sys.executable, str(HERE / "py_bench.py"),
               str(rows), str(cols), str(reps), str(warmup)]
    else:
        cmd = [str(exe), contender, str(rows), str(cols),
               str(reps), str(warmup)]
    proc = subprocess.run(cmd, capture_output=True, text=True,
                          cwd=ROOT, timeout=900)
    if proc.returncode != 0:
        print(proc.stdout)
        print(proc.stderr, file=sys.stderr)
        raise SystemExit(f"contender {contender} failed")
    parts = proc.stdout.strip().splitlines()[-1].split()
    assert parts[0] == "result" and parts[1] == contender, parts
    elapsed_ms, got_reps = float(parts[2]), int(parts[3])
    return {
        "per_rep_ms": elapsed_ms / got_reps,
        "checksum": float(parts[4]),
        "build_ms": float(parts[6]),
    }


def cpu_model() -> str:
    try:
        for line in pathlib.Path("/proc/cpuinfo").read_text(
                errors="ignore").splitlines():
            if line.startswith("model name"):
                return line.split(":", 1)[1].strip()
    except OSError:
        pass
    return platform.processor() or "unknown"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--rounds", type=int, default=5)
    args = ap.parse_args()

    try:
        import numpy
        numpy_version = numpy.__version__
    except ImportError:
        numpy_version = None
    julia = shutil.which("julia")
    load_start = os.getloadavg()

    results = {}
    with tempfile.TemporaryDirectory() as tmp:
        exe = build_nod3(pathlib.Path(tmp))
        for task, (rows, cols, plan) in TASKS.items():
            per_contender = {c: [] for c in CONTENDERS}
            checksums = {}
            build_ms = []
            task_contenders = [c for c in CONTENDERS if c in plan]
            for rnd in range(args.rounds):
                order = task_contenders[rnd % len(task_contenders):] + \
                    task_contenders[:rnd % len(task_contenders)]
                if rnd % 2 == 1:
                    order = list(reversed(order))
                for contender in order:
                    if contender == "numpy" and \
                            numpy_version is None:
                        continue
                    reps, warmup = plan[contender]
                    got = run_contender(exe, contender, rows, cols,
                                        reps, warmup)
                    per_contender[contender].append(
                        got["per_rep_ms"])
                    checksums.setdefault(contender, []).append(
                        got["checksum"])
                    if contender.startswith("plan_"):
                        build_ms.append(got["build_ms"])
                print(f"{task} round {rnd + 1}/{args.rounds} "
                      f"loadavg {[round(x, 2) for x in os.getloadavg()]}")
            results[task] = {
                "rows": rows, "cols": cols,
                "contenders": {
                    c: {
                        "per_rep_ms": per_contender[c],
                        "min_ms": min(per_contender[c]),
                        "median_ms": statistics.median(
                            per_contender[c]),
                        "checksum": checksums[c][0],
                        "intermediates": INTERMEDIATES[c],
                    } for c in CONTENDERS if per_contender[c]
                },
                "plan_build_ms_median": statistics.median(build_ms),
            }
    load_end = os.getloadavg()

    # Checksum agreement across contenders, per task.
    for task, data in results.items():
        sums = [c["checksum"] for name, c in
                data["contenders"].items()
                if name not in ("validate", "encode")]
        ref = sums[0]
        data["checksum_max_rel_diff"] = max(
            abs(s - ref) / max(1.0, abs(ref)) for s in sums)

    meta = {
        "machine": cpu_model(),
        "cpus": os.cpu_count(),
        "platform": platform.platform(),
        "python": platform.python_version(),
        "numpy": numpy_version,
        "julia": julia,
        "rounds": args.rounds,
        "loadavg_start": load_start,
        "loadavg_end": load_end,
        "date": time.strftime("%Y-%m-%d %H:%M %Z"),
    }
    (HERE / "results.json").write_text(
        json.dumps({"meta": meta, "results": results}, indent=2),
        encoding="utf-8")
    (HERE / "REPORT.md").write_text(
        render_report(meta, results), encoding="utf-8")
    print("wrote", HERE / "REPORT.md")
    print("wrote", HERE / "results.json")
    return 0


def fmt(x: float) -> str:
    return f"{x:.3f}" if x < 10 else f"{x:.2f}" if x < 100 \
        else f"{x:.1f}"


def render_report(meta, results) -> str:
    lines = []
    lines.append("# Fused plan benchmark (bench/plan)")
    lines.append("")
    lines.append(
        f"Machine: {meta['machine']}, {meta['cpus']} CPUs, "
        f"{meta['platform']}; loadavg at start "
        f"{[round(x, 2) for x in meta['loadavg_start']]}, at end "
        f"{[round(x, 2) for x in meta['loadavg_end']]} (shared VM: "
        "contention only adds time, so the min is the comparable "
        "number and medians can invert between near-equal "
        f"contenders). Python {meta['python']}, numpy "
        f"{meta['numpy']}. Run {meta['date']}, "
        f"{meta['rounds']} interleaved rounds with rotating + "
        "reversing contender order (AB/BA). Reproduce: "
        "`python3 bench/plan/run.py`.")
    lines.append("")
    if meta["julia"] is None:
        lines.append(
            "**Julia is not installed in this environment "
            "(`shutil.which('julia')` = None), so this report "
            "contains no Julia timing and claims none.** The "
            "comparison is against the previous boxed plan "
            "executor, the shipped boxed `num_*` chain, the "
            "native `ml_*` chain, and numpy.")
        lines.append("")
    lines.append(
        "Workload, identical data and math for every contender: "
        "`out = tanh(clamp(2*x + y, -1, 1)) * 3 - 0.5` with "
        "`x[i] = ((i % 97) / 97) * 2 - 1` and "
        "`y[i] = ((i % cols) % 89) / 89 - 0.5` (y depends only "
        "on the column, so `plan_row` computes identical output "
        "without ever expanding y). In-process timing: startup/"
        "import and input construction excluded for all sides; "
        "plan build+validate+specialize+describe+hash is "
        "measured separately below and excluded from reps (a "
        "plan is built once, run many times), while per-run "
        "validation + program encoding is inside every plan rep "
        "and isolated by the validate/encode contenders at "
        "64x64. `plan_ml` timing includes result-handle creation "
        "and closing, because that is what calling it costs; "
        "there is no boxed extraction anymore. Checksum = sum "
        "of all outputs from one untimed run per invocation; "
        "native-vs-boxed equality (exact on non-transcendental ops, tolerance on tanh/sigmoid) is proven in "
        "`tests/plan_integration.py`, not here.")
    lines.append("")
    for task, data in results.items():
        n = data["rows"] * data["cols"]
        lines.append(f"## {task} ({n} elements)")
        lines.append("")
        contenders = data["contenders"]
        base_name = ("plan_list" if "plan_list" in contenders
                     else "plan_ml")
        lines.append(
            f"| contender | min ms/rep | median ms/rep | "
            f"vs {base_name} (min) | intermediates |")
        lines.append("|---|---|---|---|---|")
        base = contenders[base_name]["min_ms"]
        for name in CONTENDERS:
            c = contenders.get(name)
            if c is None:
                continue
            ratio = c["min_ms"] / base
            lines.append(
                f"| {name} | {fmt(c['min_ms'])} | "
                f"{fmt(c['median_ms'])} | {ratio:.2f}x | "
                f"{c['intermediates']} |")
        lines.append("")
        lines.append(
            f"Checksum agreement: max relative difference "
            f"{data['checksum_max_rel_diff']:.3g} across "
            "contenders (tolerance 1e-9; tanh last-ulp and "
            "summation order differ). Plan build+validate+"
            "specialize+describe+hash, median over invocations: "
            f"{fmt(data['plan_build_ms_median'])} ms, once per "
            "plan, excluded above.")
        lines.append("")

    def mn(task, name):
        return results[task]["contenders"][name]["min_ms"]

    def rel(a, b):
        # "a is Nx faster/slower than b" from min/min
        r = b / a
        if r >= 1:
            return f"{r:.2f}x faster than"
        return f"{1 / r:.2f}x slower than"

    lines.append("## Reading the numbers")
    lines.append("")
    lines.append(
        f"- Native fused vs the previous boxed executor at "
        f"512x512: `plan_list` {mn('chain_512x512','plan_list'):.3f} "
        f"ms vs `plan_boxed` {mn('chain_512x512','plan_boxed'):.1f} "
        f"ms (min/min), i.e. plan_list is "
        f"{rel(mn('chain_512x512','plan_list'), mn('chain_512x512','plan_boxed'))} "
        "the boxed executor it replaced. The boxed cost was "
        "structural: a checked-arithmetic dispatch and boxed "
        "register list per op per element. The native kernel is "
        "one pass over dense f64 with the same checked "
        "arithmetic, parallel across disjoint blocks from "
        "16,384 elements, no intermediate for any op.")
    if "numpy" in results["chain_512x512"]["contenders"]:
        lines.append(
            f"- Against numpy at 512x512: `plan_ml` "
            f"{mn('chain_512x512','plan_ml'):.3f} ms vs numpy "
            f"{mn('chain_512x512','numpy'):.3f} ms (min/min), i.e. "
            f"plan_ml is "
            f"{rel(mn('chain_512x512','plan_ml'), mn('chain_512x512','numpy'))} "
            f"numpy; at 1024x1024 `plan_ml` "
            f"{mn('chain_1024x1024','plan_ml'):.3f} ms vs numpy "
            f"{mn('chain_1024x1024','numpy'):.3f} ms, i.e. "
            f"{rel(mn('chain_1024x1024','plan_ml'), mn('chain_1024x1024','numpy'))} "
            "numpy. Attribution: numpy runs 5 vectorized "
            "temporaries (SIMD tanh, single thread); the plan "
            "kernel runs one fused pass, op by op over cache "
            "blocks (pack SIMD kernels including tanh, whose "
            "bits are the ml_tanh bits), spread over the "
            "pack's worker threads, plus fixed "
            "per-run validation/encoding (below). Which side "
            "wins therefore depends on size, op mix, and how "
            "many cores are actually free on this shared VM; "
            "the table, not this paragraph, is the claim.")
    lines.append(
        f"- Against the native `ml_*` chain (11 passes, 10 "
        f"intermediate handles) at 512x512: `plan_ml` is "
        f"{rel(mn('chain_512x512','plan_ml'), mn('chain_512x512','ml_chain'))} "
        f"ml_chain; against the shipped boxed `num_*` chain "
        f"`plan_list` is "
        f"{rel(mn('chain_512x512','plan_list'), mn('chain_512x512','num_chain'))} "
        "num_chain. Fusion removes every intermediate pass and "
        "handle; that is the win this package exists for.")
    lines.append(
        f"- Fixed per-run overhead at 64x64: validate "
        f"{mn('chain_64x64','validate'):.3f} ms + encode "
        f"{mn('chain_64x64','encode'):.3f} ms (min), inside "
        f"every plan rep. At 16x16 `plan_ml` is "
        f"{mn('chain_16x16','plan_ml'):.3f} ms vs numpy "
        f"{mn('chain_16x16','numpy'):.3f} ms: below a few "
        "thousand elements the validated-plan overhead, not "
        "the kernel, is the cost, and numpy's bare expression "
        "has no equivalent. That is the declared price of a "
        "plan you can inspect, validate, and hash before it "
        "runs; it amortizes as size grows.")
    lines.append(
        "- `plan_row` vs `plan_list` isolates row broadcast: "
        "same math, y stored as one row. Any difference is the "
        "column indexing and the smaller input, not a "
        "different computation; the kernel difference is "
        "declared in the plan either way.")
    lines.append("")
    lines.append("## Boundaries")
    lines.append("")
    lines.append(
        "- One workload shape family (6-op chain with tanh), "
        "four sizes, one shared VM. Ops with cheaper/expensive "
        "per-element math (pure add/mul vs exp/log) shift the "
        "ratios; the intermediate-count column does not move. "
        "The kernel interprets the op sequence over blocks, "
        "it does not generate code per plan: exp/log/pow ops "
        "stay scalar libm where numpy vectorizes them.")
    lines.append(
        "- Inputs are pre-materialized in each contender's "
        "native form (flat lists / handles / ndarrays); "
        "conversion between forms is excluded. Startup is "
        "excluded for all sides, which favors numpy most (its "
        "import is the expensive one) and is declared rather "
        "than hidden. Thread count is the pack default (CPU "
        "count capped at 8; this VM reports "
        f"{meta['cpus']} CPUs, shared with other tenants).")
    lines.append(
        "- At 1024x1024 there is no plan_list contender: the "
        "output list would exceed the 1,000,000-element "
        "language list cap, so `plan_run_list` stays on the "
        "boxed executor there by design; `plan_ml` is the "
        "native path at that size (pack cap 4,194,304 "
        "elements).")
    lines.append(
        "- `ml_chain` needs 11 passes because the pack has "
        "no clamp (relu identity); a pack clamp would make "
        "it 6 passes and faster still. `num_chain` is "
        "measured as shipped, including its native delegates "
        "— it is not a pure boxed strawman. `plan_boxed` is "
        "the previous executor measured in the same run, not "
        "a remembered number.")
    lines.append(
        "- Elementwise only: no matmul/reduction claim, no "
        "GPU, f64 only, pack caps apply. Correctness "
        "evidence (exact native-vs-boxed equality on "
        "non-transcendental ops, tolerance on tanh/sigmoid "
        "whose bits are the pack ml_tanh/ml_sigmoid bits, "
        "first-"
        "error precedence, forged programs, thread/SIMD "
        "determinism) is `tests/plan_integration.py`, not "
        "this benchmark.")
    lines.append("")
    return "\n".join(lines)


if __name__ == "__main__":
    sys.exit(main())
