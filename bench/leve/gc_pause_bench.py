#!/usr/bin/env python3
"""Reproducible GC-pause protocol for leva2 (locality).

Re-measures the leva2 claim "explicit GC pause total 976 -> 297 ms,
max 28 -> 3 ms" (100x gc() over 40k live 2-key maps, bench/leve/
gc_pause.n3), which was not archived and did not reproduce under
load. Protocol, fixed here so anyone can rerun it:

- Same generated C for both variants; only the runtime header
  differs: current include/ vs the pre-leva2 baseline include dir
  (default ~/workspace/nod3/backup-leve/leva2/include-baseline,
  override with --baseline-include). The workload program is
  gc_pause_dist.n3: byte-identical workload to gc_pause.n3, but it
  records every pause (microseconds, monotonic()) and prints the
  full list, so distributions are computed from raw data, not from
  a floored in-program sum/max.
- Interleaved A/B rounds (order alternates each round) after
  --warmup discarded rounds, --runs measured rounds per variant.
  Optional CPU pinning via taskset (--pin-cpu N; default off, and
  recorded either way).
- Per run: wall time of the whole program, peak RSS (wait4),
  mem_live / mem_after (memory_used), checksum (must match across
  variants), and the 100 raw pauses.
- Aggregates per variant: pooled pause distribution (n, median,
  p95, max), median of per-run medians / p95s / maxes / pause-sums,
  median wall, median RSS. Pause-sum and program wall are reported
  separately: the pause-sum is only the explicit gc() calls, the
  wall includes building the live heap and the garbage churn.
- Machine state recorded in the JSON: date, loadavg before/after,
  cpu model, nproc, gcc version, pinning, runs/warmup.

Usage: python3 bench/leve/gc_pause_bench.py [--runs 15] [--warmup 2]
       [--pin-cpu 0] [--json bench/leve/gc_pause_results.json]
"""
from __future__ import annotations
import argparse, datetime, json, os, pathlib, platform, statistics
import subprocess, sys, tempfile, time

ROOT = pathlib.Path(__file__).resolve().parents[2]
BENCH = ROOT / "bench" / "leve"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
DEFAULT_BASELINE = (pathlib.Path.home() / "workspace" / "nod3"
                    / "backup-leve" / "leva2" / "include-baseline")


def run_rss(cmd):
    r, w = os.pipe()
    start = time.perf_counter()
    pid = os.fork()
    if pid == 0:
        os.dup2(w, 1)
        os.close(r); os.close(w)
        devnull = os.open(os.devnull, os.O_WRONLY)
        os.dup2(devnull, 2)
        os.execvpe(cmd[0], cmd, ENV)
    os.close(w)
    out = b""
    while True:
        chunk = os.read(r, 65536)
        if not chunk:
            break
        out += chunk
    os.close(r)
    _, status, ru = os.wait4(pid, 0)
    elapsed = time.perf_counter() - start
    if os.waitstatus_to_exitcode(status) != 0:
        raise SystemExit(f"FAIL {cmd}: exit "
                         f"{os.waitstatus_to_exitcode(status)} out={out!r}")
    return elapsed, ru.ru_maxrss, out.decode()


def pct(sorted_vals, q):
    if not sorted_vals:
        return None
    k = (len(sorted_vals) - 1) * q
    lo = int(k)
    hi = min(lo + 1, len(sorted_vals) - 1)
    return sorted_vals[lo] + (sorted_vals[hi] - sorted_vals[lo]) * (k - lo)


def dist(vals_ms):
    s = sorted(vals_ms)
    return {"n": len(s), "median_ms": statistics.median(s),
            "p95_ms": pct(s, 0.95), "max_ms": s[-1], "min_ms": s[0]}


def parse(out):
    pauses, mem_live, mem_after, checksum = [], None, None, None
    for line in out.splitlines():
        parts = line.split()
        if not parts:
            continue
        if parts[0] == "pause_us":
            pauses.append(int(parts[1]) / 1000.0)
        elif parts[0] == "mem_live":
            mem_live = int(parts[1])
        elif parts[0] == "mem_after":
            mem_after = int(parts[1])
        elif parts[0] == "checksum":
            checksum = parts[1:]
    if len(pauses) != 100 or mem_live is None or checksum is None:
        raise SystemExit(f"unexpected output: {out[:500]!r}")
    return pauses, mem_live, mem_after, checksum


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", type=int, default=15)
    ap.add_argument("--warmup", type=int, default=2)
    ap.add_argument("--pin-cpu", type=int, default=None)
    ap.add_argument("--baseline-include", default=str(DEFAULT_BASELINE))
    ap.add_argument("--json", default=str(BENCH / "gc_pause_results.json"))
    args = ap.parse_args()
    baseline = pathlib.Path(args.baseline_include)
    if not (baseline / "nod3_general_runtime.h").exists():
        raise SystemExit(f"baseline include not found: {baseline}")

    load_before = os.getloadavg()
    with tempfile.TemporaryDirectory(prefix="gc_pause_") as td:
        tmp = pathlib.Path(td)
        nod3c = tmp / "nod3c"
        subprocess.run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                        "-Werror", "-I", str(ROOT / "include"),
                        str(ROOT / "src/nod3c.c"), "-lm", "-o", str(nod3c)],
                       check=True, env=ENV)
        c = tmp / "gc_pause_dist.c"
        subprocess.run([str(nod3c), "--general",
                        str(BENCH / "gc_pause_dist.n3"), str(c)],
                       check=True, env=ENV, capture_output=True)
        exes = {}
        for vname, vinc in [("current", None), ("baseline", baseline)]:
            exe = tmp / ("gc_pause_dist." + vname)
            cmd = ["gcc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror"]
            if vinc:
                cmd += ["-I", str(vinc)]
            cmd += ["-I", str(ROOT / "include"), str(c), "-lm", "-ldl",
                    "-o", str(exe)]
            subprocess.run(cmd, check=True, env=ENV)
            exes[vname] = str(exe)
        prefix = (["taskset", "-c", str(args.pin_cpu)]
                  if args.pin_cpu is not None else [])
        runs = {"current": [], "baseline": []}
        checksums = set()
        for rnd in range(args.warmup + args.runs):
            order = ["current", "baseline"] if rnd % 2 == 0 \
                else ["baseline", "current"]
            for vname in order:
                wall, kib, out = run_rss(prefix + [exes[vname]])
                pauses, mem_live, mem_after, checksum = parse(out)
                checksums.add(tuple(checksum))
                if rnd < args.warmup:
                    continue
                runs[vname].append({
                    "wall_s": wall, "rss_kib": kib,
                    "mem_live": mem_live, "mem_after": mem_after,
                    "pauses_ms": pauses,
                    "pause_sum_ms": sum(pauses),
                    "pause_median_ms": statistics.median(pauses),
                    "pause_p95_ms": pct(sorted(pauses), 0.95),
                    "pause_max_ms": max(pauses)})
    if len(checksums) != 1:
        raise SystemExit(f"CHECKSUM DIFF across variants: {checksums}")
    load_after = os.getloadavg()

    result = {
        "protocol": {
            "program": "bench/leve/gc_pause_dist.n3 (workload identical "
                       "to gc_pause.n3: 40k live 2-key maps, 100 rounds "
                       "x 2000 garbage objects + explicit gc())",
            "variants": "same generated C; current include/ vs "
                        "pre-leva2 baseline include dir",
            "baseline_include": str(baseline),
            "runs_per_variant": args.runs, "warmup_rounds": args.warmup,
            "interleaved": True, "pin_cpu": args.pin_cpu,
            "pause_timing": "monotonic() around gc() in-program, "
                            "microseconds, full list printed",
            "wall": "whole process, perf_counter; rss: wait4 ru_maxrss",
        },
        "machine": {
            "date": datetime.datetime.now().astimezone().isoformat(),
            "platform": platform.platform(),
            "cpu": next((l.split(":", 1)[1].strip() for l in
                         pathlib.Path("/proc/cpuinfo").read_text()
                         .splitlines() if l.startswith("model name")), "?"),
            "nproc": os.cpu_count(),
            "gcc": subprocess.run(["gcc", "--version"], capture_output=True,
                                  text=True).stdout.splitlines()[0],
            "loadavg_before": load_before, "loadavg_after": load_after,
        },
        "checksum": list(next(iter(checksums))),
        "variants": {},
    }
    for vname, vruns in runs.items():
        pooled = [p for r in vruns for p in r["pauses_ms"]]
        agg = {
            "pooled_pauses": dist(pooled),
            "median_of_run_pause_median_ms": statistics.median(
                r["pause_median_ms"] for r in vruns),
            "median_of_run_pause_p95_ms": statistics.median(
                r["pause_p95_ms"] for r in vruns),
            "median_of_run_pause_max_ms": statistics.median(
                r["pause_max_ms"] for r in vruns),
            "median_pause_sum_ms": statistics.median(
                r["pause_sum_ms"] for r in vruns),
            "pause_sum_ms_all_runs": [r["pause_sum_ms"] for r in vruns],
            "median_wall_s": statistics.median(r["wall_s"] for r in vruns),
            "wall_s_all_runs": [r["wall_s"] for r in vruns],
            "median_rss_kib": statistics.median(r["rss_kib"] for r in vruns),
            "mem_live": vruns[0]["mem_live"],
            "mem_after": vruns[0]["mem_after"],
            "runs": vruns,
        }
        result["variants"][vname] = agg
    cur, base = result["variants"]["current"], result["variants"]["baseline"]
    result["ratios_current_over_baseline"] = {
        k: cur[k] / base[k] for k in
        ["median_of_run_pause_median_ms", "median_of_run_pause_p95_ms",
         "median_of_run_pause_max_ms", "median_pause_sum_ms",
         "median_wall_s", "median_rss_kib", "mem_live"]}
    result["ratios_current_over_baseline"]["pooled_pause_median_ms"] = \
        cur["pooled_pauses"]["median_ms"] / base["pooled_pauses"]["median_ms"]
    result["ratios_current_over_baseline"]["pooled_pause_p95_ms"] = \
        cur["pooled_pauses"]["p95_ms"] / base["pooled_pauses"]["p95_ms"]
    result["ratios_current_over_baseline"]["pooled_pause_max_ms"] = \
        cur["pooled_pauses"]["max_ms"] / base["pooled_pauses"]["max_ms"]

    pathlib.Path(args.json).write_text(json.dumps(result, indent=1))
    m = result["machine"]
    print(f"machine: {m['cpu']} nproc={m['nproc']} "
          f"load before={load_before} after={load_after} "
          f"pin={args.pin_cpu} runs={args.runs} warmup={args.warmup}")
    for vname in ["baseline", "current"]:
        a = result["variants"][vname]
        p = a["pooled_pauses"]
        print(f"{vname:8} pause pooled n={p['n']} median={p['median_ms']:.3f}ms "
              f"p95={p['p95_ms']:.3f} max={p['max_ms']:.3f} | "
              f"median-of-runs median={a['median_of_run_pause_median_ms']:.3f} "
              f"p95={a['median_of_run_pause_p95_ms']:.3f} "
              f"max={a['median_of_run_pause_max_ms']:.3f} | "
              f"pause-sum median={a['median_pause_sum_ms']:.1f}ms "
              f"wall median={a['median_wall_s']*1000:.1f}ms "
              f"rss={a['median_rss_kib']/1024:.1f}MiB "
              f"mem_live={a['mem_live']}")
    print("ratios current/baseline:",
          {k: round(v, 3) for k, v in
           result["ratios_current_over_baseline"].items()})
    print(f"wrote {args.json}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
