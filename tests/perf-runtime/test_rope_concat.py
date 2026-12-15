#!/usr/bin/env python3
"""Perf-runtime differentials: rope concat + flattened chains.

Concat used to copy the accumulated prefix at every +: the
s=s+chunk build loop was quadratic (100k x 16B: 45 s vs Python
+= 7 ms; bench/perf-runtime/README.md). Large concats are now
weight-balanced rope nodes flattened on first byte access;
a+b+c+... chains (f-strings included) emit one
n3g_str_concat_many; empty operand is the identity. Pinned
here: alias safety (t=s survives later appends), equality /
order / hash-as-map-key across rope and flat forms, slice /
join / split / upper / print consumers, GC survival of rope
children + cached flat, chain side-effect order, chain past
the 16-operand cap, any+any error replay, and a timing gate
on the accumulation loop (~100x below the quadratic form).
Compiler-aware like the sibling perf-runtime tests."""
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
    "accum_alias_gc": ("""
import "std/text.n3";
fn main() -> int {
    var s: str = "";
    var i: int = 0;
    while (i < 20000) { s = s + "0123456789abcdef"; i += 1; }
    let t: str = s;
    s = s + "XYZ";
    print(len(t), len(s), slice(s, len(s) - 3, len(s)));
    print(slice(t, 0, 16), slice(t, len(t) - 16, len(t)));
    gc();
    print(len(s), slice(s, 100000, 100016), upper(slice(s, 0, 4)));
    return 0;
}
""", (0, "320000 320003 XYZ\n0123456789abcdef 0123456789abcdef\n320003 0123456789abcdef 0123\n", "")),
    "rope_equal_map": ("""
fn build(n: int, chunk: str) -> str {
    var s: str = "";
    var i: int = 0;
    while (i < n) { s = s + chunk; i += 1; }
    return s;
}
fn main() -> int {
    let a: str = build(2000, "abcdefgh");
    let b: str = build(2000, "abcdefgh");
    let c: str = build(2000, "abcdefgx");
    print(a == b, a == c, a < c, c > a, a <= b);
    var m: map = {};
    m[a] = 42;
    print(m[b], has(m, c), len(keys(m)[0]));
    print(join(list(a, "!"), "" ) == a + "!");
    return 0;
}
""", (0, "true false true true true\n42 false 16000\ntrue\n", "")),
    "rope_consumers": ("""
import "std/text.n3";
import "std/idiom.n3";
fn main() -> int {
    var s: str = "";
    var i: int = 0;
    while (i < 3000) { s = s + "ab,cd\\n"; i += 1; }
    print(len(s), contains(s, "cd\\nab"), starts_with(s, "ab,"));
    let parts: list = split(slice(s, 0, 12), ",");
    print(len(parts), parts[0], parts[1]);
    print(len(lines(s)), slice(upper(s), 0, 5));
    print(str(s) == s, len(trim(slice(s, 0, 3))));
    return 0;
}
""", (0, "18000 true true\n3 ab cd\nab\n3000 AB,CD\ntrue 3\n", "")),
    "chain_order": ("""
fn main() -> int {
    var log: str = "";
    let tap = fn(x: str) -> str { log = log + x; return x; };
    let s: str = tap("a") + tap("b") + tap("c") + tap("d");
    print(s, log);
    var v: str = "x";
    let bump = fn() -> str { v = "y"; return "!"; };
    let t: str = v + bump() + v;
    print(t, v);
    return 0;
}
""", (0, "abcd abcd\nx!y y\n", "")),
    "chain_long_fstring": ("""
fn main() -> int {
    let a: str = "0123456789";
    let s: str = a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a+a;
    print(len(s), slice(s, 0, 10), slice(s, len(s) - 10, len(s)));
    print(f"{a}-{a}-{a}-{a}");
    print("" + a, a + "", "" + "");
    return 0;
}
""", (0, "200 0123456789 0123456789\n0123456789-0123456789-0123456789-0123456789\n0123456789 0123456789 \n", "")),
    "any_concat_errors": ("""
fn main() -> int {
    var x: any = "a";
    var y: any = 1;
    print(x + y);
    return 0;
}
""", (2, "", "expected a number")),
    "accum_timing": ("""
fn main() -> int {
    var s: str = "";
    var i: int = 0;
    let t0: num = monotonic();
    while (i < 100000) { s = s + "0123456789abcdef"; i += 1; }
    print(monotonic() - t0 < 2.0, len(s));
    return 0;
}
""", (0, "true 1600000\n", "")),
    "chain_timing": ("""
fn main() -> int {
    let a: str = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    var s: str = "";
    var i: int = 0;
    var tot: int = 0;
    let t0: num = monotonic();
    while (i < 200000) {
        s = a + a + a + a + a + a + a + a;
        tot += len(s);
        i += 1;
    }
    print(monotonic() - t0 < 1.0, tot);
    return 0;
}
""", (0, "true 51200000\n", "")),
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
                       env=ENV, cwd=ROOT, timeout=60)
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
