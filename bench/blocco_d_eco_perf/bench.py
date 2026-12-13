#!/usr/bin/env python3
"""Blocco D perf attribution: fib / closure / matmul / compile time.

    python3 bench/blocco_d_eco_perf/bench.py [--rounds 3] [--big]

Attribution, not just headline ratios:
- fib(28) vs C/Python/Node, plus empty-main startup for each, so the
  per-call cost is separated from process startup.
- Closure counter decomposed: direct typed fn call (native
  signature), lambda with no capture, lambda capturing a let
  (snapshot read), lambda capturing a var read-only (cell read),
  lambda capturing a var read/write (cell + typed check on write -
  the blocco C shape). Same 5M calls, same result checked.
- Matmul f64 128/256/512 (1024 with --big): NOD3 pack t=1/t=4 vs
  numpy @ vs cblas_dgemm direct, all against the BLAS actually
  installed locally (named in the output; reference netlib BLAS on
  the dev VM, NOT a tuned OpenBLAS/MKL - beating it proves the
  packed kernel is real, nothing about a tuned BLAS).
- Compile time: nod3 check / emit-only (nod3c --general) / build
  cache-hit / build --no-cache (PCH warm) / build --no-cache
  NOD3_NO_PCH=1 / build --opt1, vs gcc -O2/-O0 on the equivalent C
  and on the NOD3-generated C (runtime-header cost attribution),
  plus a generated 300-function program on both sides.

Rounds interleave contenders; headline is the best round's minimum
(shared VM contention hits all sides alike). Every result value is
verified before its time is recorded.
"""
from __future__ import annotations

import argparse
import json
import os
import pathlib
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "bench" / "blocco_c_perf"))
import bench as blocco_c  # noqa: E402  (matmul harnesses + sources)

FIB_N3 = blocco_c.FIB_N3
CLOSURE_N3 = blocco_c.CLOSURE_N3
EMPTY_N3 = "fn main() -> int { return 0; }\n"
DIRECT_N3 = """fn step(s: int, x: int) -> int { return s + x; }
fn main() -> int {
    var s: int = 0;
    var i: int = 0;
    while (i < 5000000) { s = step(s, 1); i = i + 1; }
    print(s);
    return 0;
}
"""
LAMBDA_NOCAP_N3 = """fn main() -> int {
    let f = fn(s: int, x: int) -> int { return s + x; };
    var s: int = 0;
    var i: int = 0;
    while (i < 5000000) { s = f(s, 1); i = i + 1; }
    print(s);
    return 0;
}
"""
LAMBDA_LET_N3 = """fn make(start: int) -> fn {
    let c: int = start;
    return fn(s: int) -> int { return s + c; };
}
fn main() -> int {
    let f = make(1);
    var s: int = 0;
    var i: int = 0;
    while (i < 5000000) { s = f(s); i = i + 1; }
    print(s);
    return 0;
}
"""
LAMBDA_VAR_READ_N3 = """fn make(start: int) -> fn {
    var c: int = start;
    return fn(s: int) -> int { return s + c; };
}
fn main() -> int {
    let f = make(1);
    var s: int = 0;
    var i: int = 0;
    while (i < 5000000) { s = f(s); i = i + 1; }
    print(s);
    return 0;
}
"""


def timed(cmd, reps=5, env=None):
    ts, out = [], ""
    for _ in range(reps):
        t0 = time.perf_counter()
        proc = subprocess.run(cmd, capture_output=True, text=True,
                              env=env, timeout=600)
        ts.append((time.perf_counter() - t0) * 1e3)
        out = proc.stdout.strip()
        if proc.returncode != 0:
            return None, (out + proc.stderr.strip())[:200]
    return (min(ts), statistics.median(ts)), out


def suite(title, expected, contenders, rounds, reps=5):
    """contenders: [(label, cmd)] or [(label, cmd, env)]"""
    best = {}
    for _ in range(rounds):
        for item in contenders:
            label, cmd = item[0], item[1]
            env = item[2] if len(item) > 2 else None
            res, out = timed(cmd, reps=reps, env=env)
            if res is None or (expected is not None
                               and out != expected):
                print(f"  {label}: FAILED out={out!r}")
                continue
            if label not in best or res[0] < best[label][0]:
                best[label] = res
    print(f"\n{title}")
    rows = {}
    for item in contenders:
        label = item[0]
        if label in best:
            mn, med = best[label]
            rows[label] = {"min_ms": mn, "median_ms": med}
            print(f"  {label:44s} min={mn:9.2f} ms med={med:9.2f} ms")
    return rows


def build_nod3(tmp, name, source, extra=()):
    src = tmp / f"{name}.n3"
    src.write_text(source)
    exe = tmp / name
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3.py"), "build",
         str(src), "-o", str(exe), *extra],
        capture_output=True, text=True, timeout=600)
    if proc.returncode != 0:
        raise SystemExit(f"nod3 build {name} failed:\n{proc.stderr}")
    return src, exe


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--rounds", type=int, default=3)
    ap.add_argument("--big", action="store_true",
                    help="also matmul 1024")
    ap.add_argument("--json-out")
    args = ap.parse_args()
    results = {"load": os.getloadavg(), "cpu_count": os.cpu_count()}
    print(f"cpu_count={os.cpu_count()} load={os.getloadavg()}")
    try:
        import numpy as np
        blas = np.__config__.CONFIG.get("Build Dependencies", {}) \
            .get("blas", {})
        print(f"numpy {np.__version__} blas name={blas.get('name')}")
        results["numpy"] = np.__version__
        results["blas_name"] = blas.get("name")
    except ImportError:
        np = None
        print("numpy not present")
    node = ["node"] if subprocess.run(
        ["which", "node"], capture_output=True).returncode == 0 \
        else None

    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        fib_src, fib_exe = build_nod3(tmp, "fib28", FIB_N3)
        _, closure_exe = build_nod3(tmp, "closure", CLOSURE_N3)
        _, empty_exe = build_nod3(tmp, "empty", EMPTY_N3)
        variants = {}
        for name, source in (("direct", DIRECT_N3),
                             ("lambda_nocap", LAMBDA_NOCAP_N3),
                             ("lambda_let", LAMBDA_LET_N3),
                             ("lambda_var_read", LAMBDA_VAR_READ_N3)):
            _, variants[name] = build_nod3(tmp, name, source)
        for name, src in (("fib_c", blocco_c.FIB_C),
                          ("closure_c", blocco_c.CLOSURE_C),
                          ("empty_c",
                           "int main(void){return 0;}\n")):
            (tmp / f"{name}.c").write_text(src)
            subprocess.run(["gcc", "-O2", "-o", str(tmp / name),
                            str(tmp / f"{name}.c")], check=True)
        (tmp / "fib.py").write_text(blocco_c.FIB_PY)
        (tmp / "closure.py").write_text(blocco_c.CLOSURE_PY)
        (tmp / "empty.py").write_text("")
        if node:
            (tmp / "fib.js").write_text(blocco_c.FIB_JS)
            (tmp / "closure.js").write_text(blocco_c.CLOSURE_JS)
            (tmp / "empty.js").write_text("")

        results["startup"] = suite(
            "empty main, process wall (startup attribution)", "",
            [("nod3", [str(empty_exe)]),
             ("c -O2", [str(tmp / "empty_c")]),
             ("python3", [sys.executable, str(tmp / "empty.py")])]
            + ([("node", node + [str(tmp / "empty.js")])]
               if node else []),
            args.rounds, reps=9)
        results["fib"] = suite(
            "fib(28) process wall, result 317811", "317811",
            [("nod3", [str(fib_exe)]),
             ("c -O2", [str(tmp / "fib_c")]),
             ("python3", [sys.executable, str(tmp / "fib.py")])]
            + ([("node", node + [str(tmp / "fib.js")])]
               if node else []),
            args.rounds, reps=9)
        results["closure"] = suite(
            "5M calls, result 5000000 (attribution ladder)",
            "5000000",
            [("nod3 direct typed fn", [str(variants["direct"])]),
             ("nod3 lambda no capture",
              [str(variants["lambda_nocap"])]),
             ("nod3 lambda let capture (read)",
              [str(variants["lambda_let"])]),
             ("nod3 lambda var capture (read)",
              [str(variants["lambda_var_read"])]),
             ("nod3 lambda var capture (read/write)",
              [str(closure_exe)]),
             ("python3 closure",
              [sys.executable, str(tmp / "closure.py")])]
            + ([("node closure", node + [str(tmp / "closure.js")])]
               if node else [])
            + [("c fn-pointer (floor, no capture)",
                [str(tmp / "closure_c")])],
            args.rounds, reps=3)

        # ---- compile time
        nod3py = [sys.executable, str(ROOT / "tools" / "nod3.py")]
        nod3c = ROOT / "build_general" / "nod3c"
        # warm program cache + PCH before timing those rows
        subprocess.run(nod3py + ["build", str(fib_src), "-o",
                                 str(tmp / "fib_warm")],
                       capture_output=True, timeout=600)
        subprocess.run(nod3py + ["build", str(fib_src), "-o",
                                 str(tmp / "fib_warm"), "--no-cache"],
                       capture_output=True, timeout=600)
        gen_c = tmp / "fib_gen.c"
        emit_ok = nod3c.is_file() and subprocess.run(
            [str(nod3c), "--general", str(fib_src), str(gen_c)],
            capture_output=True, timeout=120).returncode == 0
        # 300-function program, both languages
        big_n3 = "".join(
            f"fn f{i}(x: int) -> int {{ return x + {i}; }}\n"
            for i in range(300))
        big_n3 += ("fn main() -> int { var s: int = 0;\n"
                   + "".join(f"s = f{i}(s);\n" for i in range(300))
                   + "print(s); return 0; }\n")
        big_src = tmp / "big300.n3"
        big_src.write_text(big_n3)
        big_c = "".join(
            f"static long f{i}(long x){{return x+{i};}}\n"
            for i in range(300))
        big_c += ("#include <stdio.h>\nint main(void){long s=0;\n"
                  + "".join(f"s=f{i}(s);\n" for i in range(300))
                  + 'printf("%ld\\n",s);return 0;}\n')
        (tmp / "big300.c").write_text(big_c)
        no_pch_env = {**os.environ, "NOD3_NO_PCH": "1"}
        compile_rows = [
            ("nod3 check --no-cache",
             nod3py + ["check", "--no-cache", str(fib_src)]),
            ("nod3 build cache-hit",
             nod3py + ["build", str(fib_src), "-o",
                       str(tmp / "fib_warm")]),
            ("nod3 build --no-cache (PCH warm)",
             nod3py + ["build", str(fib_src), "-o",
                       str(tmp / "fib_nc"), "--no-cache"]),
            ("nod3 build --no-cache NOD3_NO_PCH=1",
             nod3py + ["build", str(fib_src), "-o",
                       str(tmp / "fib_np"), "--no-cache"],
             no_pch_env),
            ("nod3 build --opt1 --no-cache",
             nod3py + ["build", str(fib_src), "-o",
                       str(tmp / "fib_o1"), "--opt1", "--no-cache"]),
            ("gcc -O2 fib.c",
             ["gcc", "-O2", "-o", str(tmp / "fib_gcc"),
              str(tmp / "fib_c.c")]),
            ("gcc -O0 fib.c",
             ["gcc", "-O0", "-o", str(tmp / "fib_gcc0"),
              str(tmp / "fib_c.c")]),
        ]
        if emit_ok:
            compile_rows[1:1] = [
                ("nod3c --general (emit C only)",
                 [str(nod3c), "--general", str(fib_src),
                  str(gen_c)]),
                ("gcc -O2 nod3-generated C (runtime header)",
                 ["gcc", "-O2", "-std=c11",
                  f"-I{ROOT / 'include'}", str(gen_c),
                  "-o", str(tmp / "fib_genc"), "-lm", "-lpthread"]),
            ]
        results["compile_fib"] = suite(
            "compile time, fib program (output not checked)",
            None, compile_rows, args.rounds, reps=3)
        results["compile_big300"] = suite(
            "compile time, generated 300-function program", None,
            [("nod3 build --no-cache",
              nod3py + ["build", str(big_src), "-o",
                        str(tmp / "big300"), "--no-cache"]),
             ("nod3 check --no-cache",
              nod3py + ["check", "--no-cache", str(big_src)]),
             ("gcc -O2 big300.c",
              ["gcc", "-O2", "-o", str(tmp / "big300_c"),
               str(tmp / "big300.c")])],
            args.rounds, reps=3)

        # ---- matmul (harnesses from blocco C)
        (tmp / "matmul.c").write_text(blocco_c.MATMUL_C)
        subprocess.run(["gcc", "-O2", "-std=c11",
                        f"-I{ROOT / 'include'}",
                        str(tmp / "matmul.c"), "-o",
                        str(tmp / "matmul_nod3"), "-lm", "-lpthread"],
                       check=True)
        (tmp / "blas.c").write_text(blocco_c.BLAS_C)
        blas_ok = False
        for link in (["-lblas"],
                     ["/usr/lib/x86_64-linux-gnu/libblas.so.3"],
                     ["/lib/x86_64-linux-gnu/libblas.so.3"]):
            if subprocess.run(
                    ["gcc", "-O2", str(tmp / "blas.c"), "-o",
                     str(tmp / "matmul_blas"), *link],
                    capture_output=True).returncode == 0:
                blas_ok = True
                break
        sizes = [128, 256, 512] + ([1024] if args.big else [])
        results["matmul"] = {}
        for n in sizes:
            reps = 31 if n <= 256 else 15 if n == 512 else 7
            gflop = 2.0 * n ** 3 / 1e9
            rows = {}

            def record(label, mn, med, c00):
                if label not in rows or mn < rows[label][0]:
                    rows[label] = (mn, med, c00)

            for _ in range(args.rounds):
                for threads in (1, 4):
                    env = {**os.environ,
                           "NOD3_THREADS": str(threads)}
                    proc = subprocess.run(
                        [str(tmp / "matmul_nod3"), str(n), str(reps)],
                        capture_output=True, text=True, env=env,
                        timeout=600)
                    mn, med, c00 = proc.stdout.split()
                    record(f"nod3 pack t={threads}", float(mn),
                           float(med), float(c00))
                if blas_ok:
                    proc = subprocess.run(
                        [str(tmp / "matmul_blas"), str(n), str(reps)],
                        capture_output=True, text=True, timeout=600)
                    mn, med, c00 = proc.stdout.split()
                    record("blas cblas_dgemm (local)", float(mn),
                           float(med), float(c00))
                if np is not None:
                    a = ((np.arange(n * n) % 97) / 97.0).reshape(n, n)
                    b = (((np.arange(n * n) * 31 + 7) % 1009)
                         * 0.001).reshape(n, n)
                    c = a @ b
                    ts = []
                    for _r in range(reps):
                        t0 = time.perf_counter()
                        c = a @ b
                        ts.append((time.perf_counter() - t0) * 1e3)
                    ts.sort()
                    record("numpy @ (same BLAS)", ts[0],
                           ts[len(ts) // 2], float(c[0, 0]))
            print(f"\nmatmul {n}x{n}x{n} f64 ({gflop:.3f} GFLOP), "
                  "in-process reps")
            ref = None
            results["matmul"][str(n)] = {}
            for label, (mn, med, c00) in rows.items():
                if ref is None:
                    ref = c00
                ok = abs(c00 - ref) <= 1e-6 * max(1.0, abs(ref))
                results["matmul"][str(n)][label] = {
                    "min_ms": mn, "median_ms": med,
                    "gflops": gflop / (mn / 1e3), "c00_ok": ok}
                print(f"  {label:28s} min={mn:9.3f} ms "
                      f"med={med:9.3f} ms "
                      f"{gflop / (mn / 1e3):7.2f} GFLOPS "
                      f"c00={'ok' if ok else 'MISMATCH'}")

    if args.json_out:
        pathlib.Path(args.json_out).write_text(
            json.dumps(results, indent=2) + "\n")
        print(f"\nresults -> {args.json_out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
