#!/usr/bin/env python3
"""Emit pruning: unreachable definitions discarded, semantics kept.

Dead bodies are still validated (--check strict), reachable
function values / lambdas / thread workers stay, pack defines
follow reachable code only. Also covers the MSVC stdout fix:
cl prints the generated C name, _replay_cc_output drops it on
success and never writes compiler chatter to stdout, and a
build -o dest gets dest.c beside it (provenance by name).
"""
import importlib.util
import io
import subprocess
import sys
import tempfile
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FAIL = []


def check(name, ok, detail=""):
    print(f"[{'PASS' if ok else 'FAIL'}] {name}" +
          (f" -- {detail}" if detail else ""))
    if not ok:
        FAIL.append(name)


def gen(src: str, tmp: Path) -> tuple[int, str, str]:
    prog = tmp / "prog.n3"
    prog.write_text(src)
    out = tmp / "prog.c"
    proc = subprocess.run(
        [str(ROOT / "build_general" / "nod3c"), "--general",
         str(prog), str(out)], capture_output=True, text=True,
        env={"NOD3_HOME": str(ROOT), "PATH": "/usr/bin:/bin"})
    return proc.returncode, out.read_text() if out.exists() else "", \
        proc.stdout + proc.stderr


def main() -> int:
    # Ensure compiler exists / is current.
    subprocess.run([sys.executable, str(ROOT / "tools/nod3.py"),
                    "check", "examples/app/ledger.n3"],
                   cwd=ROOT, capture_output=True, timeout=300)
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        rc, c, log = gen(
            'import "std/text.n3";\n'
            'fn dead_fn(x) { return upper(x); }\n'
            'fn alive(x) { return x + 1; }\n'
            'fn main() { print(alive(41)); }\n', tmp)
        check("dead definition pruned", rc == 0
              and "n3g_fn_dead_fn" not in c
              and "n3g_fn_upper" not in c, log[-200:])
        check("alive definition kept", "n3g_fn_alive" in c
              and "n3g_fn_main" in c)
        # Dead body still validated: type error in dead fn fails.
        rc, c, log = gen(
            'fn dead_fn(x: int) -> int { return "nope"; }\n'
            'fn main() { print(1); }\n', tmp)
        check("dead body still validated", rc != 0, log[-200:])
        # Function value + lambda reachable through dispatch.
        rc, c, log = gen(
            'fn inc(x) { return x + 1; }\n'
            'fn main() { let f = inc; let g = fn(x) { return f(x) * 2; };'
            ' print(g(20)); }\n', tmp)
        check("fn value and lambda kept", rc == 0
              and "n3g_fn_inc" in c and "__lambda_" in c, log[-200:])
        # Pack define follows reachable code only.
        rc, c, log = gen(
            'fn dead_fn() { return try_sqlite_open("x.db"); }\n'
            'fn main() { print(1); }\n', tmp)
        check("dead pack not defined", rc == 0
              and "NOD3_PACK_SQLITE" not in c, log[-200:])
        # Worker-only pack user: lambda reachable only via
        # thread dispatch must still get its pack define.
        rc, c, log = gen(
            'capabilities thread;\n'
            'fn main() { let f: fn = fn(x) {'
            ' return try_sqlite_available(); };'
            ' let s: map = try_thread_spawn(f, 1); print(s["ok"]); }\n',
            tmp)
        check("worker-only pack define kept", rc == 0
              and "NOD3_PACK_SQLITE" in c
              and "NOD3_PACK_THREAD" in c, log[-200:])
        # Ledger shrinks materially, output hash unchanged is
        # covered by app_ledger_integration / try60.
        out = tmp / "ledger.c"
        proc = subprocess.run(
            [str(ROOT / "build_general" / "nod3c"), "--general",
             "examples/app/ledger.n3", str(out)], cwd=ROOT,
            capture_output=True, text=True, timeout=300)
        size = out.stat().st_size if out.exists() else 0
        check("ledger C pruned under 600KB", proc.returncode == 0
              and 0 < size < 600_000, f"{size} bytes")
        # -o dest gets dest.c beside it; opt1 run stdout clean.
        dest = tmp / "ledger-opt1"
        proc = subprocess.run(
            [sys.executable, str(ROOT / "tools/nod3.py"), "build",
             "--no-cache", "--opt1",
             str(ROOT / "bench/debolezze/workloads/fib.n3"),
             "-o", str(dest)], capture_output=True, text=True,
            timeout=300)
        check("build -o copies C beside exe",
              proc.returncode == 0
              and dest.with_suffix(".c").exists()
              and ".c" not in proc.stdout, proc.stdout[-200:])
    # MSVC stdout replay unit: generated name dropped, warnings
    # go to stderr, stdout stays program-only.
    spec = importlib.util.spec_from_file_location(
        "nod3_runner", ROOT / "tools/nod3.py")
    runner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(runner)
    out_buf, err_buf = io.StringIO(), io.StringIO()
    with redirect_stdout(out_buf), redirect_stderr(err_buf):
        runner._replay_cc_output(
            "fib-0123456789abcdef.c\nwarning C4996: deprecated\n",
            "", Path("build_general/.cache/fib-0123456789abcdef.c"),
            True)
    check("cl C-name dropped from stdout",
          out_buf.getvalue() == ""
          and "fib-" not in err_buf.getvalue()
          and "C4996" in err_buf.getvalue(),
          repr((out_buf.getvalue(), err_buf.getvalue())))
    print(f"pruning emit: {len(FAIL)} failure(s)")
    return 1 if FAIL else 0


if __name__ == "__main__":
    raise SystemExit(main())
