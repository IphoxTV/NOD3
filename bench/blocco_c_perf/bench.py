#!/usr/bin/env python3
"""Blocco C perf A/B: fib / closure / matmul, interleaved.

    python3 bench/blocco_c_perf/bench.py [--rounds 3]

Contenders, same algorithm and same result checked every run:
- fib(28): NOD3 exe vs C -O2 vs Python vs Node. Process wall time,
  startup included (declared: it favours nobody at this size for
  NOD3/C, it is most of Python/Node's number only if fib were
  small - fib(28) is ~600k calls, so compute dominates).
- closure counter, 5M calls through a captured mutable variable:
  NOD3 vs Python closure vs Node closure vs a C function pointer.
  The C number is a floor, NOT a fair closure comparison (no
  capture, no boxed values, no arity/type checks); it is printed
  to size the gap, labelled as such.
- matmul 512^3 and 1024^3 f64: NOD3 array pack (t=1 and t=4 via
  NOD3_THREADS) vs the locally available BLAS called directly
  (cblas_dgemm, -lblas: the system reference/netlib BLAS here,
  single-threaded - NOT a tuned OpenBLAS/MKL) vs numpy @ (same
  BLAS through numpy). In-process reps, min+median; c[0][0]
  cross-checked between contenders (FMA vs mul+add may differ in
  last ulps, so tolerance, not bit equality).

Rounds interleave contenders back to back so VM contention hits
all sides alike; the reported number is the best round's min.
"""
from __future__ import annotations

import argparse
import os
import pathlib
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]

FIB_N3 = """fn fib(n: int) -> int {
    if (n <= 1) { return n; }
    return fib(n - 1) + fib(n - 2);
}
fn main() -> int { print(fib(28)); return 0; }
"""
CLOSURE_N3 = """fn make_counter(start: int) -> fn {
    var c: int = start;
    return fn(step: int) -> int { c = c + step; return c; };
}
fn main() -> int {
    let f = make_counter(0);
    var s: int = 0;
    var i: int = 0;
    while (i < 5000000) { s = f(1); i = i + 1; }
    print(s);
    return 0;
}
"""
FIB_C = """#include <stdio.h>
static long fib(long n){return n<=1?n:fib(n-1)+fib(n-2);}
int main(void){printf("%ld\\n",fib(28));return 0;}
"""
CLOSURE_C = """#include <stdio.h>
static long counter;
static long (*volatile fp)(long);
static long step(long s){counter+=s;return counter;}
int main(void){fp=step;long s=0;
  for(long i=0;i<5000000;i++)s=fp(1);
  printf("%ld\\n",s);return 0;}
"""
FIB_PY = """def fib(n):
    return n if n <= 1 else fib(n - 1) + fib(n - 2)
print(fib(28))
"""
CLOSURE_PY = """def make(start):
    c = [start]
    def f(step):
        c[0] += step
        return c[0]
    return f
f = make(0)
s = 0
for _ in range(5000000):
    s = f(1)
print(s)
"""
FIB_JS = """function fib(n){return n<=1?n:fib(n-1)+fib(n-2);}
console.log(fib(28));
"""
CLOSURE_JS = """function make(start){let c=start;return (step)=>{c+=step;return c;};}
const f=make(0);let s=0;
for(let i=0;i<5000000;i++)s=f(1);
console.log(s);
"""

MATMUL_C = r"""
#define NOD3_PACK_ARRAY 1
#include "nod3_general_runtime.h"
#include <time.h>
static double now_ms(void){
    struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1e3+t.tv_nsec/1e6;
}
static N3GValue mg(N3GValue m,const char* k){
    for(size_t i=0;i<m.as.map->len;++i)
        if(!strcmp(m.as.map->keys[i],k))return m.as.map->values[i];
    return n3g_nil();
}
static int unwrap(N3GValue r){
    if(!mg(r,"ok").as.boolean){
        fprintf(stderr,"err %s\n",mg(r,"error").as.str);exit(1);
    }
    return (int)mg(r,"value").as.number;
}
static int cmpd(const void* x,const void* y){
    double a=*(const double*)x,b=*(const double*)y;
    return a<b?-1:a>b;
}
int main(int argc,char** argv){(void)argc;
    int n=atoi(argv[1]);int reps=atoi(argv[2]);
    int a=unwrap(n3g_try_arr_create(n3g_num(n),n3g_num(n),
                                    n3g_str("pattern")));
    int b=unwrap(n3g_try_arr_create(n3g_num(n),n3g_num(n),
                                    n3g_str("seq:31:7:1009")));
    int bs=unwrap(n3g_try_arr_op("scale",n3g_num(b),n3g_nil(),
                                 n3g_num(0.001)));
    n3g_try_arr_close(n3g_num(b));b=bs;
    int c=unwrap(n3g_try_arr_op("matmul",n3g_num(a),n3g_num(b),
                                n3g_num(0)));
    double* ts=(double*)malloc(reps*sizeof(double));
    for(int r=0;r<reps;++r){
        n3g_try_arr_close(n3g_num(c));
        double t0=now_ms();
        c=unwrap(n3g_try_arr_op("matmul",n3g_num(a),n3g_num(b),
                                n3g_num(0)));
        ts[r]=now_ms()-t0;
    }
    qsort(ts,reps,sizeof(double),cmpd);
    N3GArr* cc=n3g_arr_slot(n3g_num(c));
    printf("%.3f %.3f %.17g\n",ts[0],ts[reps/2],cc->data[0]);
    return 0;
}
"""

BLAS_C = r"""
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
extern void cblas_dgemm(int,int,int,int,int,int,double,
    const double*,int,const double*,int,double,double*,int);
static double now_ms(void){
    struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1e3+t.tv_nsec/1e6;
}
static int cmpd(const void* x,const void* y){
    double a=*(const double*)x,b=*(const double*)y;
    return a<b?-1:a>b;
}
int main(int argc,char** argv){(void)argc;
    int n=atoi(argv[1]);int reps=atoi(argv[2]);
    double* a=malloc((size_t)n*n*8);
    double* b=malloc((size_t)n*n*8);
    double* c=malloc((size_t)n*n*8);
    /* Same data as the NOD3 harness: a[i]=(i%97)/97 (pattern),
       b[i]=((i*31+7)%1009)*0.001. Row-major C = A*B via
       cblas RowMajor(101) NoTrans(111). */
    for(long i=0;i<(long)n*n;++i)a[i]=(i%97)/97.0;
    for(long i=0;i<(long)n*n;++i)b[i]=((i*31+7)%1009)*0.001;
    cblas_dgemm(101,111,111,n,n,n,1.0,a,n,b,n,0.0,c,n);
    double* ts=malloc(reps*sizeof(double));
    for(int r=0;r<reps;++r){
        double t0=now_ms();
        cblas_dgemm(101,111,111,n,n,n,1.0,a,n,b,n,0.0,c,n);
        ts[r]=now_ms()-t0;
    }
    qsort(ts,reps,sizeof(double),cmpd);
    printf("%.3f %.3f %.17g\n",ts[0],ts[reps/2],c[0]);
    return 0;
}
"""


def timed(cmd, reps=7, env=None):
    ts = []
    out = ""
    for _ in range(reps):
        t0 = time.perf_counter()
        proc = subprocess.run(cmd, capture_output=True, text=True,
                              env=env, timeout=300)
        ts.append((time.perf_counter() - t0) * 1e3)
        out = proc.stdout.strip()
        if proc.returncode != 0:
            return None, proc.stderr.strip()[:200]
    return (min(ts), statistics.median(ts)), out


def build_nod3(tmp: pathlib.Path, name: str, source: str) -> pathlib.Path:
    src = tmp / f"{name}.n3"
    src.write_text(source)
    exe = tmp / name
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3.py"), "build",
         str(src), "-o", str(exe)],
        capture_output=True, text=True, timeout=600)
    if proc.returncode != 0:
        raise SystemExit(f"nod3 build {name} failed:\n{proc.stderr}")
    return exe


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--rounds", type=int, default=3)
    args = ap.parse_args()
    print(f"cpu_count={os.cpu_count()} load={os.getloadavg()}")
    try:
        import numpy as np
        blas = np.__config__.CONFIG.get("Build Dependencies", {}) \
            .get("blas", {})
        print(f"numpy {np.__version__} blas name={blas.get('name')} "
              f"(system reference BLAS unless a tuned one is "
              f"installed)")
    except ImportError:
        np = None
        print("numpy not present")

    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        fib_nod3 = build_nod3(tmp, "fib28", FIB_N3)
        closure_nod3 = build_nod3(tmp, "closure", CLOSURE_N3)
        for name, src in (("fib_c", FIB_C), ("closure_c", CLOSURE_C)):
            (tmp / f"{name}.c").write_text(src)
            subprocess.run(["gcc", "-O2", "-o", str(tmp / name),
                            str(tmp / f"{name}.c")], check=True)
        (tmp / "fib.py").write_text(FIB_PY)
        (tmp / "closure.py").write_text(CLOSURE_PY)
        (tmp / "fib.js").write_text(FIB_JS)
        (tmp / "closure.js").write_text(CLOSURE_JS)
        (tmp / "matmul.c").write_text(MATMUL_C)
        subprocess.run(["gcc", "-O2", "-std=c11",
                        f"-I{ROOT / 'include'}",
                        str(tmp / "matmul.c"), "-o",
                        str(tmp / "matmul_nod3"), "-lm", "-lpthread"],
                       check=True)
        (tmp / "blas.c").write_text(BLAS_C)
        blas_ok = False
        # -lblas needs the -dev symlink; fall back to linking the
        # versioned soname directly (same library numpy uses).
        for link in (["-lblas"],
                     ["/usr/lib/x86_64-linux-gnu/libblas.so.3"],
                     ["/lib/x86_64-linux-gnu/libblas.so.3"]):
            if subprocess.run(
                    ["gcc", "-O2", str(tmp / "blas.c"), "-o",
                     str(tmp / "matmul_blas"), *link],
                    capture_output=True, text=True).returncode == 0:
                blas_ok = True
                print(f"direct BLAS harness: built ({link[0]})")
                break
        if not blas_ok:
            print("direct BLAS harness: no local BLAS to link")

        node = ["node"] if subprocess.run(
            ["which", "node"], capture_output=True).returncode == 0 \
            else None
        suites = [
            ("fib(28) process wall, startup incl.", "317811", [
                ("nod3", [str(fib_nod3)]),
                ("c -O2", [str(tmp / "fib_c")]),
                ("python3", [sys.executable, str(tmp / "fib.py")]),
            ] + ([("node", node + [str(tmp / "fib.js")])]
                 if node else [])),
            ("closure counter 5M calls, process wall", "5000000", [
                ("nod3", [str(closure_nod3)]),
                ("python3 closure",
                 [sys.executable, str(tmp / "closure.py")]),
            ] + ([("node closure", node + [str(tmp / "closure.js")])]
                 if node else []) + [
                ("c fn-pointer (floor, no capture)",
                 [str(tmp / "closure_c")]),
            ]),
        ]
        for title, expected, contenders in suites:
            best: dict[str, tuple] = {}
            for _ in range(args.rounds):
                for label, cmd in contenders:
                    res, out = timed(cmd, reps=5)
                    if res is None or out != expected:
                        print(f"  {label}: FAILED out={out!r}")
                        continue
                    if label not in best or res[0] < best[label][0]:
                        best[label] = res
            print(f"\n{title} (result {expected} verified)")
            for label, _cmd in contenders:
                if label in best:
                    mn, med = best[label]
                    print(f"  {label:36s} min={mn:9.2f} ms "
                          f"med={med:9.2f} ms")

        for n in (512, 1024):
            reps = 15 if n == 512 else 7
            gflop = 2.0 * n ** 3 / 1e9
            print(f"\nmatmul {n}x{n}x{n} f64 ({gflop:.3f} GFLOP), "
                  "in-process reps")
            rows: dict[str, tuple] = {}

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
            ref = None
            for label, (mn, med, c00) in rows.items():
                if ref is None:
                    ref = c00
                ok = abs(c00 - ref) <= 1e-6 * max(1.0, abs(ref))
                print(f"  {label:28s} min={mn:9.3f} ms "
                      f"med={med:9.3f} ms "
                      f"{gflop / (mn / 1e3):7.2f} GFLOPS "
                      f"c00={c00:.10g} {'ok' if ok else 'MISMATCH'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
