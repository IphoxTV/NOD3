#!/usr/bin/env python3
"""Blocco B: typed-local inference integration.

An unannotated let/var with a scalar initializer gets native
storage (int/num/bool) as if annotated, so pi_sum/fib/loop speed
needs no annotations. Contract checked here:
  - annotated and unannotated forms of the same program produce
    identical (exit, stdout, stderr), including the count-loop
    idiom and the one defined divergence from boxed: an inferred
    int assignment leaving +/-(2^53-1) raises the annotated
    "expected int" error instead of rounding into a double;
  - dynamic retyping still works: a var whose assignments are not
    provably of the candidate class demotes to boxed (x="s",
    x=any_expr, x=a[i] accumulation, bool->int), and an int
    candidate widened by a num assignment becomes num (y=y/2);
  - shadowing, lambda captures (celled vars), compound
    assignment, dead-code static acceptance (declared type stays
    "any") and the explicit ": any" opt-out are unchanged;
  - generated C really is native for the inferred forms
    (long long/double/bool slots, count-loop guard emitted) and
    boxed for the demoted forms.
"""
import os, pathlib, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
COMPILER = ROOT / "build_general" / "nod3c"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
CC = os.environ.get("CC", "gcc")

# (name, source, exit, stdout, stderr-substring)
CASES = [
    # --- inference: same output as annotated ---
    ('pisum_unann',
     'fn main() -> int { var s = 0.0; var j = 0; while (j < 50) { var i = 1; while (i <= 1000) { s = s + 1.0 / (i * i); i = i + 1; } j = j + 1; } print(s); return 0; }',
     0, '82.196728334079', ''),
    ('pisum_ann',
     'fn main() -> int { var s: num = 0.0; var j: int = 0; while (j < 50) { var i: int = 1; while (i <= 1000) { s = s + 1.0 / (i * i); i = i + 1; } j = j + 1; } print(s); return 0; }',
     0, '82.196728334079', ''),
    ('fib_loop_unann',
     'fn fib(n: int) -> int { if (n < 2) { return n; } return fib(n - 1) + fib(n - 2); } fn main() -> int { var s = 0; var i = 0; while (i < 20) { s = s + fib(15); i = i + 1; } print(s); return 0; }',
     0, '12200', ''),
    ('count_loop_unann',
     'fn main() -> int { var acc = 0; var i = 1; let n = 100; while (i <= n) { acc = acc + i; i = i + 1; } print(acc); print(i); return 0; }',
     0, '5050\n101', ''),
    ('count_loop_ann',
     'fn main() -> int { var acc: int = 0; var i: int = 1; let n: int = 100; while (i <= n) { acc = acc + i; i = i + 1; } print(acc); print(i); return 0; }',
     0, '5050\n101', ''),
    ('bool_unann',
     'fn main() -> int { var b = 1 < 2; print(b); b = b and false; print(b); b = not b; print(b); var c = true; c = 3 > 4; print(c); return 0; }',
     0, 'true\nfalse\ntrue\nfalse', ''),
    ('num_unann',
     'fn main() -> int { var s = 0.0; s = s + 1; print(s); print(type(s)); var t = 2.5; t = t * 4; print(t); return 0; }',
     0, '1\nnum\n10', ''),
    ('let_scalar',
     'fn g(a: int) -> int { return a + 1; } fn main() -> int { let x = g(41); print(x); let y = 2.5; print(y * 2); let b = x > 10; print(b); let z = x + 1; print(z); return 0; }',
     0, '42\n5\ntrue\n43', ''),
    ('let_nonexact_num',
     'fn main() -> int { let b = 9007199254740991; let y = b + 1; print(y); var w = b + 1; w = w + 1; print(w); return 0; }',
     0, '9.00719925474099e+15\n9.00719925474099e+15', ''),
    ('div_mod_unann',
     'fn main() -> int { var x = 7; print(x / 2); print(x % 3); var y = 0 - 7; print(y / 2); print(y % 3); return 0; }',
     0, '3.5\n1\n-3.5\n-1', ''),
    ('div_zero_unann',
     'fn main() -> int { var x = 7; print(x / 0); return 0; }',
     2, '', '[NOD3 runtime] division by zero'),
    ('nested_assign',
     'fn main() -> int { var x = 0; { x = x + 1; { x = x * 10; } } print(x); return 0; }',
     0, '10', ''),
    ('len_abs_floor_assign',
     'fn main() -> int { let a = list(1, 2, 3); var n = 0; n = len(a); print(n); n = abs(0 - 5); print(n); var s = 0.0; s = floor(2.7); print(s); s = sqrt(16.0); print(s); return 0; }',
     0, '3\n5\n2\n4', ''),
    ('compound_assign',
     'fn main() -> int { var x = 0; x += 1; x += 2; print(x); x *= 10; print(x); return 0; }',
     0, '3\n30', ''),
    # --- widening int -> num ---
    ('widen_div',
     'fn main() -> int { var y = 7; y = y / 2; print(y); y = y + 1; print(y); return 0; }',
     0, '3.5\n4.5', ''),
    ('widen_compound',
     'fn main() -> int { var c = 0; c += 1; c += 0.5; print(c); c /= 3; print(c); return 0; }',
     0, '1.5\n0.5', ''),
    ('widen_overflow_rounds',
     'fn main() -> int { var y = 9007199254740991; y = y + 0.5; print(y); return 0; }',
     0, '9.00719925474099e+15', ''),
    # --- demotion: dynamic retyping preserved ---
    ('demote_str',
     'fn main() -> int { var x = 0; x = "ciao"; print(x); x = 42; print(x); return 0; }',
     0, 'ciao\n42', ''),
    ('demote_bool_to_int',
     'fn main() -> int { var b = true; b = 5; print(b); return 0; }',
     0, '5', ''),
    ('demote_any_param',
     'fn f(v) -> int { var x = 0; x = v; print(x); return 0; } fn main() -> int { f("s"); f(2.5); return 0; }',
     0, 's\n2.5', ''),
    ('demote_index_accum',
     'fn main() -> int { let a = list(2.5); var acc = 5; acc = acc + a[0]; print(acc); return 0; }',
     0, '7.5', ''),
    ('demote_str_concat',
     'fn main() -> int { var x = 0; x = "a" + "b"; print(x); return 0; }',
     0, 'ab', ''),
    ('demote_later_shadow_type',
     'fn main() -> int { var x = 0; { let y = "s"; x = y; } print(x); return 0; }',
     0, 's', ''),
    # --- the one defined divergence: int overflow = annotated ---
    ('overflow_inferred',
     'fn main() -> int { var z = 9007199254740991; z = z + 1; print(z); return 0; }',
     2, '', '[NOD3 runtime] type mismatch: expected int'),
    ('overflow_annotated',
     'fn main() -> int { var z: int = 9007199254740991; z = z + 1; print(z); return 0; }',
     2, '', '[NOD3 runtime] type mismatch: expected int'),
    ('overflow_count_loop_unann',
     'fn main() -> int { var acc = 9007199254740986; var i = 1; let n = 10; while (i <= n) { acc = acc + i; i = i + 1; } print(acc); return 0; }',
     2, '', '[NOD3 runtime] type mismatch: expected int'),
    ('any_opt_out',
     'fn main() -> int { var z: any = 9007199254740991; z = z + 1; print(z); z = "s"; print(z); return 0; }',
     0, '9.00719925474099e+15\ns', ''),
    # --- shadowing ---
    ('shadow_inner_str',
     'fn main() -> int { var x = 1; { var x = "s"; print(x); } x = x + 1; print(x); return 0; }',
     0, 's\n2', ''),
    ('shadow_assign_before_decl',
     'fn main() -> int { var x = 0; { x = x + 1; var x = 10; x = x + 1; print(x); } print(x); return 0; }',
     0, '11\n1', ''),
    ('shadow_let_num',
     'fn main() -> int { var x = 1; { let x = 2.5; print(x); } x = x + 1; print(x); return 0; }',
     0, '2.5\n2', ''),
    # --- lambda captures: celled vars unchanged ---
    ('capture_mutation',
     'fn main() -> int { var c = 0; let f = fn() -> int { c = c + 1; return c; }; print(f()); print(f()); print(c); c = "ora stringa"; print(c); return 0; }',
     0, '1\n2\n2\nora stringa', ''),
    ('capture_let',
     'fn main() -> int { let q = 5; let h = fn() -> int { return q + 1; }; print(h()); return 0; }',
     0, '6', ''),
    ('lambda_fn_locals_correct',
     'fn main() -> int { var s = 0; var i = 0; while (i < 10) { s = s + i; i = i + 1; } let f = fn() -> int { return 1; }; print(s + f()); return 0; }',
     0, '46', ''),
    # --- static acceptance unchanged (declared type stays any) ---
    ('dead_code_type_error',
     'fn g(s: str) -> int { return len(s); } fn main() -> int { var x = 0; if (false) { print(g(x)); print(x + "a"); } print(x); return 0; }',
     0, '0', ''),
    ('for_loop_accum',
     'fn main() -> int { var acc = 0; for v in range(0, 10) { acc = acc + v; } print(acc); return 0; }',
     0, '45', ''),
    # error line attribution: a native bool assignment whose RHS
    # can error (not <num>) must keep its line store
    ('error_line_not_num',
     'fn main() -> int {\n  var x = false;\n  var y = 2.0;\n  x = not y;\n  print(x); return 0; }',
     2, '', 'condition must be bool\n  at main()'),
    ('error_line_not_num_line4',
     'fn main() -> int {\n  var x = false;\n  var y = 2.0;\n  x = not y;\n  print(x); return 0; }',
     2, '', ':4)'),
    ('list_sum_index',
     'fn main() -> int { let a = list(10, 20, 30); var i = 0; var acc = 0; while (i < len(a)) { acc = acc + a[i]; i = i + 1; } print(acc); return 0; }',
     0, '60', ''),
]

# (name, source, substrings that must appear in generated C,
#  substrings that must not appear)
C_CASES = [
    ('c_pisum_native',
     'fn main() -> int { var s = 0.0; var j = 0; while (j < 3) { var i = 1; while (i <= 4) { s = s + 1.0 / (i * i); i = i + 1; } j = j + 1; } print(s); return 0; }',
     ['double n3g_v_', 'long long n3g_v_'], []),
    ('c_count_loop_idiom',
     'fn main() -> int { var acc = 0; var i = 1; let n = 100; while (i <= n) { acc = acc + i; i = i + 1; } print(acc); return 0; }',
     ['long long n3g_v_', 'n3g_count_loop_ok'], []),
    ('c_bool_native',
     'fn main() -> int { var b = true; b = not b; print(b); return 0; }',
     ['int n3g_v_'], []),
    ('c_demote_boxed',
     'fn main() -> int { var x = 0; x = "s"; print(x); return 0; }',
     ['n3g_slots['], ['long long n3g_v_']),
    ('c_any_opt_out_boxed',
     'fn main() -> int { var x: any = 0; x = x + 1; print(x); return 0; }',
     ['n3g_slots['], ['long long n3g_v_']),
    ('c_widen_double',
     'fn main() -> int { var y = 7; y = y / 2; print(y); return 0; }',
     ['double n3g_v_'], ['long long n3g_v_']),
]

def build(td, name, src):
    s, c, exe = td/(name+".n3"), td/(name+".c"), td/name
    s.write_text(src)
    p = subprocess.run([str(COMPILER), "--general", str(s), str(c)],
                       capture_output=True, text=True, env=ENV)
    assert p.returncode == 0, (name, p.stderr)
    return s, c, exe

def main():
    if not COMPILER.exists():
        subprocess.run(["make", "-s"], cwd=ROOT, check=True)
    passed = 0
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        for name, src, want_rc, want_out, want_err in CASES:
            s, c, exe = build(td, name, src)
            p = subprocess.run([CC, "-O2", "-std=c11", "-Wall",
                                "-Wextra", "-Werror",
                                f"-I{ROOT}/include", str(c),
                                "-o", str(exe), "-lm", "-ldl"],
                               capture_output=True, text=True)
            assert p.returncode == 0, (name, p.stderr)
            p = subprocess.run([str(exe)], capture_output=True,
                               text=True, timeout=30)
            assert p.returncode == want_rc, (name, p.returncode,
                                              p.stdout, p.stderr)
            assert p.stdout.strip() == want_out, (name, p.stdout,
                                                   want_out)
            assert want_err in p.stderr, (name, p.stderr, want_err)
            passed += 1
        for name, src, must, must_not in C_CASES:
            s, c, exe = build(td, name, src)
            text = c.read_text()
            for sub in must:
                assert sub in text, (name, 'missing', sub)
            for sub in must_not:
                assert sub not in text, (name, 'unexpected', sub)
            passed += 1
    total = len(CASES) + len(C_CASES)
    print(f"[PASS] inferenza locali tipizzati: {passed}/{total}")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
