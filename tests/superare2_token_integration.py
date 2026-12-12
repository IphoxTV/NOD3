#!/usr/bin/env python3
"""SUPERARE2 blocco2: sugar desugaring + std/idiom integration.

Sugar is token-level in the shared frontend (gp_rewrite_namespaces),
so these General results are the desugared core semantics both
backends consume; PE64 execution itself needs Windows (parity gate).
"""
from __future__ import annotations
import os, pathlib, subprocess, sys, tempfile
ROOT = pathlib.Path(__file__).resolve().parents[1]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
passed = failed = 0

def check(name, src, expected=None, expect_fail=None, exit_code=0):
    global passed, failed
    with tempfile.TemporaryDirectory() as td:
        f = pathlib.Path(td) / "p.n3"; f.write_text(src)
        r = subprocess.run([sys.executable, str(ROOT/"tools/nod3.py"),
                            "run", str(f)], capture_output=True,
                           text=True, env=ENV, cwd=td, timeout=120)
        ok = r.returncode == exit_code
        stdout = "".join(l for l in r.stdout.splitlines(True)
                         if not l.startswith("[NOD3 General]"))
        if expected is not None: ok = ok and stdout == expected
        if expect_fail: ok = ok and expect_fail in (r.stdout + r.stderr)
        if ok: passed += 1; print(f"PASS {name}")
        else:
            failed += 1
            print(f"FAIL {name}: rc={r.returncode} out={r.stdout!r} "
                  f"err={r.stderr[-400:]!r}")

check("list-literal", 'fn main(){ print([1,2,3][1], len([]), [[1],[2,3]][1][1]); }',
      "2 0 3\n")
check("list-trailing-comma", 'fn main(){ print(len([1,2,])); }', "2\n")
check("for-continue-break",
      'fn main(){ var t=0; for x in [1,2,3,4,5] { if (x==2) { continue; }'
      ' if (x==5) { break; } t+=x; } print(t); }', "8\n")
check("for-range-nested",
      'fn main(){ var t=0; for i in range(0,3) { for j in range(0,3) { t+=i*j; } } print(t); }',
      "9\n")
check("for-closure-fresh-var",
      'fn main(){ let fs=[]; for x in [10,20] { push(fs, fn(){ return x; }); }'
      ' print(fs[0](), fs[1]()); }', "10 20\n")
check("compound-all",
      'fn main(){ var n=20; n-=2; n*=2; n/=4; n%=7; n+=1; print(n); }', "3\n")
check("compound-index-map-field",
      'type P { hp: num; } fn main(){ let a=[1,2]; a[0]+=10; let m=map();'
      ' set(m,"k",1); m["k"]+=4; let p=P(5); p.hp+=2; print(a[0], m["k"], p.hp); }',
      "11 5 7\n")
check("sugar-in-lambda",
      'fn main(){ let f=fn(xs){ var t=0; for x in xs { t+=x; } return t; };'
      ' print(f([1,2,3])); }', "6\n")
check("for-malformed", 'fn main(){ for x [1] { print(x); } }',
      expect_fail="for x in xs", exit_code=1)
check("list-unterminated", 'fn main(){ let a=[1,2; }',
      expect_fail="unterminated list literal", exit_code=1)
check("compound-no-expr", 'fn main(){ var x=1; x+=; }',
      expect_fail="compound assignment", exit_code=1)
check("agent-sugar-budget",
      'intent agent, ops 50;\ncapabilities;\n'
      'fn main(){ var t=0; for x in range(0,100000) { t+=x; } print(t); }',
      expected="", exit_code=2)
check("idiom-core",
      'import "std/idiom.n3";\nfn main(){'
      ' print(join_str(unique([1,2,1]),","), join(words(" a b "),"-"));'
      ' print(report_kv(count_by(words("x y x"))));'
      ' print(stats_line([2,4]));'
      ' let rows=[["a",3],["b",1],["a",2]];'
      ' print(report_kv(group_sum(rows,0,1)));'
      ' let sc=schema_check(schema_of(["n","str"]), map_of(["n",3]));'
      ' print(sc["ok"], join(sc["errors"],","));'
      ' print(join_str(ints_in("a1 b-2"),","), last([7,8]), len(pop_list([7,8]))); }',
      "1,2 a-b\nx=2\ny=1\ncount=2 sum=6 mean=3 min=2 max=4\n"
      "a=5\nb=1\nfalse type:n:num\n1,-2 8 1\n")
check("idiom-report-table",
      'import "std/idiom.n3";\nfn main(){'
      ' print(report_table(["name","n"],[["astra",10],["bo",7]])); }',
      "name  n\nastra 10\nbo    7\n")
check("script-mode",
      'import idiom;\nfn double(x){ return x*2; }\n'
      'var t=0; for x in [1,2,3] { t+=double(x); } print(t);', "12\n")
check("script-with-main-fails",
      'print(1);\nfn main(){ print(2); }',
      expect_fail="top-level statements with fn main", exit_code=1)
check("map-literal",
      'let x=3; let m={"a": x+1, "b": {"c": 9}};'
      ' print(m["a"], m["b"]["c"], len({}));', "4 9 0\n")
check("list-after-return",
      'fn f(){ return [1,2]; } print(f()[1]);', "2\n")
check("short-import", 'import idiom; print(join_str([1,2],"-"));', "1-2\n")
print(f"{passed}/{passed+failed} PASS")
sys.exit(1 if failed else 0)
