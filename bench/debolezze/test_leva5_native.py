#!/usr/bin/env python3
"""Leva5 hostile/differential tests for typed native declarations.

Old behaviour (backup-debolezze-leva5): a wrong declared signature
for a libc/libm symbol segfaulted or read garbage (strlen -> str
SIGSEGV, hypot with one declared parameter, strcmp -> int giving
4294967295 for -1 because C int was read as long long, sinf through
a double prototype giving 1). New: known libc/libm signatures are
checked at compile time and called through the true C signature
with boundary conversions; unknown libraries/symbols keep the
declared mapping (trusted FFI). Also: bounded str-return scan,
versioned-soname-first candidate order, data-symbol rejection,
variadic fixed-parameters-only, agent/capability/PE64-adjacent
rejections already in place, and legitimate FFI unchanged.

Usage:
  python3 bench/debolezze/test_leva5_native.py [--bench]
Exit 0 = all checks passed.
"""
from __future__ import annotations

import os
import pathlib
import statistics
import subprocess
import sys
import tempfile
import time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
OLD = pathlib.pathlib.Path(os.environ.get("NOD3_OLD_TREE",
        "backup-debolezze-leva5"))
FAILURES: list[str] = []
CHECKS = 0


def check(name: str, cond: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    print(f"  {'ok  ' if cond else 'FAIL'} {name}"
          + ("" if cond else f" {detail}"))
    if not cond:
        FAILURES.append(name)


def build(tmp: pathlib.Path, name: str, source: str,
          old: bool = False, cc: str = "gcc") -> pathlib.Path:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    gen = tmp / f"{name}.c"
    nod3c = OLD / "nod3c-old" if old else ROOT / "build_general/nod3c"
    proc = subprocess.run([str(nod3c), "--general", str(src), str(gen)],
                          capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(f"{name}: nod3c failed:\n{proc.stderr}")
    exe = tmp / name
    inc = OLD / "include" if old else ROOT / "include"
    proc = subprocess.run(
        [cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
         f"-I{inc}", str(gen), "-o", str(exe), "-lm", "-ldl"],
        capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(f"{name}: cc failed:\n{proc.stderr}")
    return exe


def run(exe: pathlib.Path, env: dict | None = None,
        cwd: pathlib.Path | None = None) -> tuple[int, str, str]:
    proc = subprocess.run([str(exe)], capture_output=True, text=True,
                          env=env, cwd=cwd, timeout=30)
    return proc.returncode, proc.stdout, proc.stderr


def compile_error(tmp: pathlib.Path, name: str, source: str,
                  extra: dict[str, str] | None = None) -> str:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    for rel, content in (extra or {}).items():
        (tmp / rel).write_text(content, encoding="utf-8")
    proc = subprocess.run(
        [str(ROOT / "build_general/nod3c"), "--check", str(src)],
        capture_output=True, text=True)
    return proc.stderr if proc.returncode != 0 else ""


# Legitimate programs: old and new must agree byte-for-byte.
LEGIT = {
    "hypot_strlen": """
capabilities native;
native fn c_hypot(x: num, y: num) -> num from "m" symbol "hypot";
native fn c_strlen(s: str) -> int from "c" symbol "strlen";
fn main() -> int { print(c_hypot(3, 4), c_strlen("nod3")); return 0; }
""",
    "strcmp_equal_fnvalue": """
capabilities native;
native fn c_strcmp(a: str, b: str) -> int from "c" symbol "strcmp";
fn main() -> int {
    let f: fn = c_strcmp;
    print(c_strcmp("a", "a"), f("x", "x"));
    return 0;
}
""",
    "discard_nil": """
capabilities native;
native fn c_hypot(x: num, y: num) -> nil from "m" symbol "hypot";
fn main() -> int { print(c_hypot(3, 4)); return 0; }
""",
    "math_mix": """
capabilities native;
native fn c_sin(x: num) -> num from "m" symbol "sin";
native fn c_pow(x: num, y: num) -> num from "m" symbol "pow";
native fn c_abs(x: int) -> int from "c" symbol "abs";
fn main() -> int {
    print(c_sin(0), c_pow(2, 10), c_abs(0 - 7));
    return 0;
}
""",
    "missing_lib": """
capabilities native;
native fn nope(x: num) -> num from "nod3_no_such_lib_xyz" symbol "nope";
fn main() -> int { print(nope(1)); return 0; }
""",
    "missing_symbol": """
capabilities native;
native fn nope(x: num) -> num from "m" symbol "nod3_no_such_symbol_xyz";
fn main() -> int { print(nope(1)); return 0; }
""",
    "getenv_null": """
capabilities native;
native fn f(s: str) -> str from "c" symbol "getenv";
fn main() -> int { print(f("NOD3_NOPE_XYZ")); return 0; }
""",
    "system_correct": """
capabilities native;
native fn f(s: str) -> int from "c" symbol "system";
fn main() -> int { print(f("true")); return 0; }
""",
}

# Hostile/wrong declarations: compile error now, garbage/segfault before.
REJECT = {
    "strlen_str_segfault": (
        'capabilities native;\n'
        'native fn f(s: str) -> str from "c" symbol "strlen";\n'
        'fn main() -> int { print(f("hello")); return 0; }',
        "native signature mismatch"),
    "hypot_one_param": (
        'capabilities native;\n'
        'native fn f(x: num) -> num from "m" symbol "hypot";\n'
        'fn main() -> int { print(f(3)); return 0; }',
        "native signature mismatch"),
    "hypot_str_args": (
        'capabilities native;\n'
        'native fn f(a: str, b: str) -> num from "m" symbol "hypot";\n'
        'fn main() -> int { print(f("a", "b")); return 0; }',
        "native signature mismatch"),
    "sin_int_return": (
        'capabilities native;\n'
        'native fn f(x: num) -> int from "m" symbol "sin";\n'
        'fn main() -> int { print(f(1)); return 0; }',
        "native signature mismatch"),
    "exit_str_int": (
        'capabilities native;\n'
        'native fn f(x: str) -> int from "c" symbol "exit";\n'
        'fn main() -> int { return 0; }',
        "native signature mismatch"),
    "printf_variadic_extra": (
        'capabilities native;\n'
        'native fn f(s: str, x: num) -> int from "c" symbol "printf";\n'
        'fn main() -> int { print(f("%f", 1.5)); return 0; }',
        "variadic"),
    "data_stdin": (
        'capabilities native;\n'
        'native fn f() -> int from "c" symbol "stdin";\n'
        'fn main() -> int { print(f()); return 0; }',
        "data object"),
    "sinl_long_double": (
        'capabilities native;\n'
        'native fn f(x: num) -> num from "m" symbol "sinl";\n'
        'fn main() -> int { print(f(1)); return 0; }',
        "long double"),
    "lib_traversal": (
        'capabilities native;\n'
        'native fn f(x: num) -> num from "../evil" symbol "f";\n'
        'fn main() -> int { return 0; }',
        "base name"),
    "lib_slash": (
        'capabilities native;\n'
        'native fn f(x: num) -> num from "a/b" symbol "f";\n'
        'fn main() -> int { return 0; }',
        "base name"),
    "lib_backslash": (
        'capabilities native;\n'
        'native fn f(x: num) -> num from "a\\\\b" symbol "f";\n'
        'fn main() -> int { return 0; }',
        "base name"),
    "symbol_inject": (
        'capabilities native;\n'
        'native fn f(x: num) -> num from "m" symbol "hypot$";\n'
        'fn main() -> int { return 0; }',
        "C identifier"),
    "no_capability": (
        'native fn f(x: num, y: num) -> num from "m" symbol "hypot";\n'
        'fn main() -> int { print(f(3, 4)); return 0; }',
        "requires capabilities native"),
    "legacy_no_cap": (
        'capabilities file_read;\n'
        'native fn f(x: num, y: num) -> num from "m" symbol "hypot";\n'
        'fn main() -> int { print(f(3, 4)); return 0; }',
        "requires capabilities native"),
    "agent_native": (
        'intent agent;\ncapabilities native;\n'
        'native fn f(x: num, y: num) -> num from "m" symbol "hypot";\n'
        'fn main() -> int { print(f(3, 4)); return 0; }',
        "intent agent refuses"),
    "arity_call": (
        'capabilities native;\n'
        'native fn f(x: num, y: num) -> num from "m" symbol "hypot";\n'
        'fn main() -> int { print(f(3)); return 0; }',
        "wrong function arity"),
    "type_call_known": (
        'capabilities native;\n'
        'native fn f(x: num, y: num) -> num from "m" symbol "hypot";\n'
        'fn main() -> int { print(f("3", 4)); return 0; }',
        "type mismatch"),
}

CUSTOM_LIB = r"""
#include <stdlib.h>
#include <string.h>
long long leva5_add(long long a, long long b) { return a + b; }
int leva5_neg(void) { return -3; }
float leva5_half(float x) { return x / 2.0f; }
const char* leva5_word(void) { return "leva5"; }
const char* leva5_null(void) { return NULL; }
const char* leva5_big(void) {
    static char* buf;
    if (!buf) { buf = malloc(2*1024*1024 + 1);
                memset(buf, 'a', 2*1024*1024); buf[2*1024*1024] = 0; }
    return buf;
}
const char* leva5_exact(void) {
    static char* buf;
    if (!buf) { buf = malloc(1024*1024 + 1);
                memset(buf, 'b', 1024*1024); buf[1024*1024] = 0; }
    return buf;
}
double leva5_inf(void) { return 1.0/0.0; }
"""


def main() -> int:
    bench = "--bench" in sys.argv
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)

        print("differential legitimate (old vs new):")
        for name, src in LEGIT.items():
            new = run(build(tmp, f"new_{name}", src))
            old = run(build(tmp, f"old_{name}", src, old=True))
            # normalise only the new_/old_ source-file prefix in traces
            norm = lambda r: (r[0], r[1],
                              r[2].replace("new_", "X_")
                                  .replace("old_", "X_"))
            check(name, norm(new) == norm(old), f"new={new} old={old}")

        print("hostile declarations rejected at compile time:")
        for name, (src, needle) in REJECT.items():
            err = compile_error(tmp, f"rej_{name}", src)
            check(name, needle in err, err[:200])

        err = compile_error(
            tmp, "rej_import",
            'import "n5.n3";\ncapabilities native;\n'
            'fn main() -> int { print(go()); return 0; }',
            {"n5.n3": 'native fn h(x: num, y: num) -> num from "m" '
                      'symbol "hypot";\nfn go() { return h(3, 4); }'})
        check("native in import rejected",
              "main source file" in err, err[:200])

        print("known-signature adaptation (was garbage, now exact):")
        cases = {
            "strcmp_sign": ("""
capabilities native;
native fn f(a: str, b: str) -> int from "c" symbol "strcmp";
fn main() -> int { print(f("a", "b"), f("b", "a"), f("a", "a")); return 0; }
""", "-1 1 0\n"),
            "sinf_float": ("""
capabilities native;
native fn f(x: num) -> num from "m" symbol "sinf";
fn main() -> int { print(f(1)); return 0; }
""", "0.841470956802368\n"),
            "handle_fopen": ("""
capabilities native;
native fn fo(a: str, b: str) -> int from "c" symbol "fopen";
native fn fc(h: int) -> int from "c" symbol "fclose";
fn main() -> int {
    let h: int = fo("/etc/hostname", "r");
    print(h != 0, fc(h));
    return 0;
}
""", "true 0\n"),
            "getenv_bool": ("""
capabilities native;
native fn f(s: str) -> bool from "c" symbol "getenv";
fn main() -> int { print(f("PATH"), f("NOD3_NOPE_XYZ")); return 0; }
""", "true false\n"),
            "printf_fixed_only": ("""
capabilities native;
native fn f(s: str) -> int from "c" symbol "printf";
fn main() -> int { print(f("hi\\n")); return 0; }
""", "hi\n3\n"),
            "cross_lib": ("""
capabilities native;
native fn a(s: str) -> int from "m" symbol "strlen";
native fn b(x: num, y: num) -> num from "c" symbol "hypot";
fn main() -> int { print(a("abcd"), b(3, 4)); return 0; }
""", "4 5\n"),
        }
        for name, (src, want) in cases.items():
            rc, out, err = run(build(tmp, name, src))
            check(name, rc == 0 and out == want,
                  f"rc={rc} out={out!r} err={err[:160]!r}")

        print("runtime boundary defined errors:")
        runtime = {
            "putchar_range": ("""
capabilities native;
native fn f(c: int) -> int from "c" symbol "putchar";
fn main() -> int { print(f(4294967361)); return 0; }
""", "out of range for C int"),
            "srand_negative": ("""
capabilities native;
native fn f(c: int) -> nil from "c" symbol "srand";
fn main() -> int { f(0 - 1); print("ok"); return 0; }
""", "out of range for C unsigned int"),
            "exp_nonfinite": ("""
capabilities native;
native fn f(x: num) -> num from "m" symbol "exp";
fn main() -> int { print(f(1000)); return 0; }
""", "native num return non-finite"),
            "dyn_type": ("""
capabilities native;
native fn f(s: str) -> int from "c" symbol "strlen";
fn main() -> int {
    var m: map = map(); set(m, "v", 42);
    print(f(m["v"]));
    return 0;
}
""", "type mismatch: expected str"),
            "dyn_int_frac": ("""
capabilities native;
native fn f(a: str, b: str, n: int) -> int from "c" symbol "strncmp";
fn main() -> int {
    var m: map = map(); set(m, "v", 1.5);
    print(f("a", "a", m["v"]));
    return 0;
}
""", "type mismatch: expected int"),
        }
        for name, (src, needle) in runtime.items():
            rc, out, err = run(build(tmp, name, src))
            check(name, rc == 2 and needle in err,
                  f"rc={rc} err={err[:200]!r}")

        print("unknown library: declared mapping trusted, bounded str:")
        lib_src = tmp / "leva5lib.c"
        lib_src.write_text(CUSTOM_LIB, encoding="utf-8")
        subprocess.run(["gcc", "-O2", "-shared", "-fPIC", str(lib_src),
                        "-o", str(tmp / "libleva5test.so")], check=True)
        env = dict(os.environ, LD_LIBRARY_PATH=str(tmp))
        custom = {
            "custom_add_word": ("""
capabilities native;
native fn add(a: int, b: int) -> int from "leva5test" symbol "leva5_add";
native fn word() -> str from "leva5test" symbol "leva5_word";
fn main() -> int { print(add(20, 22), word()); return 0; }
""", 0, "42 leva5\n", ""),
            "custom_null": ("""
capabilities native;
native fn f() -> str from "leva5test" symbol "leva5_null";
fn main() -> int { print(f()); return 0; }
""", 2, "", "native_null_return"),
            "custom_big_bounded": ("""
capabilities native;
native fn f() -> str from "leva5test" symbol "leva5_big";
fn main() -> int { print(len(f())); return 0; }
""", 2, "", "native str return too large"),
            "custom_exact_1mib": ("""
capabilities native;
native fn f() -> str from "leva5test" symbol "leva5_exact";
fn main() -> int { print(len(f())); return 0; }
""", 0, "1048576\n", ""),
            "custom_inf": ("""
capabilities native;
native fn f() -> num from "leva5test" symbol "leva5_inf";
fn main() -> int { print(f()); return 0; }
""", 2, "", "native num return non-finite"),
        }
        for name, (src, want_rc, want_out, needle) in custom.items():
            rc, out, err = run(build(tmp, name, src), env=env)
            check(name, rc == want_rc and out == want_out
                  and needle in err,
                  f"rc={rc} out={out!r} err={err[:200]!r}")

        # cwd must not shadow: library only in cwd, no LD_LIBRARY_PATH
        exe = build(tmp, "cwd_shadow", """
capabilities native;
native fn add(a: int, b: int) -> int from "leva5test" symbol "leva5_add";
fn main() -> int { print(add(1, 2)); return 0; }
""")
        clean_env = {k: v for k, v in os.environ.items()
                     if k != "LD_LIBRARY_PATH"}
        rc, out, err = run(exe, env=clean_env, cwd=tmp)
        check("cwd library not searched (POSIX)",
              rc == 2 and "native_library_unavailable" in err,
              f"rc={rc} out={out!r} err={err[:200]!r}")

        # versioned soname wins over unversioned .so in the same dir
        for suffix, value in ((".so", 1), (".so.3", 3)):
            src_c = tmp / f"ord{suffix}.c"
            src_c.write_text(f"long long leva5_ord(void) "
                             f"{{ return {value}; }}\n", encoding="utf-8")
            subprocess.run(["gcc", "-O2", "-shared", "-fPIC", str(src_c),
                            "-o", str(tmp / f"libleva5ord{suffix}")],
                           check=True)
        exe = build(tmp, "soname_order", """
capabilities native;
native fn f() -> int from "leva5ord" symbol "leva5_ord";
fn main() -> int { print(f()); return 0; }
""")
        rc, out, err = run(exe, env=env)
        check("versioned soname preferred over .so",
              rc == 0 and out == "3\n", f"rc={rc} out={out!r}")

        # generated C is Clang -Werror clean too (known + unknown)
        exe = build(tmp, "clang_known", LEGIT["hypot_strlen"],
                    cc="clang")
        rc, out, err = run(exe)
        check("clang generated C clean + runs",
              rc == 0 and out == "5 4\n", f"rc={rc} out={out!r}")

        if bench:
            print("overhead A/B (interleaved, median of 9):")
            src = """
capabilities native;
native fn c_hypot(x: num, y: num) -> num from "m" symbol "hypot";
native fn c_strlen(s: str) -> int from "c" symbol "strlen";
native fn c_strcmp(a: str, b: str) -> int from "c" symbol "strcmp";
fn main() -> int {
    var total: num = 0;
    var i: int = 0;
    while (i < 300000) {
        total = total + c_hypot(3, 4) + c_strlen("nod3")
              + c_strcmp("a", "a");
        i = i + 1;
    }
    print(total);
    return 0;
}
"""
            exes = {"old": build(tmp, "bench_old", src, old=True),
                    "new": build(tmp, "bench_new", src)}
            times: dict[str, list[float]] = {"old": [], "new": []}
            outs = {}
            for rep in range(9):
                order = ["old", "new"] if rep % 2 == 0 else ["new", "old"]
                for tag in order:
                    t0 = time.perf_counter()
                    rc, out, _ = run(exes[tag])
                    times[tag].append((time.perf_counter() - t0) * 1000)
                    outs[tag] = (rc, out)
            check("bench outputs identical", outs["old"] == outs["new"],
                  f"{outs}")
            for tag in ("old", "new"):
                print(f"  {tag}: median {statistics.median(times[tag]):.1f} ms"
                      f"  reps {[round(t) for t in times[tag]]}")

    print(f"{CHECKS - len(FAILURES)}/{CHECKS} checks passed")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    raise SystemExit(main())
