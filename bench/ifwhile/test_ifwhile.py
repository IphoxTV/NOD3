#!/usr/bin/env python3
"""Bare if/while conditions: `if cond { }` == `if (cond) { }`.

The sugar pass (gp_sugar_cond_body, shared by General C11 and PE64
IR79 via gp_rewrite_namespaces) inserts the core parentheses, so
both spellings must emit identical core tokens: this test proves it
at the generated-C level (byte-identical) and, when the unified
compiler builds, at the PE64 level (byte-identical .exe), plus the
ambiguity matrix (map literal / lambda / record ctor / parenthesized
first operand) and the defined-error table.

Run: python3 bench/ifwhile/test_ifwhile.py [--no-pe64]
"""
from __future__ import annotations
import os, pathlib, shutil, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
NOD3C = ROOT / "build_general" / "nod3c"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
checks = 0

def run(cmd, cwd=ROOT, timeout=180):
    return subprocess.run([str(c) for c in cmd], cwd=cwd, env=ENV,
                          capture_output=True, text=True, timeout=timeout)

def ensure_nod3c():
    cc = os.environ.get("CC") or next(
        (c for c in ("cc", "gcc", "clang") if shutil.which(c)), None)
    assert cc, "no C compiler"
    NOD3C.parent.mkdir(exist_ok=True)
    p = run([cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
             "-I", ROOT / "include", ROOT / "src/nod3c.c",
             "-o", NOD3C, "-lm", "-ldl"])
    assert p.returncode == 0, p.stderr
    return cc

def compile_run(cc, tmp, src, name):
    global checks
    s = tmp / f"{name}.n3"; c = tmp / f"{name}.c"; exe = tmp / name
    s.write_text(src)
    p = run([NOD3C, "--general", s, c]); assert p.returncode == 0, (name, p.stderr)
    p = run([cc, "-O2", "-std=c11", "-I", ROOT / "include", c, "-o", exe, "-lm", "-ldl"])
    assert p.returncode == 0, (name, p.stderr)
    checks += 1
    return run([exe], cwd=tmp)

POSITIVE = [
    ("matrix", r'''
type P { hp: int; }
var i = 0; var s = 0;
while i < 5 { i += 1;
  if i % 2 == 0 { s += i; } else if i == 3 { s += 100; } else { s += 1; } }
print(s);
if (s > 100) or (i == 5) { print("paren-first"); }
if {"k": true}["k"] { print("map-cond"); }
let m = {"k": 1};
if m == {"k": 1} { print("bad"); } else { print("map-identity"); }
if m["missing"] == nil { print("missing-nil"); }
let p = P(7);
if p.hp > 5 { print("record"); }
if [true][0] and len([1, 2]) == 2 { print("list"); }
let c = "{";
if c == "{" { print("brace-string"); }
if type(m) == "map" and type(p) != "map" { print("type-cond"); }
while (i > 0) and true { i -= 1; }
print(i);
''', "108\nparen-first\nmap-cond\nmap-identity\nmissing-nil\nrecord\nlist\nbrace-string\ntype-cond\n0\n"),
    ("lambda", r'''
let apply = fn(f, x) { return f(x); };
if apply(fn(x) { if x > 2 { return true; } return false; }, 3) { print("arg"); }
if (fn() { return true; })() { print("call"); }
let f = fn() -> bool { return true; };
if f == f { print("same"); }
if f == fn() -> bool { return true; } { print("bad"); } else { print("diff"); }
if {"f": fn() { if true { return true; } return false; }}["f"]() { print("map-lambda"); }
var n = 0;
while apply(fn(x) { return x < 3; }, n) { n += 1; }
print(n);
''', "arg\ncall\nsame\ndiff\nmap-lambda\n3\n"),
    ("nested_for_else", r'''
var out = "";
for x in [1, 2, 3] {
  if x == 2 { continue; }
  var j = 0;
  while j < x { j += 1; out += str(x); }
}
print(out);
if len(out) == 4 { print("four"); } else if (len(out) == 3) { print("three"); }
''', "1333\nfour\n"),
]

NEGATIVE = [
    ('if { print(1); }', "expects a condition before '{'"),
    ('while { print(1); }', "expects a condition before '{'"),
    ('if {hp: 1} == 1 { }', "no record literal"),
    ('var x = 0; if x = 1 { }', "assignment is not a 'if' condition"),
    ('var x = 0; while x += 1 { }', "assignment is not a 'while' condition"),
    ('if true print(1);', "expects a '{' body"),
    ('if true;', "expects a '{' body"),
    ('while true', "expects a '{' body"),
    ('if true { } else while true { }', "expected '{'"),
    ('if if true { } { }', "expected a condition expression"),
    ('if (true { }', "unterminated '(' in 'if' condition"),
    ('if fn(x) x { }', "lambda in condition expects a '{' body"),
    ('if 1 { }', "static type mismatch"),
    ('while "x" { }', "static type mismatch"),
    ('if true { } else if { print(1); }', "expects a condition before '{'"),
]

def main():
    global checks
    cc = ensure_nod3c()
    with tempfile.TemporaryDirectory(prefix="ifwhile_") as td:
        tmp = pathlib.Path(td)
        for name, src, expected in POSITIVE:
            p = compile_run(cc, tmp, src, name)
            assert p.returncode == 0 and p.stdout == expected, (name, p.stdout, p.stderr)
        # runtime bool check identical in both spellings
        for name, src in (("mapcond_bare", 'if {} { print(1); }'),
                          ("mapcond_paren", 'if ({}) { print(1); }')):
            p = compile_run(cc, tmp, src, name)
            assert p.returncode == 2, (name, p.returncode, p.stdout, p.stderr)
        for src, needle in NEGATIVE:
            f = tmp / "neg.n3"; f.write_text(src)
            p = run([NOD3C, "--check", f])
            assert p.returncode == 1 and needle in p.stderr, (src, p.returncode, p.stderr)
            checks += 1
        # generated C byte-identical: same path/lines, only parens differ
        bare = ("fn main() {\n var i = 0; var s = 0;\n"
                " while i < 10 { if i % 2 == 0 { s += i; } i += 1; }\n"
                " if s > 10 { print(s); } else if s == 10 { print(0); }\n}\n")
        paren = ("fn main() {\n var i = 0; var s = 0;\n"
                 " while (i < 10) { if (i % 2 == 0) { s += i; } i += 1; }\n"
                 " if (s > 10) { print(s); } else if (s == 10) { print(0); }\n}\n")
        cs = []
        for src in (bare, paren):
            f = tmp / "same.n3"; f.write_text(src)
            p = run([NOD3C, "--general", f, tmp / "same.c"])
            assert p.returncode == 0, p.stderr
            cs.append((tmp / "same.c").read_bytes())
        assert cs[0] == cs[1], "generated C differs bare vs parenthesized"
        checks += 1
        # PE64 byte-identical (unified compiler; .exe not executed
        # here). The unified entry includes <windows.h>: off Windows
        # this is SKIPPED, declared, never counted as PASS -- the
        # local parity proof is the shared desugar point plus the
        # byte-identical generated C above, and the parity corpus
        # case bare_if_while for the Windows CI job.
        if "--no-pe64" in sys.argv or os.name != "nt":
            print("PE64 SKIPPED (unified compiler needs Windows headers)")
        else:
            uni = tmp / "nod3c_unified"
            p = run([cc, "-O2", "-std=c11", "-I", ROOT / "include",
                     ROOT / "src/nod3c_unified_entry.c", "-o", uni, "-lm", "-ldl"],
                    timeout=600)
            assert p.returncode == 0, p.stderr[-2000:]
            pes = []
            for src in (bare, paren):
                f = tmp / "same.n3"; f.write_text(src)
                p = run([uni, "--ir79-native-auto-gc-aslr-unwind", f, tmp / "same.exe"])
                assert p.returncode == 0, p.stderr
                pes.append((tmp / "same.exe").read_bytes())
            assert pes[0] == pes[1], "PE64 differs bare vs parenthesized"
            checks += 1
            print(f"PE64 identical: {len(pes[0])} bytes")
    print(f"[PASS] bare if/while: {checks} checks")

if __name__ == "__main__":
    main()
