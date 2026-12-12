#!/usr/bin/env python3
"""Agent-mode integration: intent, default deny, budgets, audit/replay,
mechanical repair, hostile programs. Run: python3 tests/agent_integration.py"""
import json, os, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ENV = dict(os.environ, NOD3_HOME=str(ROOT))
PASS = 0


def run(cmd, cwd=ROOT, env=ENV, timeout=60):
    return subprocess.run(cmd, cwd=cwd, env=env, capture_output=True,
                          text=True, timeout=timeout)


def check(src, tmp, name="prog.n3"):
    prog = tmp / name
    prog.write_text(src)
    return run([sys.executable, str(ROOT / "tools/nod3.py"),
                "check", str(prog)]), prog


def ok(cond, label, extra=""):
    global PASS
    assert cond, f"{label}: {extra}"
    PASS += 1
    print(f"PASS {label}")


def main():
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        # default deny: intent without capabilities
        proc, _ = check('intent agent;\nfn main() -> int { return 0; }', tmp)
        ok(proc.returncode == 1 and "default deny" in proc.stderr
           and "add_declaration" in proc.stderr, "default_deny", proc.stderr)
        # native refused in agent mode
        proc, _ = check('intent agent;\ncapabilities native;\n'
                        'fn main() -> int { return 0; }', tmp)
        ok(proc.returncode == 1 and "refuses native" in proc.stderr,
           "native_refused", proc.stderr)
        # undeclared category with repair
        proc, _ = check('intent agent;\ncapabilities;\n'
                        'fn main() -> int { let r: map = try_read_text("x");'
                        ' return 0; }', tmp)
        ok(proc.returncode == 1 and '"add_capability"' in proc.stderr,
           "capability_repair", proc.stderr)
        # literal path outside roots: compile-time, no effect possible
        proc, _ = check('intent agent;\ncapabilities file_read "data";\n'
                        'fn main() -> int { let r: map = '
                        'try_read_text("../secret"); return 0; }', tmp)
        ok(proc.returncode == 1 and "intent violation" in proc.stderr,
           "literal_path", proc.stderr)
        # dynamic path escape: runtime capability_denied, file untouched
        (tmp / "data").mkdir(); (tmp / "secret.txt").write_text("S\n")
        proc, prog = check(
            'intent agent;\ncapabilities file_read "data";\n'
            'fn main() -> int { let a: list = args();'
            ' let r: map = try_read_text(a[0]);'
            ' print(r["ok"], r["error"]); return 0; }', tmp)
        ok(proc.returncode == 0, "dynamic_check", proc.stderr)
        proc = run([sys.executable, str(ROOT / "tools/nod3.py"), "run",
                    str(prog), "secret.txt"], cwd=tmp)
        ok("false capability_denied" in proc.stdout
           and "S" not in proc.stdout.splitlines()[-1],
           "dynamic_denied", proc.stdout + proc.stderr)
        # seed determinism: virtual clock identical across runs
        proc, prog = check(
            'intent agent, seed 7;\ncapabilities;\n'
            'fn main() -> int { print(now_epoch(), monotonic()); return 0; }',
            tmp)
        outs = []
        for _ in range(2):
            proc = run([sys.executable, str(ROOT / "tools/nod3.py"),
                        "run", str(prog)], cwd=tmp)
            outs.append([l for l in proc.stdout.splitlines()
                         if not l.startswith("[NOD3")])
        ok(outs[0] == outs[1] and "1700000007" in outs[0][0],
           "seed_determinism", str(outs))
        # bench: demo/audit/replay/budgets/repair/hostile measured proof
        proc = run([sys.executable, str(ROOT / "bench/agent/run_bench.py")],
                   timeout=300)
        ok(proc.returncode == 0, "bench", proc.stderr[-2000:])
        r = json.loads((ROOT / "bench/agent/results.json").read_text())
        ok(r["demo_outputs_equal"] and r["replay"]["replay"] == "identical",
           "demo_replay", json.dumps(r)[:500])
        ok(r["hostile_check_exit"] == 1
           and r["hostile_python_stdout"] == "TOPSECRET",
           "hostile_contrast", json.dumps(r)[:500])
        ok(all(v["exit"] == 2 for v in r["budgets"].values()),
           "budgets", json.dumps(r["budgets"]))
        ok(r["repair"]["rounds"] == 4, "repair_rounds", json.dumps(r["repair"]))
    print(f"agent integration: {PASS}/{PASS} PASS")


if __name__ == "__main__":
    main()
