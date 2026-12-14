#!/usr/bin/env python3
"""Fronte F matmul A/B: baseline (backup headers) vs packed kernel
vs numpy, interleaved in one session so VM contention hits all
sides alike.

    python3 bench/sistema_ml/bench_matmul.py [--baseline DIR]
        [--threads 1,4] [--rounds 3]

Builds one C harness (runtime + array pack, same TU shape as
generated code) against the current include/ and, when a baseline
tree is given (default <local-workdir>/backup-sistema-tutto),
against its include/. Each round runs every contender back to
back; reported time is the minimum over reps inside the process
(contention only ever adds time) and the best round. Hashes are
printed: baseline (mul+add) vs new (declared fma accumulation)
differ in the last ulps by design; every new-path config must
hash identically.

numpy note: this environment's numpy links the system reference
BLAS (netlib, single-threaded, ~3 GFLOPS) -- it is NOT a tuned
BLAS. The script says so from numpy's own config instead of
letting the comparison flatter us.
"""
from __future__ import annotations

import argparse
import os
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]

C_HARNESS = r"""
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
    int m=atoi(argv[1]),k=atoi(argv[2]),n=atoi(argv[3]);
    int reps=atoi(argv[4]);
    int a=unwrap(n3g_try_arr_create(n3g_num(m),n3g_num(k),
                                    n3g_str("pattern")));
    int b=unwrap(n3g_try_arr_create(n3g_num(k),n3g_num(n),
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
    uint64_t h=1469598103934665603ull;
    const unsigned char* p=(const unsigned char*)cc->data;
    for(size_t i=0;i<(size_t)m*n*8;++i){h^=p[i];h*=1099511628211ull;}
    printf("%.3f %.3f %016llx\n",ts[0],ts[reps/2],
           (unsigned long long)h);
    return 0;
}
"""

SHAPES = [(256, 256, 256), (512, 512, 512), (1024, 1024, 1024),
          (1024, 64, 512), (64, 1024, 64)]


def build(tmp: pathlib.Path, name: str, include: pathlib.Path):
    src = tmp / "bench.c"
    src.write_text(C_HARNESS)
    out = tmp / name
    cmd = ["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
           f"-I{include}", str(src), "-o", str(out),
           "-lm", "-lpthread"]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        print(proc.stderr)
        return None
    return out


def run_c(prog, shape, reps, env_extra):
    env = {**os.environ, **env_extra}
    proc = subprocess.run(
        [str(prog), *[str(x) for x in shape], str(reps)],
        capture_output=True, text=True, env=env, timeout=600)
    if proc.returncode != 0:
        return None
    mn, med, h = proc.stdout.split()
    return float(mn), float(med), h


def numpy_ms(shape, reps):
    try:
        import numpy as np
    except ImportError:
        return None
    import time
    m, k, n = shape
    a = ((np.arange(m * k) % 97) / 97.0).reshape(m, k)
    b = (((np.arange(k * n) * 31 + 7) % 1009) * 0.001).reshape(k, n)
    c = a @ b
    ts = []
    for _ in range(reps):
        t0 = time.perf_counter()
        c = a @ b
        ts.append((time.perf_counter() - t0) * 1e3)
    ts.sort()
    return ts[0], ts[len(ts) // 2], f"c00={c[0, 0]:.17g}"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--baseline",
                    default=str(pathlib.Path.home() /
                                os.environ.get("NOD3_OLD_TREE", "backup-sistema-tutto")))
    ap.add_argument("--threads", default="1,4")
    ap.add_argument("--rounds", type=int, default=3)
    args = ap.parse_args()
    threads = [int(t) for t in args.threads.split(",")]

    try:
        import numpy as np
        cfg = np.__config__.CONFIG if hasattr(
            np.__config__, "CONFIG") else {}
        print(f"numpy {np.__version__} blas="
              f"{cfg.get('Build Dependencies', {}).get('blas', {})}")
    except ImportError:
        print("numpy not present, skipped")

    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        new = build(tmp, "bench_new", ROOT / "include")
        base_inc = pathlib.Path(args.baseline) / "include"
        base = build(tmp, "bench_base", base_inc) \
            if base_inc.is_dir() else None
        if new is None:
            return 1
        print(f"baseline: {base_inc if base else 'not available'}")
        # results[(label, shape)] = best (min_ms, med_ms, hash)
        results: dict = {}

        def record(label, shape, res):
            if res is None:
                return
            key = (label, shape)
            if key not in results or res[0] < results[key][0]:
                results[key] = res

        for rnd in range(args.rounds):
            for shape in SHAPES:
                m, k, n = shape
                reps = 25 if m * n * k <= 512 ** 3 else 12
                for t in threads:
                    env = {"NOD3_THREADS": str(t)}
                    if base:
                        record(f"baseline t={t}", shape,
                               run_c(base, shape, reps, env))
                    record(f"new t={t}", shape,
                           run_c(new, shape, reps, env))
                    record(f"new-simple t={t}", shape,
                           run_c(new, shape, reps,
                                 {**env, "NOD3_MATMUL": "simple"}))
                record("numpy", shape, numpy_ms(shape, reps))
            print(f"-- round {rnd + 1} done")

        for shape in SHAPES:
            m, k, n = shape
            print(f"\n{m}x{k}x{n}  ({2.0 * m * n * k / 1e9:.3f} GFLOP)")
            for (label, shp), (mn, med, h) in sorted(results.items()):
                if shp != shape:
                    continue
                gflops = 2.0 * m * n * k / 1e9 / (mn / 1e3)
                print(f"  {label:16s} min={mn:9.3f} ms "
                      f"med={med:9.3f} ms {gflops:7.2f} GFLOPS {h}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
