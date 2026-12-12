#!/usr/bin/env python3
"""Builtin-name shadowing by locals/parameters (fresh f09 root cure).

A builtin name may be declared as a local variable, parameter,
lambda parameter or for variable; resolution is local-first (the
closure desugar lowers a shadowed call to __fn_dispatch, so calling
a shadowed non-fn is the defined runtime `expected fn` error, exit
2, exactly like calling any other non-fn local). Unshadowed, the
builtin is unchanged. Top-level fn/type/graph/import/native names
stay reserved, as do true keywords (`type`, keyword+builtin,
follows the builtin rule for locals).

Synthetic sugar calls (for -> len/type/keys/get, [..] -> list,
a[i]=v -> set, a[k]+=e -> set/get, f".." -> str, e? -> type/assert)
keep the builtin meaning inside a shadowing scope: they are marked
synthetic on the token and never resolve to the local.

Capability enforcement is scope-aware for marked local calls
(let/var/params), fail-closed otherwise (for variables, overflow).

Run: python3 bench/shadow_builtin/test_shadow_builtin.py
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
    p = run([NOD3C, "--general", s, c])
    assert p.returncode == 0, (name, p.stderr)
    p = run([cc, "-O2", "-std=c11", "-I", ROOT / "include", c,
             "-o", exe, "-lm", "-ldl"])
    assert p.returncode == 0, (name, p.stderr)
    checks += 1
    return run([exe], cwd=tmp)

POSITIVE = [
    # the fresh f09 shape: var keys = [] then use it as a list
    ("f09_shape",
     'fn main(){var keys=[];push(keys,"b");push(keys,"a");'
     'print(len(keys),keys[0]);for k in keys{print(k);}}',
     "2 b\nb\na\n"),
    # unshadowed builtin unchanged, initializer sees the builtin
    ("builtin_and_init",
     'fn main(){let m={"x":1};print(join(keys(m),","));'
     'var keys=keys(m);print(keys[0],len(keys));}',
     "x\nx 1\n"),
    ("param_and_lambda_param",
     'fn f(keys){return keys+1;} fn main(){print(f(41));'
     'let g=fn(len){return len*2;};print(g(21));'
     'print(len([1,2,3]));}',
     "42\n42\n3\n"),
    ("fn_valued_shadow",
     'fn main(){let len=fn(xs){return 99;};print(len([1,2]));'
     'for x in [10,20]{print(x);}}',
     "99\n10\n20\n"),
    # sugar-generated builtin calls ignore the shadow
    ("sugar_traps",
     'fn main(){var list=5;var set=7;var get=3;var str="s";'
     'var a=[1,2];a[0]=9;a[1]+=5;'
     'print(list,set,get,str,a[0],a[1],f"v={1+1}");}',
     "5 7 3 s 9 7 v=2\n"),
    ("for_pair_under_shadow",
     'fn main(){var keys=1;var type=2;let m={"a":10,"b":20};'
     'var s=0;for k,v in m{s+=v;}print(s,keys,type);}',
     "30 1 2\n"),
    ("result_guard_under_shadow",
     'fn g(){return {"ok":true,"value":5,"error":nil};}'
     'fn main(){var type=1;var assert=2;let x=g()?;'
     'print(x,type,assert);}',
     "5 1 2\n"),
    ("for_var_shadow",
     'fn main(){for len in [5,6]{print(len);}'
     'for keys in ["a"]{print(keys);}'
     'print(len([1,2,3]));}',
     "5\n6\na\n3\n"),
    ("capture_and_celled",
     'fn main(){var get=1;var set=2;var list=3;'
     'let f=fn(){get=get+10;return get+set+list;};'
     'print(f(),get);let ys=[7];print(ys[0]);}',
     "16 11\n7\n"),
    ("nested_restore",
     'fn main(){var keys=1;{var keys=2;print(keys);}print(keys);'
     '{let print=fn(x){return x+1;};assert(print(41)==42);}'
     'print("restored");}',
     "2\n1\nrestored\n"),
    ("type_local",
     'fn main(){let type=type(1);print(type);'
     'var len=1;len+=2;print(len);}',
     "num\n3\n"),
    ("annotated_shadow",
     'fn f(len:int)->int{return len+1;}'
     'fn main(){var keys:list=[];push(keys,"z");'
     'print(f(1),keys[0]);}',
     "2 z\n"),
    # capability scope marking: local call is not the builtin
    ("cap_local_call",
     'capabilities env; fn main(){'
     'let read_text=fn(p){return "local:"+p;};'
     'print(read_text("x"));}',
     "local:x\n"),
    ("cap_root_not_wrapped",
     'capabilities file_read "data"; fn main(){'
     'let read_text=fn(p){return p;};'
     'print(read_text("/etc/passwd"));}',
     "/etc/passwd\n"),
    ("cap_graphics_local",
     'capabilities; fn main(){'
     'let try_gfx_open=fn(a,b,c,d){return 7;};'
     'print(try_gfx_open(1,2,3,4));}',
     "7\n"),
    ("cap_self_capture",
     'capabilities env; fn main(){'
     'let read_text=fn(p){return read_text;};'
     'print(type(read_text("x")));}',
     "fn\n"),
]

# (name, source, stderr needle) compile-time defined errors
NEGATIVE = [
    ("top_fn_reserved",
     'fn keys(m){return m;} fn main(){print(1);}',
     "reserved identifier"),
    ("type_name_reserved",
     'type keys { hp: int; } fn main(){print(1);}',
     "reserved identifier"),
    ("keyword_reserved",
     'fn main(){let for=1;}',
     "reserved identifier"),
    ("graph_alias_reserved",
     'graph "g.n3" as keys; fn main(){print(1);}',
     "reserved identifier"),
    # capability: shadow in one scope does not exempt the builtin
    # in another (reachable helper), after the block, in the
    # initializer, or from a top-level fn vs script locals
    ("cap_other_fn_denied",
     'capabilities env; fn helper(){return read_text("x");}'
     'fn main(){let read_text=fn(p){return p;};'
     'print(read_text("y"),helper());}',
     "capability not declared: file_read"),
    ("cap_after_block_denied",
     'capabilities env; fn main(){'
     '{let read_text=fn(p){return p;};print(read_text("y"));}'
     'print(read_text("x"));}',
     "capability not declared: file_read"),
    ("cap_initializer_denied",
     'capabilities env; fn main(){'
     'var read_text=read_text("x");print(read_text);}',
     "capability not declared: file_read"),
    ("cap_script_vs_topfn_denied",
     'capabilities env; let read_text=fn(p){return p;};'
     'fn helper(){return read_text("x");}'
     'print(read_text("y"),helper());',
     "capability not declared: file_read"),
    # declared fail-closed: for-variable shadow stays name-checked
    ("cap_for_var_fail_closed",
     'capabilities env; fn main(){'
     'for read_text in [fn(p){return p;}]{print(read_text("y"));}}',
     "capability not declared: file_read"),
]

# (name, source, stderr needle) runtime defined errors, exit 2
RUNTIME = [
    ("shadowed_non_fn_call",
     'fn main(){var keys=[];let m={"a":1};print(keys(m));}',
     "expected fn"),
    ("shadowed_type_non_fn",
     'fn main(){var type=42;print(type);print(type(1));}',
     "expected fn"),
]

def main():
    global checks
    cc = ensure_nod3c()
    with tempfile.TemporaryDirectory(prefix="n3_shadow_") as t:
        tmp = pathlib.Path(t)
        for name, src, expected in POSITIVE:
            p = compile_run(cc, tmp, src, name)
            assert p.returncode == 0, (name, p.returncode, p.stderr)
            assert p.stdout == expected, (name, p.stdout, expected)
        for name, src, needle in NEGATIVE:
            s = tmp / f"{name}.n3"; c = tmp / f"{name}.c"
            s.write_text(src)
            p = run([NOD3C, "--general", s, c])
            assert p.returncode != 0, (name, "ACCEPTED", p.stdout)
            assert needle in p.stderr, (name, p.stderr)
            assert not c.exists(), (name, "invalid source wrote C")
            checks += 1
        for name, src, needle in RUNTIME:
            p = compile_run(cc, tmp, src, name)
            assert p.returncode == 2, (name, p.returncode, p.stdout)
            assert needle in p.stderr, (name, p.stderr)
    print(f"[PASS] shadow_builtin: {checks} checks")
    return 0

if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as e:
        print("[FAIL] shadow_builtin:", repr(e), file=sys.stderr)
        raise
