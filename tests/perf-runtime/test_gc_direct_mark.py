#!/usr/bin/env python3
"""Perf-runtime differentials: direct-header GC mark (magic in the
allocator header, no per-collection pointer index) + inline
allocator fast path must keep the exact live set and accounting
of the index-based collector: singleton strings in containers,
fused vs grown list/map storage, map keys (singleton, literal,
computed), cycles, shared substructure, closure envs, records,
literal cache roots, churn with explicit gc(), csv/json trees
surviving collections, memory_used() charge/drop behaviour.

Each case is a whole program; expected = (exit code, stdout,
stderr substring). Run:
    python3 tests/perf-runtime/test_gc_direct_mark.py
--dump prints actual results instead of asserting (used to diff
against a baseline runtime via NOD3_INCLUDE_OVERRIDE). Without an
override, nod3c is rebuilt first when missing or older than the
frontend sources.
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


CHURN = """
fn churn(n: int) -> int {
    var i: int = 0;
    var total: int = 0;
    while (i < n) {
        var junk = list("garbage-string", i, list(i, i + 1));
        total = total + junk[1];
        i = i + 1;
    }
    return total;
}
"""

CASES = {
    # singleton (empty / 1-byte) strings inside containers survive gc
    "singletons_in_containers": (CHURN + """
fn main() -> int {
    var a = list("", "x", "yy", "");
    var m = map();
    set(m, "k", "");
    set(m, "", "v");
    print(churn(3000));
    gc();
    print(len(a), a[1], a[2], len(a[0]), m["k"] == "", m[""]);
    return 0;
}
""", (0, "4498500\n4 x yy 0 true v\n", "")),
    # fused (cap<=4) and grown (>cap) list/map storage both marked
    "fused_and_grown": (CHURN + """
fn main() -> int {
    var small = list("aa", "bb");
    var big = list();
    var i: int = 0;
    while (i < 100) { push(big, "item" + str(i)); i = i + 1; }
    var m = map();
    i = 0;
    while (i < 50) { set(m, "key" + str(i), i * 2); i = i + 1; }
    print(churn(3000));
    gc();
    print(small[0], big[0], big[99], len(big), m["key0"], m["key49"]);
    return 0;
}
""", (0, "4498500\naa item0 item99 100 0 98\n", "")),
    # cycle + shared substructure: marked once, kept alive
    "cycle_and_shared": (CHURN + """
fn main() -> int {
    var shared = list("shared-value");
    var a = list(shared, shared);
    push(a, a);
    print(churn(3000));
    gc();
    print(a[0][0], a[1][0], len(a), len(a[2]));
    return 0;
}
""", (0, "4498500\nshared-value shared-value 3 3\n", "")),
    # closure env + record values survive collections
    "closure_env_gc": (CHURN + """
fn main() -> int {
    let keep = list("env-alive", 7);
    let f = fn(x: int) -> int { return x + keep[1]; };
    print(churn(3000));
    gc();
    print(f(35), keep[0]);
    return 0;
}
""", (0, "4498500\n42 env-alive\n", "")),
    # record (fused fields/values) + nested record survive gc
    "record_gc": (CHURN + """
type Player { name: str; hp: num; }
type Battle { player: Player; hits: list; }
fn main() -> int {
    let b: Battle = Battle(Player("Astra", 90), list("hit-one", "x"));
    print(churn(3000));
    gc();
    print(b.player.name, b.player.hp, b.hits[0], b.hits[1]);
    return 0;
}
""", (0, "4498500\nAstra 90 hit-one x\n", "")),
    # literal cache: same literal in a loop, still valid after gc
    "literal_cache_gc": (CHURN + """
fn main() -> int {
    var s: str = "";
    var i: int = 0;
    while (i < 100) { s = "repeated-literal"; i = i + 1; }
    print(churn(3000));
    gc();
    print(s, "repeated-literal" == s);
    return 0;
}
""", (0, "4498500\nrepeated-literal true\n", "")),
    # memory accounting: charge grows, gc() drops garbage, live kept
    "memory_accounting": ("""
fn main() -> int {
    var keep = list();
    var i: int = 0;
    while (i < 2000) { push(keep, "kept-string-" + str(i)); i = i + 1; }
    let before: num = memory_used();
    i = 0;
    while (i < 2000) {
        var junk = list("junk-string-" + str(i), i);
        i = i + 1;
    }
    let mid: num = memory_used();
    gc();
    let after: num = memory_used();
    print(before > 0, mid > before, after < mid, after > 0);
    print(keep[0], keep[1999], len(keep));
    return 0;
}
""", (0, "true true true true\nkept-string-0 kept-string-1999 2000\n", "")),
    # csv tree (rows of strings) survives churn + gc
    "csv_tree_gc": ('import "std/csv.n3";\n' + CHURN + """
fn main() -> int {
    let rows = parse_csv("a,bb,ccc\\n1,22,333\\n\\"q,z\\",x,")["value"];
    print(churn(3000));
    gc();
    print(len(rows), rows[0][2], rows[1][1], rows[2][0], len(rows[2][2]));
    return 0;
}
""", (0, "4498500\n3 ccc 22 q,z 0\n", "")),
    # json tree (maps/lists/strings/numbers) survives churn + gc
    "json_tree_gc": ('import "std/json.n3";\n' + CHURN + """
fn main() -> int {
    let doc = parse_json(
        "[{\\"id\\":1,\\"tags\\":[\\"a\\",\\"bb\\"]},{\\"id\\":2,\\"ok\\":true}]"
    )["value"];
    print(churn(3000));
    gc();
    print(len(doc), doc[0]["id"], doc[0]["tags"][1], doc[1]["ok"]);
    return 0;
}
""", (0, "4498500\n2 1 bb true\n", "")),
    # deep nesting + repeated gc is stable
    "deep_nesting_gc": (CHURN + """
fn main() -> int {
    var v: any = list("bottom");
    var i: int = 0;
    while (i < 60) { v = list(v, i); i = i + 1; }
    print(churn(2000));
    gc(); gc();
    var depth: int = 0;
    var cur: any = v;
    while (type(cur) == "list" and len(cur) == 2) {
        cur = cur[0];
        depth = depth + 1;
    }
    print(depth, cur[0]);
    return 0;
}
""", (0, "1999000\n60 bottom\n", "")),
    # map with many keys: index block + keys/values marked
    "map_index_gc": (CHURN + """
fn main() -> int {
    var m = map();
    var i: int = 0;
    while (i < 500) { set(m, "k" + str(i), list(i, "v" + str(i))); i = i + 1; }
    print(churn(3000));
    gc();
    print(len(m), m["k0"][1], m["k499"][0], m["missing"] == nil);
    return 0;
}
""", (0, "4498500\n500 v0 499 true\n", "")),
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
                print(f"  expected rc={exp_rc} stdout={exp_out!r} "
                      f"stderr~{exp_err!r}")
                print(f"  actual   rc={rc} stdout={out!r} stderr={err!r}")
    if failures:
        print(f"{failures} failure(s)")
        return 1
    if not dump:
        print(f"all {len(CASES)} cases pass")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
