#!/usr/bin/env python3
"""Runtime-only interleaved rerun using binaries already in build/
(no compiler invocations, so no build contention). Writes
results_runtime.json. Usage: python3 rerun_runtime.py [--reps 9]"""
from __future__ import annotations
import argparse, json, os, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from bench import FAMILIES, BUILD, HERE, interleaved


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--reps", type=int, default=9)
    a = ap.parse_args()
    results = {"reps": a.reps, "loadavg_start": os.getloadavg()}
    for fam, (names, arg) in FAMILIES.items():
        variants = [(n, BUILD / n) for n in names]
        results[fam] = {"n_argv": arg, **interleaved(variants, arg, a.reps)}
        print(fam, {k: v["median_ms"] for k, v in results[fam].items()
                    if isinstance(v, dict)}, flush=True)
    results["loadavg_end"] = os.getloadavg()
    (HERE / "results_runtime.json").write_text(json.dumps(results, indent=1))
    print("wrote", HERE / "results_runtime.json")


if __name__ == "__main__":
    main()
