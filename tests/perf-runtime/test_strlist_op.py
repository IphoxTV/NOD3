#!/usr/bin/env python3
"""Perf-runtime differentials: native string/list ops
(__strlist_op behind std/idiom + std/text + std/list).

The interpreted push/get/set loops ran 0.21-0.65x idiomatic
Python (trim/strip, reverse/slice, copy/slice, starts/ends,
count_by/Counter, group_by/defaultdict; bench/perf-runtime/
run_strlist.py). One kind-multiplexed internal primitive
(the __hash precedent, no new public builtin) now backs
copy/take/drop/pop_list/reverse_list/extend_list, index_of/
contains_value/count_value, count_by/group_by/index_by/
group_sum/group_count/merge_maps, trim/starts_with/ends_with/
replace and chars. Semantics pinned here: clamping, input
untouched, first-key order, last-wins position, string-value
group_sum concatenation, nil-first group_sum error, key
closure called once per element with values snapshotted,
empty/identity text cases, scale. Compiler-aware like the
sibling perf-runtime tests: without an override, nod3c is
rebuilt first when missing or older than the frontend sources.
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
    "part_family": ("""
import "std/idiom.n3";
fn main() -> int {
    let xs: list = list(10, 20, 30, 40);
    print(join_str(copy_list(xs), ","), join_str(take(xs, 2), ","),
          join_str(take(xs, 99), ","), len(take(xs, 0)),
          len(take(xs, -3)));
    print(join_str(drop(xs, 2), ","), join_str(drop(xs, 99), ","),
          join_str(drop(xs, -1), ","), join_str(pop_list(xs), ","),
          len(pop_list([])));
    print(join_str(reverse_list(xs), ","), len(reverse_list([])),
          join_str(extend_list(xs, list(50)), ","),
          join_str(xs, ","));
    let c: list = copy_list(xs);
    c[0] = 99;
    print(xs[0], c[0]);
    return 0;
}
""", (0, "10,20,30,40 10,20 10,20,30,40 0 0\n"
         "30,40  10,20,30,40 10,20,30 0\n"
         "40,30,20,10 0 10,20,30,40,50 10,20,30,40\n10 99\n", "")),
    "index_count_value": ("""
import "std/idiom.n3";
fn main() -> int {
    let xs: list = list("a", 1, "a", true, 1, nil, list(1));
    print(index_of(xs, "a"), index_of(xs, 1), index_of(xs, true),
          index_of(xs, nil), index_of(xs, "zz"), index_of([], 1));
    print(count_value(xs, "a"), count_value(xs, 1),
          count_value(xs, list(1)), contains_value(xs, true),
          contains_value(xs, 2));
    # Identity for collections: the same list object is found.
    let inner: list = list(7);
    print(index_of(list(list(7), inner), inner));
    return 0;
}
""", (0, "0 1 3 5 -1 -1\n2 2 0 true false\n1\n", "")),
    "count_by": ("""
import "std/idiom.n3";
fn main() -> int {
    let cb: map = count_by(list("b", "a", "b", 1, "1", 1.5, true,
                                nil, "a"));
    print(len(cb), join_str(keys(cb), ","));
    print(get(cb, "b"), get(cb, "a"), get(cb, "1"),
          get(cb, "1.5"), get(cb, "true"), get(cb, "nil"));
    print(len(count_by([])));
    return 0;
}
""", (0, "6 b,a,1,1.5,true,nil\n2 2 2 1 1 1\n0\n", "")),
    "group_index_sum_count": ("""
import "std/idiom.n3";
fn main() -> int {
    let rows: list = list(list("g", 1), list("h", 2),
                          list("g", 3), list(9, 4));
    let gb: map = group_by(rows, fn(r) { return r[0]; });
    print(join_str(keys(gb), ","), len(get(gb, "g")),
          get(gb, "g")[1][1], len(get(gb, "9")));
    let ib: map = index_by(rows, fn(r) { return r[0]; });
    print(join_str(keys(ib), ","), get(ib, "g")[1]);
    let gs: map = group_sum(rows, 0, 1);
    print(get(gs, "g"), get(gs, "h"), get(gs, "9"));
    let gc: map = group_count(rows, 0);
    print(get(gc, "g"), get(gc, "9"), len(group_count([], 0)));
    # String values concatenate, as the loop form's + did.
    let words: list = list(list("k", "a"), list("k", "b"));
    print(get(group_sum(words, 0, 1), "k"));
    return 0;
}
""", (0, "g,h,9 2 3 1\ng,h,9 3\n4 2 4\n2 1 0\nab\n", "")),
    "group_snapshot": ("""
import "std/idiom.n3";
fn main() -> int {
    # The key closure mutates xs elements after visiting them:
    # grouped values are the snapshots taken at visit time.
    var xs: list = list(list("a", 1), list("a", 2));
    var calls: int = 0;
    let gb: map = group_by(xs, fn(r) {
        calls = calls + 1;
        xs[0] = list("z", 99);
        return r[0];
    });
    print(calls, len(get(gb, "a")), get(gb, "a")[0][1]);
    return 0;
}
""", (0, "2 2 1\n", "")),
    "merge_maps": ("""
import "std/idiom.n3";
fn main() -> int {
    let a: map = map_of(list("x", 1, "y", 2));
    let b: map = map_of(list("y", 3, "z", 4));
    let m: map = merge_maps(a, b);
    print(join_str(keys(m), ","), get(m, "x"), get(m, "y"),
          get(m, "z"));
    print(get(a, "y"), len(a), len(merge_maps(map(), b)),
          len(merge_maps(a, map())));
    return 0;
}
""", (0, "x,y,z 1 3 4\n2 2 2 2\n", "")),
    "text_ops": ("""
import "std/idiom.n3";
fn main() -> int {
    print("[" + trim("  hi there \\t\\r\\n") + "]",
          "[" + trim("hi") + "]", "[" + trim("   ") + "]",
          "[" + trim("") + "]", "[" + trim("\\tx\\n") + "]");
    print(starts_with("hello", "he"), starts_with("hello", ""),
          starts_with("hello", "hello!"), starts_with("", ""),
          ends_with("hello", "lo"), ends_with("hello", ""),
          ends_with("hi", "hello"));
    print(replace("aaa", "aa", "b"), replace("abcabc", "b", "XX"),
          replace("abc", "", "x"), replace("abc", "z", "x"),
          replace("", "a", "x"), replace("a", "a", ""),
          replace("ab", "ab", "c"));
    print(join_str(chars("abc"), "|"), len(chars("")));
    return 0;
}
""", (0, "[hi there] [hi] [] [] [x]\n"
         "true true false true true true false\n"
         "ba aXXcaXXc abc abc   c\n"
         "a|b|c 0\n", "")),
    "group_sum_nil_first": ("""
import "std/idiom.n3";
fn main() -> int {
    let rows: list = list(list("k", nil), list("k", 1));
    print(get(group_sum(rows, 0, 1), "k"));
    return 0;
}
""", (2, "", "expected a number")),
    # Known-wrapper inline (follow-up 10): trim/starts_with/
    # ends_with calls whose callee body is exactly the std/text
    # wrapper emit the direct runtime form. Pinned here: values
    # in bool contexts, qualified import, a same-named user
    # function with a different body and a shadowing local are
    # NOT inlined, argument evaluation order, indirect calls
    # through map_list keep the wrapper, native-signature caller.
    "text_inline": ("""
import "std/text.n3" as Text;
import "std/idiom.n3";
fn f() -> str { print("f"); return "  abc  "; }
fn g() -> str { print("g"); return "  ab"; }
fn check(n: int) -> bool {
    let s: str = " x ";
    if (n > 0) { return Text.starts_with(s, " "); }
    return Text.ends_with(s, "x");
}
fn main() -> int {
    print(Text.trim("  hi  "), Text.starts_with("hello", "he"),
          Text.ends_with("hello", "lo"));
    var trim: fn = fn(s: str) -> str { return "shadow"; };
    print(trim("  hi  "));
    print(Text.starts_with(f(), g()));
    print(join_str(map_list(list("  a  ", " b "), Text.trim), "|"));
    print(check(1), check(0),
          Text.starts_with("abc", "a") and not Text.ends_with("abc", "x"));
    return 0;
}
""", (0, "hi true true\nshadow\nf\ng\ntrue\na|b\n"
         "true false true\n", "")),
    "text_inline_own_function": ("""
fn trim(s: str) -> str { return "mine"; }
fn starts_with(s: str, p: str) -> bool { return false; }
fn main() -> int {
    print(trim("  hi  "), starts_with("hello", "he"));
    return 0;
}
""", (0, "mine false\n", "")),
    "text_inline_type_error": ("""
import "std/text.n3";
fn main() -> int {
    let xs: list = list(42);
    print(trim(xs[0]));
    return 0;
}
""", (2, "", "type mismatch: expected str")),
    "text_inline_depth": ("""
import "std/text.n3";
fn deep(n: int) -> str {
    if (n == 0) { return trim("  x  "); }
    return deep(n - 1);
}
fn main() -> int { print(deep(254)); return 0; }
""", (2, "", "recursion depth exceeded")),
    "scale": ("""
import "std/idiom.n3";
fn main() -> int {
    var xs: list = [];
    var words_list: list = [];
    var i: int = 0;
    while (i < 200000) {
        push(xs, i);
        push(words_list, "w" + str((i * 7919) % 5000));
        i += 1;
    }
    let rev: list = reverse_list(xs);
    let cb: map = count_by(words_list);
    print(len(rev), rev[0], rev[199999], len(copy_list(xs)),
          len(take(xs, 50000)), len(drop(xs, 50000)));
    print(len(cb), get(cb, "w42"), index_of(xs, 199999),
          len(join(words_list, ",")));
    return 0;
}
""", (0, "200000 199999 0 200000 50000 150000\n"
         "5000 40 199999 1155599\n", "")),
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
