#!/usr/bin/env python3
"""Numeric agent integration: examples/general/numeric_agent.n3
under intent agent -- supervised run + replay identical, audit of
the one declared write root, hostile outside-root probes refused,
ops/time budgets are defined budget_exceeded exits, and the pack
memory boundary (memory_kb does not count pack buffers; the pack's
own caps do). Run: python3 tests/numeric_agent_integration.py"""
import json, os, re, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ENV = dict(os.environ, NOD3_HOME=str(ROOT))
PASS = 0


def run(cmd, cwd=ROOT, timeout=300):
    return subprocess.run(cmd, cwd=cwd, env=ENV, capture_output=True,
                          text=True, timeout=timeout)


def ok(cond, label, extra=""):
    global PASS
    assert cond, f"{label}: {extra}"
    PASS += 1
    print(f"PASS {label}")


def variant(tmp, name, src, args=(), cwd=None):
    prog = tmp / name
    prog.write_text(src)
    return run([sys.executable, str(ROOT / "tools/nod3.py"), "run",
                str(prog), *args], cwd=cwd or tmp, timeout=180)


def main():
    prog = ROOT / "examples/general/numeric_agent.n3"
    src = prog.read_text()
    # Minimal capabilities, declared in the source itself.
    cap_line = next(l for l in src.splitlines()
                    if l.startswith("capabilities"))
    ok(cap_line == 'capabilities file_write "out";',
       "minimal_capabilities", cap_line)
    proc = run([sys.executable, str(ROOT / "tools/nod3.py"), "check",
                "--no-cache", str(prog)])
    ok(proc.returncode == 0, "example_check", proc.stderr)

    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        wd = tmp / "wd"
        wd.mkdir()
        snap = tmp / "snap.json"
        proc = run([sys.executable, str(ROOT / "tools/nod3_agent.py"),
                    "run", "--workdir", str(wd), "--snapshot",
                    str(snap), str(prog)])
        ok(proc.returncode == 0, "supervised_run",
           proc.stdout + proc.stderr)
        report = (wd / "out/report.txt").read_text()
        ok(report in proc.stdout, "report_printed_and_written")
        for key in ("matmul_shape=256x128", "matmul_sum=",
                    "linreg_slope=2.499461", "kmeans_inertia="):
            ok(key in report, f"report_{key.split('=')[0]}", report)
        data = json.loads(snap.read_text())
        writes = [e for e in data["audit"]
                  if e.get("op") == "try_write_text_atomic"]
        ok(len(writes) == 1 and writes[0]["ok"]
           and writes[0]["target"] == "out/report.txt",
           "audit_write", json.dumps(data["audit"]))
        ok(set(data["final"]) == {"out/report.txt"}, "final_files",
           json.dumps(data["final"]))
        proc = run([sys.executable, str(ROOT / "tools/nod3_agent.py"),
                    "replay", str(snap)])
        ok(proc.returncode == 0 and "identical" in proc.stdout,
           "replay_identical", proc.stdout + proc.stderr)

        # Hostile literal path outside root: compile-time refusal.
        hostile = tmp / "hostile_literal.n3"
        hostile.write_text(
            'intent agent, seed 42;\ncapabilities file_write "out";\n'
            'fn main() -> int { let r: map = '
            'try_write_text_atomic("../escape.txt", "x"); '
            'print(r["ok"], r["error"]); return 0; }\n')
        proc = run([sys.executable, str(ROOT / "tools/nod3.py"),
                    "check", "--no-cache", str(hostile)])
        ok(proc.returncode == 1 and "intent violation" in proc.stderr,
           "hostile_literal", proc.stderr)
        # Hostile dynamic path: runtime capability_denied, no file.
        wd2 = tmp / "wd2"
        (wd2 / "out").mkdir(parents=True)
        proc = variant(
            tmp, "hostile_dyn.n3",
            'intent agent, seed 42;\ncapabilities file_write "out";\n'
            'fn main() -> int { let a: list = args(); let r: map = '
            'try_write_text_atomic(a[0], "x"); '
            'print(r["ok"], r["error"]); return 0; }\n',
            args=("../escape.txt",), cwd=wd2)
        ok("false capability_denied" in proc.stdout
           and not (tmp / "escape.txt").exists()
           and not (wd2 / "escape.txt").exists(),
           "hostile_dynamic", proc.stdout + proc.stderr)

        # Ops budget: the example itself with ops 2000000 -> 1000.
        assert "ops 2000000" in src
        proc = variant(tmp, "ops_variant.n3",
                       src.replace("ops 2000000", "ops 1000"), cwd=wd2)
        ok(proc.returncode == 2
           and "budget_exceeded:ops" in proc.stderr,
           "budget_ops", proc.stdout + proc.stderr)
        # Time budget: sleep past the deadline, refused up front.
        proc = variant(
            tmp, "time_variant.n3",
            'intent agent, time_ms 50;\ncapabilities;\n'
            'fn main() -> int { sleep_ms(5000); return 0; }\n')
        ok(proc.returncode == 2
           and "budget_exceeded:time_ms" in proc.stderr,
           "budget_time", proc.stdout + proc.stderr)

        # Memory boundary: minimum memory_kb 256 does not cover an
        # 8 MiB pack array (outside the GC heap, docs/ml.md); the
        # pack's own caps are the defined bound instead.
        proc = variant(
            tmp, "memory_probe.n3",
            'import "std/ml.n3";\n'
            'intent agent, memory_kb 256, ops 1000000, '
            'time_ms 10000;\ncapabilities;\n'
            'fn main() -> int {\n'
            '    let a: int = ml_pattern(1024, 1024)["value"];\n'
            '    print("pack_sum", ml_sum(a)["value"]);\n'
            '    print("memory_used", memory_used());\n'
            '    return 0;\n}\n')
        m = re.search(r"memory_used (\d+)", proc.stdout)
        ok(proc.returncode == 0 and "pack_sum" in proc.stdout
           and m and int(m.group(1)) < 256 * 1024,
           "pack_outside_memory_kb", proc.stdout + proc.stderr)
        proc = variant(
            tmp, "pack_cap_probe.n3",
            'import "std/ml.n3";\n'
            'intent agent, memory_kb 256, ops 1000000, '
            'time_ms 10000;\ncapabilities;\n'
            'fn main() -> int {\n'
            '    let big = ml_pattern(4096, 4096);\n'
            '    print("too_large", big["ok"], big["error"]);\n'
            '    let a: int = ml_pattern(2048, 2048)["value"];\n'
            '    let b: int = ml_pattern(2048, 2048)["value"];\n'
            '    let c = ml_pattern(2048, 2048);\n'
            '    print("live_total", c["ok"], c["error"]);\n'
            '    return 0;\n}\n')
        ok(proc.returncode == 0
           and "too_large false array_too_large" in proc.stdout
           and "live_total false array_memory_budget" in proc.stdout,
           "pack_own_caps", proc.stdout + proc.stderr)
    print(f"numeric_agent integration: {PASS}/{PASS} PASS")


if __name__ == "__main__":
    main()
