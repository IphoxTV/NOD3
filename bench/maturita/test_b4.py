#!/usr/bin/env python3
"""Blocco 4 maturita: sqlite param-count, idiom additions,
sort_by/unique complexity, schema_validate field/repairs, docs.

Run from repo root: python3 bench/maturita/test_b4.py
Each check builds+runs a small NOD3 program via tools/nod3.py.
"""
from __future__ import annotations
import os, pathlib, re, subprocess, sys, tempfile, time

ROOT = pathlib.Path(__file__).resolve().parents[2]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
passed = failed = 0


def check(name, src, expected=None, timeout=180):
    global passed, failed
    with tempfile.TemporaryDirectory() as td:
        f = pathlib.Path(td) / "p.n3"
        f.write_text(src)
        t0 = time.monotonic()
        r = subprocess.run([sys.executable, str(ROOT / "tools/nod3.py"),
                            "run", str(f)], capture_output=True,
                           text=True, env=ENV, cwd=td, timeout=timeout)
        dt = time.monotonic() - t0
        stdout = "".join(l for l in r.stdout.splitlines(True)
                         if not l.startswith("[NOD3 General]"))
        ok = r.returncode == 0 and (expected is None or stdout == expected)
        if ok:
            passed += 1
            print(f"PASS {name} ({dt:.1f}s)")
        else:
            failed += 1
            print(f"FAIL {name}: rc={r.returncode} out={stdout!r} "
                  f"want={expected!r} err={r.stderr[-500:]!r}")


# --- idiom: new verbs -------------------------------------------------
check("idiom-new-verbs", r'''
import idiom;
fn main() {
    let defaults = {"host": "localhost", "port": 80, "debug": false};
    let cfg = merge_maps(defaults, {"port": 8080});
    print(cfg["host"], cfg["port"], cfg["debug"], defaults["port"]);
    let totals = map();
    print(add_key(totals, "roma", 10), add_key(totals, "roma", 2.5),
          add_key(totals, "milano", 7), totals["roma"]);
    let items = [["ana", 9], ["bob", 7], ["cy", 9], ["di", 3]];
    print(max_by(items, fn(r) { return r[1]; })[0],
          min_by(items, fn(r) { return r[1]; })[0],
          max_by([], fn(r) { return r[1]; }));
    print(parse_num_or("19.99", 0), parse_num_or(" -2.5e2 ", 0),
          parse_num_or("abc", 42), parse_num_or("1.2.3", 42),
          parse_num_or(".5", 42), parse_num_or("5.", 42),
          parse_num_or("9e999", 42), parse_num_or("1e-999", 42),
          parse_num_or("", 42), parse_num_or("+7", 0));
    print(char_at("abc", 1), "[" + char_at("abc", 3) + "]",
          "[" + char_at("abc", -1) + "]");
    let xs = [1, 2, 3];
    let ys = copy_list(xs);
    push(ys, 4);
    print(len(xs), len(ys), join_str(ys, ","));
    return 0;
}
''', "localhost 8080 false 80\n"
     "10 12.5 7 12.5\n"
     "ana di nil\n"
     "19.99 -250 42 42 42 42 42 0 42 7\n"
     "b [] []\n"
     "3 4 1,2,3,4\n")

# --- idiom: unique semantics + sort_by stability/key-once -------------
check("idiom-unique-sortby", r'''
import idiom;
fn main() {
    print(join_str(unique([1, "1", true, 1, "1", true, nil, nil, 2.5, 2.5, -0, 0]), "|"));
    let a = [1, 2];
    print(len(unique([a, a, [1, 2]])));
    let calls = map();
    let rows = [["a", 2], ["b", 1], ["c", 2], ["d", 1], ["e", 3]];
    let sorted = sort_by(rows, fn(r) {
        inc_key(calls, "n");
        return r[1];
    });
    print(join_str(col(sorted, 0), ","), calls["n"], rows[0][0]);
    print(len(sort_by([], fn(x) { return x; })),
          join_str(sort_by([5], fn(x) { return x; }), ","));
    return 0;
}
''', "1|1|true|nil|2.5|0\n"
     "2\n"
     "b,d,a,c,e 5 a\n"
     "0 5\n")

# --- idiom: scale (old O(n^2) sort_by/unique would take seconds) ------
check("idiom-scale", r'''
import idiom;
fn main() {
    let xs = [];
    var i = 5000;
    while (i > 0) { push(xs, i); i = i - 1; }
    let t0 = monotonic();
    let sorted = sort_by(xs, fn(x) { return x; });
    let t1 = monotonic();
    let many = [];
    i = 0;
    while (i < 20000) { push(many, i % 5000); i = i + 1; }
    let uniq = unique(many);
    let t2 = monotonic();
    print(sorted[0], sorted[4999], len(uniq), uniq[4999]);
    print("sort_ms", floor((t1 - t0) * 1000), "unique_ms", floor((t2 - t1) * 1000));
    return 0;
}
''', None)  # timing printed; correctness asserted by exit + eyeball below

# --- idiom stays capability-free; combos with data modules work -------
check("idiom-capability-none", r'''
import idiom;
capabilities;
fn main() {
    print(merge_maps({"a": 1}, {"b": 2})["b"], parse_num_or("1.5", 0));
    return 0;
}
''', "2 1.5\n")

check("idiom-plus-data-modules", r'''
import idiom;
import csv;
import schema;
fn main() {
    let r = parse_csv("a,b\n1,2");
    print(r["ok"], result_ok(7)["value"], result_err("x")["error"]);
    let v = schema_validate({"n": "int"}, {"n": 3});
    print(v["ok"], v["value"]["n"]);
    return 0;
}
''', "true 7 x\ntrue 3\n")

# --- parse_num_or agrees with format parse_num on the grammar ---------
check("parse-num-or-vs-parse-num", r'''
import idiom;
import format;
fn main() {
    let cases = ["0", "-0", "+12", "19.99", "0.1", "1e3", "1E-3",
                 "2.5e+2", "123456789.123456789", "1e308", "9e308",
                 "1e309", "1e-320", "abc", "1a", ".5", "5.", "1e",
                 "1e+", "--1", "1_000", "inf", "", " 3.5 "];
    var bad = 0;
    for c in cases {
        let r = parse_num(trim(c));
        var want = 424242;
        if (r["ok"]) { want = r["value"]; }
        let got = parse_num_or(c, 424242);
        # 1-ulp differences from parse_num are acceptable (different
        # scaling order); anything larger is a grammar/value bug.
        if (abs(got - want) > abs(want) * 1e-12 + 1e-300) {
            bad = bad + 1;
            print("mismatch", c, got, want);
        }
    }
    print("mismatches", bad);
    return 0;
}
''', "mismatches 0\n")

# --- schema_validate: field named, errors, repairs --------------------
check("schema-field-and-repairs", r'''
import schema;
fn main() {
    let schema = map();
    set(schema, "name", "str");
    set(schema, "hp", {"type": "int", "min": 0, "max": 999});
    set(schema, "state", {"type": "str",
                          "values": ["nuovo", "evaso", "annullato"]});
    set(schema, "note", {"type": "str", "required": false});
    set(schema, "guild", {"type": "str", "required": false,
                          "default": "none"});
    let bad = schema_validate(schema,
        {"hp": 5000, "state": "boh", "extra": 1});
    print(bad["ok"], bad["error"]);
    print(join(bad["errors"], ","));
    for r in bad["repairs"] {
        print(r["field"], r["problem"], "|", r["repair"]);
    }
    print("cleaned", len(keys(bad["value"])), bad["value"]["guild"]);
    let typed = schema_validate(schema,
        {"name": 3, "hp": 10, "state": "nuovo"});
    print(typed["error"], join(typed["errors"], ","));
    let good = schema_validate(schema,
        {"name": "Astra", "hp": 90, "state": "evaso"});
    print(good["ok"], good["error"], len(good["errors"]),
          len(good["repairs"]), good["value"]["guild"],
          has(good["value"], "note"));
    let badd = schema_validate({"x": {"type": "int", "default": "no"}},
                               map());
    print(badd["ok"], badd["error"]);
    return 0;
}
''', "false schema_invalid name missing (+3 more)\n"
     "name:missing,hp:range,state:value,extra:unknown\n"
     "name missing | add field \"name\" of type str\n"
     "hp range | set field \"hp\" between 0 and 999 (got 5000)\n"
     "state value | set field \"state\" to one of: nuovo, evaso, annullato (got boh)\n"
     "extra unknown | remove field \"extra\" or add it to the schema\n"
     "cleaned 1 none\n"
     "schema_invalid name type:num name:type:num\n"
     + "true nil 0 0 none false\n"
     "false schema_invalid x default\n")

# --- sqlite: param count mismatch is invalid_params, never NULL -------
check("sqlite-param-count", r'''
import sqlite;
fn main() {
    if (not sqlite_available()) { print("unavailable"); return 0; }
    let db = sqlite_open(":memory:")["value"];
    print(sqlite_exec(db, "CREATE TABLE t(name TEXT)", list())["ok"]);
    let missing = sqlite_exec(db, "INSERT INTO t(name) VALUES (?)", list());
    print("missing", missing["ok"], missing["error"]);
    let extra = sqlite_exec(db, "INSERT INTO t(name) VALUES (?)",
                            list("a", "b"));
    print("extra", extra["ok"], extra["error"]);
    let qmissing = sqlite_query(db, "SELECT ? AS v", list());
    print("qmissing", qmissing["ok"], qmissing["error"]);
    let qextra = sqlite_query(db, "SELECT 1 AS v", list(1));
    print("qextra", qextra["ok"], qextra["error"]);
    let n = sqlite_query(db, "SELECT count(*) AS n FROM t", list());
    print("rows_after_mismatch", n["value"][0]["n"]);
    print("good", sqlite_exec(db, "INSERT INTO t(name) VALUES (?)",
                              list("ok"))["ok"]);
    let script = sqlite_exec(db,
        "CREATE TABLE u(x); INSERT INTO u VALUES (1); INSERT INTO u VALUES (?)",
        list());
    print("script_placeholder", script["ok"], script["error"]);
    let un = sqlite_query(db, "SELECT count(*) AS n FROM u", list());
    print("script_rows", un["value"][0]["n"]);
    print("literal_qmark", sqlite_exec(db,
        "INSERT INTO t(name) VALUES ('?')", list())["ok"]);
    print("empty", sqlite_exec(db, " ; -- nothing\n", list())["ok"]);
    print("txn", sqlite_begin(db)["ok"],
          sqlite_exec(db, "INSERT INTO t(name) VALUES (?)", list("tx"))["ok"],
          sqlite_commit(db)["ok"]);
    let all = sqlite_query(db, "SELECT name FROM t ORDER BY rowid", list());
    print("names", all["value"][0]["name"], all["value"][1]["name"],
          all["value"][2]["name"], len(all["value"]));
    print("close", sqlite_close(db)["ok"]);
    return 0;
}
''', "true\n"
     "missing false invalid_params\n"
     "extra false invalid_params\n"
     "qmissing false invalid_params\n"
     "qextra false invalid_params\n"
     "rows_after_mismatch 0\n"
     "good true\n"
     "script_placeholder false invalid_params\n"
     "script_rows 1\n"
     "literal_qmark true\n"
     "empty true\n"
     "txn true true true\n"
     "names ok ? tx 3\n"
     "close true\n")

# --- docs: every idiom fn has a README signature and a spec mention ---
idiom_src = (ROOT / "std/idiom.n3").read_text()
readme = (ROOT / "std/README.md").read_text()
spec = (ROOT / "LLM_SPEC.md").read_text()
core = (ROOT / "LLM_SPEC_CORE.md").read_text()
names = re.findall(r"^fn ([a-z_][a-z0-9_]*)\(", idiom_src, re.M)
missing = [n for n in names
           if f"`{n}`" not in readme and f"`{n} " not in readme
           and f"/ `{n}`" not in readme]
missing_spec = [n for n in names if n not in spec]
missing_core = [n for n in names if n not in core]
for label, miss in [("readme-signatures", missing),
                    ("spec-names", missing_spec),
                    ("core-names", missing_core)]:
    if miss:
        failed += 1
        print(f"FAIL docs-{label}: missing {miss}")
    else:
        passed += 1
        print(f"PASS docs-{label} ({len(names)} idiom functions)")
for needle in ["schema_invalid <field> <problem>", "repairs",
               "invalid_params", "result_ok"]:
    if needle in readme:
        passed += 1
        print(f"PASS docs-readme-mentions {needle!r}")
    else:
        failed += 1
        print(f"FAIL docs-readme-mentions {needle!r}")

print(f"{passed}/{passed + failed} PASS")
sys.exit(1 if failed else 0)
