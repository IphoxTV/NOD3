#!/usr/bin/env python3
"""Perf-runtime follow-up 11 differentials.

Levers (bench/perf-runtime/README.md): small-block freelist reuse
in the allocator/sweep, inline scalar skip in the GC mark scan,
fused [keys|values] map-growth storage, SWAR upper/lower.
Semantics pinned here: churned values/aliases survive collection
and block reuse, numeric containers mark correctly, map growth
keeps order/overwrite and the declared charged-bytes delta,
case transforms are byte-exact across lane boundaries, large
(>512 B charged) blocks and retention-cap overflow still free
and reuse correctly. Compiler-aware like the sibling tests.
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
    "churn_reuse_alias": ("""
import "std/idiom.n3";
fn main() -> int {
    var keep: list = list();
    var i: int = 0;
    while (i < 30000) {
        let s: str = "item-" + str(i % 977) + "-payload";
        let row: list = list(s, i, list(i + 1));
        if (i % 10000 == 0) { push(keep, row); }
        i = i + 1;
    }
    print(gc() > 0, len(keep), keep[0][0], keep[1][1],
          keep[2][2][0]);
    # Second churn reuses the freed blocks; kept values must not
    # alias the new allocations.
    var total: int = 0;
    i = 0;
    while (i < 30000) {
        let s: str = "other-" + str(i % 613);
        total = total + len(s);
        i = i + 1;
    }
    print(total, keep[0][0], keep[1][0], keep[2][1]);
    return 0;
}
""", (0, "true 3 item-0-payload 10000 20001\n"
         "264610 item-0-payload item-230-payload 20000\n", "")),
    "numeric_mark_scan": ("""
import "std/idiom.n3";
fn main() -> int {
    var xs: list = list();
    var i: int = 0;
    while (i < 100000) { push(xs, i); i = i + 1; }
    var m: map = map();
    i = 0;
    while (i < 1000) { m["k" + str(i)] = i * 2; i = i + 1; }
    let nested: list = list(xs, m, "tail", true, nil);
    print(gc() >= 0, len(nested[0]), nested[0][99999],
          nested[1]["k999"], nested[2], nested[3]);
    let cp: list = copy_list(xs);
    print(len(cp), cp[0], cp[99999], xs[50000]);
    return 0;
}
""", (0, "true 100000 99999 1998 tail true\n"
         "100000 0 99999 50000\n", "")),
    "map_growth_order": ("""
import "std/idiom.n3";
fn main() -> int {
    var m: map = map();
    var i: int = 0;
    while (i < 100) { m["key" + str(i)] = i; i = i + 1; }
    m["key3"] = 333;
    m["key99"] = 999;
    let k0: str = "key" + str(0);
    print(len(m), m[k0], m["key3"], m["key99"],
          keys(m)[0], keys(m)[3], keys(m)[99]);
    let k42: str = "key" + str(42);
    print(gc() >= 0, len(m), m[k42], keys(m)[42]);
    return 0;
}
""", (0, "100 0 333 999 key0 key3 key99\n"
         "true 100 42 key42\n", "")),
    "map_growth_accounting": ("""
fn main() -> int {
    let ks: list = list("a1", "b2", "c3", "d4", "e5", "f6");
    gc();
    let before: int = memory_used();
    var m: map = map();
    var i: int = 0;
    while (i < 6) { m[ks[i]] = i; i = i + 1; }
    # map() cap-4 fused block (152 charged) + one fused growth
    # block cap 8 (208 charged); the pre-follow-up-11 form paid
    # a second allocator header (+16) for the values array.
    print(memory_used() - before, len(m), m["f6"]);
    return 0;
}
""", (0, "360 6 5\n", "")),
    "case_transform_lanes": ("""
import "std/text.n3";
fn main() -> int {
    let s: str = "abcdefghijklmnopqrstuvwxyz0123456789" +
                  "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@# $%^&*()_+-=[]{};:,.<>?/`~";
    print(upper(s));
    print(lower(s));
    print(upper("a"), lower("Z"), upper(""), lower(""),
          upper("azAZ09"), lower("azAZ09"));
    var big: str = "";
    var i: int = 0;
    while (i < 5000) { big = big + "aBcXyZ09 "; i = i + 1; }
    let up: str = upper(big);
    let lo: str = lower(big);
    print(len(up), slice(up, 0, 18), slice(up, len(up) - 9, len(up)),
          slice(lo, 0, 18));
    return 0;
}
""", (0, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
         "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@# $%^&*()_+-=[]{};:,.<>?/`~\n"
         "abcdefghijklmnopqrstuvwxyz0123456789"
         "abcdefghijklmnopqrstuvwxyz!@# $%^&*()_+-=[]{};:,.<>?/`~\n"
         "A z   AZAZ09 azaz09\n"
         "45000 ABCXYZ09 ABCXYZ09  ABCXYZ09  abcxyz09 abcxyz09 \n", "")),
    "large_and_cap_churn": ("""
fn main() -> int {
    # >512 B charged blocks bypass the freelist; enough small
    # garbage to overflow the 4 MiB retention cap must still
    # collect and reuse correctly afterwards.
    var keep: list = list();
    var i: int = 0;
    while (i < 200) {
        var s: str = "";
        var j: int = 0;
        while (j < 100) { s = s + "0123456789"; j = j + 1; }
        if (i == 199) { push(keep, s); }
        i = i + 1;
    }
    i = 0;
    var total: int = 0;
    while (i < 400000) {
        let s: str = "x" + str(i % 1000) + "yyyyyyyyyyyy";
        total = total + len(s);
        i = i + 1;
    }
    print(len(keep[0]), slice(keep[0], 0, 10), total,
          gc() >= 0, len(keep[0]));
    let again: str = "after-" + str(42);
    print(again, len(again));
    return 0;
}
""", (0, "1000 0123456789 6356000 true 1000\nafter-42 8\n", "")),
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
