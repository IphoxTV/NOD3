#!/usr/bin/env python3
"""Score external-model answers for the llm_fresh benchmark.

Answer layout (one directory per model/run):

    answers/<name>/meta.json            (optional, see below)
    answers/<name>/nod3/<task_id>.n3    first-shot answer
    answers/<name>/nod3/<task_id>.attempt2.n3   repair round 1, ...
    answers/<name>/python/<task_id>.py  (same, .attemptN.py)

An answer file may be raw source or a markdown fenced code block
(the fence is stripped; anything else is scored as-is, so prose
around code fails -- that is part of the measurement). meta.json
may carry {"model": ..., "independent": true/false,
"usage": {"context_tokens": N, "output_tokens": N}} with
provider-reported token counts; without it, tokens are estimated
as ceil(bytes/4) and labelled as estimates everywhere.

Scoring per task: check (nod3c --check / py_compile), then build
(NOD3) and run every sealed case in a temp dir, exact stdout and
exit code. First-shot and final (after repair attempts) results
are reported separately; repair rounds = attempts - 1.

Usage:
    python3 bench/llm_fresh/score.py answers/<name> [--json out.json]
    python3 bench/llm_fresh/score.py answers/<a> answers/<b>  # compare
    python3 bench/llm_fresh/score.py --verify-seal
    python3 bench/llm_fresh/score.py answers/<name> --feedback DIR

--feedback writes one file per failing task with exactly what may
be sent back to the model for a repair round: the check error, or
the first failing case's expected vs actual stdout/exit. It never
reveals the other cases. Declare in the run report that repair
feedback reveals one case's expected output (hardcoding risk is
bounded by the remaining hidden cases, not eliminated).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
NOD3C = ROOT / "build_general" / "nod3c"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}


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


def attempts_for(folder: Path, task_id: str, ext: str) -> list[Path]:
    first = folder / f"{task_id}.{ext}"
    out = [first] if first.exists() else []
    n = 2
    while (folder / f"{task_id}.attempt{n}.{ext}").exists():
        out.append(folder / f"{task_id}.attempt{n}.{ext}")
        n += 1
    return out


def run_cases(lang: str, source: Path, task: dict) -> dict:
    """Check + run all cases for one answer file."""
    result = {"check_pass": False, "check_ms": None, "pass": False,
              "stage": "missing", "error": "", "cases": []}
    if not source.exists():
        result["error"] = f"missing {source.name}"
        return result
    code = extract_code(source.read_text(errors="replace"))
    with tempfile.TemporaryDirectory(prefix="llm_fresh_") as tmp_name:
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
        cmd_prefix: list[str]
        if lang == "nod3":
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
            if build.returncode != 0:
                result["stage"] = "c_build"
                result["error"] = build.stderr.strip()[:2000]
                return result
            cmd_prefix = [str(exe)]
        else:
            cmd_prefix = [sys.executable, str(prog_src)]
        all_pass = True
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
        result["pass"] = all_pass
        result["stage"] = "pass" if all_pass else "output_mismatch"
        if not all_pass:
            bad = next(c for c in result["cases"] if not c["pass"])
            case = task["cases"][bad["case"]]
            result["error"] = (
                f"case {bad['case']}: expected stdout="
                f"{case['expected_stdout']!r} exit={case['expected_exit']},"
                f" actual stdout={bad['stdout']!r} exit={bad['exit']}"
                + (f", stderr={bad['error']!r}" if bad["error"] else ""))
        return result


def score_answer_dir(answer_dir: Path, tasks: list[dict],
                     feedback_dir: Path | None) -> dict:
    meta = {}
    if (answer_dir / "meta.json").exists():
        meta = json.loads((answer_dir / "meta.json").read_text())
    report: dict = {"answer_dir": str(answer_dir), "meta": meta,
                    "languages": {}}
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
            first = (run_cases(lang, attempts[0], task) if attempts
                     else run_cases(lang, folder / f"{task['id']}.{ext}",
                                    task))
            final = first
            if len(attempts) > 1:
                final = run_cases(lang, attempts[-1], task)
            rows.append({
                "id": task["id"], "attempts": len(attempts),
                "repair_rounds": max(0, len(attempts) - 1),
                "context_bytes": context_bytes,
                "context_tokens_est": est_tokens(context_bytes),
                "output_bytes": output_bytes,
                "output_tokens_est": est_tokens(output_bytes),
                "first_shot": {k: first[k] for k in
                               ("check_pass", "check_ms", "pass",
                                "stage", "error")},
                "final": {k: final[k] for k in
                          ("check_pass", "check_ms", "pass",
                           "stage", "error")},
            })
            if feedback_dir is not None and not final["pass"]:
                feedback_dir.mkdir(parents=True, exist_ok=True)
                (feedback_dir / f"{task['id']}.{lang}.feedback.txt"
                 ).write_text(
                    "Your program did not pass. Fix it and reply with "
                    "only the complete corrected program.\n\n"
                    f"Failure stage: {final['stage']}\n{final['error']}\n")
        n = len(rows)
        usage = (meta.get("usage") or {}).get(lang, {})
        summary = {
            "tasks": n,
            "check_first_try": sum(r["first_shot"]["check_pass"]
                                   for r in rows),
            "pass_first_shot": sum(r["first_shot"]["pass"] for r in rows),
            "pass_final": sum(r["final"]["pass"] for r in rows),
            "repair_rounds_total": sum(r["repair_rounds"] for r in rows),
            "context_bytes_total": sum(r["context_bytes"] for r in rows),
            "output_bytes_total": sum(r["output_bytes"] for r in rows),
            "context_tokens_est_total": sum(
                r["context_tokens_est"] for r in rows),
            "output_tokens_est_total": sum(
                r["output_tokens_est"] for r in rows),
            "token_source": ("provider-reported" if usage
                             else "estimate ceil(bytes/4)"),
            "usage_reported": usage or None,
            "median_check_ms": sorted(
                r["first_shot"]["check_ms"] or 0 for r in rows)[n // 2]
            if n else None,
        }
        # Two honest accountings: fresh context per task (spec paid
        # every task) and prompt-cache/shared context (the byte-
        # identical common prefix of the prompts paid once; L1
        # mini-specs and tasks are suffix, paid per task).
        summary["total_tokens_est_fresh_context_each"] = (
            summary["context_tokens_est_total"]
            + summary["output_tokens_est_total"])
        if lang == "nod3" and n:
            blobs = []
            for task in tasks:
                prompt = HERE / "prompts" / f"{task['id']}.nod3.txt"
                if prompt.exists():
                    blobs.append(prompt.read_bytes())
            prefix = 0
            if blobs:
                while all(prefix < len(b) and b[prefix] == blobs[0][prefix]
                          for b in blobs):
                    prefix += 1
            summary["common_prefix_bytes"] = prefix
            summary["total_tokens_est_spec_paid_once"] = (
                summary["total_tokens_est_fresh_context_each"]
                - (n - 1) * est_tokens(prefix))
        report["languages"][lang] = {"summary": summary, "tasks": rows}
    return report


def print_report(report: dict) -> None:
    meta = report["meta"]
    print(f"== {report['answer_dir']}  model={meta.get('model', '?')} "
          f"independent={meta.get('independent', 'UNDECLARED')}")
    for lang, data in report["languages"].items():
        s = data["summary"]
        print(f"-- {lang}: check {s['check_first_try']}/{s['tasks']} "
              f"first try, pass {s['pass_first_shot']}/{s['tasks']} "
              f"first shot, {s['pass_final']}/{s['tasks']} final, "
              f"repairs {s['repair_rounds_total']}")
        print(f"   context {s['context_bytes_total']} B "
              f"(~{s['context_tokens_est_total']} tok), output "
              f"{s['output_bytes_total']} B "
              f"(~{s['output_tokens_est_total']} tok), "
              f"total fresh-context ~"
              f"{s['total_tokens_est_fresh_context_each']} tok "
              f"[{s['token_source']}]")
        if "total_tokens_est_spec_paid_once" in s:
            print(f"   total if spec paid once (cached/shared context): "
                  f"~{s['total_tokens_est_spec_paid_once']} tok")
        for r in data["tasks"]:
            f = r["first_shot"]
            mark = "PASS" if r["final"]["pass"] else "FAIL"
            print(f"   {r['id']:22} {mark} stage={r['final']['stage']:16}"
                  f" attempts={r['attempts']} out={r['output_bytes']}B")
            if not r["final"]["pass"] and r["final"]["error"]:
                print(f"      {r['final']['error'].splitlines()[0][:160]}")
            elif not f["pass"] and r["attempts"] > 1:
                print(f"      first shot failed ({f['stage']}), "
                      f"repaired in {r['repair_rounds']} round(s)")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("answer_dirs", nargs="*",
                        help="answers/<name> directories to score")
    parser.add_argument("--json", metavar="PATH")
    parser.add_argument("--feedback", metavar="DIR",
                        help="write repair feedback files for failures")
    parser.add_argument("--verify-seal", action="store_true")
    parser.add_argument("--no-verify", action="store_true",
                        help="score even if the seal does not verify")
    args = parser.parse_args()

    problems = verify_seal()
    if problems:
        print("SEAL BROKEN:", *problems, sep="\n  ", file=sys.stderr)
        if args.verify_seal or not args.no_verify:
            return 2
    elif args.verify_seal:
        print("seal ok: tasks, spec and prompts unchanged")
        return 0
    if not args.answer_dirs:
        parser.error("give at least one answers/<name> directory")
    if not NOD3C.exists():
        print(f"error: {NOD3C} missing; build the compiler first "
              f"(python3 tools/nod3.py check <any.n3>)", file=sys.stderr)
        return 2
    tasks = json.loads((HERE / "tasks.json").read_text())["tasks"]
    reports = [score_answer_dir(Path(d), tasks,
                                Path(args.feedback) if args.feedback
                                else None)
               for d in args.answer_dirs]
    for report in reports:
        print_report(report)
    if args.json:
        Path(args.json).write_text(
            json.dumps({"seal_ok": not problems, "reports": reports},
                       indent=2) + "\n")
    ok = all(s["summary"]["pass_final"] == s["summary"]["tasks"]
             for r in reports for s in r["languages"].values())
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
