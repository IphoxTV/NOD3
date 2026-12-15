#!/usr/bin/env python3
"""Perf-runtime differentials: native keyed sort (__sort_keyed).

std/idiom sort_by/sort_desc_by decorate into a flat key list and
the runtime sorts flat (key, index) scratch (numeric radix,
string merge) instead of allocating a [key, payload] pair list
per element -- the pair form blew the 64 MiB managed budget at
1M elements and ran 0.58x Python sorted(key=) at 200k on the PC.
Semantics pinned here: stability both directions, key closure
called once per element, input untouched, mixed/other keys a
defined error, singleton key unchecked, NaN/-0 ordering, scale
(300k and 1M numeric keys complete; the pair form needed ~3x
the memory), and small-sort cost: the 16-bit radix count[65536]
fixed cost made 20k repeated n=2 numeric sorts take 4.87s
(243us/call) vs 0.009s for string keys, so n<=2048 merges,
2049..16383 uses 8-bit radix with a stack count[256], and only
n>=16384 pays the wide passes; the timing gate below fails if
a fixed per-call cost like that returns. Compiler-aware like
the sibling perf-runtime tests:
without an override, nod3c is rebuilt first when missing or older
than the frontend sources.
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
    "num_stable": ("""
import "std/idiom.n3";
fn main() -> int {
    let rows: list = list(list(2, "a"), list(1, "b"), list(2, "c"),
                          list(1, "d"), list(2, "e"));
    let out: list = sort_by(rows, fn(r) { return r[0]; });
    for r in out { print(r[0], r[1]); }
    print("input", rows[0][1], rows[1][1]);
    return 0;
}
""", (0, "1 b\n1 d\n2 a\n2 c\n2 e\ninput a b\n", "")),
    "desc_stable": ("""
import "std/idiom.n3";
fn main() -> int {
    let rows: list = list(list(2, "a"), list(1, "b"), list(2, "c"),
                          list(1, "d"), list(2, "e"));
    let out: list = sort_desc_by(rows, fn(r) { return r[0]; });
    for r in out { print(r[0], r[1]); }
    return 0;
}
""", (0, "2 a\n2 c\n2 e\n1 b\n1 d\n", "")),
    "str_keys": ("""
import "std/idiom.n3";
fn main() -> int {
    let out: list = sort_by(list("pear", "apple", "kiwi", "apple"),
                            fn(s) { return s; });
    print(join_str(out, ","));
    let d: list = sort_desc_by(list("pear", "apple", "kiwi"),
                               fn(s) { return s; });
    print(join_str(d, ","));
    return 0;
}
""", (0, "apple,apple,kiwi,pear\npear,kiwi,apple\n", "")),
    "key_once": ("""
import "std/idiom.n3";
fn main() -> int {
    var calls: int = 0;
    let out: list = sort_by(list(3, 1, 2), fn(x) {
        calls = calls + 1; return x; });
    print(join_str(out, ","), calls);
    return 0;
}
""", (0, "1,2,3 3\n", "")),
    "mixed_keys": ("""
import "std/idiom.n3";
fn main() -> int {
    let out: list = sort_by(list(1, "a"), fn(x) { return x; });
    print(len(out));
    return 0;
}
""", (2, "", "sort_by keys must be all num or all str")),
    "bool_keys": ("""
import "std/idiom.n3";
fn main() -> int {
    let out: list = sort_by(list(true, false), fn(x) { return x; });
    print(len(out));
    return 0;
}
""", (2, "", "sort_by keys must be all num or all str")),
    "empty_singleton": ("""
import "std/idiom.n3";
fn main() -> int {
    print(len(sort_by([], fn(x) { return x; })),
          sort_by([true], fn(x) { return x; })[0],
          len(sort_desc_by([], fn(x) { return x; })));
    return 0;
}
""", (0, "0 true 0\n", "")),
    "floats_neg_zero": ("""
import "std/idiom.n3";
fn main() -> int {
    let out: list = sort_by(list(1.5, -2.25, 0, 1.5, -100),
                            fn(x) { return x; });
    print(join_str(out, ","));
    return 0;
}
""", (0, "-100,-2.25,0,1.5,1.5\n", "")),
    "scale_300k": ("""
import "std/idiom.n3";
fn main() -> int {
    var xs: list = [];
    var i: int = 0;
    var s: int = 123456789;
    while (i < 300000) {
        s = (s * 1103515245 + 12345) % 2147483648;
        push(xs, s % 1000003);
        i += 1;
    }
    let out: list = sort_by(xs, fn(x) { return x; });
    var ok: bool = true;
    i = 1;
    while (i < len(out)) {
        if (out[i] < out[i - 1]) { ok = false; }
        i += 1;
    }
    print(len(out), ok, out[0], out[len(out) - 1]);
    return 0;
}
""", (0, "300000 true 125 999711\n", "")),
    "scale_str_50k": ("""
import "std/idiom.n3";
fn main() -> int {
    var xs: list = [];
    var i: int = 0;
    var s: int = 987654321;
    while (i < 50000) {
        s = (s * 1103515245 + 12345) % 2147483648;
        push(xs, "k" + str(s % 100000));
        i += 1;
    }
    let out: list = sort_by(xs, fn(x) { return x; });
    var ok: bool = true;
    i = 1;
    while (i < len(out)) {
        if (out[i] < out[i - 1]) { ok = false; }
        i += 1;
    }
    print(len(out), ok);
    return 0;
}
""", (0, "50000 true\n", "")),
    # -0/+0 are equal keys: input order among them (mz, pz, mz2)
    # in both directions, on the small-sort merge path.
    "neg_zero_desc": ("""
import "std/idiom.n3";
fn main() -> int {
    let mz: num = 0.0 / -1.0;
    let rows: list = list(list(1, "one"), list(mz, "mz"),
                          list(0, "pz"), list(-1, "neg"),
                          list(mz, "mz2"));
    let a: list = sort_by(rows, fn(r) { return r[0]; });
    for r in a { print(r[1]); }
    let d: list = sort_desc_by(rows, fn(r) { return r[0]; });
    for r in d { print(r[1]); }
    return 0;
}
""", (0, "neg\nmz\npz\nmz2\none\none\nmz\npz\nmz2\nneg\n", "")),
    "str_dup_stable": ("""
import "std/idiom.n3";
fn main() -> int {
    let rows: list = list(list("b", 0), list("a", 1), list("b", 2),
                          list("a", 3), list("b", 4));
    let a: list = sort_by(rows, fn(r) { return r[0]; });
    for r in a { print(r[0], r[1]); }
    let d: list = sort_desc_by(rows, fn(r) { return r[0]; });
    for r in d { print(r[0], r[1]); }
    return 0;
}
""", (0, "a 1\na 3\nb 0\nb 2\nb 4\nb 0\nb 2\nb 4\na 1\na 3\n", "")),
    # Every scratch/algorithm boundary: stack (128), merge (2048),
    # 8-bit radix, wide 16-bit radix (16384). Duplicated keys with
    # -0/+0 rows first; sortedness and stability both directions.
    "boundary_sizes": ("""
import "std/idiom.n3";
fn check(n: int) -> bool {
    let mz: num = 0.0 / -1.0;
    var rows: list = list(list(mz, -2), list(0, -1));
    var i: int = 0;
    while (i < n) {
        push(rows, list((i * 37) % 101 - 50, i));
        i += 1;
    }
    let a: list = sort_by(rows, fn(r) { return r[0]; });
    let d: list = sort_desc_by(rows, fn(r) { return r[0]; });
    var ok: bool = len(a) == n + 2 && len(d) == n + 2;
    i = 1;
    while (i < len(a)) {
        if (a[i][0] < a[i - 1][0]) { ok = false; }
        if (a[i][0] == a[i - 1][0] && a[i][1] < a[i - 1][1]) {
            ok = false;
        }
        if (d[i][0] > d[i - 1][0]) { ok = false; }
        if (d[i][0] == d[i - 1][0] && d[i][1] < d[i - 1][1]) {
            ok = false;
        }
        i += 1;
    }
    return ok;
}
fn main() -> int {
    print(check(127), check(128), check(129), check(2047),
          check(2048), check(2049), check(16383), check(16384),
          check(16385));
    return 0;
}
""", (0, "true true true true true true true true true\n", "")),
    # Timing gate for repeated small numeric sorts. Bounds are
    # ~80x the measured VM time (20k n=2 in ~0.006s, string-key
    # parity) and ~10x below the count[65536] regression
    # (20k n=2 in 4.87s; 5k n=16 would take ~1.2s).
    "small_repeated_timing": ("""
import "std/idiom.n3";
fn main() -> int {
    var i: int = 0;
    var acc: int = 0;
    var t0: num = monotonic();
    while (i < 20000) {
        let out: list = sort_by(list(2, 1), fn(x) { return x; });
        acc += out[0];
        i += 1;
    }
    print(monotonic() - t0 < 0.5, acc);
    i = 0; acc = 0; t0 = monotonic();
    while (i < 20000) {
        let out: list = sort_desc_by(list(1, 2), fn(x) { return x; });
        acc += out[0];
        i += 1;
    }
    print(monotonic() - t0 < 0.5, acc);
    i = 0; acc = 0; t0 = monotonic();
    while (i < 5000) {
        let out: list = sort_by(
            list(8, 7, 6, 5, 4, 3, 2, 1, 0, -1, -2, -3, -4, -5, -6, -7),
            fn(x) { return x; });
        acc += out[0];
        i += 1;
    }
    print(monotonic() - t0 < 0.5, acc);
    return 0;
}
""", (0, "true 20000\ntrue 40000\ntrue -35000\n", "")),
    "scale_1m": ("""
import "std/idiom.n3";
fn main() -> int {
    var xs: list = [];
    var i: int = 0;
    var s: int = 123456789;
    while (i < 1000000) {
        # Park-Miller: product stays exact in a double, unlike
        # the 300k LCG above whose sequence degenerates.
        s = (s * 48271) % 2147483647;
        push(xs, s % 1000003);
        i += 1;
    }
    let out: list = sort_by(xs, fn(x) { return x; });
    var ok: bool = true;
    var total: num = 0;
    i = 0;
    while (i < len(out)) {
        if (i > 0 && out[i] < out[i - 1]) { ok = false; }
        total += out[i];
        i += 1;
    }
    print(len(out), ok, out[0], out[len(out) - 1], total);
    return 0;
}
""", (0, "1000000 true 0 1000001 499899891782\n", "")),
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
