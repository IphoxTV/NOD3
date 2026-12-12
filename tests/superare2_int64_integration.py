#!/usr/bin/env python3
"""SUPERARE2 blocco1: int64 locals boundary integration.

Every expected (exit, stdout, stderr) triple was captured from
the pre-blocco compiler (double int storage) on the same
sources: int64 storage, range analysis, fused checks and the
counting-loop idiom must be semantics-identical, including
intermediate crossing of +/-(2^53-1) with cancellation back
into range, negative bounds, division/modulo signs and
errors, idiom guard rejection falling back to the checked
loop, recursion depth and error traces. Maturita2 A: runtime
traces gained (file:line) per frame plus a frames-total line
past 12 frames; expected traces below are expanded with the
case file path (every source is one line) in main().
"""
import os, pathlib, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
COMPILER = ROOT / "build_general" / "nod3c"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}

CASES = [
    ('bound_print', 'fn main() -> int { let b: int = 9007199254740991; print(b == 9007199254740991); print(b + 1 == 9007199254740992); print(b + 2 == 9007199254740992); print(b + 3 == 9007199254740994); return 0; }', 0, 'true\ntrue\ntrue\ntrue', ''),
    ('bound_int_error', 'fn main() -> int { let b: int = 9007199254740991; var x: int = b + 1; print(x); return 0; }', 2, '', '[NOD3 runtime] type mismatch: expected int\n  at main()'),
    ('cancel_pos', 'fn main() -> int { let b: int = 9007199254740991; var x: int = (b + 2) - 2; print(x == 9007199254740990); print(x == b); var y: num = (b + 2) - 2; print(y == 9007199254740990); return 0; }', 0, 'true\nfalse\ntrue', ''),
    ('cancel_neg', 'fn main() -> int { let b: int = 9007199254740991; var x: int = (-b - 2) + 2; print(x == -9007199254740990); print(x == -b); print(-b - 1 == -9007199254740992); return 0; }', 0, 'true\nfalse\ntrue', ''),
    ('neg_bound_error', 'fn main() -> int { let b: int = 9007199254740991; var x: int = -b - 1; print(x); return 0; }', 2, '', '[NOD3 runtime] type mismatch: expected int\n  at main()'),
    ('mul_cross', 'fn main() -> int { var x: num = 3037000500 * 3037000500; print(x); var y: int = 94906265 * 94906265; print(y == 9007199136250225); return 0; }', 0, '9.22337203700025e+18\ntrue', ''),
    ('mul_int_error', 'fn main() -> int { var x: int = 94906266 * 94906266; print(x); return 0; }', 2, '', '[NOD3 runtime] type mismatch: expected int\n  at main()'),
    ('mul_cancel', 'fn main() -> int { let b: int = 9007199254740991; var x: num = (b * 2) / 2; print(x == b); print((b * 3) % 7); return 0; }', 0, 'true\n1', ''),
    ('div_mod', 'fn main() -> int { print(7 / 2); print(-7 / 2); print(7 % 3); print(-7 % 3); print(7 % -3); print(-7 % -3); return 0; }', 0, '3.5\n-3.5\n1\n-1\n1\n-1', ''),
    ('div_zero', 'fn main() -> int { var x: int = 7; print(x / 0); return 0; }', 2, '', '[NOD3 runtime] division by zero\n  at main()'),
    ('mod_zero', 'fn main() -> int { var x: int = 7; print(x % 0); return 0; }', 2, '', '[NOD3 runtime] modulo by zero\n  at main()'),
    ('mod_nonint', 'fn main() -> int { print(7.5 % 2); return 0; }', 2, '', '[NOD3 runtime] modulo needs integers\n  at main()'),
    ('mod_huge', 'fn main() -> int { let b: int = 9007199254740991; print((b + 2) % 3); print(b % 2); print(-b % 2); return 0; }', 0, '2\n1\n-1', ''),
    ('cmp_cross', 'fn main() -> int { let b: int = 9007199254740991; print((b + 2) == 9007199254740992); print((b + 2) > (b + 1)); print((b + 1) > b); print(-b - 2 == -9007199254740992); return 0; }', 0, 'true\nfalse\ntrue\ntrue', ''),
    ('eq_mixed', 'fn main() -> int { var x: int = 5; var y: num = 5.0; print(x == y); print(x == 5); print(x != "a"); print(x == "a"); return 0; }', 0, 'true\ntrue\nfalse\nfalse', ''),
    ('idiom_basic', 'fn main() -> int { var acc: int = 0; var i: int = 1; var n: int = 100; while (i <= n) { acc = acc + i; i = i + 1; } print(acc); print(i); return 0; }', 0, '5050\n101', ''),
    ('idiom_lt_step', 'fn main() -> int { var acc: int = 0; var i: int = 0; var n: int = 100; while (i < n) { acc = acc + i; i = i + 7; } print(acc); print(i); return 0; }', 0, '735\n105', ''),
    ('idiom_sub', 'fn main() -> int { var acc: int = 1000; var i: int = 1; var n: int = 10; while (n >= i) { acc = acc - i; i = i + 1; } print(acc); print(i); return 0; }', 0, '945\n11', ''),
    ('idiom_neg', 'fn main() -> int { var acc: int = 0; var i: int = -50; var n: int = 50; while (i <= n) { acc = acc + i; i = i + 1; } print(acc); print(i); return 0; }', 0, '0\n51', ''),
    ('idiom_zero', 'fn main() -> int { var acc: int = 5; var i: int = 10; var n: int = 3; while (i <= n) { acc = acc + i; i = i + 1; } print(acc); print(i); return 0; }', 0, '5\n10', ''),
    ('idiom_overflow_acc', 'fn main() -> int { var acc: int = 9007199254740986; var i: int = 1; var n: int = 10; while (i <= n) { acc = acc + i; i = i + 1; } print(acc); return 0; }', 2, '', '[NOD3 runtime] type mismatch: expected int\n  at main()'),
    ('idiom_overflow_i', 'fn main() -> int { var acc: int = 0; var i: int = 9007199254740991; var n: int = 9007199254740991; while (i <= n) { acc = acc + i; i = i + 1; } print(acc); return 0; }', 2, '', '[NOD3 runtime] type mismatch: expected int\n  at main()'),
    ('idiom_fallback_error', 'fn main() -> int { var acc: int = 0; var i: int = -9007199254740991; var n: int = -9007199254740990; while (i <= n) { acc = acc + i; i = i + 1; } print(acc); return 0; }', 2, '', '[NOD3 runtime] type mismatch: expected int\n  at main()'),
    ('idiom_guard_reject_ok', 'fn main() -> int { var acc: int = 9007199254740991 - 1000; var i: int = -100; var n: int = 100; while (i <= n) { acc = acc + i; i = i + 1; } print(acc == 9007199254740991 - 1000); print(i); return 0; }', 0, 'true\n101', ''),
    ('lcg', 'fn main() -> int { var x: int = 12345; var i: int = 0; var acc: int = 0; while (i < 100000) { x = (x * 1103515245 + 12345) % 2147483648; acc = acc + x % 1000; i = i + 1; } print(x); print(acc); return 0; }', 0, '1777412096\n49220872', ''),
    ('fib_bound', 'fn f(n: int) -> int { if (n <= 1) { return n; } return f(n - 1) + f(n - 2); } fn main() -> int { print(f(30)); print(f(-5)); return 0; }', 0, '832040\n-5', ''),
    ('return_overflow', 'fn f() -> int { let b: int = 9007199254740991; return b + 1; } fn main() -> int { print(f()); return 0; }', 2, '', '[NOD3 runtime] type mismatch: expected int\n  at f()\n  at main()'),
    ('param_overflow', 'fn f(n: int) -> int { return n; } fn main() -> int { let b: int = 9007199254740991; print(f(b + 1)); return 0; }', 2, '', '[NOD3 runtime] type mismatch: expected int\n  at main()'),
    ('num_mix', 'fn main() -> int { var x: int = 7; var y: num = 2.5; print(x + y); print(x * y); var z: int = x + 1; print(z); print(abs(0 - x)); print(floor(y)); print(ceil(y)); return 0; }', 0, '9.5\n17.5\n8\n7\n2\n3', ''),
    ('len_index', 'fn main() -> int { let a: list = list(10, 20, 30); var i: int = 0; var acc: int = 0; while (i < len(a)) { acc = acc + a[i]; i = i + 1; } print(acc); print(len(a)); print(get(a, 1)); return 0; }', 0, '60\n3\n20', ''),
    ('index_oob', 'fn main() -> int { let a: list = list(1, 2); var i: int = 5; print(a[i]); return 0; }', 2, '', '[NOD3 runtime] list index out of bounds\n  at main()'),
    ('index_neg', 'fn main() -> int { let a: list = list(1, 2); var i: int = 0 - 1; print(a[i]); return 0; }', 2, '', '[NOD3 runtime] invalid index\n  at main()'),
    ('recursion_depth', 'fn f(n: int) -> int { if (n > 1000) { return n; } return f(n + 1); } fn main() -> int { print(f(0)); return 0; }', 2, '', '[NOD3 runtime] recursion depth exceeded\n  at f()\n  at f()\n  at f()\n  at f()\n  at f()\n  at f()\n  at f()\n  at f()\n  at f()\n  at f()\n  at f()\n  at f()'),
    ('error_trace', 'fn g(n: int) -> int { var x: int = n; return x / (n - n); } fn f(n: int) -> int { return g(n); } fn main() -> int { print(f(3)); return 0; }', 2, '', '[NOD3 runtime] division by zero\n  at g()\n  at f()\n  at main()'),
    ('shadow_int', 'fn main() -> int { var x: int = 1; { var x: int = 2; print(x); } print(x); return 0; }', 0, '2\n1', ''),
    ('closure_int', 'fn main() -> int { var x: int = 10; let f: fn = fn() -> int { return x + 1; }; print(f()); return 0; }', 0, '11', ''),
    ('boxed_sum', 'fn main() -> int { let a: list = list(10, 20, 30); var acc: int = 5; acc = acc + a[1]; print(acc); acc = a[2] - acc; print(acc); acc = acc * a[0]; print(acc); return 0; }', 0, '25\n5\n50', ''),
    ('boxed_sum_nonint', 'fn main() -> int { let a: list = list(2.5); var acc: int = 5; acc = acc + a[0]; print(acc); return 0; }', 2, '', '[NOD3 runtime] type mismatch: expected int\n  at main()'),
    ('boxed_sum_str', 'fn main() -> int { let a: list = list("x"); var acc: int = 5; acc = acc + a[0]; print(acc); return 0; }', 2, '', '[NOD3 runtime] expected a number\n  at main()'),
    ('boxed_sum_num', 'fn main() -> int { let a: list = list(2.5); var acc: int = 5; var y: num = acc + a[0]; print(y); return 0; }', 0, '7.5', ''),
    ('boxed_sum_huge', 'fn main() -> int { let a: list = list(9007199254740991); var acc: int = 5; acc = acc + a[0]; print(acc); return 0; }', 2, '', '[NOD3 runtime] type mismatch: expected int\n  at main()'),
]

def main():
    if not COMPILER.exists():
        subprocess.run(["make", "-s"], cwd=ROOT, check=True)
    passed = 0
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        for name, src, want_rc, want_out, want_err in CASES:
            s, c, exe = td/(name+".n3"), td/(name+".c"), td/name
            s.write_text(src)
            p = subprocess.run([str(COMPILER), "--general", str(s), str(c)],
                               capture_output=True, text=True, env=ENV)
            assert p.returncode == 0, (name, p.stderr)
            p = subprocess.run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                                "-Werror", f"-I{ROOT}/include", str(c),
                                "-o", str(exe), "-lm"],
                               capture_output=True, text=True)
            assert p.returncode == 0, (name, p.stderr)
            p = subprocess.run([str(exe)], capture_output=True, text=True,
                               timeout=30)
            got = (p.returncode, p.stdout.strip(), p.stderr.strip())
            # Maturita2 A trace format: at fn() (file:line), and
            # a frames-total line when more than 12 frames print.
            want_err = want_err.replace("()", f"() ({s}:1)")
            if name == "recursion_depth":
                want_err += "\n  ... (256 frames total)"
            want = (want_rc, want_out, want_err)
            assert got == want, (name, got, want)
            passed += 1
    print(f"[PASS] SUPERARE2 int64 boundaries: {passed}/{len(CASES)}")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
