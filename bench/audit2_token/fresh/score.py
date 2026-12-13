#!/usr/bin/env python3
"""Score fresh-context answers for audit2_token/fresh.

Layout: answers/<run>/{nod3,python}/<task_id>.{n3,py}
(+ .attempt2. etc. for repair rounds), optional meta.json
{model, independent, usage}. A markdown fence is stripped;
prose around code is scored as-is.

Per task: check (nod3c --check / py_compile), build (NOD3 -> C11
-> cc), run every sealed case in a temp dir, exact stdout/exit.
Reports first-shot vs final, repair rounds, context/output bytes
and token estimates ceil(bytes/4) unless meta usage is given,
both accountings: spec paid per task (fresh context) and common
prefix paid once. --feedback DIR writes exactly what may be sent
back for one repair round (check error, or first failing case
expected vs actual; declare the hardcoding bound).

Usage:
  python3 bench/audit2_token/fresh/score.py --verify-seal
  python3 bench/audit2_token/fresh/score.py answers/<run> \
      [--feedback DIR] [--json out.json] [--no-verify]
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
ROOT = HERE.parents[2]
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
    result = {"check_pass": False, "check_ms": None, "pass": False,
              "stage": "missing", "error": ""}
    if not source.exists():
        result["error"] = f"missing {source.name}"
        return result
    code = extract_code(source.read_text(errors="replace"))
    with tempfile.TemporaryDirectory(prefix="audit2_fresh_") as tmp_name:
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
        for idx, case in enumerate(task["cases"]):
            case_dir = tmp / f"case{idx}"
            case_dir.mkdir()
            for name, content in case.get("fixtures", {}).items():
                dest = case_dir / name
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_text(content)
            try:
                run = subprocess.run(
                    cmd_prefix + case.get("args", []),
                    input=case.get("stdin", ""), cwd=case_dir, env=ENV,
                    capture_output=True, text=True, timeout=15)
                ok = (run.stdout == case["expected_stdout"]
                      and run.returncode == case["expected_exit"])
                actual = (f"stdout={run.stdout!r} exit={run.returncode}"
                          + (f" stderr={run.stderr.strip()[:500]!r}"
                             if run.stderr.strip() else ""))
            except subprocess.TimeoutExpired:
                ok, actual = False, "timeout after 15s"
            if not ok:
                result["stage"] = "output_mismatch"
                result["error"] = (
                    f"case {idx}: expected "
                    f"stdout={case['expected_stdout']!r} "
                    f"exit={case['expected_exit']}, actual {actual}")
                return result
        result["pass"] = True
        result["stage"] = "pass"
        return result


def common_prefix_bytes(lang: str, tasks: list[dict]) -> int:
    blobs = [(HERE / "prompts" / f"{t['id']}.{lang}.txt").read_bytes()
             for t in tasks]
    n = 0
    while all(n < len(b) and b[n] == blobs[0][n] for b in blobs):
        n += 1
    return n


def score(answer_dir: Path, tasks: list[dict]) -> dict:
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
            ctx = prompt.stat().st_size if prompt.exists() else 0
            attempts = attempts_for(folder, task["id"], ext)
            first = run_cases(lang, attempts[0] if attempts
                              else folder / f"{task['id']}.{ext}", task)
            final = (run_cases(lang, attempts[-1], task)
                     if len(attempts) > 1 else first)
            rows.append({
                "id": task["id"], "attempts": len(attempts),
                "repair_rounds": max(0, len(attempts) - 1),
                "context_bytes": ctx,
                "output_bytes": sum(p.stat().st_size for p in attempts),
                "first_shot": first, "final": final})
        prefix = common_prefix_bytes(lang, tasks)
        ctx_b = sum(r["context_bytes"] for r in rows)
        out_b = sum(r["output_bytes"] for r in rows)
        fresh_tok = est_tokens(ctx_b) + est_tokens(out_b)
        cached_tok = fresh_tok - (len(rows) - 1) * est_tokens(prefix)
        report["languages"][lang] = {
            "rows": rows, "common_prefix_bytes": prefix,
            "context_bytes": ctx_b, "output_bytes": out_b,
            "total_tokens_est_fresh_context": fresh_tok,
            "total_tokens_est_prefix_paid_once": cached_tok,
            "check_first_shot": sum(r["first_shot"]["check_pass"]
                                    for r in rows),
            "pass_first_shot": sum(r["first_shot"]["pass"] for r in rows),
            "pass_final": sum(r["final"]["pass"] for r in rows),
            "tasks": len(rows)}
    return report


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("answers", nargs="?")
    ap.add_argument("--verify-seal", action="store_true")
    ap.add_argument("--no-verify", action="store_true")
    ap.add_argument("--feedback")
    ap.add_argument("--json")
    args = ap.parse_args()
    problems = verify_seal()
    if args.verify_seal:
        print("seal OK" if not problems else f"seal BROKEN: {problems}")
        return 0 if not problems else 1
    if problems and not args.no_verify:
        print(f"seal BROKEN: {problems} (use --no-verify to score "
              "anyway, and declare it)")
        return 1
    if not args.answers:
        ap.error("answers dir required")
    tasks = json.loads((HERE / "tasks.json").read_text())["tasks"]
    report = score(Path(args.answers), tasks)
    for lang, s in report["languages"].items():
        print(f"{lang}: check {s['check_first_shot']}/{s['tasks']} "
              f"pass-first {s['pass_first_shot']}/{s['tasks']} "
              f"pass-final {s['pass_final']}/{s['tasks']} "
              f"context {s['context_bytes']}B output "
              f"{s['output_bytes']}B tokens-est fresh="
              f"{s['total_tokens_est_fresh_context']} prefix-once="
              f"{s['total_tokens_est_prefix_paid_once']} "
              f"(common prefix {s['common_prefix_bytes']}B)")
        for r in s["rows"]:
            f = r["final"]
            print(f"  {r['id']}: attempts={r['attempts']} "
                  f"stage={f['stage']}"
                  + ("" if f["pass"] else f" error={f['error'][:200]}"))
    if args.feedback:
        fb = Path(args.feedback)
        fb.mkdir(parents=True, exist_ok=True)
        for lang, s in report["languages"].items():
            for r in s["rows"]:
                if not r["final"]["pass"]:
                    (fb / f"{r['id']}.{lang}.txt").write_text(
                        "Your previous program failed:\n"
                        f"{r['final']['error']}\n"
                        "Reply with only the complete corrected "
                        "program, no explanation.\n")
        print(f"feedback written to {fb}")
    if args.json:
        Path(args.json).write_text(json.dumps(report, indent=1) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
