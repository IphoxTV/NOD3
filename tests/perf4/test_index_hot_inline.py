#!/usr/bin/env python3
"""Perf4 differentials: exact-int index on an unknown-kind collection
(n3g_get_i from the postfix operator, the nested a[i][k] shape) and
the N3G_HOT forced-inline runtime helpers must keep the exact
semantics of the generic boxed path: values, error messages and
precedence, evaluation order under mutation, closure dispatch,
recursion depth, GC roots across allocating closures.

Each case is a whole program; expected = (exit code, stdout,
stderr substring). Run: python3 tests/perf4/test_index_hot_inline.py
--dump prints actual results instead of asserting (used to diff
against a baseline compiler via NOD3C_OVERRIDE / NOD3_INCLUDE_OVERRIDE).
"""
from __future__ import annotations
import os, pathlib, shutil, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
COMPILER = os.environ.get("NOD3C_OVERRIDE") or str(
    ROOT / "build_general" / ("nod3c.exe" if os.name == "nt" else "nod3c"))
INCLUDE = os.environ.get("NOD3_INCLUDE_OVERRIDE") or str(ROOT / "include")
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}

CASES = {
    # --- nested index values (unknown element kind after first index)
    "nested_values": ("""
fn main() -> int {
    var a = list(list(1, 2), list(3, 4));
    var i: int = 1;
    print(a[i][0] + a[0][i] * 10);
    var x: int = a[i][i];
    print(x);
    print(a[0][0] + 0.5);
    return 0;
}
""", (0, "23\n4\n1.5\n", "")),
    "nested_string_element": ("""
fn main() -> int {
    var a = list(list("x", "y"));
    var i: int = 1;
    print(a[0][i]);
    return 0;
}
""", (0, "y\n", "")),
    "any_container": ("""
fn main() -> int {
    var a: any = list(10, 20, 30);
    var i: int = 2;
    print(a[i]);
    a = map();
    print(a["missing"]);
    return 0;
}
""", (0, "30\nnil\n", "")),
    # --- errors: same messages as the generic boxed path
    "err_nested_oob": ("""
fn main() -> int {
    var a = list(list(1));
    var i: int = 5;
    print(a[0][i]);
    return 0;
}
""", (2, "", "list index out of bounds")),
    "err_nested_negative": ("""
fn main() -> int {
    var a = list(list(1));
    var i: int = 0 - 1;
    print(a[0][i]);
    return 0;
}
""", (2, "", "invalid index")),
    "err_nested_huge": ("""
fn main() -> int {
    var a = list(list(1));
    var i: int = 10000001;
    print(a[0][i]);
    return 0;
}
""", (2, "", "invalid index")),
    "err_map_int_index": ("""
fn main() -> int {
    var a = list(map());
    var i: int = 0;
    print(a[0][i]);
    return 0;
}
""", (2, "", "expected a string")),
    "err_index_number": ("""
fn main() -> int {
    var a = list(5);
    var i: int = 0;
    print(a[0][i]);
    return 0;
}
""", (2, "", "indexing requires list or map")),
    # fractional pair index on unknown base keeps the generic error
    # (the get_i lever is exact-only for exactly this case)
    "err_fractional_pair_index": ("""
fn main() -> int {
    var a = list(list(10, 20, 30));
    let b: list = list(1.5);
    print(a[0][b[0] + 0]);
    return 0;
}
""", (2, "", "invalid index")),
    # --- evaluation order: container before index, mutation via capture
    "eval_order": ("""
fn main() -> int {
    var a = list(list(1, 2), list(3, 4));
    var i: int = 0;
    let bump = fn() -> int { i = 1; return 1; };
    print(a[i][bump()]);
    print(i);
    return 0;
}
""", (0, "2\n1\n", "")),
    "eval_order_container_swap": ("""
fn main() -> int {
    var a = list(list(1, 2));
    var i: int = 1;
    let swap = fn() -> int { a = list(list(9, 9)); return 0; };
    print(a[swap()][i]);
    return 0;
}
""", (0, "2\n", "")),
    # --- closure dispatch through the hot helpers
    "closure_capture_counter": ("""
fn main() -> int {
    var n: int = 0;
    let inc = fn() -> int { n = n + 1; return n; };
    print(inc()); print(inc()); print(n);
    return 0;
}
""", (0, "1\n2\n2\n", "")),
    "err_closure_arity": ("""
fn main() -> int { let f = fn(x: int) -> int { return x; }; print(f(1, 2)); return 0; }
""", (2, "", "arity")),
    "err_closure_nonfn": ("""
fn main() -> int { var f: any = 5; print(f(1)); return 0; }
""", (2, "", "type mismatch: expected fn")),
    "err_closure_recursion": ("""
fn main() -> int {
    var f: any = nil;
    f = fn(n: int) -> int { return f(n + 1); };
    print(f(0)); return 0;
}
""", (2, "", "recursion depth exceeded")),
    # allocating closure: GC roots (env/args) survive collections
    "closure_gc_roots": ("""
fn main() -> int {
    let keep: list = list("alive", 42);
    let f = fn(x: int) -> int {
        var junk = list();
        var i: int = 0;
        while (i < 2000) { push(junk, list(i, "padpadpad")); i = i + 1; }
        return x + keep[1];
    };
    var total: int = 0;
    var j: int = 0;
    while (j < 50) { total = total + f(j); j = j + 1; }
    print(total);
    print(keep[0]);
    return 0;
}
""", (0, "3325\nalive\n", "")),
    # native recursion: depth limit and checked arithmetic unchanged
    "err_fib_recursion": ("""
fn dive(n: int) -> int { if (n > 1000000) { return n; } return dive(n + 1); }
fn main() -> int { print(dive(0)); return 0; }
""", (2, "", "recursion depth exceeded")),
    "fib_values": ("""
fn fib(n: int) -> int {
    if (n <= 1) { return n; }
    return fib(n - 1) + fib(n - 2);
}
fn main() -> int { print(fib(20)); return 0; }
""", (0, "6765\n", "")),
}


def build_run(name, src, tmp):
    source = tmp / (name + ".n3"); c = tmp / (name + ".c")
    exe = tmp / (name + (".exe" if os.name == "nt" else ""))
    source.write_text(src, encoding="utf-8")
    p = subprocess.run([COMPILER, "--general", str(source), str(c)],
                       capture_output=True, text=True, env=ENV, cwd=ROOT)
    if p.returncode != 0:
        return ("nod3c-fail", p.stdout, p.stderr)
    cc = os.environ.get("CC") or next(
        (x for x in ("cc", "gcc", "clang") if shutil.which(x)), None)
    assert cc, "no C compiler"
    cmd = [cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
           "-I" + INCLUDE, str(c), "-o", str(exe)]
    if os.name != "nt":
        cmd += ["-lm", "-ldl"] if sys.platform.startswith("linux") else ["-lm"]
    p = subprocess.run(cmd, capture_output=True, text=True, env=ENV, cwd=ROOT)
    if p.returncode != 0:
        return ("cc-fail", p.stdout, p.stderr)
    p = subprocess.run([str(exe)], capture_output=True, text=True,
                       env=ENV, cwd=ROOT, timeout=30)
    return (p.returncode, p.stdout, p.stderr)


def main():
    dump = "--dump" in sys.argv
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
                print(f"  expected rc={exp_rc} stdout={exp_out!r} "
                      f"stderr~{exp_err!r}")
                print(f"  actual   rc={rc} stdout={out!r} stderr={err!r}")
    if failures:
        print(f"{failures} failure(s)")
        return 1
    print(f"all {len(CASES)} cases pass" if not dump else "dump done")
    return 0


if __name__ == "__main__":
    sys.exit(main())
