#!/usr/bin/env python3
"""Leva 3 bench: canonical binary N3C1 vs JSON (size + time).

Baselines: compact sorted JSON (the existing canonical form used for
signing in tools/nod3pkg.py / nod3proof.py) and pretty JSON.
Python side uses tools/nod3canon.py vs the C-accelerated json module
-- an honest comparison: pure-Python canon is not expected to beat
C json on speed; the claim to measure is size, determinism, typed
round-trip and strict decode. The NOD3 side (canon_bench.n3) compares
std/canon.n3 against std/json.n3, both pure NOD3.

    python3 bench/leve/canon_bench.py [--no-nod3]
Writes bench/leve/canon_results.json and prints a table.
"""
from __future__ import annotations

import hashlib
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

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import nod3canon as canon  # noqa: E402


def datasets() -> dict:
    manifest = {"name": "demo", "version": "1.0.0", "entry": "main.n3",
                "description": "demo package",
                "dependencies": {"util": "^1.2.0", "net": ">=0.9.0"},
                "files": {f"mod{i}.n3": hashlib.sha256(
                    f"file{i}".encode()).hexdigest() for i in range(20)}}
    records = [{"id": i, "name": f"player_{i}", "hp": 50 + i % 100,
                "active": i % 3 != 0, "score": i * 1.5}
               for i in range(10000)]
    return {
        "manifest_20files": manifest,
        "records_10k": records,
        "ints_100k": [(i * 2654435761) % 2000001 - 1000000
                      for i in range(100000)],
        "floats_10k": [i * 0.137 + 0.001 for i in range(10000)],
        "strings_1k": [f"the quick brown fox {i} jumps over the lazy dog"
                       for i in range(1000)],
        "wide_map_5k": {f"key_{i:05d}": i for i in range(5000)},
        "nested_config": {f"section_{s}": {
            f"opt_{o}": {"enabled": o % 2 == 0, "value": o * 10,
                         "label": f"option {o}"}
            for o in range(20)} for s in range(20)},
    }


def bench(fn, repeats: int) -> float:
    """Median seconds per call."""
    times = []
    for _ in range(repeats):
        start = time.perf_counter()
        fn()
        times.append(time.perf_counter() - start)
    return statistics.median(times)


def python_side() -> list[dict]:
    rows = []
    for name, value in datasets().items():
        canon_bytes = canon.encode(value)
        json_compact = json.dumps(value, sort_keys=True,
                                  separators=(",", ":")).encode()
        json_pretty = json.dumps(value, sort_keys=True,
                                 indent=2).encode()
        repeats = 5 if len(canon_bytes) < 200_000 else 3
        row = {
            "dataset": name,
            "canon_bytes": len(canon_bytes),
            "json_compact_bytes": len(json_compact),
            "json_pretty_bytes": len(json_pretty),
            "canon_vs_compact_pct": round(
                100 * (1 - len(canon_bytes) / len(json_compact)), 1),
            "canon_encode_s": bench(lambda: canon.encode(value), repeats),
            "json_encode_s": bench(
                lambda: json.dumps(value, sort_keys=True,
                                   separators=(",", ":")).encode(), repeats),
            "canon_decode_s": bench(lambda: canon.decode(canon_bytes),
                                    repeats),
            "json_decode_s": bench(lambda: json.loads(json_compact),
                                   repeats),
            "canon_hash_s": bench(lambda: canon.canon_hash(value), repeats),
            "json_canonical_hash_s": bench(
                lambda: hashlib.sha256(json.dumps(
                    value, sort_keys=True,
                    separators=(",", ":")).encode()).hexdigest(), repeats),
        }
        # The bench only counts if both forms round-trip the dataset.
        assert canon.decode(canon_bytes) == value, name
        assert json.loads(json_compact) == value, name
        rows.append(row)
    # Program source: token canon vs source text.
    source = (ROOT / "std/json.n3").read_text("utf-8")
    tokens = canon.source_tokens(source)
    rows.append({
        "dataset": "source_std_json_n3_tokens",
        "canon_bytes": len(canon.encode(canon.source_canon_value(source))),
        "json_compact_bytes": len(source.encode()),
        "json_pretty_bytes": len(source.encode()),
        "canon_vs_compact_pct": round(
            100 * (1 - len(canon.encode(
                canon.source_canon_value(source))) / len(source.encode())), 1),
        "tokens": len(tokens),
        "note": "json columns hold raw source bytes for this row",
    })
    return rows


def nod3_side() -> dict:
    nod3c = ROOT / "build_general" / "nod3c"
    cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not nod3c.exists() or not cc:
        return {"skipped": "nod3c or cc missing"}
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        c_file, exe = tmp / "bench.c", tmp / "bench"
        subprocess.run([str(nod3c), "--general",
                        str(ROOT / "bench/leve/canon_bench.n3"),
                        str(c_file)],
                       check=True, env=env, capture_output=True, text=True,
                       timeout=120)
        subprocess.run([cc, "-O2", "-std=c11", "-I", str(ROOT / "include"),
                        str(c_file), "-o", str(exe), "-lm", "-ldl"],
                       check=True, capture_output=True, text=True,
                       timeout=300)
        out = subprocess.run([str(exe)], check=True, capture_output=True,
                             text=True, timeout=300)
    result = {}
    for line in out.stdout.splitlines():
        key, _, val = line.partition(" ")
        try:
            result[key] = float(val)
        except ValueError:
            result[key] = val
    # Same dataset on the Python side: hashes must agree.
    rows = [{"id": i, "name": f"player_{i}", "hp": 50 + i % 100,
             "active": i % 3 != 0, "score": i * 1.5} for i in range(500)]
    result["python_sha256_same_dataset"] = canon.canon_hash(rows)
    result["hash_agrees"] = (
        result.get("nod3_canon_sha256") == result["python_sha256_same_dataset"])
    return result


def main() -> int:
    rows = python_side()
    nod3 = {} if "--no-nod3" in sys.argv else nod3_side()
    print(f"{'dataset':28} {'canon':>9} {'json':>9} {'pretty':>9} "
          f"{'saved':>6} {'enc ms c/j':>16} {'dec ms c/j':>16}")
    for r in rows:
        enc = (f"{r['canon_encode_s']*1e3:.2f}/{r['json_encode_s']*1e3:.2f}"
               if "canon_encode_s" in r else "-")
        dec = (f"{r['canon_decode_s']*1e3:.2f}/{r['json_decode_s']*1e3:.2f}"
               if "canon_decode_s" in r else "-")
        print(f"{r['dataset']:28} {r['canon_bytes']:>9} "
              f"{r['json_compact_bytes']:>9} {r['json_pretty_bytes']:>9} "
              f"{r['canon_vs_compact_pct']:>5}% {enc:>16} {dec:>16}")
    if nod3:
        print("nod3 side:", json.dumps(nod3, indent=2))
    out = {"python": platform.python_version(),
           "platform": platform.platform(),
           "datasets": rows, "nod3": nod3}
    path = ROOT / "bench/leve/canon_results.json"
    path.write_text(json.dumps(out, indent=2) + "\n")
    print(f"wrote {path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
