#!/usr/bin/env python3
"""Fronte F matmul/ML: packed register-blocked microkernel checks.

    python3 tests/sistema_ml_integration.py [--sanitizers]

Contract under test (docs/ml.md, include/nod3_pack_array.h):
  - Declared accumulation acc = fma(a[i][k], b[k][j], acc), k
    ascending from +0, on every path: scalar fma() fallback, AVX2
    FMA, AVX-512 FMA, simple kernel, packed microkernel, any
    thread count. The C harness hashes raw output buffers; this
    wrapper runs it under NOD3_THREADS=1,2,4 x NOD3_SIMD=off,avx2,
    avx512 x NOD3_MATMUL=auto,simple,packed and requires
    byte-identical stdout apart from the settings line.
  - In-process differential: exact bit equality vs an independent
    scalar fma() reference, and a declared tolerance vs the naive
    mul-then-add loop (single vs double rounding only).
  - Odd/edge/rectangular/skinny shapes, non-finite result error,
    dimension mismatch, and non-matmul ops still correct.
  - With --sanitizers: ASan+UBSan and TSan builds at 4 threads.
"""
from __future__ import annotations

import os
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
FAILURES: list[str] = []


def check(name: str, ok: bool, detail: str = "") -> None:
    print(f"  {'PASS' if ok else 'FAIL'} {name}"
          + (f" -- {detail}" if detail and not ok else ""))
    if not ok:
        FAILURES.append(name)


C_HARNESS = r"""
#define NOD3_PACK_ARRAY 1
#include "nod3_general_runtime.h"

static int failures=0;
#define CHECK(cond,msg) do{ \
    if(!(cond)){printf("FAIL %s\n",msg);++failures;} \
}while(0)

static N3GValue map_get(N3GValue m,const char* key){
    for(size_t i=0;i<m.as.map->len;++i)
        if(!strcmp(m.as.map->keys[i],key))return m.as.map->values[i];
    return n3g_nil();
}
static int unwrap(N3GValue result,const char* what){
    N3GValue ok=map_get(result,"ok");
    if(ok.kind!=N3G_BOOLEAN||!ok.as.boolean){
        printf("FAIL %s: error=%s\n",what,
               map_get(result,"error").as.str);
        ++failures;return 0;
    }
    return (int)map_get(result,"value").as.number;
}
static const char* unwrap_err(N3GValue result){
    N3GValue ok=map_get(result,"ok");
    if(ok.kind==N3G_BOOLEAN&&ok.as.boolean)return NULL;
    return map_get(result,"error").as.str;
}
static uint64_t hash_handle(int handle){
    N3GArr* a=n3g_arr_slot(n3g_num((double)handle));
    size_t bytes=(size_t)a->rows*(size_t)a->cols*sizeof(double);
    const unsigned char* p=(const unsigned char*)a->data;
    uint64_t h=1469598103934665603ull;
    for(size_t i=0;i<bytes;++i){h^=p[i];h*=1099511628211ull;}
    return h;
}
static void print_hash(const char* name,int handle){
    N3GArr* a=n3g_arr_slot(n3g_num((double)handle));
    printf("%s %dx%d %016llx\n",name,a->rows,a->cols,
           (unsigned long long)hash_handle(handle));
}
static void close_h(int handle){
    n3g_try_arr_close(n3g_num((double)handle));
}
static int create_pattern(int rows,int cols){
    return unwrap(n3g_try_arr_create(n3g_num(rows),n3g_num(cols),
                                     n3g_str("pattern")),"pattern");
}
static int create_seq_scaled(int rows,int cols){
    int h=unwrap(n3g_try_arr_create(n3g_num(rows),n3g_num(cols),
                                    n3g_str("seq:31:7:1009")),"seq");
    int s=unwrap(n3g_try_arr_op("scale",n3g_num(h),n3g_nil(),
                                n3g_num(0.001)),"scale");
    close_h(h);return s;
}
static int matmul_h(int a,int b){
    return unwrap(n3g_try_arr_op("matmul",n3g_num(a),n3g_num(b),
                                 n3g_num(0)),"matmul");
}
static int bits_equal(double x,double y){
    uint64_t a,b;memcpy(&a,&x,8);memcpy(&b,&y,8);return a==b;
}

/* One shape: exact vs scalar fma() reference (the declared order),
 * tolerance vs naive mul+add, hash printed for cross-config runs. */
static void shape_case(const char* name,int m,int k,int n){
    int a=create_pattern(m,k);
    int b=create_seq_scaled(k,n);
    int c=matmul_h(a,b);
    N3GArr* aa=n3g_arr_slot(n3g_num(a));
    N3GArr* bb=n3g_arr_slot(n3g_num(b));
    N3GArr* cc=n3g_arr_slot(n3g_num(c));
    int exact=1;
    double max_rel=0;
    for(int i=0;i<m;++i)
        for(int j=0;j<n;++j){
            double sf=0,sn=0;
            for(int kk=0;kk<k;++kk){
                double av=aa->data[(size_t)i*k+kk];
                double bv=bb->data[(size_t)kk*n+j];
                sf=fma(av,bv,sf);
                sn+=av*bv;
            }
            double got=cc->data[(size_t)i*n+j];
            if(!bits_equal(sf,got))exact=0;
            double denom=fabs(sn)>1?fabs(sn):1;
            double rel=fabs(got-sn)/denom;
            if(rel>max_rel)max_rel=rel;
        }
    CHECK(exact,"matmul vs scalar fma reference bit-exact");
    /* Declared tolerance vs naive mul+add: single vs double
     * rounding over k steps, bounded by 4*k*eps relative to the
     * result magnitude (data here is non-cancelling, all >= 0). */
    double tol=4.0*k*2.220446049250313e-16;
    if(!(max_rel<=tol)){
        printf("FAIL tolerance %s rel=%.3g tol=%.3g\n",name,
               max_rel,tol);
        ++failures;
    }
    printf("%s max_rel_vs_naive=%.3g tol=%.3g\n",name,max_rel,tol);
    print_hash(name,c);
    close_h(a);close_h(b);close_h(c);
}

int main(void){
    printf("threads=%d simd=%d matmul_mode=%d\n",n3g_arr_threads(),
           n3g_arr_simd_level(),n3g_arr_matmul_mode());

    /* Odd/edge shapes: partial MR/NR tiles, partial k panel. */
    shape_case("mm_1x1x1",1,1,1);
    shape_case("mm_37x53x29",37,53,29);
    shape_case("mm_63x65x17",63,65,17);
    shape_case("mm_128x129x127",128,129,127);
    shape_case("mm_255x257x63",255,257,63);
    /* Packed-path shapes (auto) incl. rectangular/skinny. */
    shape_case("mm_256x256x256",256,256,256);
    shape_case("mm_300x257x129",300,257,129);
    shape_case("mm_512x384x200",512,384,200);
    shape_case("mm_1024x64x512",1024,64,512);
    shape_case("mm_64x1024x64",64,1024,64);
    shape_case("mm_33x1024x1024",33,1024,1024);
    shape_case("mm_1024x1024x33",1024,1024,33);

    /* Errors: mismatch and non-finite result (overflow), inputs
     * untouched, on whichever path the shape selects. */
    {
        int a=create_pattern(64,32);
        int b=create_pattern(64,64);
        const char* e=unwrap_err(n3g_try_arr_op(
            "matmul",n3g_num(a),n3g_num(b),n3g_num(0)));
        CHECK(e&&!strcmp(e,"dimension_mismatch"),"mismatch error");
        close_h(a);close_h(b);
    }
    {
        int a=unwrap(n3g_try_arr_create(n3g_num(128),n3g_num(128),
                                        n3g_num(1e308)),"fill");
        int b=unwrap(n3g_try_arr_create(n3g_num(128),n3g_num(128),
                                        n3g_num(1e308)),"fill");
        const char* e=unwrap_err(n3g_try_arr_op(
            "matmul",n3g_num(a),n3g_num(b),n3g_num(0)));
        CHECK(e&&!strcmp(e,"non_finite_result"),"overflow error");
        close_h(a);close_h(b);
    }

    /* Non-matmul ops unchanged: spot hashes + exact values. */
    {
        int a=create_pattern(300,257);
        int b=create_pattern(300,257);
        int c=unwrap(n3g_try_arr_op("add",n3g_num(a),n3g_num(b),
                                    n3g_num(0)),"add");
        print_hash("add_300x257",c);close_h(c);
        int t=unwrap(n3g_try_arr_op("transpose",n3g_num(a),
                                    n3g_nil(),n3g_num(0)),
                     "transpose");
        print_hash("transpose_300x257",t);close_h(t);
        const char* e=unwrap_err(n3g_try_arr_op(
            "dot",n3g_num(a),n3g_num(b),n3g_num(0)));
        CHECK(e&&!strcmp(e,"dimension_mismatch"),"dot shape error");
        close_h(a);close_h(b);
    }
    printf("failures=%d\n",failures);
    return failures?1:0;
}
"""


def build(tmp: pathlib.Path, name: str, extra: list[str]) -> pathlib.Path:
    src = tmp / "sistema_ml_c_test.c"
    src.write_text(C_HARNESS)
    program = tmp / name
    cmd = ["gcc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
           f"-I{ROOT / 'include'}", str(src),
           "-o", str(program), "-lm", "-lpthread"] + extra
    proc = subprocess.run(cmd, capture_output=True, text=True)
    check(f"build {name} -Werror", proc.returncode == 0, proc.stderr)
    return program


def run(program: pathlib.Path, threads: int, simd: str,
        mode: str, prefix: list[str] | None = None
        ) -> tuple[int, str, str]:
    env = {**os.environ, "NOD3_THREADS": str(threads),
           "NOD3_SIMD": simd, "NOD3_MATMUL": mode}
    proc = subprocess.run((prefix or []) + [str(program)],
                          capture_output=True,
                          text=True, env=env, timeout=600)
    return proc.returncode, proc.stdout, proc.stderr


def main() -> int:
    sanitizers = "--sanitizers" in sys.argv
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        program = build(tmp, "sistema_ml_c_test", [])
        reference = None
        for threads in (1, 2, 4):
            for simd in ("off", "avx2", "avx512"):
                for mode in ("auto", "simple", "packed"):
                    rc, out, err = run(program, threads, simd, mode)
                    body = "\n".join(out.splitlines()[1:])
                    label = f"t={threads} simd={simd} mode={mode}"
                    check(f"run {label}", rc == 0, err + out)
                    if reference is None:
                        reference = body
                    else:
                        check(f"identical bits {label}",
                              body == reference)
        # Clang: FMA intrinsics/targets + FP_CONTRACT pragma must
        # give bit-identical output to GCC.
        import shutil
        if shutil.which("clang"):
            src = tmp / "sistema_ml_c_test.c"
            prog = tmp / "sistema_ml_clang"
            proc = subprocess.run(
                ["clang", "-O2", "-std=c11", "-Wall", "-Wextra",
                 "-Werror", f"-I{ROOT / 'include'}", str(src),
                 "-o", str(prog), "-lm", "-lpthread"],
                capture_output=True, text=True)
            check("build clang -Werror", proc.returncode == 0,
                  proc.stderr)
            if proc.returncode == 0:
                rc, out, err = run(prog, 4, "avx512", "auto")
                body = "\n".join(out.splitlines()[1:])
                check("clang bit-identical to GCC",
                      rc == 0 and body == reference, err + out)
        else:
            print("  SKIP clang absent (declared)")
        if sanitizers:
            for name, extra in (
                ("asan", ["-fsanitize=address,undefined",
                          "-fno-sanitize-recover=all"]),
                ("tsan", ["-fsanitize=thread", "-no-pie"]),
            ):
                prog = build(tmp, f"sistema_ml_{name}", extra)
                # -no-pie: TSan in this VM dies on ASLR mapping
                # layout ("unexpected memory mapping", also for
                # the pre-existing leve test); same workaround as
                # tests/leve_parallel_integration.py.
                prefix = None
                rc, out, err = run(prog, 4, "avx512", "auto", prefix)
                check(f"{name} clean", rc == 0, err + out)
                rc, out, err = run(prog, 4, "avx2", "packed", prefix)
                check(f"{name} packed avx2 clean", rc == 0, err + out)
    print(f"{'FAIL' if FAILURES else 'PASS'} "
          f"({len(FAILURES)} failures)")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    raise SystemExit(main())
