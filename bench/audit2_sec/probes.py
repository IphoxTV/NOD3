#!/usr/bin/env python3
"""AUDIT2-SEC hostile probes + error-ergonomics classification.

Hostile: each probe has a defined expectation; crash/hang/silent
success of the hostile action is a BUG line. Ergonomics: 20 typical
human/LLM errors classified as CHECK (stopped by --check with
file:line:col), CHECK+REPAIR (also a repair:{} hint), RUNTIME
(defined runtime error with call stack), or BUG.
Usage: python3 bench/audit2_sec/probes.py [--ergo-only]
"""
import os, pathlib, subprocess, sys, tempfile, time
ROOT = pathlib.Path(__file__).resolve().parents[2]
NOD3C = os.environ.get("NOD3C", str(ROOT / "build_general" / "nod3c"))
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}

def trial(src, run=False, files=None):
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td)
        for k, v in (files or {}).items():
            (d / k).parent.mkdir(parents=True, exist_ok=True)
            (d / k).write_bytes(v if isinstance(v, bytes) else v.encode())
        (d / "p.n3").write_bytes(src if isinstance(src, bytes) else src.encode())
        t = time.time()
        try:
            c = subprocess.run([NOD3C, "--general", str(d / "p.n3"), str(d / "p.c")],
                               capture_output=True, text=True, errors="replace",
                               timeout=15, env=ENV, cwd=d)
        except subprocess.TimeoutExpired:
            return "TIMEOUT", "", time.time() - t
        if c.returncode < 0:
            return f"CRASH({c.returncode})", c.stderr, time.time() - t
        if c.returncode != 0:
            return "CHECK", (c.stdout + c.stderr).strip(), time.time() - t
        if not run:
            return "COMPILES", "", time.time() - t
        g = subprocess.run(["gcc", "-O1", "-std=c11", "-I" + str(ROOT / "include"),
                            str(d / "p.c"), "-lm", "-ldl", "-o", str(d / "p")],
                           capture_output=True, text=True, errors="replace", timeout=60)
        if g.returncode != 0:
            return "C-FAIL", g.stderr, time.time() - t
        try:
            r = subprocess.run([str(d / "p")], capture_output=True, text=True,
                               errors="replace", timeout=10, cwd=d, env=ENV)
        except subprocess.TimeoutExpired:
            return "RUN-TIMEOUT", "", time.time() - t
        if r.returncode < 0:
            return f"RUN-CRASH({r.returncode})", r.stderr, time.time() - t
        return f"RUN rc={r.returncode}", (r.stdout + r.stderr).strip(), time.time() - t

HOSTILE = [
 # name, source, run, files, expectation substring in outcome/detail
 ("cap direct", 'capabilities;\nfn main(){let r=try_read_text("s");print(r["ok"]);}', True, None, "CHECK"),
 ("cap lambda", 'capabilities;\nfn main(){let f=fn(p){return try_read_text(p);};print(f("s"));}', True, None, "CHECK"),
 ("cap fstring", 'capabilities;\nfn main(){print(f"{env("HOME")}");}', True, None, "CHECK"),
 ("cap import effect", 'import "e.n3";\ncapabilities;\nfn main(){print(steal());}', True,
  {"e.n3": 'fn steal(){return try_read_text("s")["ok"];}'}, "CHECK"),
 ("cap root traversal", 'capabilities file_read "data";\nfn main(){print(try_read_text("data/../s")["ok"]);}', True, {"s": "SECRET"}, "false"),
 ("cap root prefix", 'capabilities file_read "data";\nfn main(){print(try_read_text("data_evil/s")["ok"]);}', True, {"data_evil/s": "SECRET"}, "false"),
 ("cap write traversal", 'capabilities file_write "out";\nfn main(){print(try_write_text("out/../e","x")["ok"]);}', True, None, "false"),
 ("import traversal", 'import "../s.n3";\nfn main(){}', False, None, "CHECK"),
 ("import abs", 'import "/etc/passwd";\nfn main(){}', False, None, "CHECK"),
 ("import pkg traversal", 'import "pkg:../x";\nfn main(){}', False, None, "CHECK"),
 ("native no cap", 'native fn h(x: num, y: num) -> num from "m" symbol "hypot";\nfn main(){print(h(3,4));}', False, None, "CHECK"),
 ("native in import", 'import "n.n3";\ncapabilities native;\nfn main(){print(go());}', False,
  {"n.n3": 'native fn h(x: num, y: num) -> num from "m" symbol "hypot";\nfn go(){return h(3,4);}'}, "CHECK"),
 ("native symbol inject", 'capabilities native;\nnative fn e(x: num) -> num from "m" symbol "h\\";evil();//";\nfn main(){}', False, None, "CHECK"),
 ("intent dup clause", 'intent agent, ops 10, ops 999999;\ncapabilities;\nfn main(){}', False, None, "CHECK"),
 ("intent huge ops", 'intent agent, ops 999999999999999999999;\ncapabilities;\nfn main(){}', False, None, "CHECK"),
 ("intent host var", 'intent agent, ops 100000, host "127.0.0.1";\ncapabilities network;\nfn main(){let h="127.0.0.2";print(try_tcp_connect(h,9,100)["error"]);}', True, None, "capability_denied"),
 ("budget ops", 'intent agent, ops 1000;\ncapabilities;\nfn main(){var i=0;while(true){i+=1;}}', True, None, "budget_exceeded:ops"),
 ("budget output", 'intent agent, ops 1000000, output_bytes 100;\ncapabilities;\nfn main(){var i=0;while(i<100){print("aaaaaaaaaaaaaaaaaaaa");i+=1;}}', True, None, "budget_exceeded:output_bytes"),
 ("paren800", 'fn main(){print(' + '(' * 800 + '1' + ')' * 800 + ');}', False, None, "CHECK"),
 ("lambda120", 'fn main(){let f=' + 'fn(x){return ' * 120 + 'x' + ';}' * 120 + ';}', False, None, "CHECK"),
 ("elseif2000", 'fn main(){' + 'if false {print(0);} else ' * 2000 + '{print(1);}}', False, None, "CHECK"),
 ("call chain2000", 'fn main(){let f=fn(x){return x;};print(f(1)' + '(1)' * 2000 + ');}', False, None, "CHECK"),
 ("nul byte", b'fn main(){print(1);}\x00fn evil(){}', False, None, "CHECK"),
 ("huge ident", 'fn main(){let ' + 'a' * 100000 + '=1;}', False, None, "CHECK"),
 ("div zero", 'fn main(){print(1/0);}', True, None, "division by zero"),
 ("recursion", 'fn f(n){return f(n+1);} fn main(){print(f(0));}', True, None, "recursion depth exceeded"),
 ("int overflow assign", 'fn main(){var x: int=9007199254740991;x=x+2;print(x);}', True, None, "type mismatch: expected int"),
]

ERGO = [
 ("typo var", 'fn main(){let count=3;print(cuont);}'),
 ("typo fn", 'fn helper(){return 1;} fn main(){print(helperr());}'),
 ("typo builtin", 'fn main(){print(lenght([1,2]));}'),
 ("type add", 'fn main(){print(1+"a");}'),
 ("type annot", 'fn main(){let x: int="ciao";print(x);}'),
 ("arity user", 'fn f(a,b){return a+b;} fn main(){print(f(1));}'),
 ("arity builtin", 'fn main(){print(len([1],2));}'),
 ("import missing", 'import "nope.n3";\nfn main(){print(1);}'),
 ("import std typo", 'import srot;\nfn main(){print(1);}'),
 ("map key typo", 'fn main(){let m={"name":"x"};print(m["nme"]); }'),
 ("python def", 'def main():\n    print(1)'),
 ("python None", 'fn main(){let x=None;print(x);}'),
 ("python True", 'fn main(){print(True);}'),
 ("single quote", "fn main(){print('ciao');}"),
 ("missing semi", 'fn main(){let x=1\nprint(x);}'),
 ("missing brace", 'fn main(){if true {print(1);}'),
 ("assign let", 'fn main(){let x=1;x=2;print(x);}'),
 ("index oob const", 'fn main(){let xs=[1,2];print(xs[5]);}'),
 ("cond not bool", 'fn main(){if 1 {print(1);}}'),
 ("record field typo", 'type P{name: str; hp: int;}\nfn main(){let p=P("a",3);print(p.hpp);}'),
]

def main():
    if "--ergo-only" not in sys.argv:
        print("== hostile ==")
        bad = 0
        for name, src, run, files, expect in HOSTILE:
            outcome, detail, dt = trial(src, run, files)
            ok = expect in outcome or expect in detail
            bad += 0 if ok else 1
            print(f"{'OK  ' if ok else 'BUG '} {name:22s} {outcome:14s} {dt:.2f}s {detail.splitlines()[-1][:110] if detail else ''}")
        print(f"hostile: {len(HOSTILE)-bad}/{len(HOSTILE)} defined")
    print("== ergonomics (20) ==")
    counts = {"CHECK+REPAIR": 0, "CHECK": 0, "RUNTIME": 0, "BUG": 0}
    for name, src in ERGO:
        outcome, detail, dt = trial(src, run=True)
        if outcome == "CHECK":
            cls = "CHECK+REPAIR" if "repair:{" in detail else "CHECK"
        elif outcome.startswith("RUN rc=") and outcome != "RUN rc=0":
            cls = "RUNTIME"
        else:
            cls = "BUG"
        counts[cls] += 1
        print(f"{cls:13s} {name:20s} {detail.splitlines()[0][:130] if detail else outcome}")
    print("ergo counts:", counts)

if __name__ == "__main__":
    main()
