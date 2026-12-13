#!/usr/bin/env python3
"""Perf residui follow-up differentials: n3g_list_set_i/_num/_d and
unboxed element load (int context / int arithmetic) must keep the
exact semantics of the generic boxed set/get path: values, error
messages, error precedence, evaluation order under mutation through
captured variables, and closure dispatch behaviour.

Each case is a whole program; expected = (exit code, stdout,
stderr substring). Run: python3 tests/perf-residui/test_set_load_closure.py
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
    # --- values: set with computed index, int/double/boxed values
    "set_values": ("""
fn main() -> int {
    let xs: list = list(10, 20, 30, 40);
    var i: int = 1;
    xs[i + 1] = i * 100;
    set(xs, i, 2.5);
    xs[3] = "str";
    xs[0] = true;
    print(xs[0]); print(xs[1]); print(xs[2]); print(xs[3]);
    var any_xs: any = xs;
    set(any_xs, i + 2, 77);
    print(xs[3]);
    let m: map = map();
    m["k"] = 5;
    print(m["k"]);
    return 0;
}
""", (0, "true\n2.5\n100\nstr\n77\n5\n", "")),
    # --- load into int context + int arithmetic, fractional/past-bound
    "load_int_pair": ("""
fn main() -> int {
    let xs: list = list(6, 1.5, 9007199254740992);
    var a: int = xs[0];
    var b: int = get(xs, 0) + 1;
    print(a); print(b);
    print(xs[0] + 1); print(1 + xs[0]);
    print(xs[1] + 1); print(1 + xs[1]);
    print(xs[2] + 0);
    print(xs[0] * 3); print(3 * xs[0] - 1);
    return 0;
}
""", (0, "6\n7\n7\n7\n2.5\n2.5\n9.00719925474099e+15\n18\n17\n", "")),
    # --- evaluation order: container/index/value, mutation via capture
    "eval_order": ("""
fn main() -> int {
    var xs: list = list(1, 2, 3);
    var i: int = 0;
    let bump = fn() -> int { i = 2; return 99; };
    xs[i] = bump();
    print(xs[0]); print(xs[2]);
    let swap = fn() -> int { xs = list(7, 8, 9); return 1; };
    print(xs[swap()]);
    print(xs[1]);
    let idx = fn() -> int { print("idx"); return 0; };
    let val = fn() -> int { print("val"); return 42; };
    set(xs, idx(), val());
    print(xs[0]);
    return 0;
}
""", (0, "99\n3\n2\n8\nidx\nval\n42\n", "")),
    "eval_order_get_pair": ("""
fn main() -> int {
    var xs: list = list(1, 2, 3);
    let swap = fn() -> int { xs = list(7, 8, 9); return 1; };
    print(get(xs, swap()));
    var a: int = get(xs, swap());
    print(a);
    let f = fn() -> int { print("f"); return 0; };
    let g = fn() -> int { print("g"); return 10; };
    print(xs[f()] + g());
    print(g() + xs[f()]);
    return 0;
}
""", (0, "2\n8\nf\ng\n17\ng\nf\n17\n", "")),
    # --- closure: let/var capture, reassignment, shadowing, arity via ok path
    "closure_ok": ("""
fn main() -> int {
    let k: int = 3;
    var n: int = 10;
    let f = fn(x: int) -> int { return x * 2 + k + n; };
    print(f(1));
    n = 20;
    print(f(1));
    var g: any = f;
    g = fn(x: int) -> int { return x + 100; };
    print(g(1));
    print(f(2));
    return 0;
}
""", (0, "15\n25\n101\n27\n", "")),
    # --- errors: bounds / invalid index on set and load
    "err_set_oob": ("""
fn main() -> int { let xs: list = list(1, 2); var i: int = 5; xs[i] = 9; return 0; }
""", (2, "", "list index out of bounds")),
    "err_set_negative": ("""
fn main() -> int { let xs: list = list(1, 2); xs[0 - 1] = 9; return 0; }
""", (2, "", "invalid index")),
    "err_set_huge": ("""
fn main() -> int { let xs: list = list(1, 2); var i: int = 10000001; xs[i] = 9; return 0; }
""", (2, "", "invalid index")),
    "err_set_fractional_idx": ("""
fn main() -> int {
    let xs: list = list(1, 2); let fs: list = list(1.5);
    xs[fs[0] + 0] = 9; return 0;
}
""", (2, "", "invalid index")),
    "err_load_oob_int": ("""
fn main() -> int { let xs: list = list(1); var a: int = xs[3]; print(a); return 0; }
""", (2, "", "list index out of bounds")),
    "err_load_fractional_int": ("""
fn main() -> int { let xs: list = list(1.5); var a: int = xs[0]; print(a); return 0; }
""", (2, "", "type mismatch: expected int")),
    "err_load_string_int": ("""
fn main() -> int { let xs: list = list("a"); var a: int = xs[0]; print(a); return 0; }
""", (2, "", "type mismatch: expected int")),
    "err_load_past_bound_int": ("""
fn main() -> int { let xs: list = list(9007199254740992); var a: int = xs[0]; print(a); return 0; }
""", (2, "", "type mismatch: expected int")),
    "err_pair_string": ("""
fn main() -> int { let xs: list = list("a"); print(xs[0] + 1); return 0; }
""", (2, "", "expected a number")),
    "err_pair_string_r": ("""
fn main() -> int { let xs: list = list("a"); print(1 + xs[0]); return 0; }
""", (2, "", "expected a number")),
    "err_pair_fractional_int_ctx": ("""
fn main() -> int { let xs: list = list(1.5); var a: int = xs[0] + 1; print(a); return 0; }
""", (2, "", "type mismatch: expected int")),
    # --- errors: set on map / non-collection with int index+value
    "err_set_map_int_idx": ("""
fn main() -> int { let m: map = map(); m[0] = 1; return 0; }
""", (2, "", "expected a string")),
    "err_set_any_map_int_idx": ("""
fn main() -> int { var m: any = map(); set(m, 0, 1); return 0; }
""", (2, "", "expected a string")),
    "err_set_num": ("""
fn main() -> int { var x: any = 5; set(x, 0, 1); return 0; }
""", (2, "", "set requires list or map")),
    "err_set_oob_double_value": ("""
fn main() -> int { let xs: list = list(1); xs[9] = 2.5; return 0; }
""", (2, "", "list index out of bounds")),
    # value error beats bounds error (value evaluates first)
    "err_value_before_bounds": ("""
fn main() -> int {
    let xs: list = list(1); var big: num = 1e308;
    xs[9] = big * big; return 0;
}
""", (2, "", "non-finite numeric result")),
    # --- closure errors: arity, non-fn, recursion depth, lambda error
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
    "err_closure_body": ("""
fn main() -> int {
    let xs: list = list(1);
    let f = fn() -> int { var a: int = xs[7]; return a; };
    print(f()); return 0;
}
""", (2, "", "list index out of bounds")),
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
    cmd = [cc, "-O1", "-std=c11", "-Wall", "-Wextra", "-Werror",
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
