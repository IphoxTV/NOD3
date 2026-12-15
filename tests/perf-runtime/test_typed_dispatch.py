#!/usr/bin/env python3
"""Perf-runtime differentials: typed arity-1 dispatch.

An indirect call f(i) with a proved-exact int argument whose result
feeds int arithmetic runs through n3g_dispatch1_pair: int->int
lambdas/refs through an unboxed entry, every other candidate
through its boxed entry with the result extracted by
n3g_i64_from_number after the dispatch frame pops. Frame, ticks
(agent ops included), kind/arity checks, error messages/traces,
recursion depth and past-bound cancellation must match the boxed
dispatch exactly; other contexts keep the boxed call.

Each case is a whole program; expected = (exit code, stdout,
stderr substring). Run:
    python3 tests/perf-runtime/test_typed_dispatch.py
--dump prints actual results instead of asserting (used to diff
against a baseline compiler via NOD3C_OVERRIDE /
NOD3_INCLUDE_OVERRIDE). Without an override, nod3c is rebuilt first
when missing or older than the frontend sources.
"""
from __future__ import annotations
import os, pathlib, shutil, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
COMPILER_OVERRIDE = os.environ.get("NOD3C_OVERRIDE")
COMPILER = COMPILER_OVERRIDE or str(
    ROOT / "build_general" / ("nod3c.exe" if os.name == "nt" else "nod3c"))
INCLUDE = os.environ.get("NOD3_INCLUDE_OVERRIDE") or str(ROOT / "include")
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}


def cc_command(source, output):
    """Portable C11 compile command (shared perf-runtime shape).

    CC is honoured as-is; otherwise MSVC cl is preferred on Windows
    (gcc/clang/cc as fallback), cc/gcc/clang elsewhere. cl gets MSVC
    flags (no /WX: MSVC warnings are not GCC's) with an explicit obj
    path next to the exe and no incremental link; gcc/clang keep
    -Wall -Wextra -Werror, plus ws2_32 on Windows, libm (and libdl
    on Linux) elsewhere.
    """
    candidates = ("cl", "gcc", "clang", "cc") if os.name == "nt" \
        else ("cc", "gcc", "clang")
    cc = os.environ.get("CC") or next(
        (c for c in candidates if shutil.which(c)), None)
    assert cc, "no C11 compiler found (set CC)"
    if cc.replace("\\", "/").rsplit("/", 1)[-1].lower() in ("cl", "cl.exe"):
        out = str(output)
        obj = out[:-4] + ".obj" if out.lower().endswith(".exe") \
            else out + ".obj"
        return [cc, "/nologo", "/O2", "/std:c11", "/W4",
                "/I" + INCLUDE, str(source),
                "/Fo" + str(obj), "/Fe:" + str(output),
                "/link", "/INCREMENTAL:NO"]
    cmd = [cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
           "-I" + INCLUDE, str(source), "-o", str(output)]
    if os.name == "nt":
        cmd.append("-lws2_32")
    else:
        cmd += ["-lm", "-ldl"] if sys.platform.startswith("linux") else ["-lm"]
    return cmd


def ensure_compiler():
    """Build nod3c when missing/stale (never when overridden)."""
    compiler = pathlib.Path(COMPILER)
    if COMPILER_OVERRIDE:
        assert compiler.exists(), f"NOD3C_OVERRIDE not found: {COMPILER}"
        return
    sources = [ROOT / "src" / "nod3c.c",
               ROOT / "src" / "nod3_general_frontend.h"]
    if compiler.exists() and all(
            compiler.stat().st_mtime >= s.stat().st_mtime for s in sources):
        return
    compiler.parent.mkdir(exist_ok=True)
    tmp = compiler.with_name(
        compiler.stem + f".tmp{os.getpid()}" + compiler.suffix)
    p = subprocess.run(cc_command(ROOT / "src" / "nod3c.c", tmp),
                       capture_output=True, text=True, env=ENV, cwd=ROOT)
    assert p.returncode == 0, ("frontend compilation failed",
                               p.stdout, p.stderr)
    os.replace(tmp, compiler)


APPLY = """
fn apply(f: fn, n: int) -> int {
    var a: int = 0; var i: int = 0;
    while (i < n) { a = a + f(i); i = i + 1; }
    return a;
}
"""

CASES = {
    "bench_shape": (APPLY + """
fn main() -> int {
    let k: int = 1;
    let f: fn = fn(x: int) -> int { return x + k; };
    print(apply(f, 100000));
    return 0;
}
""", (0, "5000050000\n", "")),
    # mixed candidates: boxed leaf keeps boxed errors/cancellation
    "mixed_string_result": ("""
fn main() -> int {
    let g: fn = fn(x: int) -> int { return x; };
    let f: fn = fn(x: any) -> any { return "ciao"; };
    var a: int = 1; print(a + f(2)); return 0;
}
""", (2, "", "expected a number")),
    "mixed_str_param": ("""
fn main() -> int {
    let g: fn = fn(x: int) -> int { return x; };
    let f: fn = fn(s: str) -> str { return s; };
    var a: int = 1; print(a + f(2)); return 0;
}
""", (2, "", "type mismatch: expected str")),
    "mixed_fractional_int_demand": ("""
fn main() -> int {
    let g: fn = fn(x: int) -> int { return x; };
    let f: fn = fn(x: any) -> any { return 1.5; };
    var a: int = 1; var r: int = a + f(2); print(r); return 0;
}
""", (2, "", "type mismatch: expected int")),
    "mixed_cancel_past_bound": ("""
fn main() -> int {
    let g: fn = fn(x: int) -> int { return x; };
    let f: fn = fn(x: any) -> any { return 9007199254740992; };
    var a: int = -9007199254740991;
    print(a + f(0), g(5)); return 0;
}
""", (0, "1 5\n", "")),
    "arity_mismatch": ("""
fn main() -> int {
    let g: fn = fn(x: int) -> int { return x; };
    let f: fn = fn(x: int, y: int) -> int { return x + y; };
    var a: int = 1; print(a + f(2)); return 0;
}
""", (2, "", "function arity mismatch: expected 2 argument(s), got 1")),
    "non_fn": ("""
fn main() -> int {
    let g: fn = fn(x: int) -> int { return x; };
    var f: any = 5; print(1 + f(1)); return 0;
}
""", (2, "", "type mismatch: expected fn")),
    "recursion_depth": ("""
fn main() -> int {
    var f: any = nil;
    f = fn(n: int) -> int { return 1 + f(n + 1); };
    print(f(0)); return 0;
}
""", (2, "", "recursion depth exceeded")),
    "body_error": ("""
fn main() -> int {
    let xs: list = list(1);
    let f: fn = fn(x: int) -> int { var a: int = xs[7]; return a + x; };
    var a: int = 1; print(a + f(2)); return 0;
}
""", (2, "", "list index out of bounds")),
    "arg_error_boxed": ("""
fn main() -> int {
    let f: fn = fn(x: int) -> int { return x; };
    print(f("x")); return 0;
}
""", (2, "", "type mismatch: expected int")),
    "gc_allocating_lambda": ("""
fn main() -> int {
    let keep: list = list("alive", 42);
    let f: fn = fn(x: int) -> int {
        var junk = list("garbage", x, list(x, x + 1));
        return x + junk[1];
    };
    var a: int = 0; var i: int = 0;
    while (i < 20000) { a = a + f(i); i = i + 1; }
    gc(); print(a, keep[0], keep[1]); return 0;
}
""", (0, "399980000 alive 42\n", "")),
    "captured_var_cell": ("""
fn main() -> int {
    var k: int = 0;
    let f: fn = fn(x: int) -> int { k = k + 1; return x + k; };
    var a: int = 0; var i: int = 0;
    while (i < 100) { a = a + f(i); i = i + 1; }
    print(a, k); return 0;
}
""", (0, "10000 100\n", "")),
    "top_level_ref": ("""
fn inc(x: int) -> int { return x + 1; }
""" + APPLY + """
fn main() -> int {
    let f: fn = inc;
    print(apply(f, 1000)); print(f(41)); return 0;
}
""", (0, "500500\n42\n", "")),
    "multi_candidates": (APPLY + """
fn main() -> int {
    let a: fn = fn(x: int) -> int { return x + 1; };
    let b: fn = fn(x: int) -> int { return x * 2; };
    let c: fn = fn(s: str) -> str { return s; };
    let d: fn = fn(x: int) -> int { return x - 3; };
    print(apply(a, 100), apply(b, 100), apply(d, 100), c("ok"));
    return 0;
}
""", (0, "5050 9900 4650 ok\n", "")),
    "missing_return_typed": ("""
fn main() -> int {
    let f: fn = fn(x: int) -> int { var y: int = x; print(y); };
    var a: int = 1; print(a + f(2)); return 0;
}
""", (2, "2\n", "type mismatch: expected int")),
    "operand_positions": ("""
fn main() -> int {
    let f: fn = fn(x: int) -> int { return x + 10; };
    var a: int = 100;
    print(f(1) + a, f(1) * 3, f(1) - a, a - f(1), 2 * f(1));
    return 0;
}
""", (0, "111 33 -89 89 22\n", "")),
    "boxed_contexts_unchanged": ("""
fn main() -> int {
    let f: fn = fn(x: int) -> int { return x + 10; };
    var x: int = f(1);
    print(x, f(1) == 11, f(1) == "no"); return 0;
}
""", (0, "11 true false\n", "")),
    "nested_arg_order": ("""
fn main() -> int {
    var k: int = 0;
    let g: fn = fn(x: int) -> int { k = k + 1; return x + k; };
    let f: fn = fn(x: int) -> int { return x * 10; };
    var a: int = 1; print(a + f(g(5)), k); return 0;
}
""", (0, "61 1\n", "")),
    "agent_ops_single": ("""
capabilities;
intent agent, time_ms 5000, ops 3000, memory_kb 16384, output_bytes 4096, seed 42;
""" + APPLY + """
fn main() -> int {
    let f: fn = fn(x: int) -> int { return x + 1; };
    print(apply(f, 100000)); return 0;
}
""", (2, "", "budget_exceeded:ops")),
    "agent_ops_mixed": ("""
capabilities;
intent agent, time_ms 5000, ops 3000, memory_kb 16384, output_bytes 4096, seed 42;
""" + APPLY + """
fn main() -> int {
    let g: fn = fn(x: int) -> int { return x; };
    let f: fn = fn(x: any) -> any { return x + 1; };
    print(apply(f, 100000)); return 0;
}
""", (2, "", "budget_exceeded:ops")),
}


def build_run(name, src, tmp):
    source = tmp / (name + ".n3"); c = tmp / (name + ".c")
    exe = tmp / (name + (".exe" if os.name == "nt" else ""))
    source.write_text(src, encoding="utf-8")
    p = subprocess.run([COMPILER, "--general", str(source), str(c)],
                       capture_output=True, text=True, env=ENV, cwd=ROOT)
    if p.returncode != 0:
        return ("nod3c-fail", p.stdout, p.stderr)
    p = subprocess.run(cc_command(c, exe), capture_output=True,
                       text=True, env=ENV, cwd=ROOT)
    if p.returncode != 0:
        return ("cc-fail", p.stdout, p.stderr)
    p = subprocess.run([str(exe)], capture_output=True, text=True,
                       env=ENV, cwd=ROOT, timeout=30)
    return (p.returncode, p.stdout, p.stderr)


def main():
    dump = "--dump" in sys.argv
    ensure_compiler()
    failures = 0
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        for name, (src, expected) in CASES.items():
            rc, out, err = build_run(name, src, tmp)
            if dump:
                print(f"== {name}: rc={rc} stdout={out!r} stderr={err!r}")
                continue
            exp_rc, exp_out, exp_err = expected
            ok = rc == exp_rc and out == exp_out and exp_err in err
            print(("PASS " if ok else "FAIL ") + name)
            if not ok:
                failures += 1
                print(f"  expected rc={exp_rc} out={exp_out!r} err~{exp_err!r}")
                print(f"  actual   rc={rc} out={out!r} err={err!r}")
    if failures:
        print(f"{failures} failure(s)")
        return 1
    if not dump:
        print(f"all {len(CASES)} cases pass")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
