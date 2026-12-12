#!/usr/bin/env python3
"""SUPERARE2 blocco2 token bench: NOD3 (LLM_SPEC_CORE context) vs
Python (no spec), same 20 tasks/prompts, bytes/4 token estimate
declared (no tokenizer available offline). First-shot candidates in
llm2/candidates/; a repair, if needed, goes in llm2/repaired/ and its
bytes + the fed-back error are counted separately.
Usage: python3 bench/superare/token_bench.py [--write]
"""
from __future__ import annotations
import json, os, pathlib, statistics, subprocess, sys, tempfile, time
ROOT = pathlib.Path(__file__).resolve().parents[2]
LLM2 = ROOT / "bench/superare/llm2"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}

def run(cmd, cwd, timeout=180):
    t0 = time.monotonic()
    r = subprocess.run(cmd, cwd=cwd, env=ENV, capture_output=True,
                       text=True, timeout=timeout)
    return r, (time.monotonic() - t0) * 1000

def strip_banner(out):
    return "".join(l for l in out.splitlines(True)
                   if not l.startswith("[NOD3 General]"))

def attempt(task, lang, src_path):
    """Returns dict(check_ok, pass, check_ms, stdout, exit, error)."""
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        for rel, content in task["fixtures"].items():
            f = td / rel; f.parent.mkdir(parents=True, exist_ok=True)
            f.write_text(content)
        if lang == "nod3":
            nod3c = ROOT/"build_general"/"nod3c"
            chk, chk_ms = run([str(nod3c), "--check", str(src_path)], td)
            r, _ = run([sys.executable, str(ROOT/"tools/nod3.py"), "run",
                        str(src_path), *task["args"]], td)
            stdout = strip_banner(r.stdout)
        else:
            chk, chk_ms = run([sys.executable, "-m", "py_compile",
                               str(src_path)], td)
            r, _ = run([sys.executable, str(src_path), *task["args"]], td)
            stdout = r.stdout
        ok = (stdout == task["expected_stdout"]
              and r.returncode == task["expected_exit"])
        return {"check_ok": chk.returncode == 0, "pass": ok,
                "check_ms": round(chk_ms, 1), "exit": r.returncode,
                "stdout": stdout,
                "error": (chk.stderr + r.stderr)[-300:] if not ok else ""}

def main():
    data = json.loads((LLM2/"tasks.json").read_text())
    spec_bytes = (ROOT/"LLM_SPEC_CORE.md").stat().st_size
    full_bytes = (ROOT/"LLM_SPEC.md").stat().st_size
    rows, totals = [], {}
    for lang, ext in (("nod3", "n3"), ("python", "py")):
        totals[lang] = {"prompt": 0, "output": 0, "repair": 0,
                        "check_pass": 0, "pass_first": 0, "pass_final": 0,
                        "repairs": 0, "check_ms": []}
    for task in data["tasks"]:
        row = {"id": task["id"]}
        for lang, ext in (("nod3", "n3"), ("python", "py")):
            src = LLM2/"candidates"/lang/f"{task['id']}.{ext}"
            prompt = task[f"prompt_{lang}"].encode()
            first = attempt(task, lang, src)
            t = totals[lang]
            t["prompt"] += len(prompt); t["output"] += src.stat().st_size
            t["check_pass"] += first["check_ok"]
            t["pass_first"] += first["pass"]
            t["check_ms"].append(first["check_ms"])
            final_pass = first["pass"]
            if not first["pass"]:
                rep = LLM2/"repaired"/lang/f"{task['id']}.{ext}"
                if rep.exists():
                    t["repairs"] += 1
                    t["repair"] += rep.stat().st_size + len(first["error"].encode())
                    final_pass = attempt(task, lang, rep)["pass"]
            t["pass_final"] += final_pass
            row[lang] = {"bytes": src.stat().st_size,
                         "prompt_bytes": len(prompt),
                         "check_ok": first["check_ok"],
                         "pass_first": first["pass"],
                         "pass_final": final_pass,
                         "check_ms": first["check_ms"],
                         "error": first["error"]}
        rows.append(row)
        print(row["id"], "nod3", row["nod3"]["bytes"],
              "pass" if row["nod3"]["pass_first"] else "FAIL",
              "| py", row["python"]["bytes"],
              "pass" if row["python"]["pass_first"] else "FAIL")
    summary = {"spec_core_bytes": spec_bytes, "spec_full_bytes": full_bytes,
               "token_method": "bytes/4 estimate, no tokenizer offline",
               "tasks": rows}
    for lang in totals:
        t = totals[lang]
        ctx = spec_bytes if lang == "nod3" else 0
        total_bytes = ctx + t["prompt"] + t["output"] + t["repair"]
        summary[lang] = {**{k: v for k, v in t.items() if k != "check_ms"},
                         "context_bytes": ctx,
                         "total_bytes": total_bytes,
                         "total_tokens_est": round(total_bytes/4),
                         "output_tokens_est": round(t["output"]/4),
                         "check_ms_median": round(statistics.median(t["check_ms"]), 1)}
        print(lang, summary[lang])
    n_out = totals["nod3"]["output"]; p_out = totals["python"]["output"]
    saving_per_task = (p_out - n_out) / len(rows)
    summary["output_ratio_nod3_python"] = round(n_out/p_out, 3)
    summary["saving_bytes_per_task"] = round(saving_per_task, 1)
    summary["breakeven_tasks_uncached"] = (
        round(spec_bytes/saving_per_task) if saving_per_task > 0 else None)
    print("ratio", summary["output_ratio_nod3_python"],
          "saving/task B", summary["saving_bytes_per_task"],
          "breakeven tasks", summary["breakeven_tasks_uncached"])
    if "--write" in sys.argv:
        (LLM2/"results.json").write_text(json.dumps(summary, indent=1)+"\n")
        print("wrote", LLM2/"results.json")

if __name__ == "__main__":
    main()
