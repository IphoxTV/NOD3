#!/usr/bin/env python3
"""Leva 4 bench: proof emission/verification cost, proof size, and
corpus behaviour of tools/nod3proof.py.

Corpus: examples/general, the LLM candidate sets, bench/tesi.
For every program: does it declare capabilities/intent, does a proof
emit, does the independent verifier accept it, proof vs source size.
Programs that declare and pass `nod3c --check` but get no proof are
reported as conservative rejections (the honest false-positive
analogue for a proof tool: safe programs it cannot prove). Hostile
examples must all be refused (false acceptance would be the real
false positive). Writes bench/leve/proof_results.json.
"""
from __future__ import annotations

import json
import os
import pathlib
import re
import statistics
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import nod3proof as npf  # noqa: E402

CORPUS = [
    "examples/general/*.n3",
    "bench/llm/candidates/m12-nod3/*.n3",
    "bench/superare/llm/candidates/nod3/*.n3",
    "bench/superare/llm2/candidates/nod3/*.n3",
    "bench/tesi/*.n3",
]
DECLARE_RE = re.compile(r"^\s*(capabilities\b|intent\s+agent\b)", re.M)
REPEATS = 5


def timed(fn):
    samples = []
    result = None
    for _ in range(REPEATS):
        t0 = time.process_time()
        result = fn()
        samples.append((time.process_time() - t0) * 1000)
    return result, statistics.median(samples)


def main():
    nod3c = ROOT / "build_general" / "nod3c"
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    rows = []
    for pattern in CORPUS:
        for path in sorted(ROOT.glob(pattern)):
            src = path.read_text(encoding="utf-8", errors="replace")
            row = {"file": str(path.relative_to(ROOT)),
                   "source_bytes": len(src.encode()),
                   "declares": bool(DECLARE_RE.search(src)),
                   "proof": "rejected", "rule": None}
            try:
                proof, emit_ms = timed(lambda: npf.emit(path))
            except npf.Reject as exc:
                row["rule"] = exc.rule
                row["detail"] = exc.detail
                rows.append(row)
                continue
            _claim, verify_ms = timed(lambda: npf.verify(path, proof))
            row.update({
                "proof": "emitted+verified",
                "mode": proof["claim"]["mode"],
                "termination": proof["claim"]["termination"],
                "proof_bytes_compact": len(json.dumps(
                    proof, sort_keys=True, separators=(",", ":"))
                    .encode()),
                "emit_ms_median": round(emit_ms, 3),
                "verify_ms_median": round(verify_ms, 3),
                "effects": len(proof["claim"]["effects"]),
                "loops": len(proof["claim"]["loops"]),
                "imports": len(proof["claim"]["imports"]),
            })
            rows.append(row)
    # conservative rejections: declares + compiler accepts + no proof
    conservative = []
    if nod3c.exists():
        for row in rows:
            if row["declares"] and row["proof"] == "rejected":
                r = subprocess.run(
                    [str(nod3c), "--check", str(ROOT / row["file"])],
                    capture_output=True, text=True, env=env, timeout=30)
                row["nod3c_check"] = r.returncode == 0
                if r.returncode == 0:
                    conservative.append(row["file"])
    hostile = []
    for path in sorted((ROOT / "bench/leve/examples").glob("hostile_*.n3")):
        try:
            npf.emit(path)
            hostile.append({"file": path.name, "refused": False})
        except npf.Reject as exc:
            hostile.append({"file": path.name, "refused": True,
                            "rule": exc.rule})
    accepted = [r for r in rows if r["proof"] == "emitted+verified"]
    declaring = [r for r in rows if r["declares"]]
    # CLI wall time on the flagship (includes interpreter startup)
    cli_ms = []
    for _ in range(REPEATS):
        t0 = time.perf_counter()
        subprocess.run([sys.executable, str(ROOT / "tools/nod3proof.py"),
                        "check",
                        str(ROOT / "examples/general/agent_report.n3")],
                       capture_output=True, check=True)
        cli_ms.append((time.perf_counter() - t0) * 1000)
    summary = {
        "corpus_programs": len(rows),
        "declaring_capabilities_or_intent": len(declaring),
        "proofs_emitted_and_verified": len(accepted),
        "accepted_modes": {m: sum(1 for r in accepted
                                  if r["mode"] == m)
                           for m in ("agent", "capped")},
        "accepted_termination": {
            t: sum(1 for r in accepted if r["termination"] == t)
            for t in ("statically-bounded", "ops-budget")},
        "conservative_rejections_compiler_valid": conservative,
        "hostile_examples_refused":
            f"{sum(1 for h in hostile if h['refused'])}/{len(hostile)}",
        "emit_ms_median_of_medians": round(statistics.median(
            [r["emit_ms_median"] for r in accepted]), 3) if accepted
            else None,
        "verify_ms_median_of_medians": round(statistics.median(
            [r["verify_ms_median"] for r in accepted]), 3) if accepted
            else None,
        "proof_to_source_ratio_median": round(statistics.median(
            [r["proof_bytes_compact"] / r["source_bytes"]
             for r in accepted]), 2) if accepted else None,
        "cli_check_agent_report_wall_ms_median":
            round(statistics.median(cli_ms), 1),
        "note": "process_time for emit/verify (shared-CPU wall clock "
                "is noisy); CLI is wall incl. interpreter startup",
    }
    out = {"summary": summary, "hostile": hostile, "corpus": rows}
    (ROOT / "bench/leve/proof_results.json").write_text(
        json.dumps(out, indent=1) + "\n", encoding="utf-8")
    print(json.dumps(summary, indent=1))
    print("\naccepted:")
    for r in accepted:
        print(f"  {r['file']} mode={r['mode']} "
              f"term={r['termination']} src={r['source_bytes']}B "
              f"proof={r['proof_bytes_compact']}B "
              f"emit={r['emit_ms_median']}ms "
              f"verify={r['verify_ms_median']}ms")
    print("\ndeclaring but rejected:")
    for r in declaring:
        if r["proof"] == "rejected":
            print(f"  {r['file']} rule={r['rule']} "
                  f"nod3c_check={r.get('nod3c_check')} "
                  f"{r.get('detail', '')}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
