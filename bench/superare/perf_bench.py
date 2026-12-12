#!/usr/bin/env python3
"""SUPERARE performance bench: NOD3 vs C vs Python vs Node, N from
argv for every program (no constant folding), median wall time
including process startup. Arms run round-robin so machine load
drift hits every arm alike. Programs: loop_argv (counting-loop
idiom), loop_checked_argv (same loop, idiom defeated by a third
statement: checked int64 path), fib_argv, lcg_argv (mul/mod int
loop), array_argv, sort_argv in this directory; C/Python/Node
equivalents are generated here. Python arms run fewer repetitions
(declared in the output) because they are ~100x slower.

    python bench/superare/perf_bench.py [--runs N]
        [--old-compiler DIR]   # DIR/nod3c + DIR/include: prima/dopo
"""
import argparse, os, shutil, statistics, subprocess, sys, tempfile, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
NOD3C = ROOT / "build_general" / "nod3c"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}

C_SRC = {
    "loop": '#include <stdio.h>\n#include <stdlib.h>\n'
            'int main(int argc,char**argv){long long n=atoll(argv[1]);'
            'long long t=0;for(long long i=1;i<=n;i++)t+=i;'
            'printf("%lld\\n",t);return 0;}\n',
    "fib": '#include <stdio.h>\n#include <stdlib.h>\n'
           'static long long fib(long long n){return n<=1?n:fib(n-1)+fib(n-2);}\n'
           'int main(int argc,char**argv){printf("%lld\\n",fib(atoll(argv[1])));return 0;}\n',
    "lcg": '#include <stdio.h>\n#include <stdlib.h>\n'
           'int main(int argc,char**argv){long long n=atoll(argv[1]);'
           'long long x=12345;for(long long i=0;i<n;i++)'
           'x=(x*1664525+1013904223)%2147483648LL;'
           'printf("%lld\\n",x);return 0;}\n',
}
PY_SRC = {
    "loop": "import sys\nn=int(sys.argv[1]);t=0\n"
            "for i in range(1,n+1):t+=i\nprint(t)\n",
    "fib": "import sys\ndef fib(n):\n    return n if n<=1 else fib(n-1)+fib(n-2)\n"
           "print(fib(int(sys.argv[1])))\n",
    "lcg": "import sys\nn=int(sys.argv[1]);x=12345\n"
           "for i in range(n):x=(x*1664525+1013904223)%2147483648\nprint(x)\n",
}
JS_SRC = {
    "loop": "let n=Number(process.argv[2]),t=0;"
            "for(let i=1;i<=n;i++)t+=i;console.log(t);\n",
    "fib": "function fib(n){return n<=1?n:fib(n-1)+fib(n-2);}"
           "console.log(fib(Number(process.argv[2])));\n",
    "lcg": "let n=Number(process.argv[2]),x=12345;"
           "for(let i=0;i<n;i++)x=(x*1664525+1013904223)%2147483648;"
           "console.log(x);\n",
}
CASES = [("loop_argv", "10000000"), ("loop_checked_argv", "10000000"),
         ("fib_argv", "25"), ("lcg_argv", "10000000"),
         ("array_argv", "100000"), ("sort_argv", "20000")]
ARGS = {"loop": "10000000", "fib": "25", "lcg": "10000000"}


def build_nod3(compiler, include, stem, tmp, tag):
    gen = tmp / f"{stem}_{tag}.c"
    subprocess.run([str(compiler), "--general", str(HERE / f"{stem}.n3"),
                    str(gen)], check=True, capture_output=True, env=ENV)
    exe = tmp / f"{stem}_{tag}"
    subprocess.run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                    "-Werror", f"-I{include}", str(gen),
                    "-o", str(exe), "-lm"], check=True)
    return exe


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", type=int, default=15)
    ap.add_argument("--old-compiler", type=Path, default=None,
                    help="directory with nod3c and include/ (prima arm)")
    ns = ap.parse_args()
    if not NOD3C.exists():
        subprocess.run(["make", "-s"], cwd=ROOT, check=True)
    arms = []
    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = Path(tmp_name)
        for stem, arg in CASES:
            exe = build_nod3(NOD3C, ROOT / "include", stem, tmp, "new")
            arms.append((f"nod3 {stem} {arg}", [str(exe), arg], ns.runs))
            if ns.old_compiler:
                old = build_nod3(ns.old_compiler / "nod3c",
                                 ns.old_compiler / "include",
                                 stem, tmp, "old")
                arms.append((f"old  {stem} {arg}", [str(old), arg],
                             ns.runs))
        for name, src in C_SRC.items():
            c = tmp / f"{name}.c"; c.write_text(src)
            exe = tmp / f"{name}_c"
            subprocess.run(["gcc", "-O2", str(c), "-o", str(exe)],
                           check=True)
            arms.append((f"C {name} {ARGS[name]}",
                         [str(exe), ARGS[name]], ns.runs))
        for name, src in PY_SRC.items():
            f = tmp / f"{name}.py"; f.write_text(src)
            arms.append((f"python {name} {ARGS[name]}",
                         [sys.executable, str(f), ARGS[name]],
                         min(ns.runs, 5)))
        node = shutil.which("node")
        if node:
            for name, src in JS_SRC.items():
                f = tmp / f"{name}.js"; f.write_text(src)
                arms.append((f"node {name} {ARGS[name]}",
                             [node, str(f), ARGS[name]],
                             min(ns.runs, 9)))
        else:
            print("node: not present, arm skipped (declared)")
        times = {name: [] for name, _, _ in arms}
        outs = {}
        for rnd in range(max(r for _, _, r in arms)):
            for name, cmd, runs in arms:
                if rnd >= runs:
                    continue
                start = time.perf_counter()
                r = subprocess.run(cmd, capture_output=True, text=True,
                                   env=ENV)
                times[name].append(time.perf_counter() - start)
                outs[name] = r.stdout.strip()
        for name, _, runs in arms:
            ts = times[name]
            med = statistics.median(ts) * 1000
            print(f"{name:28} median {med:9.2f}ms  "
                  f"min {min(ts)*1000:9.2f}ms  runs={runs}  "
                  f"out={outs[name]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
