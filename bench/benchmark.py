#!/usr/bin/env python3
"""NOD3 General runtime benchmarks vs Python/Node/C (when available).

    python bench/benchmark.py

Reports median wall time. Numbers are machine-dependent; the point is
tracking NOD3 against itself across codegen changes.
"""
from __future__ import annotations

import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3 as runner  # noqa: E402


def bench(name: str, cmd: list[str], runs: int = 5) -> None:
    times, out = [], ""
    for _ in range(runs):
        start = time.perf_counter()
        result = subprocess.run(cmd, capture_output=True, text=True)
        times.append(time.perf_counter() - start)
        out = result.stdout.strip()
    print(f"{name:22} median {statistics.median(times):7.3f}s  out={out}")


def build_nod3(source: Path, tmp: Path) -> Path:
    generated = tmp / (source.stem + ".c")
    subprocess.run([str(runner.NOD3C), "--general", str(source), str(generated)],
                   check=True, capture_output=True)
    program = tmp / (source.stem + runner.EXE)
    cc = runner.find_cc()
    assert cc and runner.cc_compile(cc, generated, program) == 0
    return program


def main() -> int:
    if runner.ensure_compiler() != 0:
        return 2
    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = Path(tmp_name)
        fib = build_nod3(ROOT / "bench" / "fib.n3", tmp)
        loop = build_nod3(ROOT / "bench" / "loop.n3", tmp)
        closure_src = tmp / "closure.n3"
        closure_src.write_text(
            "fn apply(f: fn, n: int) -> int {\n"
            "    var a: int = 0; var i: int = 0;\n"
            "    while (i < n) { a = a + f(i); i = i + 1; }\n"
            "    return a;\n}\n"
            "fn main() -> int {\n"
            "    let f: fn = fn(x: int) -> int { return x + 1; };\n"
            "    print(apply(f, 10000000));\n    return 0;\n}\n",
            encoding="utf-8")
        closure = build_nod3(closure_src, tmp)
        bench("nod3 fib(25)", [str(fib)])
        bench("nod3 loop 10M", [str(loop)], runs=3)
        bench("nod3 closure 10M", [str(closure)], runs=3)
        bench("nod3c --check fib",
              [str(runner.NOD3C), "--check", str(ROOT / "bench" / "fib.n3")],
              runs=10)
        if shutil.which("python3"):
            bench("python fib(25)", ["python3", "-c",
                  "def f(n):\n return n if n<=1 else f(n-1)+f(n-2)\nprint(f(25))"], runs=3)
        if shutil.which("node"):
            bench("node loop 10M", ["node", "-e",
                  "let t=0;for(let i=1;i<=10000000;i++)t+=i;console.log(t)"], runs=3)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
