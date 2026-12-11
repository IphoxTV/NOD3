#!/usr/bin/env python3
"""LLM benchmark harness for NOD3 General (milestone M3).

Usage:
    python bench/llm/run_benchmark.py [candidate_dir] [--json results.json]
        [--tasks tasks_m12.json] [--lang nod3|python]

candidate_dir defaults to bench/llm/candidates/claude-baseline and must
contain one <task_id>.n3 file per task (or <task_id>.py with
--lang python, where `python3 -m py_compile` is the --check equivalent).
Task "env" values may contain {ROOT} and {TMP} placeholders.

For each task: `nod3c --check` first (the LLM repair-loop step), then
compile to C11, build with the system C compiler, run in a temp dir with
the task fixtures/stdin/args, and compare stdout + exit code exactly.
Prints a table and a JSON summary; --json also writes the JSON to a file.
Token estimate is bytes/4, a rough cross-model approximation.
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
EXE = ".exe" if os.name == "nt" else ""
NOD3C = ROOT / "build_general" / f"nod3c{EXE}"


def ensure_compiler() -> bool:
    if NOD3C.exists():
        return True
    cc = next((c for c in ("cc", "gcc", "clang", "cl") if shutil.which(c)), None)
    if not cc:
        print("error: no C compiler found to build nod3c", file=sys.stderr)
        return False
    NOD3C.parent.mkdir(exist_ok=True)
    if Path(cc).name.lower() in ("cl", "cl.exe"):
        cmd = [cc, "/nologo", "/O2", "/std:c11", f"/I{ROOT / 'include'}",
               str(ROOT / "src" / "nod3c.c"), f"/Fe:{NOD3C}"]
    else:
        cmd = [cc, "-O2", "-std=c11", f"-I{ROOT / 'include'}",
               str(ROOT / "src" / "nod3c.c"), "-o", str(NOD3C)]
        if os.name != "nt":
            cmd.append("-lm")
    return subprocess.run(cmd, capture_output=True).returncode == 0


def cc_build(source_c: Path, program: Path) -> subprocess.CompletedProcess:
    cc = next((c for c in ("cc", "gcc", "clang", "cl") if shutil.which(c)), None)
    if Path(cc).name.lower() in ("cl", "cl.exe"):
        cmd = [cc, "/nologo", "/O2", "/std:c11", f"/I{ROOT / 'include'}",
               str(source_c), f"/Fe:{program}"]
    else:
        cmd = [cc, "-O2", "-std=c11", f"-I{ROOT / 'include'}",
               str(source_c), "-o", str(program)]
        if os.name != "nt":
            cmd.append("-lm")
    return subprocess.run(cmd, capture_output=True, text=True, timeout=120)


def task_env(task: dict, tmp: Path) -> dict:
    env = dict(os.environ)
    for key, value in task.get("env", {}).items():
        env[key] = value.replace("{ROOT}", str(ROOT)).replace("{TMP}", str(tmp))
    return env


def run_task_python(task: dict, candidate: Path) -> dict:
    source = (candidate / f"{task['id']}.py").resolve()
    result = {"id": task["id"], "difficulty": task.get("difficulty"),
              "source_bytes": 0, "source_tokens_est": 0,
              "check_pass": False, "check_ms": None, "check_error": "",
              "pass": False, "stage": "missing", "stdout": "",
              "expected_stdout": task["expected_stdout"],
              "exit": None, "expected_exit": task["expected_exit"],
              "error": ""}
    if not source.exists():
        result["error"] = f"missing candidate file {source.name}"
        return result
    data = source.read_bytes()
    result["source_bytes"] = len(data)
    result["source_tokens_est"] = round(len(data) / 4)
    start = time.perf_counter()
    check = subprocess.run([sys.executable, "-m", "py_compile", str(source)],
                           capture_output=True, text=True, timeout=30)
    result["check_ms"] = round((time.perf_counter() - start) * 1000, 1)
    result["check_pass"] = check.returncode == 0
    if not result["check_pass"]:
        result["stage"] = "check"
        result["check_error"] = (check.stderr or check.stdout).strip()
        result["error"] = result["check_error"]
        return result
    with tempfile.TemporaryDirectory(prefix="nod3_llm_py_") as tmp_name:
        tmp = Path(tmp_name)
        for name, content in task.get("fixtures", {}).items():
            dest = tmp / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_text(content)
        try:
            run = subprocess.run([sys.executable, str(source), *task.get("args", [])],
                                 input=task.get("stdin", ""), cwd=tmp,
                                 env=task_env(task, tmp),
                                 capture_output=True, text=True, timeout=15)
        except subprocess.TimeoutExpired:
            result["stage"] = "timeout"
            result["error"] = "program timed out after 15s"
            return result
        result["stdout"] = run.stdout
        result["exit"] = run.returncode
        result["error"] = run.stderr.strip()
        result["pass"] = (run.stdout == task["expected_stdout"]
                          and run.returncode == task["expected_exit"])
        result["stage"] = "pass" if result["pass"] else "output_mismatch"
        return result


def run_task(task: dict, candidate: Path) -> dict:
    source = (candidate / f"{task['id']}.n3").resolve()
    result = {"id": task["id"], "difficulty": task.get("difficulty"),
              "source_bytes": 0, "source_tokens_est": 0,
              "check_pass": False, "check_ms": None, "check_error": "",
              "pass": False, "stage": "missing", "stdout": "",
              "expected_stdout": task["expected_stdout"],
              "exit": None, "expected_exit": task["expected_exit"],
              "error": ""}
    if not source.exists():
        result["error"] = f"missing candidate file {source.name}"
        return result
    data = source.read_bytes()
    result["source_bytes"] = len(data)
    result["source_tokens_est"] = round(len(data) / 4)

    start = time.perf_counter()
    check = subprocess.run([str(NOD3C), "--check", str(source)],
                           capture_output=True, text=True, timeout=30,
                           env=task_env(task, Path(tempfile.gettempdir())))
    result["check_ms"] = round((time.perf_counter() - start) * 1000, 1)
    result["check_pass"] = check.returncode == 0
    if not result["check_pass"]:
        result["stage"] = "check"
        result["check_error"] = (check.stderr or check.stdout).strip()
        result["error"] = result["check_error"]
        return result

    with tempfile.TemporaryDirectory(prefix="nod3_llm_") as tmp_name:
        tmp = Path(tmp_name)
        generated = tmp / "prog.c"
        gen = subprocess.run([str(NOD3C), "--general", str(source), str(generated)],
                             capture_output=True, text=True, timeout=30,
                             env=task_env(task, tmp))
        if gen.returncode != 0:
            result["stage"] = "codegen"
            result["error"] = (gen.stderr or gen.stdout).strip()
            return result
        program = tmp / f"prog{EXE}"
        build = cc_build(generated, program)
        if build.returncode != 0:
            result["stage"] = "c_build"
            result["error"] = (build.stderr or build.stdout).strip()[:2000]
            return result
        for name, content in task.get("fixtures", {}).items():
            dest = tmp / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_text(content)
        try:
            run = subprocess.run([str(program), *task.get("args", [])],
                                 input=task.get("stdin", ""), cwd=tmp,
                                 env=task_env(task, tmp),
                                 capture_output=True, text=True, timeout=15)
        except subprocess.TimeoutExpired:
            result["stage"] = "timeout"
            result["error"] = "program timed out after 15s"
            return result
        result["stdout"] = run.stdout
        result["exit"] = run.returncode
        result["error"] = run.stderr.strip()
        result["pass"] = (run.stdout == task["expected_stdout"]
                          and run.returncode == task["expected_exit"])
        result["stage"] = "pass" if result["pass"] else "output_mismatch"
        return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("candidate", nargs="?",
                        default=str(HERE / "candidates" / "claude-baseline"),
                        help="folder with <task_id>.n3 files")
    parser.add_argument("--json", metavar="PATH",
                        help="also write the JSON summary to PATH")
    parser.add_argument("--tasks", metavar="PATH", default=str(HERE / "tasks.json"),
                        help="task file (default tasks.json; M12 set: tasks_m12.json)")
    parser.add_argument("--lang", choices=("nod3", "python"), default="nod3",
                        help="candidate language (python: .py files, py_compile check)")
    args = parser.parse_args()

    if args.lang == "nod3" and not ensure_compiler():
        return 2
    tasks = json.loads(Path(args.tasks).read_text())["tasks"]
    candidate = Path(args.candidate)
    runner = run_task_python if args.lang == "python" else run_task
    results = [runner(task, candidate) for task in tasks]

    print(f"{'task':22} {'check':6} {'result':6} {'bytes':>6} {'tok~':>5}  stage")
    for r in results:
        print(f"{r['id']:22} {'ok' if r['check_pass'] else 'FAIL':6} "
              f"{'PASS' if r['pass'] else 'FAIL':6} {r['source_bytes']:6} "
              f"{r['source_tokens_est']:5}  {r['stage']}")
        if not r["pass"] and r["error"]:
            print(f"    error: {r['error'].splitlines()[0][:160]}")
        if r["stage"] == "output_mismatch":
            print(f"    expected stdout={r['expected_stdout']!r} exit={r['expected_exit']}")
            print(f"    actual   stdout={r['stdout']!r} exit={r['exit']}")
    passed = sum(r["pass"] for r in results)
    checked = sum(r["check_pass"] for r in results)
    summary = {
        "candidate": str(candidate),
        "lang": args.lang,
        "tasks_file": str(args.tasks),
        "tasks": len(results),
        "check_pass_first_try": checked,
        "pass": passed,
        "pass_rate": passed / len(results) if results else 0,
        "total_source_bytes": sum(r["source_bytes"] for r in results),
        "total_source_tokens_est": sum(r["source_tokens_est"] for r in results),
        "results": results,
    }
    print(f"\n{passed}/{len(results)} pass, {checked}/{len(results)} --check "
          f"first try, {summary['total_source_bytes']} source bytes "
          f"(~{summary['total_source_tokens_est']} tokens)")
    print(json.dumps(summary, indent=2))
    if args.json:
        Path(args.json).write_text(json.dumps(summary, indent=2) + "\n")
    return 0 if passed == len(results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
