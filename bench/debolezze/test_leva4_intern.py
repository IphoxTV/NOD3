#!/usr/bin/env python3
"""Leva4 differential: interned token text must be invisible.

Old vs new nod3c on every case: exit code, stdout, stderr (work
path normalised) and the generated C bytes must match exactly.
Cases target the places that used to rewrite token text in place
(anchored capability roots, __capdead_ rename/restore, namespace
mangling), synthetic-token passes (sugar, closures, capability
insertions), lexical-error positions/messages (partial token text
in "near '...'" ), limits, and deep-nesting guards. --pe also
builds the unified entry from the old sources and compares the
emitted PE64 bytes for a subset.

Usage:
  python3 bench/debolezze/test_leva4_intern.py \
      --old-binary ~/workspace/nod3/backup-debolezze-leva4/nod3c-old \
      [--old-src ~/workspace/nod3/backup-debolezze-leva4/src] [--pe]
"""
from __future__ import annotations

import argparse
import os
import pathlib
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]

# name -> source, or (source, {extra relative path: content})
CASES: dict[str, object] = {
    "hello": 'fn main() -> int { print("hello"); return 0; }',
    "closures": """
fn apply(f: fn, x: int) -> int { return f(x); }
fn main() -> int {
    var total: int = 0;
    let inc = fn(a: int) -> int { total = total + a; return total; };
    print(apply(inc, 3), apply(inc, 4));
    let many = fn(a,b,c,d,e,f,g,h,i) { return a+b+c+d+e+f+g+h+i; };
    print(many(1,2,3,4,5,6,7,8,9));
    return 0;
}""",
    "sugar": """
fn main() -> int {
    var xs = [1, 2, 3];
    var s: int = 0;
    for x in xs { s = s + x; }
    print(s, f"totale {s} di {len(xs)}", xs[0]);
    var list = 5;
    print(list, f"v={1+1}");
    return 0;
}""",
    "script": 'print(1);\nprint("due");\n',
    "identical_strings": """
fn main() -> int {
    print("same", "same", "same");
    let a: str = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    print(a, a == "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    return 0;
}""",
    # Anchored root: the declaration literal and the path-argument
    # literal are stripped; the identical plain string must not be.
    "anchored_aliasing": """
capabilities file_read "./data", file_write "./data";
fn main() -> int {
    print(try_read_text("./data/a.txt")["ok"]);
    print(try_write_text("./data/b.txt", "B")["ok"]);
    print("./data/a.txt", "./data");
    return 0;
}""",
    "anchored_dot": """
capabilities file_read "./.";
fn main() -> int { print(try_read_text("./a.txt")["ok"]); return 0; }
""",
    # Unreachable effect builtin renamed __capdead_ then restored;
    # the same name reachable elsewhere keeps its identity.
    "capdead_restore": """
capabilities env;
fn dead() -> int { print(try_read_text("x.txt")); return 0; }
fn main() -> int { print(env("HOME") != ""); return 0; }
""",
    "capdead_only_dead": """
capabilities file_read;
fn dead() -> int { print(env("HOME")); return 0; }
fn main() -> int { print(1); return 0; }
""",
    "cap_insertions": """
capabilities file_read "data", file_write "data";
fn main() -> int {
    print(try_write_text("data/a.txt", "hi")["ok"]);
    print(try_read_text("data/a.txt")["value"]);
    print(try_rename("data/a.txt", "data/b.txt")["ok"]);
    return 0;
}""",
    "namespace_import": (
        'import "mod.n3" as M;\n'
        'fn main() -> int { print(M.answer(), M.helper(2)); return 0; }',
        {"mod.n3": "fn helper(x: int) -> int { return x * 10; }\n"
                   "fn answer() -> int { return helper(4) + 2; }\n"}),
    "plain_import": (
        'import "mod.n3";\nfn main() -> int { print(answer()); return 0; }',
        {"mod.n3": "fn answer() -> int { return 42; }\n"}),
    "std_import": """
import "std/idiom.n3";
import "std/json.n3";
fn main() -> int { print(to_json({"a": [1, 2]}), upper("abc")); return 0; }
""",
    "records_types": """
type Point { x: int; y: int; }
fn main() -> int { let p = Point(3, 4); print(p.x + p.y); return 0; }
""",
    # Lexical errors: message + position + near-text must match.
    "err_ident_too_long": "fn main() { let " + "a" * 70 + " = 1; }",
    "err_string_too_long": 'fn main() { print("' + "x" * 1100 + '"); }',
    "err_unterminated": 'fn main() { print("abc); }',
    "err_newline_string": 'fn main() { print("ab\ncd"); }',
    "err_bad_escape": r'fn main() { print("a\qb"); }',
    "err_invalid_number": "fn main() { print(1e999); }",
    "err_number_too_long": "fn main() { print(1" + "0" * 1100 + "); }",
    "err_unexpected_char": "fn main() { print(1 ~ 2); }",
    "err_single_quote": "fn main() { print('x'); }",
    "err_non_ascii": "fn main() { print(caf\u00e9); }",
    "err_fstring_malformed": 'fn main() { print(f"totale {x"); }',
    "err_fstring_empty": 'fn main() { print(f"totale {}"); }',
    "err_fstring_too_long": 'fn main() { print(f"' + "y" * 1100 + '"); }',
    "err_too_many_args": "fn g(a) { return a; }\nfn main() { print(g("
                         + ",".join(str(i) for i in range(30)) + ")); }",
    "err_syntax": "fn main( { print(1); }",
    "err_undefined": "fn main() { print(nosuchfn(1)); }",
    "err_import_missing": 'import "nope_missing.n3";\nfn main() { print(1); }',
    # Deep nesting guards (frontend + desugar recursion limits).
    "deep_parens_40": "fn main() -> int { print(" + "(" * 40 + "1"
                      + ")" * 40 + "); return 0; }",
    "deep_parens_200": "fn main() -> int { print(" + "(" * 200 + "1"
                       + ")" * 200 + "); return 0; }",
    "deep_blocks": "fn main() -> int { " + "if (true) { " * 30
                   + "print(1);" + " }" * 30 + " return 0; }",
    "deep_lambda": "fn main() -> int { let f = "
                   + "".join(f"fn() {{ return " for _ in range(30))
                   + "1" + "(); }" * 30 + "; print(f); return 0; }",
    # Truncated declarations: desugar reads one token past the end;
    # the EOF sentinel must give the pre-interning defined error
    # (fuzz_extended case 1797 segfaulted here before the fix).
    "trunc_params_open": "fn f(",
    "trunc_param_type": "fn f(x:",
    "trunc_ret_type": "fn f() ->",
    "trunc_graph": 'graph "x"',
    "trunc_graph_as": 'graph "x" as',
    "many_statements": "fn main(){" + "print(1);" * 8000 + "}",
    "many_functions": "\n".join(
        [f"fn f{i}(x: int) -> int {{ return x + {i}; }}" for i in range(800)]
        + ["fn main() -> int { print(f799(1)); return 0; }"]),
}

PE_CASES = ["hello", "closures", "sugar", "identical_strings",
            "std_import", "records_types", "many_functions"]


def run_case(nod3c, work, name, source, extra, env, pe=False):
    case_dir = work / name
    case_dir.mkdir(parents=True, exist_ok=True)
    for rel, content in extra.items():
        path = case_dir / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)
    src = case_dir / "main.n3"
    src.write_text(source)
    out = case_dir / ("prog.exe" if pe else "prog.c")
    if out.exists():
        out.unlink()
    argv = [str(nod3c)] + (["--ir79-native-auto-gc-aslr-unwind"] if pe
                           else ["--general"]) + [str(src), str(out)]
    p = subprocess.run(argv, capture_output=True, text=True, env=env,
                       cwd=case_dir)
    gen = out.read_bytes() if out.exists() else None
    if gen is not None and not pe:
        # Generated C embeds the source path (enter_at, cap_srcdir);
        # old/new run in different directories by construction.
        gen = gen.replace(str(case_dir).encode(), b"<case>")
    norm = lambda s: s.replace(str(case_dir), "<case>").replace(
        str(work), "<work>")
    return p.returncode, norm(p.stdout), norm(p.stderr), gen


def build(cmd, what):
    p = subprocess.run(cmd, capture_output=True, text=True)
    if p.returncode != 0:
        sys.exit(f"building {what} failed:\n{p.stderr[-3000:]}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--old-binary", required=True)
    ap.add_argument("--old-src", default=None,
                    help="old src/ dir, required for --pe")
    ap.add_argument("--pe", action="store_true")
    args = ap.parse_args()
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    failures = 0
    with tempfile.TemporaryDirectory(prefix="leva4-diff-") as td:
        work = pathlib.Path(td)
        new = work / "nod3c_new"
        build(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
               "-I", str(ROOT / "include"), str(ROOT / "src/nod3c.c"),
               "-o", str(new), "-lm"], "new nod3c")
        old = pathlib.Path(args.old_binary).expanduser()
        for name, spec in CASES.items():
            source, extra = spec if isinstance(spec, tuple) else (spec, {})
            a = run_case(old, work / "old", name, source, extra, env)
            b = run_case(new, work / "new", name, source, extra, env)
            if a != b:
                failures += 1
                print(f"FAIL {name}: old rc={a[0]} new rc={b[0]}")
                for label, x, y in zip(("stdout", "stderr", "gen"),
                                       a[1:], b[1:]):
                    if x != y:
                        print(f"  {label} old: {str(x)[:300]!r}")
                        print(f"  {label} new: {str(y)[:300]!r}")
            else:
                print(f"ok {name} (rc={a[0]})")
        if args.pe:
            if not args.old_src:
                sys.exit("--pe needs --old-src")
            old_src = pathlib.Path(args.old_src).expanduser()
            unified = {}
            for tag, src_dir in (("old", old_src), ("new", ROOT / "src")):
                exe = work / f"unified_{tag}"
                build(["gcc", "-O1", "-std=gnu11", "-w",
                       f"-I{ROOT}/bench/superare/pe64_stub",
                       f"-I{ROOT}/include", f"-I{src_dir}",
                       str(src_dir / "nod3c_unified_entry.c"),
                       str(src_dir / "nod3_typed_ir.c"),
                       "-o", str(exe), "-lm"], f"unified {tag}")
                unified[tag] = exe
            for name in PE_CASES:
                spec = CASES[name]
                source, extra = spec if isinstance(spec, tuple) else (spec, {})
                a = run_case(unified["old"], work / "pe_old", name,
                             source, extra, env, pe=True)
                b = run_case(unified["new"], work / "pe_new", name,
                             source, extra, env, pe=True)
                if a != b:
                    failures += 1
                    print(f"FAIL pe {name}: old rc={a[0]} new rc={b[0]} "
                          f"gen equal={a[3] == b[3]}")
                    print(f"  stderr old: {a[2][:200]!r}")
                    print(f"  stderr new: {b[2][:200]!r}")
                else:
                    print(f"ok pe {name} (rc={a[0]}, "
                          f"{len(a[3]) if a[3] else 0} bytes)")
    total = len(CASES) + (len(PE_CASES) if args.pe else 0)
    print(f"{total - failures}/{total} match")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
