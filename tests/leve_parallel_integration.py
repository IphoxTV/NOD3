#!/usr/bin/env python3
"""Leva1 deterministic physical parallelism integration checks.

    python3 tests/leve_parallel_integration.py [--sanitizers]

1. Builds tests/leve_parallel_c_test.c against the runtime + array
   pack with GCC -Werror and runs it under NOD3_THREADS=1,2,3,4,8 x
   NOD3_SIMD=off,avx2,avx512 (levels capped by the CPU): stdout must
   be byte-identical apart from the first line, which reports the
   thread/SIMD settings actually used. That is the bit-determinism
   contract of docs/leve-parallel.md, including hash fingerprints
   of every large op and exact reference checks inside the C test.
2. Same binary under taskset -c 0 when available (oversubscribed
   workers on one CPU must not change a bit).
3. End-to-end NOD3 program via std/ml.n3 at parallel sizes, run
   with NOD3_THREADS=1 and =4: identical stdout.
4. With --sanitizers: ASan+UBSan and TSan builds of the C test run
   at NOD3_THREADS=4 and must pass clean (no data race evidence).
"""
from __future__ import annotations

import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3 as runner  # noqa: E402

FAILURES: list[str] = []


def check(name: str, ok: bool, detail: str = "") -> None:
    print(f"  {'PASS' if ok else 'FAIL'} {name}"
          + (f" -- {detail}" if detail and not ok else ""))
    if not ok:
        FAILURES.append(name)


def build_c(tmp: pathlib.Path, name: str,
            extra: list[str]) -> pathlib.Path:
    program = tmp / name
    cmd = ["gcc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
           f"-I{ROOT / 'include'}",
           str(ROOT / "tests" / "leve_parallel_c_test.c"),
           "-o", str(program), "-lm"] + extra
    proc = subprocess.run(cmd, capture_output=True, text=True)
    check(f"build {name} -Werror", proc.returncode == 0, proc.stderr)
    return program


def run_c(program: pathlib.Path, threads: int, simd: str,
          prefix: list[str] | None = None) -> tuple[int, str, str]:
    env = {**os.environ, "NOD3_THREADS": str(threads),
           "NOD3_SIMD": simd}
    proc = subprocess.run((prefix or []) + [str(program)],
                          capture_output=True, text=True, env=env,
                          timeout=300)
    return proc.returncode, proc.stdout, proc.stderr


NOD3_PROGRAM = r"""
import "std/ml.n3";
fn main() -> int {
    let a: int = ml_pattern(300, 257)["value"];
    let b: int = ml_pattern(257, 129)["value"];
    let c: int = ml_matmul(a, b)["value"];
    print("matmul", ml_sum(c)["value"], ml_norm(c)["value"]);
    let x: int = ml_pattern(2000, 1000)["value"];
    let y: int = ml_mul(x, x)["value"];
    print("mul", ml_sum(y)["value"], ml_std(y)["value"]);
    let s: int = ml_sigmoid(x)["value"];
    print("sigmoid", ml_sum(s)["value"]);
    let cs: int = ml_colsum(x)["value"];
    print("colsum", ml_sum(cs)["value"], ml_max(cs)["value"]);
    let rs: int = ml_rowsum(x)["value"];
    print("rowsum", ml_sum(rs)["value"]);
    ml_close(x); ml_close(y); ml_close(s);
    ml_close(cs); ml_close(rs);
    let v: int = ml_pattern(1, 2000000)["value"];
    let vt: int = ml_transpose(v)["value"];
    print("sum", ml_sum(v)["value"], "dot",
          ml_dot(v, vt)["value"]);
    print("small", ml_sum(ml_from(list(list(1,2),list(3,4)))["value"])["value"]);
    return 0;
}
"""


def main() -> int:
    sanitizers = "--sanitizers" in sys.argv
    if runner.ensure_compiler() != 0:
        return 2
    with tempfile.TemporaryDirectory(prefix="nod3_leve_test_") as td:
        tmp = pathlib.Path(td)
        program = build_c(tmp, "leve_c_test", [])
        bodies: dict[tuple[int, str], str] = {}
        for threads in (1, 2, 3, 4, 8):
            for simd in ("off", "avx2", "avx512"):
                rc, out, err = run_c(program, threads, simd)
                head, _, body = out.partition("\n")
                bodies[(threads, simd)] = body
                check(f"C test T={threads} SIMD={simd} ({head})",
                      rc == 0 and "RESULT PASS" in body, err + out)
        reference = bodies[(1, "off")]
        check("bit-identical across threads x SIMD (15 configs)",
              all(body == reference for body in bodies.values()))
        if shutil.which("clang"):
            # Clang contracts mul+add into FMA under AVX targets by
            # default; the pack's FP_CONTRACT pragma must keep its
            # bits identical to GCC's (zero vfmadd, same hashes).
            prog = tmp / "leve_c_clang"
            proc = subprocess.run(
                ["clang", "-O2", "-std=c11", "-Wall", "-Wextra",
                 "-Werror", f"-I{ROOT / 'include'}",
                 str(ROOT / "tests" / "leve_parallel_c_test.c"),
                 "-o", str(prog), "-lm"],
                capture_output=True, text=True)
            check("build clang -Werror", proc.returncode == 0,
                  proc.stderr)
            if proc.returncode == 0:
                rc, out, err = run_c(prog, 4, "avx512")
                check("clang T=4 AVX512 bit-identical to GCC",
                      rc == 0 and out.partition("\n")[2] == reference,
                      err + out)
        else:
            print("  SKIP clang absent (declared)")
        if shutil.which("taskset"):
            rc, out, err = run_c(program, 4, "avx512",
                                 prefix=["taskset", "-c", "0"])
            check("taskset -c 0 oversubscribed identical",
                  rc == 0 and out.partition("\n")[2] == reference,
                  err + out)
        # End-to-end through the language.
        src = tmp / "leve_e2e.n3"
        src.write_text(NOD3_PROGRAM, encoding="utf-8")
        generated = tmp / "leve_e2e.c"
        proc = subprocess.run(
            [str(runner.NOD3C), "--general", str(src), str(generated)],
            capture_output=True, text=True, env=runner.ENV)
        check("nod3c --general e2e", proc.returncode == 0,
              proc.stderr)
        exe = tmp / "leve_e2e"
        cc = runner.find_cc()
        assert cc
        check("compile e2e", runner.cc_compile(cc, generated, exe) == 0)
        outputs = {}
        for threads in (1, 4):
            env = {**os.environ, "NOD3_THREADS": str(threads)}
            proc = subprocess.run([str(exe)], capture_output=True,
                                  text=True, env=env, timeout=120)
            outputs[threads] = proc.stdout
            check(f"e2e T={threads} exit 0", proc.returncode == 0,
                  proc.stderr)
        check("e2e stdout identical T=1 vs T=4",
              outputs[1] == outputs[4],
              f"{outputs[1]} vs {outputs[4]}")
        print("e2e output:\n" + outputs[4])
        if sanitizers:
            for name, flags in (
                    ("leve_c_asan", ["-fsanitize=address,undefined",
                                     "-fno-sanitize-recover=all"]),
                    ("leve_c_tsan", ["-fsanitize=thread", "-no-pie"])):
                prog = build_c(tmp, name, flags)
                rc, out, err = run_c(prog, 4, "avx512")
                check(f"{name} T=4 clean",
                      rc == 0 and "RESULT PASS" in out
                      and "sanitizer" not in err.lower()
                      and "data race" not in err.lower(),
                      err[-2000:] + out[-500:])
    print("RESULT " + ("FAIL " + ", ".join(FAILURES)
                       if FAILURES else "PASS"))
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
