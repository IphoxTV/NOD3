#!/usr/bin/env python3
"""Reproducible NOD3-vs-Python comparison on one real task.

Task (task.n3 / task.py, same spec): read a sales CSV
(id,date,category,amount_cents,quantity,status), keep status=="paid",
aggregate per category (orders, revenue_cents, units, max_cents),
print a report sorted by revenue desc / category asc, a TOTAL line,
and a one-line JSON summary. Money is integer cents in both.

Datasets (generated here, deterministic seed, not committed):
  quoted  80,000 rows, one category is "home, garden" -> the CSV
          contains quoted fields, as real exports do.
  plain   the same rows with that category renamed "home garden",
          so no field needs quoting.
  small   header + first 10 rows of `quoted` (startup-dominated).

Method: both programs are run as fresh processes, interleaved in
the same session, alternating order every round (AB, BA, AB, ...),
after 2 discarded warmup rounds. Wall time per run; peak RSS per
run from wait4 rusage (Linux). Outputs must be byte-identical on
every dataset or the run fails. NOD3 is compiled once with
`tools/nod3.py build --no-cache` (build time recorded separately,
not counted in run times); Python runs as `python3 task.py`.

Usage: python3 bench/confronto/run.py [--keep]
Writes bench/confronto/results.json. Generated CSVs and the NOD3
binary are deleted afterwards unless --keep.
"""
import csv
import hashlib
import json
import os
import platform
import random
import statistics
import subprocess
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
ROWS = 80_000
ROUNDS = 15        # per big dataset, per program
SMALL_ROUNDS = 25  # startup dataset
WARMUP = 2
CATEGORIES = ["books", "games", "music", "movies", "toys", "sports",
              "kitchen", "garden", "home, garden", "office", "pets",
              "tools"]


def generate() -> dict:
    rng = random.Random(20261214)
    rows = []
    for i in range(ROWS):
        rows.append([i + 1,
                     f"2026-{rng.randint(1, 12):02d}-{rng.randint(1, 28):02d}",
                     rng.choice(CATEGORIES),
                     rng.randint(199, 49999),
                     rng.randint(1, 5),
                     rng.choices(["paid", "refunded", "pending"],
                                 [85, 8, 7])[0]])
    header = ["id", "date", "category", "amount_cents", "quantity", "status"]
    paths = {}
    for name, data in [("quoted", rows),
                       ("plain", [[*r[:2],
                                   r[2].replace("home, garden", "home garden"),
                                   *r[3:]] for r in rows]),
                       ("small", rows[:10])]:
        p = HERE / f"data_{name}.csv"
        with open(p, "w", newline="", encoding="utf-8") as f:
            w = csv.writer(f)
            w.writerow(header)
            w.writerows(data)
        paths[name] = p
    return paths


# Each measurement runs through a fresh helper process: in some
# sandboxes wait4 rusage is the cumulative max over all children of
# the parent, not per-child. A fresh helper has exactly one child,
# so its wait4 rusage is that child's. Wall time is measured inside
# the helper around the child only (helper startup excluded).
_HELPER = """
import os, subprocess, sys, time
out_path, cwd, argv = sys.argv[1], sys.argv[2], sys.argv[3:]
with open(out_path, "wb") as out:
    t0 = time.perf_counter()
    proc = subprocess.Popen(argv, cwd=cwd, stdout=out,
                            stderr=subprocess.PIPE)
    _, status, rusage = os.wait4(proc.pid, 0)
    wall = time.perf_counter() - t0
    stderr = proc.stderr.read()
rc = os.waitstatus_to_exitcode(status)
print(wall, rusage.ru_maxrss, rc)
sys.stderr.write(stderr.decode(errors="replace"))
"""


def run_once(argv, cwd):
    """Fresh process; returns (wall_s, peak_rss_kib, stdout_bytes)."""
    out_path = HERE / ".stdout.tmp"
    r = subprocess.run([sys.executable, "-c", _HELPER, str(out_path),
                        str(cwd), *argv], capture_output=True, text=True)
    wall, rss_kib, rc = r.stdout.split()
    if int(rc) != 0:
        raise SystemExit(f"FAILED {argv}: rc={rc} {r.stderr}")
    return float(wall), int(rss_kib), out_path.read_bytes()


def measure(commands: dict, rounds: int) -> dict:
    """Interleaved timing; order alternates every round."""
    samples = {name: [] for name in commands}
    rss = {name: [] for name in commands}
    outputs = {}
    names = list(commands)
    for r in range(WARMUP + rounds):
        order = names if r % 2 == 0 else names[::-1]
        for name in order:
            wall, peak, out = run_once(commands[name], ROOT)
            outputs[name] = out
            if r >= WARMUP:
                samples[name].append(wall)
                rss[name].append(peak)
    if len(set(outputs.values())) != 1:
        raise SystemExit("OUTPUTS DIFFER between programs")
    result = {"output_sha256": hashlib.sha256(
                  next(iter(outputs.values()))).hexdigest(),
              "output_bytes": len(next(iter(outputs.values())))}
    for name in names:
        s = sorted(samples[name])
        result[name] = {
            "wall_s_median": statistics.median(s),
            "wall_s_min": s[0],
            "wall_s_max": s[-1],
            "wall_s_all": s,
            "peak_rss_kib_median": statistics.median(rss[name]),
            "peak_rss_kib_max": max(rss[name]),
            "runs": len(s),
        }
    return result


def cmd_text(argv):
    try:
        return subprocess.run(argv, cwd=ROOT, capture_output=True,
                              text=True, timeout=30).stdout.strip().splitlines()[0]
    except Exception:
        return None


def main() -> int:
    keep = "--keep" in sys.argv
    data = generate()
    binary = HERE / "task_nod3"
    nod3c_existed = (ROOT / "build_general" / "nod3c").exists()
    t0 = time.perf_counter()
    subprocess.run([sys.executable, "tools/nod3.py", "build",
                    "bench/confronto/task.n3", "-o", str(binary),
                    "--no-cache"], cwd=ROOT, check=True,
                   capture_output=True, text=True)
    build_s = time.perf_counter() - t0

    results = {
        "task": "sales CSV -> per-category aggregation, sorted report, "
                "TOTAL line, JSON summary line (task.n3 vs task.py)",
        "measured_at_utc": datetime.now(timezone.utc).isoformat(),
        "environment": {
            "platform": platform.platform(),
            "machine": platform.machine(),
            "cpu_count": os.cpu_count(),
            "python": platform.python_version(),
            "cc": cmd_text(["cc", "--version"]),
            "nod3": cmd_text([sys.executable, "tools/nod3.py", "--version"]),
            "git_head": cmd_text(["git", "rev-parse", "--short", "HEAD"]),
        },
        "load_average_start": os.getloadavg(),
        "rss_floor_kib_bin_true": run_once(["/bin/true"], ROOT)[1],
        "method": f"fresh process per run, interleaved alternating order, "
                  f"{WARMUP} warmup rounds discarded, wall time, peak RSS "
                  f"via wait4 rusage; outputs verified byte-identical",
        "sources": {
            name: {"bytes": (HERE / f"task.{ext}").stat().st_size,
                   "lines": len((HERE / f"task.{ext}")
                                .read_text().splitlines())}
            for name, ext in [("nod3", "n3"), ("python", "py")]},
        "nod3_build": {"seconds_no_cache": build_s,
                       "binary_bytes": binary.stat().st_size,
                       "nod3c_already_built": nod3c_existed,
                       "note": "one C compile (-O2) via tools/nod3.py; "
                               "not counted in run times"},
        "datasets": {},
    }
    for name, rounds in [("quoted", ROUNDS), ("plain", ROUNDS),
                         ("small", SMALL_ROUNDS)]:
        rel = f"bench/confronto/data_{name}.csv"
        commands = {
            "nod3": [str(binary), rel],
            "python": [sys.executable, "bench/confronto/task.py", rel],
        }
        m = measure(commands, rounds)
        m["rows"] = ROWS if name != "small" else 10
        m["csv_bytes"] = data[name].stat().st_size
        results["datasets"][name] = m
        print(f"{name:7s} nod3 {m['nod3']['wall_s_median']*1000:8.1f} ms  "
              f"python {m['python']['wall_s_median']*1000:8.1f} ms  "
              f"rss nod3 {m['nod3']['peak_rss_kib_median']/1024:.1f} MiB  "
              f"python {m['python']['peak_rss_kib_median']/1024:.1f} MiB  "
              f"output identical ({m['output_bytes']} B)")
    print(f"nod3 build (--no-cache): {build_s:.2f} s, "
          f"binary {binary.stat().st_size} B")
    (HERE / "results.json").write_text(json.dumps(results, indent=2) + "\n")
    print("wrote", HERE / "results.json")
    if not keep:
        for p in [*data.values(), binary, HERE / ".stdout.tmp"]:
            p.unlink(missing_ok=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
