#!/usr/bin/env python3
"""Reproducible logvault measurements: NOD3 exe vs Python equivalent.

Generates a deterministic corpus (20 files x 2000 lines = 40k log
lines; the corpus that exposed the interpreted FNV-1a
bottleneck before hash-native -- see README), verifies both
implementations produce identical report and
manifest bytes on it, then measures scan/backup/startup medians,
binary and source sizes, build/check time, and path-escape probes.
Writes bench-results.json next to this script.

    python3 demo/logvault/bench.py [--runs 5]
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

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
LEVELS = ["INFO", "INFO", "WARN", "ERROR", "DEBUG", "INFO"]


def corpus(base: Path, files: int = 20, lines: int = 2000) -> int:
    logs = base / "logs"
    logs.mkdir(parents=True)
    total = 0
    for f in range(files):
        rows = []
        for i in range(lines):
            level = LEVELS[(i + f) % len(LEVELS)]
            svc = f"svc{(i * 7 + f) % 9}"
            msg = f"event {(i * 31 + f) % 500} handled"
            if level == "ERROR":
                msg = f"failure {(i * 13 + f) % 40}"
            rows.append(f"2026-12-12T{i % 24:02d}:{i % 60:02d}:"
                        f"{(i * 7) % 60:02d} {level} {svc} {msg}")
        data = "\n".join(rows) + "\n"
        (logs / f"app{f:02d}.log").write_text(data)
        total += len(data)
    return total


def timed(cmd, cwd, runs):
    times = []
    last = None
    for _ in range(runs):
        start = time.perf_counter()
        last = subprocess.run(cmd, cwd=cwd, env=ENV,
                              capture_output=True, text=True, timeout=300)
        times.append(time.perf_counter() - start)
        assert last.returncode == 0, (cmd, last.stdout, last.stderr)
    return statistics.median(times), last.stdout


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runs", type=int, default=5)
    args = parser.parse_args()
    results: dict = {"runs": args.runs}
    with tempfile.TemporaryDirectory(prefix="logvault_bench_") as t:
        tmp = Path(t)
        exe = tmp / "logvault_n3"
        start = time.perf_counter()
        build = subprocess.run(
            [sys.executable, str(ROOT / "tools/nod3.py"), "build",
             "--no-cache", str(HERE / "logvault.n3"), "-o", str(exe)],
            capture_output=True, text=True, env=ENV, timeout=600)
        assert build.returncode == 0, build.stdout + build.stderr
        results["build_s"] = round(time.perf_counter() - start, 3)
        start = time.perf_counter()
        check = subprocess.run(
            [str(ROOT / "build_general/nod3c"), "--check",
             str(HERE / "logvault.n3")],
            capture_output=True, text=True, env=ENV, timeout=120)
        assert check.returncode == 0, check.stderr
        results["check_s"] = round(time.perf_counter() - start, 3)

        works = {}
        for impl in ("nod3", "python"):
            work = tmp / impl
            work.mkdir()
            results["corpus_bytes"] = corpus(work)
            works[impl] = work
        results["corpus_lines"] = 20 * 2000
        cmds = {"nod3": [str(exe)],
                "python": [sys.executable, str(HERE / "logvault.py")]}
        for impl in ("nod3", "python"):
            work = works[impl]
            scan_s, scan_out = timed(cmds[impl] + ["scan"], work,
                                     args.runs)
            backup_s, _ = timed(cmds[impl] + ["backup"], work, 1)
            rebackup_s, rebackup_out = timed(cmds[impl] + ["backup"],
                                             work, 3)
            startup_s, _ = timed(cmds[impl] + ["report"], work, 21)
            help_s, _ = timed(cmds[impl] + [], work, 21)
            results[impl] = {
                "scan_median_s": round(scan_s, 4),
                "backup_first_s": round(backup_s, 4),
                "backup_unchanged_median_s": round(rebackup_s, 4),
                "startup_report_median_s": round(startup_s, 4),
                "startup_help_median_s": round(help_s, 4),
                "scan_stdout": scan_out,
                "rebackup_stdout": rebackup_out.strip(),
            }
        identical = all(
            (works["nod3"] / rel).read_bytes()
            == (works["python"] / rel).read_bytes()
            for rel in ("out/report.json", "backup/manifest.json"))
        results["report_and_manifest_byte_identical"] = identical
        results["scan_stdout_identical"] = (
            results["nod3"].pop("scan_stdout")
            == results["python"].pop("scan_stdout"))
        # Path-escape probes (both must refuse, same message).
        probes = {}
        for impl in ("nod3", "python"):
            proc = subprocess.run(
                cmds[impl] + ["scan", "--dir", "../logs"],
                cwd=works[impl], env=ENV, capture_output=True,
                text=True, timeout=60)
            probes[impl] = {"exit": proc.returncode,
                            "stdout": proc.stdout.strip()}
        results["traversal_probe"] = probes
        results["exe_bytes"] = exe.stat().st_size
        results["python_interpreter_bytes"] = Path(
            sys.executable).resolve().stat().st_size
    nod3_src = sum((HERE / f).stat().st_size
                   for f in ("core.n3", "logvault.n3"))
    agent_src = (HERE / "logvault_agent.n3").stat().st_size
    py_src = (HERE / "logvault.py").stat().st_size
    results["source_bytes"] = {
        "nod3_cli_web_core": nod3_src,
        "nod3_agent_variant_extra": agent_src,
        "python_equivalent": py_src,
        "nod3_tokens_est": -(-nod3_src // 4),
        "python_tokens_est": -(-py_src // 4),
    }
    out = HERE / "bench-results.json"
    out.write_text(json.dumps(results, indent=2) + "\n")
    print(json.dumps(results, indent=2))
    ok = (results["report_and_manifest_byte_identical"]
          and results["scan_stdout_identical"]
          and all(p["exit"] == 1 for p in
                  results["traversal_probe"].values()))
    print("IDENTICAL" if ok else "MISMATCH")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
