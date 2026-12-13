#!/usr/bin/env python3
"""Gate for bench/migliora: hostile probes must all report OK and
the std differential must produce the expected semantic lines.

    python3 bench/migliora/test_migliora.py
"""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent


def main() -> int:
    failures = []
    probes = subprocess.run(
        [sys.executable, str(HERE / "hostile_probes.py")],
        capture_output=True, text=True, cwd=ROOT, timeout=600)
    print(probes.stdout, end="")
    if "VULN" in probes.stdout:
        failures.append("hostile probe reported VULN")
    if probes.returncode != 0:
        failures.append(f"hostile_probes rc={probes.returncode} "
                        f"{probes.stderr[:200]}")
    diff = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3.py"), "run",
         str(HERE / "differential.n3")],
        capture_output=True, text=True, cwd=ROOT, timeout=300)
    expected = [
        "words_mix=[a,b,c,d,e]",
        "ints=[12,-3,-4,5,-6,7,7]",
        "sort_desc=[5:b,5:d,2:a,2:c,1:e]",
        "count=5 sum=14 mean=2.8 min=1 max=5",
        "pad_empty_left=[x]",
        "glob_hostile=false",
        "glob_hostile2=true",
        "words_big=240000",
    ]
    for line in expected:
        if line not in diff.stdout:
            failures.append(f"differential missing {line!r}")
    if diff.returncode != 0:
        failures.append(f"differential rc={diff.returncode} "
                        f"{diff.stderr[:200]}")
    if failures:
        for failure in failures:
            print(f"FAIL {failure}")
        return 1
    print("test_migliora: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
