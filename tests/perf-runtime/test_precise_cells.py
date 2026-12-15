#!/usr/bin/env python3
"""Perf-runtime differentials: precise closure cells, type-kind
equality, known-kind len (2026-12-14 general perf pass).

Only var/param declarations actually captured by a lambda become
cells; uncaptured locals in a function that merely contains a
lambda keep native storage. Captured var sharing, let snapshot,
for-loop capture, shadowing, self-recursion and nested capture
must be unchanged. type(x)=="str" (and the other kind literals)
lowers to a kind compare; nominal/other literals keep the string
form. len() of a known list/map/str reads the length field;
unknown kind keeps the n3g_len_i error.

Each case is a whole program; expected = (exit code, stdout,
stderr substring). Run:
    python3 tests/perf-runtime/test_precise_cells.py
--dump prints actual results instead of asserting (used to diff
against a baseline compiler via NOD3C_OVERRIDE /
NOD3_INCLUDE_OVERRIDE). Without an override, nod3c is rebuilt first
when missing or older than the frontend sources.
"""
from __future__ import annotations
import os, pathlib, shutil, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
COMPILER_OVERRIDE = os.environ.get("NOD3C_OVERRIDE")
COMPILER = COMPILER_OVERRIDE or str(
    ROOT / "build_general" / ("nod3c.exe" if os.name == "nt" else "nod3c"))
INCLUDE = os.environ.get("NOD3_INCLUDE_OVERRIDE") or str(ROOT / "include")
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}


def cc_command(source, output):
    """Portable C11 compile command (shared perf-runtime shape).

    CC is honoured as-is; otherwise MSVC cl is preferred on Windows
    (gcc/clang/cc as fallback), cc/gcc/clang elsewhere. cl gets MSVC
    flags (no /WX: MSVC warnings are not GCC's) with an explicit obj
    path next to the exe and no incremental link; gcc/clang keep
    -Wall -Wextra -Werror, plus ws2_32 on Windows, libm (and libdl
    on Linux) elsewhere.
    """
    candidates = ("cl", "gcc", "clang", "cc") if os.name == "nt" \
        else ("cc", "gcc", "clang")
    cc = os.environ.get("CC") or next(
        (c for c in candidates if shutil.which(c)), None)
    assert cc, "no C11 compiler found (set CC)"
    if cc.replace("\\", "/").rsplit("/", 1)[-1].lower() in ("cl", "cl.exe"):
        out = str(output)
        obj = out[:-4] + ".obj" if out.lower().endswith(".exe") \
            else out + ".obj"
        return [cc, "/nologo", "/O2", "/std:c11", "/W4",
                "/I" + INCLUDE, str(source),
                "/Fo" + str(obj), "/Fe:" + str(output),
                "/link", "/INCREMENTAL:NO"]
    cmd = [cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
           "-I" + INCLUDE, str(source), "-o", str(output)]
    if os.name == "nt":
        cmd.append("-lws2_32")
    else:
        cmd += ["-lm", "-ldl"] if sys.platform.startswith("linux") else ["-lm"]
    return cmd


def ensure_compiler():
    """Build nod3c when missing/stale (never when overridden)."""
    compiler = pathlib.Path(COMPILER)
    if COMPILER_OVERRIDE:
        assert compiler.exists(), f"NOD3C_OVERRIDE not found: {COMPILER}"
        return
    sources = [ROOT / "src" / "nod3c.c",
               ROOT / "src" / "nod3_general_frontend.h"]
    if compiler.exists() and all(
            compiler.stat().st_mtime >= s.stat().st_mtime for s in sources):
        return
    compiler.parent.mkdir(exist_ok=True)
    tmp = compiler.with_name(
        compiler.stem + f".tmp{os.getpid()}" + compiler.suffix)
    p = subprocess.run(cc_command(ROOT / "src" / "nod3c.c", tmp),
                       capture_output=True, text=True, env=ENV, cwd=ROOT)
    assert p.returncode == 0, ("frontend compilation failed",
                               p.stdout, p.stderr)
    os.replace(tmp, compiler)



CASES = {
    "counter_shared_cell": ("""
fn main() -> int {
    var k: int = 0;
    let inc: fn = fn() -> int { k = k + 1; return k; };
    let get: fn = fn() -> int { return k; };
    print(inc(), inc(), get());
    k = 10;
    print(get(), inc());
    return 0;
}
""", (0, "1 2 2\n10 11\n", "")),
    "let_snapshot": ("""
fn main() -> int {
    var x: int = 1;
    let a: int = x;
    let f: fn = fn() -> int { return a; };
    x = 2;
    print(f(), x);
    return 0;
}
""", (0, "1 2\n", "")),
    "for_capture_mutation": ("""
fn main() -> int {
    var fns: list = list();
    var i: int = 0;
    while (i < 3) {
        var v: int = i * 100;
        push(fns, fn() -> int { return v; });
        v = v + 2;
        i = i + 1;
    }
    print(fns[0](), fns[1](), fns[2]());
    return 0;
}
""", (0, "2 102 202\n", "")),
    "param_captured_and_plain": ("""
fn make(base: int, unused: int) -> fn {
    var total: int = base;
    var scratch: int = unused * 2;
    scratch = scratch + 1;
    return fn(x: int) -> int { total = total + x; return total; };
}
fn main() -> int {
    let f: fn = make(10, 5);
    let g: fn = make(100, 5);
    print(f(1), f(2), g(3));
    return 0;
}
""", (0, "11 13 103\n", "")),
    "nested_capture": ("""
fn main() -> int {
    var s: int = 50;
    let outer: fn = fn(a: int) -> fn {
        var t: int = a + s;
        return fn(b: int) -> int { t = t + b; return t; };
    };
    let inner: fn = outer(5);
    s = 1000;
    print(inner(2), inner(1));
    return 0;
}
""", (0, "57 58\n", "")),
    "shadowing": ("""
fn main() -> int {
    var x: int = 1;
    let f: fn = fn() -> int { return x; };
    var r: int = 0;
    if (true) {
        var x: int = 3;
        r = x;
    }
    print(r, f());
    return 0;
}
""", (0, "3 1\n", "")),
    "self_recursive_cell": ("""
fn main() -> int {
    var fact: any = nil;
    fact = fn(n: int) -> int {
        if (n <= 1) { return 1; }
        return n * fact(n - 1);
    };
    print(fact(6));
    return 0;
}
""", (0, "720\n", "")),
    "uncaptured_loop_with_lambda_present": ("""
fn main() -> int {
    let tag: fn = fn() -> str { return "x"; };
    var a: int = 0; var i: int = 0;
    while (i < 100000) { a = a + i; i = i + 1; }
    print(a, tag());
    return 0;
}
""", (0, "4999950000 x\n", "")),
    "type_kind_equality": ("""
type Point { x: int; y: int; }
fn main() -> int {
    var vals: list = list(nil, 1, true, "s", list(1), map(), Point(1, 2));
    var i: int = 0;
    while (i < len(vals)) {
        var v: any = vals[i];
        print(type(v) == "nil", type(v) == "num",
              type(v) == "bool", type(v) == "str",
              type(v) == "list", type(v) == "map",
              type(v) == "fn", type(v) == "Point",
              type(v) != "str", "str" == type(v));
        i = i + 1;
    }
    let f: fn = fn() -> int { return 1; };
    print(type(f) == "fn", type(1) == "int");
    return 0;
}
""", (0, "true false false false false false false false true false\n"
          "false true false false false false false false true false\n"
          "false false true false false false false false true false\n"
          "false false false true false false false false false true\n"
          "false false false false true false false false true false\n"
          "false false false false false true false false true false\n"
          "false false false false false false false true true false\n"
          "true false\n", "")),
    "known_kind_len": ("""
fn main() -> int {
    var xs: list = list(1, 2, 3);
    var m: map = map();
    m["a"] = 1; m["b"] = 2;
    var s: str = "ciao";
    var any_v: any = xs;
    print(len(xs), len(m), len(s), len(any_v), len(list(9)));
    return 0;
}
""", (0, "3 2 4 3 1\n", "")),
    "len_unknown_kind_error": ("""
fn main() -> int {
    var v: any = 5;
    print(len(v));
    return 0;
}
""", (2, "", "len requires str/list/map")),
}


def build_run(name, src, tmp):
    source = tmp / (name + ".n3"); c = tmp / (name + ".c")
    exe = tmp / (name + (".exe" if os.name == "nt" else ""))
    source.write_text(src, encoding="utf-8")
    p = subprocess.run([COMPILER, "--general", str(source), str(c)],
                       capture_output=True, text=True, env=ENV, cwd=ROOT)
    if p.returncode != 0:
        return ("nod3c-fail", p.stdout, p.stderr)
    p = subprocess.run(cc_command(c, exe), capture_output=True,
                       text=True, env=ENV, cwd=ROOT)
    if p.returncode != 0:
        return ("cc-fail", p.stdout, p.stderr)
    p = subprocess.run([str(exe)], capture_output=True, text=True,
                       env=ENV, cwd=ROOT, timeout=30)
    return (p.returncode, p.stdout, p.stderr)


def main():
    dump = "--dump" in sys.argv
    ensure_compiler()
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
                print(f"  expected rc={exp_rc} out={exp_out!r} err~{exp_err!r}")
                print(f"  actual   rc={rc} out={out!r} err={err!r}")
    if failures:
        print(f"{failures} failure(s)")
        return 1
    if not dump:
        print(f"all {len(CASES)} cases pass")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
