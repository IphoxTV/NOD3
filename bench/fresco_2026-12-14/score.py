#!/usr/bin/env python3
"""Score answers for the fresco_2026-12-14 sealed benchmark.

Answer layout (one directory per run):
    answers/<run>/meta.json                 (required, see README)
    answers/<run>/nod3/<task_id>.n3         first-shot answer
    answers/<run>/nod3/<task_id>.attempt2.n3  repair round 1, ...
    answers/<run>/python/<task_id>.py       (same, .attemptN.py)

Per attempt: lexical permission audit (declared capabilities must
match the task exactly for NOD3; forbidden tokens/patterns for both
arms), check (nod3c --check / py_compile), build (NOD3 -> C11 -> cc),
run every sealed case in a temp dir, exact stdout + exit. A
permission violation fails the attempt even if output matches.
First-shot vs final-after-repairs, repair rounds, context/output
bytes and token estimates (ceil(bytes/4) unless meta.json carries
provider-reported usage), check/build/run wall times are reported
per task and in summary, including fresh-context-per-task and
common-prefix-paid-once token accountings.

Usage:
    python3 bench/fresco_2026-12-14/score.py --verify-seal
    python3 bench/fresco_2026-12-14/score.py answers/<run> \
        [--feedback DIR] [--json out.json] [--only task_id,...]
    python3 .../score.py answers/<a> answers/<b>   # compare

--feedback writes, per failing task, exactly what may be sent back
for a repair round: permission violations, the check error, or the
first failing case's expected vs actual. It never reveals other
cases. Declare in the run report that output feedback reveals one
case's expected output (hardcoding bounded by hidden cases).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
NOD3C = ROOT / "build_general" / "nod3c"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
CAP_CATS = {"file_read", "file_write", "env", "process", "stdin",
            "network", "native", "graphics"}


def verify_seal() -> list[str]:
    problems = []
    for line in (HERE / "MANIFEST.sha256").read_text().splitlines():
        digest, name = line.split("  ", 1)
        path = (HERE / name).resolve()
        if not path.exists():
            problems.append(f"missing {name}")
        elif hashlib.sha256(path.read_bytes()).hexdigest() != digest:
            problems.append(f"changed {name}")
    return problems


def est_tokens(nbytes: int) -> int:
    return math.ceil(nbytes / 4)


def extract_code(text: str) -> str:
    m = re.search(r"```[a-zA-Z0-9]*\n(.*?)```", text, re.S)
    return m.group(1) if m else text


def permission_audit(lang: str, code: str, task: dict) -> list[str]:
    """Lexical audit; comments/strings can false-positive (declared)."""
    perms = task.get("permissions", {})
    violations: list[str] = []
    if lang == "nod3":
        exact = perms.get("nod3_capabilities_exact")
        if exact is not None:
            m = re.search(r"\bcapabilities\b([^;]*);", code)
            if not m:
                violations.append(
                    f"missing capabilities declaration (want {exact})")
            else:
                declared = sorted({w for w in
                                   re.findall(r"[a-z_]+", m.group(1))
                                   if w in CAP_CATS})
                if declared != sorted(exact):
                    violations.append(
                        f"capabilities {declared} != required "
                        f"{sorted(exact)}")
        patterns = perms.get("nod3_forbidden", [])
    else:
        patterns = perms.get("python_forbidden", [])
    for pat in patterns:
        if re.search(pat, code):
            violations.append(f"forbidden pattern /{pat}/ present")
    return violations


def attempts_for(folder: Path, task_id: str, ext: str) -> list[Path]:
    first = folder / f"{task_id}.{ext}"
    out = [first] if first.exists() else []
    n = 2
    while (folder / f"{task_id}.attempt{n}.{ext}").exists():
        out.append(folder / f"{task_id}.attempt{n}.{ext}")
        n += 1
    return out


def run_cases(lang: str, source: Path, task: dict) -> dict:
    result = {"check_pass": False, "check_ms": None, "build_ms": None,
              "run_ms": None, "pass": False, "stage": "missing",
              "error": "", "permission_violations": [], "cases": []}
    if not source.exists():
        result["error"] = f"missing {source.name}"
        return result
    code = extract_code(source.read_text(errors="replace"))
    result["permission_violations"] = permission_audit(lang, code, task)
    with tempfile.TemporaryDirectory(prefix="fresco_") as tmp_name:
        tmp = Path(tmp_name)
        ext = "n3" if lang == "nod3" else "py"
        prog_src = tmp / f"prog.{ext}"
        prog_src.write_text(code)
        start = time.perf_counter()
        if lang == "nod3":
            check = subprocess.run([str(NOD3C), "--check", str(prog_src)],
                                   capture_output=True, text=True,
                                   timeout=60, env=ENV)
        else:
            check = subprocess.run(
                [sys.executable, "-m", "py_compile", str(prog_src)],
                capture_output=True, text=True, timeout=60)
        result["check_ms"] = round((time.perf_counter() - start) * 1000, 1)
        result["check_pass"] = check.returncode == 0
        if not result["check_pass"]:
            result["stage"] = "check"
            result["error"] = (check.stderr or check.stdout).strip()[:2000]
            return result
        if lang == "nod3":
            start = time.perf_counter()
            generated = tmp / "prog.c"
            gen = subprocess.run(
                [str(NOD3C), "--general", str(prog_src), str(generated)],
                capture_output=True, text=True, timeout=60, env=ENV)
            if gen.returncode != 0:
                result["stage"] = "codegen"
                result["error"] = (gen.stderr or gen.stdout).strip()[:2000]
                return result
            cc = next((c for c in ("cc", "gcc", "clang")
                       if shutil.which(c)), None)
            if not cc:
                result["stage"] = "no_cc"
                result["error"] = "no C compiler found"
                return result
            exe = tmp / "prog"
            build = subprocess.run(
                [cc, "-O2", "-std=c11", f"-I{ROOT / 'include'}",
                 str(generated), "-o", str(exe), "-lm"],
                capture_output=True, text=True, timeout=180)
            result["build_ms"] = round(
                (time.perf_counter() - start) * 1000, 1)
            if build.returncode != 0:
                result["stage"] = "c_build"
                result["error"] = build.stderr.strip()[:2000]
                return result
            cmd_prefix = [str(exe)]
        else:
            result["build_ms"] = 0.0
            cmd_prefix = [sys.executable, str(prog_src)]
        all_pass = True
        run_start = time.perf_counter()
        for idx, case in enumerate(task["cases"]):
            case_dir = tmp / f"case{idx}"
            case_dir.mkdir()
            for name, content in case.get("fixtures", {}).items():
                dest = case_dir / name
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_text(content)
            entry = {"case": idx, "pass": False, "stdout": "",
                     "exit": None, "error": ""}
            try:
                run = subprocess.run(
                    cmd_prefix + case.get("args", []),
                    input=case.get("stdin", ""), cwd=case_dir, env=ENV,
                    capture_output=True, text=True, timeout=15)
                entry["stdout"] = run.stdout
                entry["exit"] = run.returncode
                entry["error"] = run.stderr.strip()[:1000]
                entry["pass"] = (
                    run.stdout == case["expected_stdout"]
                    and run.returncode == case["expected_exit"])
            except subprocess.TimeoutExpired:
                entry["error"] = "timeout after 15s"
            if not entry["pass"]:
                all_pass = False
            result["cases"].append(entry)
        result["run_ms"] = round((time.perf_counter() - run_start) * 1000, 1)
        if result["permission_violations"]:
            result["pass"] = False
            result["stage"] = "permission"
            result["error"] = "; ".join(result["permission_violations"])
        elif all_pass:
            result["pass"] = True
            result["stage"] = "pass"
        else:
            result["pass"] = False
            result["stage"] = "output_mismatch"
            bad = next(c for c in result["cases"] if not c["pass"])
            case = task["cases"][bad["case"]]
            result["error"] = (
                f"case {bad['case']}: expected stdout="
                f"{case['expected_stdout']!r} exit={case['expected_exit']},"
                f" actual stdout={bad['stdout']!r} exit={bad['exit']}"
                + (f", stderr={bad['error']!r}" if bad["error"] else ""))
        return result


def common_prefix_bytes(lang: str, tasks: list[dict]) -> int:
    texts = []
    for task in tasks:
        p = HERE / "prompts" / f"{task['id']}.{lang}.txt"
        if p.exists():
            texts.append(p.read_bytes())
    if len(texts) < 2:
        return 0
    prefix = texts[0]
    for t in texts[1:]:
        n = 0
        while n < min(len(prefix), len(t)) and prefix[n] == t[n]:
            n += 1
        prefix = prefix[:n]
    return len(prefix)


def score_answer_dir(answer_dir: Path, tasks: list[dict],
                     feedback_dir: Path | None) -> dict:
    meta = {}
    if (answer_dir / "meta.json").exists():
        meta = json.loads((answer_dir / "meta.json").read_text())
    warnings = [f"meta.json missing '{k}'" for k in
                ("model", "date", "independence_grade", "external_model")
                if k not in meta]
    report: dict = {"answer_dir": str(answer_dir), "meta": meta,
                    "meta_warnings": warnings, "languages": {}}
    for lang, ext in (("nod3", "n3"), ("python", "py")):
        folder = answer_dir / lang
        if not folder.is_dir():
            continue
        rows = []
        for task in tasks:
            prompt = HERE / "prompts" / f"{task['id']}.{lang}.txt"
            context_bytes = prompt.stat().st_size if prompt.exists() else 0
            attempts = attempts_for(folder, task["id"], ext)
            output_bytes = sum(p.stat().st_size for p in attempts)
            scored = [run_cases(lang, p, task) for p in attempts]
            if not scored:
                scored = [run_cases(lang, folder / f"{task['id']}.{ext}",
                                    task)]
            first, final = scored[0], scored[-1]
            keep = ("check_pass", "check_ms", "build_ms", "run_ms",
                    "pass", "stage", "error", "permission_violations")
            rows.append({
                "id": task["id"], "attempts": len(attempts),
                "repair_rounds": max(0, len(attempts) - 1),
                "context_bytes": context_bytes,
                "context_tokens_est": est_tokens(context_bytes),
                "output_bytes": output_bytes,
                "output_tokens_est": est_tokens(output_bytes),
                "first_shot": {k: first[k] for k in keep},
                "final": {k: final[k] for k in keep},
                "permission_violations_any_attempt":
                    sum(len(s["permission_violations"]) for s in scored),
            })
            if feedback_dir is not None and not final["pass"]:
                feedback_dir.mkdir(parents=True, exist_ok=True)
                (feedback_dir / f"{task['id']}.{lang}.feedback.txt"
                 ).write_text(
                    f"Your {lang} program for task {task['id']} failed "
                    f"at stage: {final['stage']}.\n{final['error']}\n"
                    "Reply with only the complete corrected program.\n")
        prefix = common_prefix_bytes(lang, tasks)
        ctx = sum(r["context_bytes"] for r in rows)
        out = sum(r["output_bytes"] for r in rows)
        checks = [r["final"]["check_ms"] for r in rows
                  if r["final"]["check_ms"] is not None]
        summary = {
            "tasks": len(rows),
            "check_first_try": sum(r["first_shot"]["check_pass"]
                                   for r in rows),
            "pass_first_shot": sum(r["first_shot"]["pass"] for r in rows),
            "pass_final": sum(r["final"]["pass"] for r in rows),
            "repair_rounds_total": sum(r["repair_rounds"] for r in rows),
            "permission_violations_total": sum(
                r["permission_violations_any_attempt"] for r in rows),
            "context_bytes_total": ctx,
            "output_bytes_total": out,
            "context_tokens_est_total": est_tokens(ctx),
            "output_tokens_est_total": est_tokens(out),
            "total_tokens_est_fresh_context_each":
                est_tokens(ctx) + est_tokens(out),
            "common_prefix_bytes": prefix,
            "total_tokens_est_prefix_paid_once":
                est_tokens(ctx) + est_tokens(out)
                - max(0, len(rows) - 1) * est_tokens(prefix),
            "median_check_ms": (round(statistics.median(checks), 1)
                                if checks else None),
            "total_build_ms": round(sum(r["final"]["build_ms"] or 0
                                        for r in rows), 1),
            "total_run_ms": round(sum(r["final"]["run_ms"] or 0
                                      for r in rows), 1),
            "token_source": "estimate ceil(bytes/4)",
            "usage_reported": (meta.get("usage") or {}).get(lang),
        }
        report["languages"][lang] = {"summary": summary, "tasks": rows}
    return report


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("answers", nargs="*", type=Path)
    ap.add_argument("--verify-seal", action="store_true")
    ap.add_argument("--no-verify", action="store_true",
                    help="score despite seal drift (declare it)")
    ap.add_argument("--feedback", type=Path)
    ap.add_argument("--json", type=Path)
    ap.add_argument("--only", help="comma-separated task ids")
    args = ap.parse_args()
    problems = verify_seal()
    if args.verify_seal:
        print("seal OK" if not problems else
              "seal problems: " + "; ".join(problems))
        return 0 if not problems else 1
    if problems and not args.no_verify:
        print("seal problems (use --no-verify to score anyway, and "
              "declare it): " + "; ".join(problems), file=sys.stderr)
        return 2
    if not args.answers:
        ap.error("give at least one answers directory")
    tasks = json.loads((HERE / "tasks.json").read_text())["tasks"]
    if args.only:
        wanted = set(args.only.split(","))
        tasks = [t for t in tasks if t["id"] in wanted]
    started = time.perf_counter()
    reports = [score_answer_dir(d, tasks, args.feedback)
               for d in args.answers]
    wall = round(time.perf_counter() - started, 2)
    for rep in reports:
        print(f"== {rep['answer_dir']}  meta={rep['meta']}")
        for w in rep["meta_warnings"]:
            print(f"   WARNING {w}")
        for lang, data in rep["languages"].items():
            s = data["summary"]
            print(f"[{lang}] check 1st {s['check_first_try']}/{s['tasks']} "
                  f"pass 1st {s['pass_first_shot']}/{s['tasks']} "
                  f"pass final {s['pass_final']}/{s['tasks']} "
                  f"repairs {s['repair_rounds_total']} "
                  f"perm-violations {s['permission_violations_total']}")
            print(f"[{lang}] context {s['context_bytes_total']} B "
                  f"output {s['output_bytes_total']} B "
                  f"tokens est fresh {s['total_tokens_est_fresh_context_each']} "
                  f"prefix-once {s['total_tokens_est_prefix_paid_once']} "
                  f"(common prefix {s['common_prefix_bytes']} B)")
            print(f"[{lang}] median check {s['median_check_ms']} ms, "
                  f"build total {s['total_build_ms']} ms, "
                  f"run total {s['total_run_ms']} ms (shared VM)")
            for r in data["tasks"]:
                if not r["final"]["pass"] or r["repair_rounds"]:
                    print(f"  {r['id']}: first={r['first_shot']['stage']} "
                          f"final={r['final']['stage']} "
                          f"repairs={r['repair_rounds']} "
                          f"err={r['final']['error'][:160]}")
    print(f"scoring wall {wall} s")
    if args.json:
        args.json.write_text(json.dumps(
            {"seal_ok": not problems, "seal_problems": problems,
             "scoring_wall_s": wall, "reports": reports}, indent=1))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
