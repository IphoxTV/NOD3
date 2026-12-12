#!/usr/bin/env python3
"""Hash-native measurements: logvault demo + micro hash, NOD3 vs Python.

Same harness before/after the native-hash change (run it on the old
tree, then on the new tree; --label tags the JSON it prints).
Corpus is byte-identical to demo/logvault/bench.py (20 files x 2000
lines). Micro: one deterministic 1 MiB string hashed fnv1a32 /
sha256 / sha1 by a NOD3 exe and by Python (hashlib; FNV is the
byte loop from demo/logvault/logvault.py). Reps are parameters so
the interpreted implementation (seconds per rep) and the native
one (milliseconds) are both measurable; results are per-rep ms.

    python3 bench/hash_native/bench_hash.py --label before \
        --fnv-reps 1 --sha-reps 1 --demo-runs 1
    python3 bench/hash_native/bench_hash.py --label after \
        --fnv-reps 200 --sha-reps 200 --demo-runs 5
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import os
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}

spec = importlib.util.spec_from_file_location(
    "logvault_bench", ROOT / "demo/logvault/bench.py")
lv = importlib.util.module_from_spec(spec)
spec.loader.exec_module(lv)


def build(tmp: Path, src: Path, name: str) -> Path:
    c_file = tmp / f"{name}.c"
    exe = tmp / name
    r = subprocess.run([str(ROOT / "build_general/nod3c"), "--general",
                        str(src), str(c_file)], capture_output=True,
                       text=True, env=ENV, timeout=600)
    assert r.returncode == 0, r.stdout + r.stderr
    r = subprocess.run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                        "-Werror", "-I" + str(ROOT / "include"),
                        str(c_file), "-lm", "-ldl", "-o", str(exe)],
                       capture_output=True, text=True, timeout=600)
    assert r.returncode == 0, r.stdout + r.stderr
    return exe


def timed(cmd, cwd, runs):
    times, last = [], None
    for _ in range(runs):
        start = time.perf_counter()
        last = subprocess.run(cmd, cwd=cwd, env=ENV,
                              capture_output=True, text=True, timeout=900)
        times.append(time.perf_counter() - start)
        assert last.returncode == 0, (cmd, last.stdout, last.stderr)
    return statistics.median(times), last.stdout


def micro_source() -> str:
    return """
import "std/hash.n3";
fn main() -> int {
    let data: str = read_text("data.txt");
    let a: list = args();
    let parsed: map = try_parse_int(a[1]);
    var reps: int = parsed["value"];
    var out: str = "";
    var i: int = 0;
    while (i < reps) {
        if (a[0] == "fnv") { out = str(fnv1a32(data)["value"]); }
        else if (a[0] == "sha256") { out = sha256(data)["value"]; }
        else { out = sha1(data)["value"]; }
        i = i + 1;
    }
    print(out);
    return 0;
}
"""


def py_fnv(data: bytes) -> int:
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) % 4294967296
    return h


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--label", default="run")
    ap.add_argument("--fnv-reps", type=int, default=200)
    ap.add_argument("--sha-reps", type=int, default=200)
    ap.add_argument("--demo-runs", type=int, default=5)
    ap.add_argument("--micro-bytes", type=int, default=1024 * 1024)
    args = ap.parse_args()
    results: dict = {"label": args.label}
    with tempfile.TemporaryDirectory(prefix="hash_bench_") as t:
        tmp = Path(t)
        # ---- micro ----
        unit = b"2026-12-12T10:00:00 INFO svc3 event 42 handled\n"
        data = (unit * (args.micro_bytes // len(unit) + 1))[:args.micro_bytes]
        (tmp / "data.txt").write_bytes(data)
        (tmp / "micro.n3").write_text(micro_source())
        micro = build(tmp, tmp / "micro.n3", "micro")
        results["micro_bytes"] = len(data)
        results["micro"] = {}
        for which, reps, py in (
                ("fnv", args.fnv_reps, lambda: str(py_fnv(data))),
                ("sha256", args.sha_reps,
                 lambda: hashlib.sha256(data).hexdigest()),
                ("sha1", args.sha_reps,
                 lambda: hashlib.sha1(data).hexdigest())):
            # Interleave NOD3 process runs and Python in-process reps.
            nod3_ms, py_ms, out, expected = [], [], None, None
            for _ in range(3):
                s, out = timed([str(micro), which, str(reps)], tmp, 1)
                nod3_ms.append(s * 1000 / reps)
                start = time.perf_counter()
                for _ in range(reps):
                    expected = py()
                py_ms.append((time.perf_counter() - start) * 1000 / reps)
            results["micro"][which] = {
                "reps": reps,
                "nod3_ms_per_rep": round(statistics.median(nod3_ms), 4),
                "python_ms_per_rep": round(statistics.median(py_ms), 4),
                "output_matches_python": out.strip() == expected,
            }
        # ---- demo ----
        start = time.perf_counter()
        exe = build(tmp, ROOT / "demo/logvault/logvault.n3", "logvault_n3")
        results["demo_build_s"] = round(time.perf_counter() - start, 3)
        works = {}
        for impl in ("nod3", "python"):
            work = tmp / impl
            work.mkdir()
            results["corpus_bytes"] = lv.corpus(work)
            works[impl] = work
        cmds = {"nod3": [str(exe)],
                "python": [sys.executable,
                           str(ROOT / "demo/logvault/logvault.py")]}
        results["demo"] = {}
        for impl in ("nod3", "python"):
            work = works[impl]
            scan_s, _ = timed(cmds[impl] + ["scan"], work, args.demo_runs)
            backup_s, _ = timed(cmds[impl] + ["backup"], work, 1)
            rebackup_s, rebackup_out = timed(
                cmds[impl] + ["backup"], work, max(1, args.demo_runs))
            verify_s, verify_out = timed(
                cmds[impl] + ["verify"], work, max(1, args.demo_runs))
            results["demo"][impl] = {
                "scan_median_s": round(scan_s, 4),
                "backup_first_s": round(backup_s, 4),
                "backup_unchanged_median_s": round(rebackup_s, 4),
                "verify_median_s": round(verify_s, 4),
                "rebackup_stdout": rebackup_out.strip(),
                "verify_stdout": verify_out.strip(),
            }
        results["manifest_byte_identical"] = (
            (works["nod3"] / "backup/manifest.json").read_bytes()
            == (works["python"] / "backup/manifest.json").read_bytes())
        results["report_byte_identical"] = (
            (works["nod3"] / "out/report.json").read_bytes()
            == (works["python"] / "out/report.json").read_bytes())
        results["exe_bytes"] = exe.stat().st_size
    print(json.dumps(results, indent=2))
    ok = (results["manifest_byte_identical"]
          and results["report_byte_identical"]
          and all(m["output_matches_python"]
                  for m in results["micro"].values()))
    print("IDENTICAL" if ok else "MISMATCH")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
