#!/usr/bin/env python3
"""ASan/UBSan gate for the native fused plan kernel.

    python3 bench/plan/asan_check.py

Generates C for a program that exercises the pack PLAN SECTION
(native plan_run_list / plan_run_ml at parallel size, element
errors across blocks, forged internal programs, const-only and
row/scalar broadcast), compiles it with
-fsanitize=address,undefined -fno-sanitize-recover=all, and runs
it. Exit 0 = clean run with the expected output markers; any
sanitizer report fails the gate. Leak detection is off: the
runtime's GC heap is intentionally not freed at exit on every
path, which is a runtime property, not a plan-kernel leak; the
kernel itself allocates only through the pack table and the
language allocator.
"""
from __future__ import annotations

import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]

PROGRAM = r"""
import "std/plan.n3";

fn main() -> int {
    # Parallel-size native list + ml runs (40000 elements).
    var xs: list = list();
    var ys: list = list();
    var i: int = 0;
    while (i < 40000) {
        push(xs, (i % 97) / 97 * 2 - 1);
        push(ys, (i % 89) / 89 - 0.5);
        i = i + 1;
    }
    let spec: map = plan_specialize(
        plan_make(list("x", "y"), list(
            {"op": "scale", "a": "x", "k": 2},
            {"op": "add", "a": "$0", "b": "y"},
            {"op": "clamp", "a": "$1", "lo": -1, "hi": 1},
            {"op": "tanh", "a": "$2"},
            {"op": "pow", "a": "$3", "k": 3},
            {"op": "sigmoid", "a": "$4"}))["value"],
        {"rows": 200, "cols": 200})["value"];
    let ran: map = plan_run_list(spec, {"x": xs, "y": ys});
    print("list_ok", ran["ok"], ran["value"][39999]);
    let hx: int = try_arr_create(200, 200, xs)["value"];
    let hy: int = try_arr_create(200, 200, ys)["value"];
    let rml: map = plan_run_ml(spec, {"x": hx, "y": hy});
    print("ml_ok", rml["ok"]);
    ml_close(rml["value"]); ml_close(hx); ml_close(hy);
    # Row + scalar broadcast, const-only.
    let bspec: map = plan_specialize(
        plan_make(list("x", "y", "z"), list(
            {"op": "add", "a": "x", "b": "y"},
            {"op": "mul", "a": "$0", "b": "z"}))["value"],
        {"rows": 3, "cols": 4, "row_inputs": list("y"),
         "scalar_inputs": list("z")})["value"];
    let bran: map = plan_run_list(bspec,
        {"x": list(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12),
         "y": list(10, 20, 30, 40), "z": list(2)});
    print("bcast_ok", bran["ok"], bran["value"][11]);
    let cspec: map = plan_specialize(
        plan_make(list(), list({"op": "const", "k": 3.5}))["value"],
        {"rows": 2, "cols": 2})["value"];
    print("const_ok", plan_run_list(cspec, map())["value"][3]);
    # Element errors across parallel blocks, both precedences.
    let dspec: map = plan_specialize(
        plan_make(list("x", "y"), list(
            {"op": "div", "a": "x", "b": "y"}))["value"],
        {"rows": 200, "cols": 200})["value"];
    var ones: list = list();
    var dens: list = list();
    i = 0;
    while (i < 40000) { push(ones, 1); push(dens, 1); i = i + 1; }
    set(dens, 30000, 0);
    set(ones, 35000, "no");
    let e1: map = plan_run_list(dspec, {"x": ones, "y": dens});
    print("err1", e1["error"], e1["element_index"]);
    set(ones, 35000, 1);
    set(ones, 100, "no");
    let e2: map = plan_run_list(dspec, {"x": ones, "y": dens});
    print("err2", e2["error"], e2["element_index"]);
    # Forged internal programs: defined errors, never crashes.
    print("f1", try_arr_op("plan1_list", list(list(1, 2, 3, 4)),
        list(2, 2, 1, 1, 0, 25, 99, -1, 0, 0), nil)["error"]);
    print("f2", try_arr_op("plan1_list", list(list(1, 2, 3, 4)),
        list(2, 2, 1, 1, 0, 31, 0, -1, 2, 1), nil)["error"]);
    print("f3", try_arr_op("plan1_list", "nope",
        list(2, 2, 1, 1, 0, 25, 0, -1, 0, 0), nil)["error"]);
    print("f4", try_arr_op("plan1_ml", list(424242),
        list(2, 2, 1, 1, 0, 25, 0, -1, 0, 0), nil)["value"]["error"]);
    print("f5", try_arr_op("plan1_list", list(list(1, 2)),
        list(2000, 2000, 1, 1, 0, 25, 0, -1, 0, 0), nil)["value"]["error"]);
    print("f6", try_arr_op("plan1_list", list(list(1, 2, 3, 4)),
        list(2, 2, 1, 1, 7, 25, 0, -1, 0, 0), nil)["error"]);
    print("asan_plan_done");
    return 0;
}
"""

EXPECTED = [
    "list_ok true", "ml_ok true", "bcast_ok true 104",
    "const_ok 3.5", "err1 division_by_zero 30000",
    "err2 invalid_data 100", "f1 invalid_argument",
    "f2 invalid_argument", "f3 invalid_argument",
    "f4 invalid_handle", "f5 dimension_mismatch",
    "f6 invalid_argument", "asan_plan_done",
]


def main() -> int:
    cc = os.environ.get("CC") or shutil.which("cc") or \
        shutil.which("gcc") or shutil.which("clang")
    if not cc:
        print("no C compiler found", file=sys.stderr)
        return 2
    nod3c = ROOT / "build_general" / "nod3c"
    if not nod3c.exists():
        # Build the compiler through the normal entry point.
        proc = subprocess.run(
            [sys.executable, str(ROOT / "tools" / "nod3.py"),
             "run", str(HERE / "plan_bench.n3"),
             "plan_list", "2", "2", "1", "0"],
            capture_output=True, text=True, cwd=ROOT, timeout=900)
        if proc.returncode != 0 or not nod3c.exists():
            print(proc.stdout, proc.stderr, file=sys.stderr)
            print("could not build nod3c", file=sys.stderr)
            return 2
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        src = tmp / "asan_plan.n3"
        gen = tmp / "asan_plan.c"
        exe = tmp / "asan_plan"
        src.write_text(PROGRAM, encoding="utf-8")
        proc = subprocess.run(
            [str(nod3c), "--general", str(src), str(gen)],
            capture_output=True, text=True, cwd=ROOT, timeout=300)
        if proc.returncode != 0:
            print(proc.stdout, proc.stderr, file=sys.stderr)
            return 1
        proc = subprocess.run(
            [cc, "-O1", "-g", "-std=c11", "-Wall", "-Wextra",
             "-fsanitize=address,undefined",
             "-fno-sanitize-recover=all",
             f"-I{ROOT / 'include'}", str(gen), "-o", str(exe),
             "-lm"],
            capture_output=True, text=True, cwd=ROOT, timeout=900)
        if proc.returncode != 0:
            print(proc.stdout, proc.stderr, file=sys.stderr)
            return 1
        env = dict(os.environ)
        env["ASAN_OPTIONS"] = "detect_leaks=0"
        env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
        proc = subprocess.run(
            [str(exe)], capture_output=True, text=True, cwd=ROOT,
            timeout=300, env=env)
        print(proc.stdout, end="")
        if proc.returncode != 0:
            print(proc.stderr, file=sys.stderr)
            print(f"FAIL: sanitizer run rc={proc.returncode}")
            return 1
        missing = [e for e in EXPECTED if e not in proc.stdout]
        if missing:
            print(f"FAIL: missing markers {missing}")
            return 1
    print("PASS asan/ubsan plan kernel")
    return 0


if __name__ == "__main__":
    sys.exit(main())
