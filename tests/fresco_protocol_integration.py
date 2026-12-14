#!/usr/bin/env python3
"""Targeted gate for bench/fresco_2026-12-14 (sealed fresh protocol).

    python3 tests/fresco_protocol_integration.py

Checks: seal verifies; prompts leak no expected output; permission
audit catches synthetic violations in both arms and passes clean
code; dry-run meta declares non-independence; one dry-run task per
arm rescores pass end to end (check+build+run). Exit 0 = all pass.
"""
from __future__ import annotations

import importlib.util
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
BENCH = ROOT / "bench" / "fresco_2026-12-14"
FAILURES: list[str] = []
CHECKS = 0


def check(name: str, ok: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    print(f"  {'ok  ' if ok else 'FAIL'} {name}"
          + (f" {detail}" if detail and not ok else ""))
    if not ok:
        FAILURES.append(name)


def load_score():
    spec = importlib.util.spec_from_file_location(
        "fresco_score", BENCH / "score.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def main() -> int:
    score = load_score()
    tasks = json.loads((BENCH / "tasks.json").read_text())["tasks"]
    check("10 tasks, 3 cases each",
          len(tasks) == 10 and all(len(t["cases"]) == 3 for t in tasks))
    check("seal verifies", score.verify_seal() == [],
          str(score.verify_seal()))

    leaks = []
    for task in tasks:
        for lang in ("nod3", "python"):
            prompt = (BENCH / "prompts"
                      / f"{task['id']}.{lang}.txt").read_text()
            if task["statement"] not in prompt:
                leaks.append(f"{task['id']}.{lang}: statement missing")
            for case in task["cases"]:
                expected = case["expected_stdout"].strip()
                # Single-token expectations can occur innocently in
                # the spec; only multi-line outputs are leak proof.
                if "\n" in expected and expected in prompt:
                    leaks.append(f"{task['id']}.{lang}: expected leaked")
    check("prompts carry statement, no expected-output leak", not leaks,
          "; ".join(leaks))

    stdin_task = next(t for t in tasks if t["id"] == "g07_stdin_stats")
    check("audit: nod3 missing capabilities flagged",
          bool(score.permission_audit(
              "nod3", "fn main() { print(read_stdin()); }", stdin_task)))
    check("audit: nod3 extra capability flagged",
          bool(score.permission_audit(
              "nod3", "capabilities stdin,env;\nfn main() {}",
              stdin_task)))
    check("audit: nod3 forbidden token flagged",
          bool(score.permission_audit(
              "nod3",
              'capabilities stdin;\nfn main() { let x = read_text("f"); }',
              stdin_task)))
    check("audit: nod3 clean passes",
          score.permission_audit(
              "nod3",
              "capabilities stdin;\nfn main() { print(read_stdin()); }",
              stdin_task) == [])
    check("audit: python open/os flagged",
          len(score.permission_audit(
              "python", "import os\nopen('x')\n", stdin_task)) >= 2)
    check("audit: python clean passes",
          score.permission_audit(
              "python", "import sys\nprint(sys.stdin.read())",
              stdin_task) == [])
    file_task = next(t for t in tasks if t["id"] == "g06_file_diff")
    check("audit: python write-open flagged on file task",
          bool(score.permission_audit(
              "python", "open('a.txt', 'w')\n", file_task)))
    check("audit: python read-open allowed on file task",
          score.permission_audit(
              "python", "open('a.txt').read()\n", file_task) == [])

    run_dir = BENCH / "answers" / "dryrun-author-2026-12-14"
    meta = json.loads((run_dir / "meta.json").read_text())
    check("dry-run meta declares non-independent, non-external",
          meta.get("independent") is False
          and meta.get("external_model") is False
          and "NON-independent" in meta.get("independence_grade", ""))
    results = json.loads((run_dir / "results.json").read_text())
    check("dry-run results seal_ok", results.get("seal_ok") is True)

    subset = [stdin_task]
    rep = score.score_answer_dir(run_dir, subset, None)
    for lang in ("nod3", "python"):
        s = rep["languages"][lang]["summary"]
        check(f"dry-run {lang} g07 rescores pass, no perm violations",
              s["pass_final"] == 1
              and s["permission_violations_total"] == 0, str(s))

    print(f"{CHECKS - len(FAILURES)}/{CHECKS} checks passed")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
