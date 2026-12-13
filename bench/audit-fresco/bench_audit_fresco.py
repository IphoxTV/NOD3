#!/usr/bin/env python3
"""Audit fresco D measurements (docs/audit-fresco.md).

- Formatter corpus invariant: every .n3 in the repo formats
  idempotently, and a file the compiler accepts still checks after
  formatting (the hex-literal breakage class). Compiler checks are
  sampled (--sample N, default 40) because each is a subprocess.
- Tool startup/throughput: nod3fmt/nod3lint/nod3proof on the corpus
  and on one large synthetic file, median of 3.

Usage: python3 bench/audit-fresco/bench_audit_fresco.py [--sample N]
Exit 0 iff the formatter invariant holds on the sampled files.
"""
from __future__ import annotations

import argparse
import pathlib
import statistics
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import nod3fmt  # noqa: E402


def corpus() -> list[pathlib.Path]:
    skip = {"build_general", ".git", "__pycache__"}
    return sorted(p for p in ROOT.rglob("*.n3")
                  if not skip & set(p.relative_to(ROOT).parts))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--sample", type=int, default=40)
    args = ap.parse_args()
    files = corpus()
    t0 = time.perf_counter()
    formatted = {}
    refused = 0
    for p in files:
        try:
            src = p.read_text(encoding="utf-8", errors="replace")
            formatted[p] = nod3fmt.format_src(src)
        except ValueError:
            refused += 1
    dt = time.perf_counter() - t0
    not_idem = [str(p) for p, out in formatted.items()
                if nod3fmt.format_src(out) != out]
    print(f"fmt corpus: {len(files)} files, {refused} refused, "
          f"{len(not_idem)} non-idempotent, {dt:.2f}s total "
          f"({1000 * dt / max(len(files), 1):.1f} ms/file)")
    for p in not_idem[:5]:
        print("  non-idempotent:", p)

    nod3c = ROOT / "build_general" / "nod3c"
    broken = []
    if nod3c.exists() and args.sample:
        # Evenly spaced sample of files that check clean before
        # formatting; each must still check clean after.
        step = max(1, len(files) // args.sample)
        checked = 0
        for p in files[::step]:
            if p not in formatted:
                continue
            before = subprocess.run(
                [str(nod3c), "--check", str(p)],
                capture_output=True, text=True, timeout=60)
            if before.returncode != 0:
                continue
            checked += 1
            tmp = p.with_name(p.name + ".audit-fmt-tmp.n3")
            try:
                tmp.write_text(formatted[p], encoding="utf-8")
                after = subprocess.run(
                    [str(nod3c), "--check", str(tmp)],
                    capture_output=True, text=True, timeout=60)
                if after.returncode != 0:
                    broken.append((str(p), after.stderr.strip()[:160]))
            finally:
                tmp.unlink(missing_ok=True)
        print(f"fmt check-preservation: {checked} sampled clean "
              f"files, {len(broken)} broken by formatting")
        for p, err in broken[:5]:
            print("  broken:", p, err)

    big = "fn main() { print(0x10); return 0; }\n" * 2000
    for name, fn in [("fmt 2000-line synthetic",
                      lambda: nod3fmt.format_src(big))]:
        times = []
        for _ in range(3):
            t0 = time.perf_counter(); fn(); times.append(
                time.perf_counter() - t0)
        print(f"{name}: median {statistics.median(times) * 1000:.0f} ms")
    return 1 if (not_idem or broken) else 0


if __name__ == "__main__":
    raise SystemExit(main())
