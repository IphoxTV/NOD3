#!/usr/bin/env python3
"""Leva2 differential test: __json_write / __upper / __parse_int_or.

Every case is compiled and run with BOTH the old compiler+std
(interpreted to_json/upper/parse_int_or) and the new one (native
internal primitives); exit code, stdout and stderr must match,
normalising only the per-side work path. Declared non-goals, not
compared here: memory_used()/agent ops accounting (the native
forms allocate far less, the same shift __json_parse declared),
and direct calls to the new __ primitives (they did not exist
before; the documented std wrappers are the surface).

Usage:
  python3 bench/debolezze/test_leva2_prims.py --old /path/old-repo \
      [--new /path/new-repo] [--work /tmp/debolezze-leva2-diff]
"""
from __future__ import annotations

import argparse
import os
import pathlib
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]

CASES: dict[str, str] = {}


def case(name: str, src: str) -> None:
    CASES[name] = src


PRE = '''
import "std/json.n3";
import "std/idiom.n3";
fn show(r: map) -> nil {
    if (r["ok"]) { print("ok", r["value"]); }
    else { print("err", r["error"], r["value"] == nil); }
    return nil;
}
'''

case("json_scalars", PRE + '''
fn main() -> int {
    show(to_json(nil)); show(to_json(true)); show(to_json(false));
    show(to_json(0)); show(to_json(0.0 * -1)); show(to_json(-1));
    show(to_json(2.5)); show(to_json(0.1)); show(to_json(1 / 3));
    show(to_json(1e20)); show(to_json(1e-7)); show(to_json(100));
    show(to_json(1e15)); show(to_json(1e16)); show(to_json(0.0001));
    show(to_json(0.00001)); show(to_json(-2.5e-10));
    show(to_json(123456789012345678));
    show(to_json(9007199254740991));
    show(to_json(999999999999999)); show(to_json(100000000000000));
    show(to_json(-999999999999999)); show(to_json(123456789012345));
    show(to_json(-1000000000000000));
    show(to_json(1e-300 / 1e20));
    show(to_json(1.7976931348623157e308));
    show(to_json("")); show(to_json("hello"));
    show(to_json(list())); show(to_json(map()));
    return 0;
}
''')

case("json_strings", PRE + r'''
fn main() -> int {
    show(to_json("quote \" backslash \\ slash /"));
    show(to_json("tab\tlf\ncr\r end"));
    show(to_json("àé€😀 citta'"));
    show(to_json({"ke\"y": "va\\l", "": "", "à": list("\n")}));
    let r: map = to_json({"a": 1});
    print(keys(r), r["ok"], type(r["value"]), r["error"] == nil);
    let e: map = to_json(fn(x) { return x; });
    print(keys(e), e["ok"], e["value"] == nil, e["error"]);
    return 0;
}
''')

case("json_structures", PRE + '''
fn main() -> int {
    var m: map = map();
    m = set(m, "z", 1); m = set(m, "a", 2); m = set(m, "z", 3);
    show(to_json(m));
    show(to_json(list(list(list(1, 2), list()), map(), "x")));
    var rows: list = list();
    var i: int = 0;
    while (i < 200) {
        push(rows, {"id": i, "name": "item-" + str(i),
                    "tags": list("a", "b"), "ok": i % 2 == 0,
                    "val": i * 0.5, "none": nil});
        i = i + 1;
    }
    let out: str = to_json({"items": rows})["value"];
    print(len(out), slice(out, 0, 60), slice(out, len(out) - 40, len(out)));
    let back: map = parse_json(out);
    print(back["ok"], len(back["value"]["items"]),
          back["value"]["items"][199]["name"]);
    var big: map = map();
    i = 0;
    while (i < 1000) { big = set(big, "k" + str(i), i); i = i + 1; }
    let bout: str = to_json(big)["value"];
    print(len(bout), slice(bout, 0, 30), slice(bout, len(bout) - 30, len(bout)));
    return 0;
}
''')

case("json_deep", PRE + '''
fn wrap(v: any, n: int) -> any {
    var w: any = v;
    var i: int = 0;
    while (i < n) { w = list(w); i = i + 1; }
    return w;
}
fn main() -> int {
    for n in list(62, 63, 64, 65, 66, 100) {
        let r: map = to_json(wrap(1, n));
        var rl: int = -1;
        if (r["ok"]) { rl = len(r["value"]); }
        print("scalar", n, r["ok"], r["error"], rl);
        let e: map = to_json(wrap(list(), n));
        var el: int = -1;
        if (e["ok"]) { el = len(e["value"]); }
        print("empty", n, e["ok"], e["error"], el);
        let m: map = to_json(wrap({"a": 1}, n));
        print("map", n, m["ok"], m["error"]);
    }
    return 0;
}
''')

case("json_cycles_dag", PRE + '''
fn main() -> int {
    var a: list = list(1, 2);
    push(a, a);
    show(to_json(a));
    var m: map = map();
    m = set(m, "self", m);
    show(to_json(m));
    var x: list = list(1);
    var y: list = list(x);
    push(x, y);
    show(to_json(x));
    var d: any = list(1, "s");
    var i: int = 0;
    while (i < 10) { d = list(d, d); i = i + 1; }
    let r: map = to_json(d);
    print("dag", r["ok"], len(r["value"]));
    return 0;
}
''')

case("json_unsupported_values", PRE + '''
type Point { x: int; y: int; }
fn main() -> int {
    show(to_json(fn(x) { return x; }));
    show(to_json(Point(1, 2)));
    show(to_json(list(1, fn(x) { return x; })));
    show(to_json({"f": fn(x) { return x; }}));
    show(to_json(list(Point(3, 4))));
    show(to_json({"ok": 1, "bad": Point(0, 0)}));
    return 0;
}
''')

# Unsupported/supported raw bytes via a binary file round-trip:
# try_read_text rejects only NUL, so every other byte is reachable.
case("json_raw_bytes", PRE + '''
fn raw_string(bytes: list) -> str {
    let w: map = try_write_bytes("hostile.bin", bytes);
    if (not w["ok"]) { print("write failed", w["error"]); return ""; }
    let r: map = try_read_text("hostile.bin");
    if (not r["ok"]) { print("read failed", r["error"]); return ""; }
    return r["value"];
}
fn main() -> int {
    for b in list(1, 8, 11, 12, 14, 31, 127, 192, 193, 245, 255) {
        let r: map = to_json(raw_string(list(97, b, 98)));
        print("byte", b, r["ok"], r["error"]);
        var m: map = map();
        m = set(m, raw_string(list(b)), 1);
        let k: map = to_json(m);
        print("keybyte", b, k["ok"], k["error"]);
    }
    for b in list(9, 10, 13, 32, 126, 128, 160, 191, 194, 200, 244) {
        let r: map = to_json(raw_string(list(97, b, 98)));
        var desc: str = "err";
        if (r["ok"]) { desc = join_str(bytes_of(r["value"]), ","); }
        print("okbyte", b, r["ok"], desc);
    }
    return 0;
}
''')

case("json_error_precedence", PRE + '''
fn wrap(v: any, n: int) -> any {
    var w: any = v;
    var i: int = 0;
    while (i < n) { w = list(w); i = i + 1; }
    return w;
}
fn raw_string(bytes: list) -> str {
    try_write_bytes("hostile2.bin", bytes);
    return try_read_text("hostile2.bin")["value"];
}
fn main() -> int {
    let bad: str = raw_string(list(127));
    # First error in traversal order wins.
    show(to_json(list(bad, fn(x) { return x; })));
    show(to_json(list(fn(x) { return x; }, bad)));
    var m1: map = map(); m1 = set(m1, bad, fn(x) { return x; });
    show(to_json(m1));
    # fn at depth 65: too_deep is checked before the kind.
    show(to_json(wrap(fn(x) { return x; }, 65)));
    show(to_json(wrap(fn(x) { return x; }, 64)));
    # Map at depth 64: key escapes before the value depth check.
    var m2: map = map(); m2 = set(m2, bad, 1);
    show(to_json(wrap(m2, 64)));
    show(to_json(wrap({"a": 1}, 64)));
    show(to_json(wrap({"a": bad}, 63)));
    return 0;
}
''')

case("json_long_string", PRE + r'''
fn main() -> int {
    var s: str = repeat_str("abcdefghij", 10000);
    s = s + "\"\\\n" + repeat_str("z", 5000);
    let r: map = to_json(list(s, s));
    print(r["ok"], len(r["value"]),
          slice(r["value"], 100000, 100020));
    let back: map = parse_json(r["value"]);
    print(back["ok"], back["value"][0] == s, back["value"][1] == s);
    return 0;
}
''')

case("upper_cases", PRE + '''
fn raw_string(bytes: list) -> str {
    try_write_bytes("hostile3.bin", bytes);
    return try_read_text("hostile3.bin")["value"];
}
fn main() -> int {
    print("[" + upper("") + "]", upper("a"), upper("Z"), upper("1"));
    print(upper("abcdefghijklmnopqrstuvwxyz"));
    print(upper("ABCDEFGHIJKLMNOPQRSTUVWXYZ"));
    print(upper("the quick brown fox 0123456789!@#"));
    print(upper("àé€ zß"));
    for n in list(32766, 32767, 32768, 32769, 65536, 70001) {
        let s: str = repeat_str("aB3 z!", floor(n / 6)) + "q";
        let u: str = upper(s);
        print("len", len(s), len(u), slice(u, 0, 6),
              slice(u, len(u) - 6, len(u)), contains(u, "a"),
              contains(u, "z"), contains(u, "q"));
    }
    let raw: str = raw_string(list(97, 127, 98, 255, 99, 1, 100));
    let up: str = upper(raw);
    print(len(up), slice(up, 0, 1), slice(up, 2, 3),
          slice(up, 4, 5), slice(up, 6, 7),
          byte_value(slice(up, 1, 2)), byte_value(slice(up, 3, 4)));
    print(upper(upper("aBc")), lower(upper("aBc")));
    return 0;
}
''')

case("parse_int_or_cases", PRE + r"""
fn check(s: str) -> nil {
    print("pio", parse_int_or(s, -99), str(parse_int_or(s, -99)));
    return nil;
}
fn main() -> int {
    for s in list("42", " 42 ", "-7", "+42", "0042", "-0", "+0", "0",
                  "  -123\t", "\n42\r", "4x", "x4", "", "  ", "+",
                  "-") { check(s); }
    for s in list("++1", "--1", "+-1", "4 2", "42\n43",
                  "9007199254740991", "9007199254740992",
                  "-9007199254740991", "-9007199254740992",
                  "00000000000000000000042",
                  "99999999999999999999999999",
                  " 9007199254740992 ", "٤٢", "42€", "0x10",
                  "1e3") { check(s); }
    for s in list("3.0", "\t\r\n 17 \r\n\t", "  +0007  ") { check(s); }
    print(parse_int_or("nope", 0), parse_int_or("nope", 9007199254740991),
          parse_int_or("5", -1));
    # Internal idiom users of parse_int_or keep working.
    print(parse_num_or("3.25", -1), parse_num_or("-1.5e3", -1),
          parse_num_or("junk", 7));
    print(ints_in("a12 b-3 c400"));
    var total: int = 0;
    var i: int = 0;
    while (i < 5000) {
        total = total + parse_int_or(str(i % 97) + " ", -1);
        total = total + parse_int_or("x" + str(i), 2);
        i = i + 1;
    }
    print("total", total);
    return 0;
}
""")

case("wrapper_type_errors", PRE + '''
fn main() -> int {
    print(upper(42));
    return 0;
}
''')
case("wrapper_type_errors2", PRE + '''
fn main() -> int {
    print(parse_int_or(42, 1));
    return 0;
}
''')
case("wrapper_type_errors3", PRE + '''
fn main() -> int {
    print(parse_int_or("42", "x"));
    return 0;
}
''')
case("wrapper_type_errors4", PRE + '''
fn main() -> int {
    print(parse_int_or("42", 1.5));
    return 0;
}
''')

case("shadowing", PRE + '''
fn apply(f: fn, v: any) -> any { return f(v); }
fn main() -> int {
    let upper: fn = fn(s) { return "shadow:" + s; };
    print(upper("x"));
    print(apply(upper, "y"));
    var to_json: int = 5;
    print(to_json + 1);
    return 0;
}
''')

case("gc_stress", PRE + '''
fn main() -> int {
    var keep: list = list();
    var i: int = 0;
    while (i < 300) {
        push(keep, {"i": i, "s": repeat_str("abcd", 50),
                    "u": upper(repeat_str("wxyz", 50))});
        i = i + 1;
    }
    print(gc() >= 0);
    var total: int = 0;
    i = 0;
    while (i < 300) {
        total = total + len(to_json(keep[i])["value"]);
        total = total + parse_int_or(str(i), -1);
        i = i + 1;
    }
    print("total", total, keep[299]["i"]);
    return 0;
}
''')


def build_compiler(repo: pathlib.Path, work: pathlib.Path, tag: str):
    nod3c = work / f"nod3c_{tag}"
    p = subprocess.run(
        ["gcc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
         "-I", str(repo / "include"), str(repo / "src" / "nod3c.c"),
         "-o", str(nod3c), "-lm", "-ldl"],
        capture_output=True, text=True)
    if p.returncode != 0:
        sys.exit(f"building nod3c ({tag}) failed:\n{p.stderr}")
    return nod3c


def run_case(repo, nod3c, work, name, src):
    work = work / name
    work.mkdir(parents=True, exist_ok=True)
    src_path = work / f"{name}.n3"
    src_path.write_text(src)
    gen = work / f"{name}.c"
    exe = work / f"{name}.exe"
    env = {**os.environ, "NOD3_HOME": str(repo)}
    p = subprocess.run([str(nod3c), "--general", str(src_path), str(gen)],
                       capture_output=True, text=True, env=env)
    if p.returncode != 0:
        return (p.returncode, "", p.stderr)
    p = subprocess.run(
        ["gcc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
         "-I", str(repo / "include"), str(gen), "-o", str(exe),
         "-lm", "-ldl"], capture_output=True, text=True)
    if p.returncode != 0:
        return (-99, "", "gcc: " + p.stderr)
    p = subprocess.run([str(exe)], capture_output=True, text=True,
                       timeout=60, cwd=work)
    return (p.returncode, p.stdout, p.stderr)


def normalize(result, work: pathlib.Path):
    rc, out, err = result
    return (rc, out, err.replace(str(work), "<work>"))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--old", required=True, type=pathlib.Path)
    ap.add_argument("--new", type=pathlib.Path, default=ROOT)
    ap.add_argument("--work", type=pathlib.Path,
                    default=pathlib.Path("/tmp/debolezze-leva2-diff"))
    a = ap.parse_args()
    sides = {}
    for tag, repo in (("old", a.old), ("new", a.new)):
        work = a.work / tag
        work.mkdir(parents=True, exist_ok=True)
        sides[tag] = (repo, build_compiler(repo, work, tag), work)
    failed = 0

    def check(item):
        name, src = item
        return name, {tag: normalize(run_case(repo, nod3c, work, name, src),
                                     work)
                      for tag, (repo, nod3c, work) in sides.items()}

    with ThreadPoolExecutor(max_workers=4) as pool:
        checked = list(pool.map(check, sorted(CASES.items())))
    for name, results in checked:
        if results["old"] != results["new"]:
            failed += 1
            print(f"FAIL {name}\n  old={results['old']}\n  new={results['new']}")
        else:
            print(f"ok   {name}: rc={results['old'][0]} "
                  f"out={results['old'][1].strip()[:110]!r}")
    print(f"{len(CASES) - failed}/{len(CASES)} differential cases match")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
