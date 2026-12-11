#!/usr/bin/env python3
"""M7 scale gate: a generated program beyond the pre-M7 ceilings
(128 functions / 16000 tokens) must check, build and run correctly.
Deterministic; expected sum computed independently in Python."""
import pathlib, subprocess, sys, tempfile
ROOT = pathlib.Path(__file__).resolve().parent.parent
N = 800
lines = [f"fn f{i}(x: int) -> int {{ let a: int = x + {i}; return a * 2 - {i}; }}"
         for i in range(N)]
lines.append("fn main() -> int { var s: int = 0;")
lines += [f"s = s + f{i}(1);" for i in range(N)]
lines.append("print(s); return 0; }")
expected = str(sum(2 + i for i in range(N)))
with tempfile.TemporaryDirectory() as td:
    src = pathlib.Path(td) / "big.n3"
    src.write_text("\n".join(lines))
    out = subprocess.run([sys.executable, str(ROOT / "tools/nod3.py"), "run", str(src)],
                         capture_output=True, text=True, cwd=ROOT, timeout=300)
    got = out.stdout.strip().splitlines()[-1] if out.stdout.strip() else ""
    if out.returncode != 0 or got != expected:
        print(f"[FAIL] large program: exit={out.returncode} got={got!r} expected={expected}")
        print(out.stdout[-2000:], out.stderr[-2000:])
        sys.exit(1)
print(f"[PASS] large program: {N + 1} functions, sum={expected}")
