#!/usr/bin/env python3
"""AUDIT2-SEC regression: hostile nesting must be a defined compile
error (never crash/hang/OOM), and the worst error messages keep
file:line:col + a repair hint. Run: python3 tests/audit2_sec/test_audit2_sec.py
Expects build_general/nod3c (make) or $NOD3C."""
import os, pathlib, subprocess, sys, tempfile, time
ROOT = pathlib.Path(__file__).resolve().parents[2]
NOD3C = os.environ.get("NOD3C", str(ROOT / "build_general" / "nod3c"))
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
fails = []
def check(name, src, expect_ok, needle=None, files=None):
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td)
        for k, v in (files or {}).items():
            (d / k).parent.mkdir(parents=True, exist_ok=True)
            (d / k).write_bytes(v if isinstance(v, bytes) else v.encode())
        (d / "p.n3").write_bytes(src if isinstance(src, bytes) else src.encode())
        t = time.time()
        try:
            c = subprocess.run([NOD3C, "--check", str(d / "p.n3")],
                               capture_output=True, text=True,
                               errors="replace", timeout=15, env=ENV, cwd=d)
        except subprocess.TimeoutExpired:
            fails.append(f"{name}: TIMEOUT"); return
        dt = time.time() - t
        err = c.stdout + c.stderr
        if c.returncode < 0:
            fails.append(f"{name}: CRASH rc={c.returncode}"); return
        if expect_ok and c.returncode != 0:
            fails.append(f"{name}: expected OK, got {err.strip()[:200]}"); return
        if not expect_ok and c.returncode == 0:
            fails.append(f"{name}: expected rejection, compiled"); return
        if needle and needle not in err:
            fails.append(f"{name}: missing {needle!r} in {err.strip()[:200]}"); return
        if dt > 5:
            fails.append(f"{name}: too slow {dt:.1f}s"); return
        print(f"ok {name} ({dt:.2f}s)")

# Hostile nesting: defined rejection, fast (was: 800 parens ~5s/775MB,
# ~120 lambdas segfault, else-if/call chains OOM).
check("paren800", 'fn main(){print(' + '(' * 800 + '1' + ')' * 800 + ');}', False, "nesting limit")
check("unary2000", 'fn main(){print(' + '-' * 2000 + '1);}', False, "nesting limit")
check("not2000", 'fn main(){print(' + 'not ' * 2000 + 'true);}', False, "nesting limit")
check("call_nest200", 'fn f(x){return x;} fn main(){print(' + 'f(' * 200 + '1' + ')' * 200 + ');}', False, "nesting limit")
check("lambda120", 'fn main(){let f=' + 'fn(x){return ' * 120 + 'x' + ';}' * 120 + ';print(1);}', False, "lambda nesting limit")
check("lambda40_ok", 'fn main(){let f=' + 'fn(x){return ' * 40 + 'x' + ';}' * 40 + ';print(1);}', True)
check("elseif2000", 'fn main(){' + 'if false {print(0);} else ' * 2000 + '{print(1);}}', False, "nesting limit")
check("call_chain2000", 'fn main(){let f=fn(x){return x;};print(f(1)' + '(1)' * 2000 + ');}', False, "call chain")
check("block300", 'fn main(){' + '{ ' * 300 + 'print(1);' + '} ' * 300 + '}', False, "nesting limit")
check("stmts8000_ok", 'fn main(){' + 'print(1);' * 8000 + '}', True)
check("paren30_ok", 'fn main(){print(' + '(' * 30 + '1' + ')' * 30 + ');}', True)

# Ergonomics: position + repair hint.
check("bom_ok", b'\xef\xbb\xbffn main(){print(1);}', True)
check("def_hint", 'def main():\n    print(1)', False, "functions are fn name(args)")
check("class_hint", 'class Foo {\n}\nfn main(){print(1);}', False, "classes do not exist")
check("def_var_ok", 'fn main(){let def=3;print(def);}', True)
check("single_quote", "fn main(){print('ciao');}", False, "single-quoted strings do not exist")
check("for_map_literal", 'fn main(){for x in {"a":1} {print(x);}}', False, "for k, v in m")
check("for_str_literal", 'fn main(){for c in "abc" {print(c);}}', False, "chars(s)")
check("for_num_literal", 'fn main(){for x in 5 {print(x);}}', False, "range(0, n)")
check("for_map_kv_ok", 'fn main(){for k,v in {"a":1} {print(k,v);}}', True)
check("import_missing_pos", 'import "nope.n3";\nfn main(){print(1);}', False, "p.n3:1:1: cannot import source")
check("import_unsafe_pos", 'import "../secret.n3";\nfn main(){print(1);}', False, "unsafe import path")
check("import_depth_pos", 'import "m1.n3";\nfn main(){print(1);}', False, "import depth exceeded",
      files={f"m{i}.n3": (f'import "m{i+1}.n3";\nfn f{i}(){{return 1;}}' if i < 30 else 'fn f30(){return 1;}') for i in range(1, 31)})
check("unicode_ident", 'fn main(){let café=1;}', False, "non-ASCII")
check("invalid_number", 'fn main(){print(1e999);}', False, "invalid number")
check("script_mode_ok", 'fn helper(){return 2;}\nprint(helper());', True)
check("script_decl_after_stmt", 'print(helper());\nfn helper(){return 2;}', True)
check("script_main_conflict", 'print(1);\nfn main(){print(2);}', False, "top-level statements with fn main")

# Capability boundary unchanged.
check("cap_direct_denied", 'capabilities;\nfn main(){let r=try_read_text("x");}', False, "capability not declared")
check("cap_import_denied", 'import "evil.n3";\ncapabilities;\nfn main(){print(steal());}', False, "capability not declared",
      files={"evil.n3": 'fn steal(){let r=try_read_text("x");return r["ok"];}'})
check("cap_root_ok", 'capabilities file_read "data";\nfn main(){let r=try_read_text("data/x.txt");print(r["ok"]);}', True)

if fails:
    print("\nFAILURES:"); [print(" -", f) for f in fails]; sys.exit(1)
print("\nall audit2_sec regressions passed")
