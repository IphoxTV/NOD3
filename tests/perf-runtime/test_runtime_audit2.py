#!/usr/bin/env python3
"""Perf-runtime differentials: app-shaped audit (follow-up 7).

unique (seen-map str / native radix num / mixed restart paths,
first-occurrence order, -0/+0, identity for collections/fn/
records), join_str all-str direct join, lines LF/CRLF shapes,
sorted_keys/diff_keys on the native keyed sort, sum_field
single lookup, record field get/set (pointer-equality fast
path in the runtime), upper across its 32 KiB chunk boundary,
and string-key sort byte order with prefixes. Expected outputs
are the pre-change semantics, dump-diffed against the backup
runtime+idiom during development. Compiler-aware like the
sibling perf-runtime tests.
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
    "unique_str_order": ("""
import "std/idiom.n3";
fn main() -> int {
    print(join_str(unique(list("b", "a", "b", "c", "a", "")), "|"));
    print(len(unique(list())), join_str(unique(list("x")), "|"));
    return 0;
}
""", (0, "b|a|c|\n0 x\n", "")),
    # First-occurrence order, not value order; -0/+0 collapse to
    # the first of the two.
    "unique_num_order": ("""
import "std/idiom.n3";
fn main() -> int {
    print(join_str(unique(list(3, 1, 3, 2, 1, -0.0, 0, 2.5, 2.5)),
                   "|"));
    print(join_str(unique(list(0, -0.0, 1)), "|"));
    return 0;
}
""", (0, "3|1|2|0|2.5\n0|1\n", "")),
    "unique_mixed": ("""
import "std/idiom.n3";
fn main() -> int {
    print(join_str(unique(list(1, "1", true, 1, "1", false, true,
                               nil, nil, 0, false)), "|"));
    return 0;
}
""", (0, "1|1|true|false|nil|0\n", "")),
    # Collections/fn/records deduplicate by identity.
    "unique_identity": ("""
import "std/idiom.n3";
type Row { id: int; }
fn main() -> int {
    let l1: list = list(1, 2);
    let l2: list = list(1, 2);
    let u: list = unique(list(l1, l2, l1, "a", l2, "a"));
    print(len(u), u[0] == l1, u[1] == l2, u[2]);
    let r1: Row = Row(1);
    let r2: Row = Row(1);
    let ur: list = unique(list(r1, r2, r1, 5, r2, 5));
    print(len(ur), ur[0] == r1, ur[1] == r2, ur[2]);
    let f1: fn = fn(x: int) -> int { return x + 1; };
    print(len(unique(list(f1, f1, "s", f1))), f1(41));
    return 0;
}
""", (0, "3 true true a\n3 true true 5\n2 42\n", "")),
    # Speculative homogeneous fast paths restart into the general
    # path on a late foreign element, order preserved.
    "unique_restart": ("""
import "std/idiom.n3";
fn main() -> int {
    var xs: list = [];
    var i: int = 0;
    while (i < 1000) { push(xs, "k" + str(i % 100)); i += 1; }
    push(xs, 42); push(xs, "k0"); push(xs, 42);
    let ux: list = unique(xs);
    print(len(ux), ux[0], ux[len(ux) - 1]);
    var ys: list = [];
    i = 0;
    while (i < 1000) { push(ys, i % 100); i += 1; }
    push(ys, "tail"); push(ys, 0); push(ys, "tail");
    let uy: list = unique(ys);
    print(len(uy), uy[0], uy[len(uy) - 1]);
    return 0;
}
""", (0, "101 k0 42\n101 0 tail\n", "")),
    # Scale + order checksum: 100k elements, 30k distinct; the
    # last first-occurrence pins input order at scale.
    "unique_scale": ("""
import "std/idiom.n3";
fn main() -> int {
    var us: list = [];
    var un: list = [];
    var i: int = 0;
    while (i < 100000) {
        push(us, "key" + str((i * 7919) % 30000));
        push(un, (i * 7919) % 30000);
        i += 1;
    }
    let a: list = unique(us);
    let b: list = unique(un);
    print(len(a), a[0], a[len(a) - 1]);
    print(len(b), b[0], b[len(b) - 1]);
    return 0;
}
""", (0, "30000 key0 key22081\n30000 0 22081\n", "")),
    "join_str_shapes": ("""
import "std/idiom.n3";
fn main() -> int {
    print(join_str(list("a", "b", "c"), ","));
    print(join_str(list("a", 1, true, nil, 2.5), ","));
    print(len(join_str(list(), ",")));
    print(join_str(list("only"), ","));
    print(join_str(list(1, 2), "-"));
    return 0;
}
""", (0, "a,b,c\na,1,true,nil,2.5\n0\nonly\n1-2\n", "")),
    "lines_shapes": ("""
import "std/idiom.n3";
fn main() -> int {
    print(join_str(lines("a\\nb\\nc"), "|"));
    print(join_str(lines("a\\nb\\nc\\n"), "|"));
    print(join_str(lines("a\\r\\nb\\r\\nc\\r\\n"), "|"));
    print(join_str(lines("a\\r\\nb\\nc"), "|"));
    print(len(lines("")), len(lines("\\n")));
    print(join_str(lines("a\\n\\nb"), "|"));
    print(len(lines("a\\rb")[0]));
    print(join_str(lines("a\\r"), "|"));
    return 0;
}
""", (0, "a|b|c\na|b|c\na|b|c\na|b|c\n0 1\na||b\n3\na\n", "")),
    "sorted_diff_keys": ("""
import "std/idiom.n3";
fn main() -> int {
    let m: map = map();
    m["pear"] = 1; m["apple"] = 2; m["kiwi"] = 3;
    m["app"] = 4; m["apple2"] = 5;
    print(join_str(sorted_keys(m), "|"));
    print(len(sorted_keys(map())));
    let m2: map = map();
    m2["apple"] = 2; m2["pear"] = 9; m2["fig"] = 1;
    print(join_str(diff_keys(m, m2), "|"));
    print(len(diff_keys(m, m)));
    return 0;
}
""", (0, "app|apple|apple2|kiwi|pear\n0\n"
        "app|apple2|fig|kiwi|pear\n0\n", "")),
    "sum_field_ragged": ("""
import "std/idiom.n3";
fn main() -> int {
    print(sum_field(list({"v": 1.5}, {"v": 2}, {"x": 9},
                         {"v": "s"}, "junk", {"v": nil},
                         list(1), {"v": -0.5}), "v"));
    print(sum_field(list(), "v"));
    return 0;
}
""", (0, "3\n0\n", "")),
    "record_field": ("""
type Row { id: int; name: str; score: int; active: bool; }
fn main() -> int {
    let row: Row = Row(7, "n", 42, true);
    print(row.id, row.name, row.score, row.active);
    row.score = row.score + 1;
    row.name = "m";
    print(row.score, row.name);
    var total: int = 0;
    var i: int = 0;
    while (i < 1000) {
        let r: Row = Row(i, "x", i % 10, false);
        total = total + r.score + r.id;
        i += 1;
    }
    print(total);
    return 0;
}
""", (0, "7 n 42 true\n43 m\n504000\n", "")),
    # upper across the 32 KiB chunk boundary, exact bytes.
    "upper_chunks": ("""
import "std/idiom.n3";
fn main() -> int {
    print(upper("aBc9z!"));
    var big: str = "";
    var i: int = 0;
    while (i < 5000) { big = big + "aBcDeFgHiJ"; i += 1; }
    let up: str = upper(big);
    print(len(up), slice(up, 0, 10),
          slice(up, len(up) - 10, len(up)));
    print(lower("AbC9Z!"));
    return 0;
}
""", (0, "ABC9Z!\n50000 ABCDEFGHIJ ABCDEFGHIJ\nabc9z!\n", "")),
    # String-key sort byte order with prefixes (the memcmp
    # compare), stability on equal keys.
    "sort_by_str_prefix": ("""
import "std/idiom.n3";
fn main() -> int {
    let rows: list = list(list("pear", 1), list("app", 2),
                           list("apple", 3), list("app", 4),
                           list("", 5));
    let sorted: list = sort_by(rows, fn(r) { return r[0]; });
    for r in sorted { print(r[0], r[1]); }
    return 0;
}
""", (0, " 5\napp 2\napp 4\napple 3\npear 1\n", "")),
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
