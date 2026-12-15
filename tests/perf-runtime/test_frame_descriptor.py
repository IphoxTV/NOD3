#!/usr/bin/env python3
"""Perf-runtime differentials: single frame descriptor per function.

The frontend emits one static descriptor per function
(`static const N3GFrameDesc n3g_desc_<fn> = {...}`) and enters frames
through the *_desc entry points (e.g. n3g_enter_depth_desc), so a
runtime frame is 32B with a descriptor pointer instead of carrying
name/file/line strings at every call site. Behaviour must be
identical to the pre-descriptor runtime: recursive native calls,
exact error traces (function name + file:line of the failing
statement and of each caller) for native-int, boxed, lambda/closure
and FFI native-decl frames, the defined recursion-depth error past
256 frames, and GC roots surviving gc() inside nested boxed calls.

Expected stderr is compared exactly; "{src}" in a template stands
for the temporary source path as passed to nod3c (the path embedded
in traces). Run:
    python3 tests/perf-runtime/test_frame_descriptor.py
--dump prints actual results instead of asserting (used to diff
against a baseline compiler via NOD3C_OVERRIDE /
NOD3_INCLUDE_OVERRIDE). Without an override, nod3c is rebuilt first
when missing or older than the frontend sources.
"""
from __future__ import annotations
import os, pathlib, re, shutil, subprocess, sys, tempfile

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


FIB = """fn fib(n: int) -> int {
    if (n < 2) { return n; }
    return fib(n - 1) + fib(n - 2);
}
fn main() -> int {
    print(fib(20));
    return 0;
}
"""


def deep_stderr(frame_line):
    """Exact stderr of the depth error: 12 frames shown, then total."""
    return ("[NOD3 runtime] recursion depth exceeded\n"
            + frame_line * 12
            + "  ... (256 frames total)\n")


# name -> (source, (exit code, exact stdout, exact stderr template))
CASES = {
    "fib_recursive": (FIB, (0, "6765\n", "")),
    # native (unboxed int) frame: failing statement line in boom,
    # call-site line in main
    "native_int_error_trace": ("""fn boom(n: int) -> int {
    var z: int = n - n;
    return 10 / z;
}
fn main() -> int {
    print("before");
    print(boom(3));
    return 0;
}
""", (2, "before\n",
      "[NOD3 runtime] division by zero\n"
      "  at boom() ({src}:3)\n"
      "  at main() ({src}:7)\n")),
    # boxed (untyped) frame, same trace contract
    "boxed_error_trace": ("""fn bboom(x) {
    var xs = list(1);
    return xs[7] + x;
}
fn main() -> int {
    print(bboom(1));
    return 0;
}
""", (2, "",
      "[NOD3 runtime] list index out of bounds\n"
      "  at bboom() ({src}:3)\n"
      "  at main() ({src}:6)\n")),
    # lambda/closure frame (captures base) plus its dispatch frame
    "lambda_closure_error_trace": ("""fn main() -> int {
    let base: int = 5;
    let f: fn = fn(x: int) -> int {
        var z: int = x - x;
        return base / z;
    };
    print(f(2));
    return 0;
}
""", (2, "",
      "[NOD3 runtime] division by zero\n"
      "  at __lambda_0() ({src}:5)\n"
      "  at __fn_dispatch1() ({src}:1)\n"
      "  at main() ({src}:7)\n")),
    # FFI native decl: direct typed call and through an fn value
    "ffi_hypot_ok": ("""capabilities native;
native fn c_hypot(x: num, y: num) -> num from "m" symbol "hypot";
fn main() -> int {
    print(c_hypot(3, 4));
    let f: fn = c_hypot;
    print(f(6, 8));
    return 0;
}
""", (0, "5\n10\n", "")),
    # FFI native decl reached through an fn value: the ref-wrapper
    # frame reports the type error with its own name/line
    "ffi_hypot_type_error_trace": ("""capabilities native;
native fn c_hypot(x: num, y: num) -> num from "m" symbol "hypot";
fn main() -> int {
    print(c_hypot(3, 4));
    let f: fn = c_hypot;
    print(f("3", 4));
    return 0;
}
""", (2, "5\n",
      "[NOD3 runtime] type mismatch: expected num\n"
      "  at __ref_0() ({src}:5)\n"
      "  at __fn_dispatch2() ({src}:3)\n"
      "  at main() ({src}:6)\n")),
    # FFI native decl frame itself: declared name + declaration line
    "ffi_native_decl_error_trace": ("""capabilities native;
native fn nope(x: num) -> num from "m" symbol "nod3_no_such_symbol_xyz";
fn wrap(v: num) -> num { return nope(v); }
fn main() -> int {
    print(wrap(1));
    return 0;
}
""", (2, "",
      "[NOD3 runtime] native_symbol_unavailable: m "
      "(nod3_no_such_symbol_xyz)\n"
      "  at nope() ({src}:2)\n"
      "  at wrap() ({src}:3)\n"
      "  at main() ({src}:5)\n")),
    # recursion past 256 frames: defined error, truncated trace;
    # native-int entry path
    "deep_recursion_native": ("""fn dive(n: int) -> int {
    if (n > 1000000) { return n; }
    return dive(n + 1) + 1;
}
fn main() -> int {
    print(dive(0));
    return 0;
}
""", (2, "", deep_stderr("  at dive() ({src}:3)\n"))),
    # same through the boxed entry path
    "deep_recursion_boxed": ("""fn dive(x) {
    if (x > 1000000) { return x; }
    return dive(x + 1) + 1;
}
fn main() -> int {
    print(dive(0));
    return 0;
}
""", (2, "", deep_stderr("  at dive() ({src}:3)\n"))),
    # GC roots: boxed nested calls allocate churn, gc() runs inside
    # the innermost and middle frames; outer/middle locals and the
    # returned lists must survive every collection
    "gc_roots_nested_boxed": ("""fn inner(keep) {
    var i: int = 0;
    var total: int = 0;
    while (i < 5000) {
        var junk = list("garbage", i, list(i, i + 1));
        total = total + junk[1];
        i = i + 1;
    }
    gc();
    return list(total, keep[0], keep[1][0]);
}
fn middle(keep) {
    var local = list("middle-alive", keep);
    let r = inner(keep);
    gc();
    return list(r[0], r[1], r[2], local[0], local[1][1][0]);
}
fn main() -> int {
    var keep = list("outer-alive", list(42));
    let r = middle(keep);
    gc();
    print(r[0], r[1], r[2], r[3], r[4], keep[0]);
    return 0;
}
""", (0, "12497500 outer-alive 42 middle-alive 42 outer-alive\n", "")),
}


def build_run(name, src, tmp):
    """Compile one program; return (rc, stdout, stderr, generated C)."""
    source = tmp / (name + ".n3"); c = tmp / (name + ".c")
    exe = tmp / (name + (".exe" if os.name == "nt" else ""))
    source.write_text(src, encoding="utf-8")
    p = subprocess.run([COMPILER, "--general", str(source), str(c)],
                       capture_output=True, text=True, env=ENV, cwd=ROOT)
    if p.returncode != 0:
        return ("nod3c-fail", p.stdout, p.stderr, "")
    c_text = c.read_text(encoding="utf-8", errors="replace")
    p = subprocess.run(cc_command(c, exe), capture_output=True,
                       text=True, env=ENV, cwd=ROOT)
    if p.returncode != 0:
        return ("cc-fail", p.stdout, p.stderr, c_text)
    p = subprocess.run([str(exe)], capture_output=True, text=True,
                       env=ENV, cwd=ROOT, timeout=30)
    return (p.returncode, p.stdout, p.stderr, c_text)


def check_generated_c(c_text, source_name):
    """Descriptor contract on the generated C for the fib program.

    Returns a list of problems (empty when the contract holds).
    """
    problems = []
    if not re.search(r"static\s+const\s+N3GFrameDesc\s+n3g_desc_fib\b",
                     c_text):
        problems.append("no `static const N3GFrameDesc n3g_desc_fib`")
    else:
        m = re.search(r"n3g_desc_fib\s*=\s*\{([^}]*)\}", c_text)
        init = m.group(1) if m else ""
        if '"fib"' not in init:
            problems.append('n3g_desc_fib initializer lacks "fib"')
        if source_name not in init:
            problems.append(
                f"n3g_desc_fib initializer lacks {source_name!r}")
    if not re.search(r"n3g_enter_depth_desc\s*\([^;]*n3g_desc_fib",
                     c_text):
        problems.append("no n3g_enter_depth_desc(... n3g_desc_fib ...)")
    if re.search(r'n3g_enter_depth_at\s*\([^;]*"', c_text):
        problems.append(
            "n3g_enter_depth_at( called with string literals "
            "(name/file must come from the descriptor)")
    return problems


def main():
    dump = "--dump" in sys.argv
    ensure_compiler()
    failures = 0
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        for name, (src, expected) in CASES.items():
            rc, out, err, c_text = build_run(name, src, tmp)
            if dump:
                print(f"== {name}: rc={rc} stdout={out!r} stderr={err!r}")
                continue
            exp_rc, exp_out, exp_err = expected
            exp_err = exp_err.replace("{src}", str(tmp / (name + ".n3")))
            ok = rc == exp_rc and out == exp_out and err == exp_err
            print(("PASS " if ok else "FAIL ") + name)
            if not ok:
                failures += 1
                print(f"  expected rc={exp_rc} stdout={exp_out!r} "
                      f"stderr={exp_err!r}")
                print(f"  actual   rc={rc} stdout={out!r} stderr={err!r}")
            if name == "fib_recursive":
                problems = check_generated_c(c_text, "fib_recursive.n3")
                print(("PASS " if not problems else "FAIL ")
                      + "generated_c_fib_descriptor")
                for problem in problems:
                    failures += 1
                    print(f"  {problem}")
    if failures:
        print(f"{failures} failure(s)")
        return 1
    if not dump:
        print(f"all {len(CASES) + 1} cases pass")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
