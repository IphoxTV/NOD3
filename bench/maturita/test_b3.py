#!/usr/bin/env python3
"""Maturita blocco3: sugar a[i]=v / for pair, did-you-mean, import dedup.

Builds nod3c from src/ into a temp dir (CC env or gcc), then compiles
and runs cases. Exit 0 = all pass. No repo files are written.
"""
from __future__ import annotations
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
CC = os.environ.get("CC", "gcc")
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
passed = 0


def run(cmd, cwd=None):
    return subprocess.run([str(c) for c in cmd], cwd=cwd, env=ENV,
                          text=True, capture_output=True, timeout=120)


class Harness:
    def __init__(self, tmp: pathlib.Path):
        self.tmp = tmp
        self.nod3c = tmp / "nod3c"
        p = run([CC, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                 "-I" + str(ROOT / "include"), ROOT / "src/nod3c.c",
                 "-lm", "-ldl", "-o", self.nod3c])
        assert p.returncode == 0, p.stderr
        self.seq = 0

    def compile(self, src, name=None):
        self.seq += 1
        name = name or f"case{self.seq}"
        source = self.tmp / f"{name}.n3"
        source.parent.mkdir(parents=True, exist_ok=True)
        source.write_text(src)
        out_c = self.tmp / f"{name}.c"
        p = run([self.nod3c, "--general", source, out_c])
        return p, source, out_c

    def ok(self, src, expected, name=None):
        global passed
        p, source, out_c = self.compile(src, name)
        assert p.returncode == 0, (src, p.stderr)
        exe = out_c.with_suffix(".exe")
        p = run([CC, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                 "-I" + str(ROOT / "include"), out_c, "-lm", "-ldl",
                 "-o", exe])
        assert p.returncode == 0, p.stderr
        p = run([exe], cwd=self.tmp)
        assert p.returncode == 0, (src, p.stderr)
        assert p.stdout == expected, (src, p.stdout, expected)
        passed += 1

    def err(self, src, *needles, name=None):
        global passed
        p, _, _ = self.compile(src, name)
        assert p.returncode != 0, (src, "accepted", p.stdout)
        for needle in needles:
            assert needle in p.stderr, (src, needle, p.stderr)
        passed += 1
        return p.stderr


def main():
    with tempfile.TemporaryDirectory(prefix="b3_") as td:
        h = Harness(pathlib.Path(td))

        # ---- 1) index assignment sugar -> set(...) ----
        h.ok("""fn main(){
          let a=[1,2,3]; a[0]=9; a[1+1]=7; print(a[0],a[1],a[2]);
          let m=map(); m["k"]=5; m["k"]=m["k"]+1; print(m["k"]);
          let grid=[[1,2],[3,4]]; grid[1][0]=30;
          print(grid[1][0],grid[0][1]);
          let rows=[{"hp":1}]; rows[0]["hp"]=42; print(rows[0]["hp"]);
        }""", "9 2 7\n6\n30 2\n42\n")
        # container/key/value evaluated once, in order
        h.ok("""fn side(xs,i,v){ push(xs,i); return v; }
          fn main(){
            let trace_log=list(); let a=[0,0,0];
            a[side(trace_log,1,2)]=side(trace_log,3,9);
            print(len(trace_log),trace_log[0],trace_log[1],a[2]);
          }""", "2 1 3 9\n")
        # chain containers + record field on element
        h.ok("""type P { hp: num; }
          fn main(){
            let a=[1]; (a)[0]=9; print(a[0]);
            let rows=[P(1),P(2)]; rows[1].hp=42; print(rows[1].hp);
            let grid=[[1]]; grid[0][0]=7; print(grid[0][0]);
          }""", "9\n42\n7\n")
        # comparison is not assignment; compound still works
        h.ok("""fn main(){ let a=[1]; print(a[0]==1); a[0]+=4;
          print(a[0]); }""", "true\n5\n")
        # script mode
        h.ok("let a=[1,2];\na[1]=5;\nprint(a[0],a[1]);\n", "1 5\n")
        # out of bounds is the set() runtime error, not a parse error
        p, _, out_c = h.compile("fn main(){ let a=[1]; a[5]=9; }")
        assert p.returncode == 0, p.stderr  # compiles; runtime rejects

        # ---- 1b) for pair: list index+elem, map key+value ----
        h.ok("""fn main(){
          for i, x in [10,20,30] { print(i,x); }
          let counts={"red":3,"blue":2};
          for k, v in counts { print(k,v); }
          for k, v in {"solo":1} { print(k,v); }
          for i, x in [] { print("mai"); }
          for k, v in {} { print("mai"); }
          print("fine");
        }""", "0 10\n1 20\n2 30\nred 3\nblue 2\nsolo 1\nfine\n")
        # break/continue, push extends list, keys snapshot + live value
        h.ok("""fn main(){
          var n=0;
          for i, x in [5,6,7,8] {
            if(x==6){continue;} if(x==8){break;} n=n+x;
          }
          print(n);
          let xs=[1,2];
          for i, x in xs { if(i==0){push(xs,3);} print(i,x); }
          let m={"a":1,"b":2};
          for k, v in m { m["c"]=3; m["b"]=20; print(k,v); }
          print(len(keys(m)));
        }""", "12\n0 1\n1 2\n2 3\na 1\nb 20\n3\n")
        # lambda capture: fresh a/b per iteration
        h.ok("""fn main(){
          let fs=list();
          for i, x in [10,20,30] {
            push(fs, fn() { return i*100+x; });
          }
          print(fs[0](),fs[1](),fs[2]());
          let gs=list();
          for k, v in {"a":1,"b":2} { push(gs, fn() { return k; }); }
          print(gs[0](),gs[1]());
        }""", "10 120 230\na b\n")
        # nested pair loops + single for unchanged
        h.ok("""fn main(){
          var s=0;
          for i, row in [[1,2],[3]] {
            for j, v in row { s=s+v; }
          }
          for x in [4,5] { s=s+x; }
          print(s);
        }""", "15\n")
        h.err("fn main(){ for x, x in [1] { print(x); } }",
              "for pair variables must differ")
        h.err("fn main(){ for i x in [1] { print(i); } }",
              "expected 'for x in xs")

        # ---- 2) did-you-mean + name + position ----
        err = h.err("fn main(){ var contatore=0; print(contatote); }",
                    "unknown variable 'contatote', did you mean "
                    "'contatore'?", "near 'contatote'")
        assert ":1:35:" in err, err
        m = re.search(r"repair:(\{.*?\}) near", err)
        assert m and json.loads(m.group(1)) == {
            "action": "replace_token", "find": "contatote",
            "text": "contatore"}, err
        err = h.err("fn main(){ prnit(1); }",
                    "undefined function 'prnit', did you mean 'print'?",
                    "near 'prnit'")
        assert ":1:12:" in err, err
        m = re.search(r"repair:(\{.*?\}) near", err)
        assert m and json.loads(m.group(1))["text"] == "print(", err
        # typo of a known alias lands on the canonical builtin
        h.err("fn main(){ let xs=[1]; print(lenght(xs)); }",
              "undefined function 'lenght', did you mean 'len'?")
        h.err("fn main(){ print(length([1])); }",
              "undefined function 'length', did you mean 'len'?")
        # user function typo, builtin arity at the name, fn arity named
        err = h.err("fn helper(a){return a;} fn main(){ print(helperr(1)); }",
                    "undefined function 'helperr', did you mean 'helper'?")
        err = h.err("fn main(){ print(len(1,2)); }",
                    "builtin arity: len expects 1..1", "near 'len'")
        assert ":1:18:" in err, err
        err = h.err("fn helper(a,b){return a;} fn main(){ print(helper(1)); }",
                    "wrong function arity: 'helper' expects 2 argument(s), "
                    "received 1", "near 'helper'")
        # unknown with no close name: name present, no fake suggestion
        err = h.err("fn main(){ print(zzqqxx); }",
                    "unknown variable 'zzqqxx'", "near 'zzqqxx'")
        assert "did you mean" not in err, err
        err = h.err("fn main(){ launch_program(); }",
                    "undefined function 'launch_program'")
        assert "did you mean" not in err, err
        # assignment to unknown / immutable: name + position at the name
        err = h.err("fn main(){ var contatore=0; contatote=1; }",
                    "assignment to unknown variable 'contatote', "
                    "did you mean 'contatore'?")
        err = h.err("fn main(){\n  let x=1;\n  x=2;\n}",
                    "assignment to immutable let 'x'")
        assert ":3:3:" in err, err
        # null -> nil keeps its repair
        h.err("fn main(){ print(null); }",
              "unknown variable 'null', did you mean 'nil'?")

        # ---- 3) import dedup by resolved file, any folder depth ----
        # ATTRITI-A repro: entry imports csv, submodule in moduli/
        # imports json; both pull std/bytes.n3 via different spellings.
        (h.tmp / "moduli").mkdir(exist_ok=True)
        (h.tmp / "moduli" / "sub.n3").write_text(
            'import json;\nfn helper(){ return 1; }\n')
        p, _, out_c = h.compile(
            'import csv;\nimport "moduli/sub.n3";\n'
            'fn main(){ print(helper()); }\n', name="dedup_main")
        assert p.returncode == 0, p.stderr
        assert "duplicate function" not in p.stderr
        # same std module imported directly from two depths
        (h.tmp / "moduli" / "sub2.n3").write_text(
            'import csv;\nfn helper2(){ return 2; }\n')
        p, _, _ = h.compile(
            'import csv;\nimport "moduli/sub2.n3";\n'
            'fn main(){ print(helper2()); }\n', name="dedup_main2")
        assert p.returncode == 0, p.stderr
        # local module reached via two spellings (symlink) dedups too
        if hasattr(os, "symlink"):
            (h.tmp / "real.n3").write_text("fn real_fn(){ return 3; }\n")
            link = h.tmp / "link.n3"
            if not link.exists():
                os.symlink(h.tmp / "real.n3", link)
            p, _, _ = h.compile(
                'import "real.n3";\nimport "link.n3";\n'
                'fn main(){ print(real_fn()); }\n', name="dedup_link")
            assert p.returncode == 0, p.stderr
        # plain cycle still import-once; duplicate fn still an error
        (h.tmp / "cyc_a.n3").write_text(
            'import "cyc_b.n3";\nfn fa(){ return 1; }\n')
        (h.tmp / "cyc_b.n3").write_text(
            'import "cyc_a.n3";\nfn fb(){ return 2; }\n')
        h.ok('import "cyc_a.n3"; fn main(){ print(fa()+fb()); }', "3\n",
             name="dedup_cycle")
        (h.tmp / "dupmod.n3").write_text("fn main(){}\n")
        h.err('import "dupmod.n3"; fn main(){}', "duplicate function",
              name="dedup_dup")
        # error inside std names a file that exists
        err = h.err('import csv; fn main(){ print(nope_xyz); }',
                    "unknown variable 'nope_xyz'", name="dedup_err")
        assert "std/bytes" not in err, err

        # ---- 4) harmful a[0]=9 repair is gone: it is valid sugar ----
        h.ok("fn main(){ let a=[1,2]; a[0]=9; print(a[0]); }", "9\n")

    print(f"test_b3: {passed} cases PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
