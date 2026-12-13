#!/usr/bin/env python3
"""Gate for spec levels L0/L1/L2 + prompt prefix + check cache.

Author-written probes (core_probes/) exercise only names/semantics
declared in LLM_SPEC_CORE.md; they are not a fresh-context model
measurement. Run: python3 bench/llm_fresh/test_spec_levels.py
"""
from __future__ import annotations

import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
from make_prompts import nod3_prompt, select_domains  # noqa: E402

FAIL = []


def check(cond: bool, label: str) -> None:
    print(("PASS " if cond else "FAIL ") + label)
    if not cond:
        FAIL.append(label)


core = (ROOT / "LLM_SPEC_CORE.md").read_text()
full = (ROOT / "LLM_SPEC.md").read_text()
check(len(core.encode()) <= 4750,
      f"L0 budget {len(core.encode())}B <= 4750B")
for anchor in ("`if c {} else if c {} while c {}` (()opt.)",
               "builtin names shadowable by locals/params/for only",
               "count_by", "parse_json", "fnv1a32", "try_read_text",
               "docs/spec/"):
    check(anchor in core, f"L0 anchor {anchor!r}")

minis = sorted((ROOT / "docs" / "spec").glob("*.md"))
check(len(minis) == 9, f"L1 files {len(minis)} == 8 domains + INDEX")
for mini in minis:
    data = mini.read_bytes()
    check(len(data) <= 1700, f"L1 {mini.name} {len(data)}B <= 1700B")
    names = set(re.findall(r"\b[a-z][a-z0-9]*_[a-z0-9_]+\b",
                           mini.read_text()))
    # INDEX names files, not APIs; domain minis must not invent
    # names absent from the full L2 spec.
    if mini.name != "INDEX.md":
        unknown = sorted(n for n in names if n not in full)
        check(not unknown, f"L1 {mini.name} names in L2 {unknown}")

# Selector: core-covered topics select nothing; named domains do.
cases = [
    ("Read data.json, print scores sorted", []),
    ("Aggregate sales.csv per region", []),
    ("Declare capabilities file_read \"data\" and read it", ["agent"]),
    ("Use regex_search and base64_encode", ["data"]),
    ("Call http_get on https://example.com/", ["net-web"]),
    ("Open a SQLite database and run SQL", ["db"]),
    ("Draw a headless graphics window", ["gfx"]),
    ("Run ml_kmeans on a dense matrix", ["ml"]),
    ("Build an event loop with timers", ["task"]),
    ("Parse command-line options with cli_spec", ["cli-fs"]),
]
for stmt, want in cases:
    got = select_domains(stmt)
    check(got == want, f"selector {stmt[:38]!r} -> {got} == {want}")

# Prompt-cache structure: identical prefix, task last.
prompts = [nod3_prompt(core, s)[0] for s, _ in cases]
blobs = [p.encode() for p in prompts]
prefix = 0
while all(prefix < len(b) and b[prefix] == blobs[0][prefix]
          for b in blobs):
    prefix += 1
check(prefix >= len(core.encode()),
      f"common prompt prefix {prefix}B >= L0 {len(core.encode())}B")
check(all(p.rstrip().endswith(s) for p, (s, _) in zip(prompts, cases)),
      "task statement is last in every prompt")

# Sealed bench prompts on disk share the same prefix and seal.
seal = subprocess.run([sys.executable, str(HERE / "score.py"),
                       "--verify-seal"], capture_output=True, text=True)
check(seal.returncode == 0, f"seal verifies {seal.stdout.strip()}")

# Core-only probes: check + run, exact stdout.
expected = {
    "p01_records_lambda.n3": "Astra 101\n",
    "p02_idiom_sort.n3": "3 c,b,a\n",
    "p03_data_result.n3": "false not_found 1 true\n",
    "p04_text_map.n3": "x=2;y=1 bcd i\n",
}
for name, want in expected.items():
    src = HERE / "core_probes" / name
    run = subprocess.run([sys.executable, str(ROOT / "tools/nod3.py"),
                          "run", str(src)], capture_output=True,
                         text=True, timeout=300, cwd=ROOT)
    check(run.returncode == 0 and run.stdout == want,
          f"probe {name} -> {run.stdout!r} == {want!r} "
          f"(rc={run.returncode} {run.stderr.strip()[:120]})")

# Check cache: hit replays, import edit invalidates, failure and
# capabilities programs are never served stale.
with tempfile.TemporaryDirectory() as tmp:
    d = Path(tmp)
    (d / "helper.n3").write_text("fn helper(){return 1;}\n")
    prog = d / "prog.n3"
    prog.write_text('import idiom;\nimport "helper.n3";\n'
                    'print(helper(),len(words("a b")));\n')
    cache = ROOT / "build_general" / ".cache"
    before = set(cache.glob("check-*.ok")) if cache.exists() else set()

    def run_check(*extra: str) -> subprocess.CompletedProcess:
        return subprocess.run(
            [sys.executable, str(ROOT / "tools/nod3.py"), "check",
             *extra, str(prog)], capture_output=True, text=True,
            timeout=300, cwd=ROOT)

    r1 = run_check()
    entries = set(cache.glob("check-*.ok")) - before
    check(r1.returncode == 0 and len(entries) == 1,
          f"check cache stored 1 entry (rc={r1.returncode})")
    entry = next(iter(entries)) if entries else None
    mtime = entry.stat().st_mtime_ns if entry else None
    r2 = run_check()
    check(r2.returncode == 0 and r2.stdout == r1.stdout and entry
          and entry.stat().st_mtime_ns == mtime,
          "check cache hit replays identical OK line")
    r3 = run_check("--no-cache")
    check(r3.returncode == 0 and r3.stdout == r1.stdout,
          "check --no-cache still validates")
    (d / "helper.n3").write_text("fn helper(){return ;;;}\n")
    r4 = run_check()
    check(r4.returncode != 0,
          "edited import invalidates cache (failure, not stale OK)")
    (d / "helper.n3").write_text("fn helper(){return 1;}\n")
    r5 = run_check()
    check(r5.returncode == 0, "restored import checks OK again")
    prog.write_text('capabilities;\nprint(1);\n')
    n_before = len(set(cache.glob("check-*.ok")))
    r6 = run_check()
    check(r6.returncode == 0
          and len(set(cache.glob("check-*.ok"))) == n_before,
          "capabilities program bypasses check cache")

print(f"\n{'FAIL' if FAIL else 'PASS'} spec-levels gate "
      f"({len(FAIL)} failures)")
raise SystemExit(1 if FAIL else 0)
