#!/usr/bin/env python3
"""Injected common-LLM-error repair cases (SUPERARE blocco 2).

Each broken program is fed to tools/nod3_agent.py repair; the
mechanical repair loop must reach --check pass with zero human edits.
Hint-only errors must be reported, not guessed.
"""
import json, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CASES = {
    "sort_alias": 'fn main() -> int { let a: list = sort(list(3, 1, 2)); print(a[0]); return 0; }\n',
    "append_alias": 'fn main() -> int { let a: list = list(1); append(a, 2); print(len(a)); return 0; }\n',
    "length_alias": 'fn main() -> int { print(length("abcd")); return 0; }\n',
    "null_token": 'fn main() -> int { let x: any = null; print(x == nil); return 0; }\n',
    "missing_semicolon": 'fn main() -> int { let x: int = 1\n print(x); return 0; }\n',
    "immutable_let": 'fn main() -> int { let x: int = 1; x = x + 1; print(x); return 0; }\n',
    "list_literal_hint": 'fn main() -> int { let a: list = [1, 2]; print(len(a)); return 0; }\n',
    "for_hint": 'fn main() -> int { for (i in range(0, 3)) { print(i); } return 0; }\n',
}
EXPECT_PASS = {"sort_alias", "append_alias", "length_alias", "null_token",
               "missing_semicolon", "immutable_let"}

def main():
    results = {}
    with tempfile.TemporaryDirectory() as tmp:
        for name, src in CASES.items():
            broken = Path(tmp) / f"{name}.n3"
            fixed = Path(tmp) / f"{name}.fixed.n3"
            broken.write_text(src)
            proc = subprocess.run(
                [sys.executable, str(ROOT / "tools/nod3_agent.py"), "repair",
                 str(broken), "--out", str(fixed)],
                capture_output=True, text=True, timeout=120)
            try:
                report = json.loads(proc.stdout.strip().splitlines()[-1])
            except Exception:
                report = {"repair": "unparseable", "stdout": proc.stdout}
            results[name] = {"exit": proc.returncode, **report}
            print(name, proc.returncode, report.get("repair"),
                  "rounds", report.get("rounds"))
    ok = all((results[n]["exit"] == 0) == (n in EXPECT_PASS) for n in CASES)
    print("PASS" if ok else "FAIL", f"{sum(results[n]['exit']==0 for n in CASES)}/{len(CASES)} mechanically repaired")
    return 0 if ok else 1

if __name__ == "__main__":
    raise SystemExit(main())
