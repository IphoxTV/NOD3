#!/usr/bin/env python3
"""Differential tests for the audit2 std performance fixes.

Semantics must be identical to the pre-fix std: every case below is
checked against a Python/reference computation of the documented
behaviour (csv/json modules where they define the same grammar).
Builds in /tmp only. Usage: test_audit2.py [--repo PATH]
"""
import argparse
import csv
import io
import json
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent

PROG = r'''
import "std/idiom.n3";
import "std/json.n3";
import "std/csv.n3";

fn show_words(s: str) -> nil {
    let ws: list = words(s);
    print("words", len(ws), join(ws, "|"));
    return nil;
}
fn show_csv(s: str) -> nil {
    let r: map = parse_csv(s);
    if (not r["ok"]) { print("csv err", r["error"]); return nil; }
    let rows: list = r["value"];
    var parts: list = list();
    for row in rows { push(parts, join(row, "|")); }
    print("csv", len(rows), join(parts, ";"));
    return nil;
}
fn main() -> int {
    # upper: boundaries around the 32 KiB chunk, UTF-8 passthrough
    print("upper0", len(upper("")), upper("abc XYZ 123!"));
    print("upper-utf8", upper("citta' perche' àé z"));
    for n in list(32767, 32768, 32769, 70000) {
        let s: str = repeat_str("aB3 z", floor(n / 5));
        let u: str = upper(s);
        print("uppern", len(u), slice(u, 0, 5), slice(u, len(u) - 5, len(u)),
              contains(u, "a"), contains(u, "z"));
    }
    # words: short scan path and long split path, all whitespace kinds
    show_words("");
    show_words("  one\ttwo\r\nthree   four ");
    show_words(repeat_str("alpha beta\tgamma\r\ndelta  ", 40));
    show_words(repeat_str(" \t\r\n", 200));
    show_words(repeat_str("x", 300));
    # counting / grouping with mixed key types
    let c: map = count_by(list(1, "1", true, "a", "a", 2, "a"));
    print("count_by", c["1"], c["true"], c["a"], c["2"], len(keys(c)));
    let rows: list = list(list("g1", 10), list("g2", 20), list("g1", 5),
                          list(7, 1), list(7, 2));
    let gc: map = group_count(rows, 0);
    let gs: map = group_sum(rows, 0, 1);
    print("group", gc["g1"], gc["7"], gs["g1"], gs["7"]);
    let gb: map = group_by(list("a", "bb", "c", "dd"),
                           fn(x) { return len(x); });
    print("group_by", len(gb["1"]), len(gb["2"]));
    let ib: map = index_by(list(list("k1", 1), list("k2", 2)),
                           fn(r) { return r[0]; });
    print("index_by", ib["k1"][1], ib["k2"][1]);
    # get_or / inc_key / add_key incl. stored nil for get_or
    let m: map = {"a": 5, "n": nil};
    print("get_or", get_or(m, "a", 9), get_or(m, "missing", 9),
          get_or(m, "n", 9) == nil);
    print("inc", inc_key(m, "a"), inc_key(m, "new"), m["a"], m["new"]);
    print("add", add_key(m, "a", 2.5), add_key(m, "fresh", 3));
    # parse_int_or
    for s in list("42", " 42 ", "-7", "4x", "", "  ", "+42", "0042") {
        print("pio", parse_int_or(s, -99));
    }
    # csv: plain fast path, CRLF, bare CR, quoted, errors, blanks
    show_csv("");
    show_csv("a,b\n1,2\n");
    show_csv("a,b\r\n1,2\r\n");
    show_csv("a,b\r1,2\r");
    show_csv("\n");
    show_csv("a\n\n");
    show_csv(",");
    show_csv("a,");
    show_csv("\"x,y\",2\n\"q\"\"z\",3");
    show_csv("\"unterminated");
    show_csv("a\"b,c");
    show_csv("\"a\"junk");
    show_csv(" a , b ");
    show_csv("a,b\n\n1,2");
    show_csv("\r\n");
    show_csv("a\r\n\r\nb");
    # json write: repeated keys, escapes, nesting, errors
    let recs: list = list();
    var i: int = 0;
    while (i < 50) {
        push(recs, {"id": i, "name": "n\"\\\t" + str(i), "ok": i % 2 == 0,
                    "v": nil, "f": 1.5});
        i = i + 1;
    }
    print("json", to_json({"items": recs})["value"]);
    print("json2", to_json(list(1, "a\nb", true, nil, list(), map()))["value"]);
    print("json3", to_json({"weird\"key": 1})["value"]);
    var deep: any = 1;
    i = 0;
    while (i < 70) { deep = list(deep); i = i + 1; }
    let dr: map = to_json(deep);
    print("json-deep", dr["ok"], dr["error"]);
    let fr: map = to_json(fn(x) { return x; });
    print("json-fn", fr["ok"], fr["error"]);
    return 0;
}
'''

NIL_INC = r'''
import "std/idiom.n3";
fn main() -> int {
    let m: map = {"n": nil};
    print(inc_key(m, "n"));
    return 0;
}
'''


def expected_lines():
    lines = []
    lines.append("upper0 0 ABC XYZ 123!")
    lines.append("upper-utf8 CITTA' PERCHE' àé Z")
    for n in (32767, 32768, 32769, 70000):
        s = "aB3 z" * (n // 5)
        u = "".join(chr(ord(c) - 32) if "a" <= c <= "z" else c for c in s)
        lines.append(f"uppern {len(u)} {u[:5]} {u[-5:]} false false")
    for s in ["", "  one\ttwo\r\nthree   four ",
              "alpha beta\tgamma\r\ndelta  " * 40,
              " \t\r\n" * 200, "x" * 300]:
        ws = s.split()
        lines.append(f"words {len(ws)} {'|'.join(ws)}".rstrip())
    lines.append("count_by 2 1 3 1 4")
    lines.append("group 2 2 15 3")
    lines.append("group_by 2 2")
    lines.append("index_by 1 2")
    lines.append("get_or 5 9 true")
    lines.append("inc 6 1 6 1")
    lines.append("add 8.5 3")
    for s in ["42", " 42 ", "-7", "4x", "", "  ", "+42", "0042"]:
        try:
            v = int(s.strip()) if s.strip().lstrip("+-").isdigit() else -99
        except ValueError:
            v = -99
        lines.append(f"pio {v}")
    csv_cases = ["", "a,b\n1,2\n", "a,b\r\n1,2\r\n", "a,b\r1,2\r", "\n",
                 "a\n\n", ",", "a,", '"x,y",2\n"q""z",3', None, None, None,
                 " a , b ", "a,b\n\n1,2", "\r\n", "a\r\n\r\nb"]
    for s in csv_cases:
        if s is None:
            lines.append("csv err invalid_csv")
            continue
        rows = list(csv.reader(io.StringIO(s, newline="")))
        # Python csv yields [] for a blank line; NOD3 yields [""].
        rows = [r if r else [""] for r in rows]
        lines.append(f"csv {len(rows)} " +
                     ";".join("|".join(r) for r in rows))
    recs = [{"id": i, "name": 'n"\\\t' + str(i), "ok": i % 2 == 0,
             "v": None, "f": 1.5} for i in range(50)]
    lines.append("json " + json.dumps({"items": recs},
                                       separators=(",", ":"),
                                       ensure_ascii=False))
    lines.append("json2 " + json.dumps([1, "a\nb", True, None, [], {}],
                                        separators=(",", ":")))
    lines.append('json3 {"weird\\"key":1}')
    lines.append("json-deep false too_deep")
    lines.append("json-fn false unsupported_value")
    return lines


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", default=str(HERE.parents[1]))
    ap.add_argument("--work", default="/tmp/audit2-test")
    args = ap.parse_args()
    repo, work = Path(args.repo), Path(args.work)
    work.mkdir(parents=True, exist_ok=True)
    (work / "diff.n3").write_text(PROG)
    (work / "nil_inc.n3").write_text(NIL_INC)
    for stem in ("diff", "nil_inc"):
        r = subprocess.run(
            [sys.executable, str(repo / "tools/nod3.py"), "build",
             str(work / f"{stem}.n3"), "-o", str(work / stem)],
            capture_output=True, text=True)
        if r.returncode != 0:
            print(f"BUILD FAIL {stem}\n{r.stdout}\n{r.stderr}")
            return 1
    r = subprocess.run([str(work / "diff")], capture_output=True, text=True)
    if r.returncode != 0:
        print(f"diff rc={r.returncode}\n{r.stdout}\n{r.stderr}")
        return 1
    got = [ln.rstrip() for ln in r.stdout.splitlines()]
    want = expected_lines()
    # print() of a trailing empty join leaves a trailing space; the
    # NOD3 words line for empty input is "words 0 " -> rstripped both.
    want = [ln.rstrip() for ln in want]
    ok = True
    if len(got) != len(want):
        print(f"line count got {len(got)} want {len(want)}")
        ok = False
    for i, (g, w) in enumerate(zip(got, want)):
        if g != w:
            print(f"line {i}:\n  got  {g!r}\n  want {w!r}")
            ok = False
    r2 = subprocess.run([str(work / "nil_inc")], capture_output=True, text=True)
    if r2.returncode == 0:
        print("inc_key on stored nil must error, got rc=0:", r2.stdout)
        ok = False
    print("audit2 differential:", "PASS" if ok else "FAIL",
          f"({len(want)} lines)")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
