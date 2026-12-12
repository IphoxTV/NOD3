#!/usr/bin/env python3
"""Regressione cure Blocco B maturita3: std + errori frontend."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ENV = dict(os.environ, NOD3_HOME=str(ROOT))
falliti = []


def check(nome, cond, dettaglio=""):
    print(("OK  " if cond else "FAIL"), nome, dettaglio if not cond else "")
    if not cond:
        falliti.append(nome)


PROGRAMMA = r'''
import idiom;
import datetime;
import fs;
import format;
import cli;
import web;
import data;
import sqlite;
import json;
capabilities file_read, file_write, network;
fn main() {
  # datetime: num epoch floored
  assert(format_iso(1797066000.9) == "2026-12-12T09:00:00Z");
  assert(epoch_to_civil(-0.5)[2] == 31);
  # idiom: lines CRLF, sum_field ragged, group_by, count_where
  assert(lines("a\r\nb\nc\r\n")[0] == "a");
  assert(len(lines("a\r\nb\n")) == 2);
  assert(sum_field([{"a": 1}, {"b": 2}, {"a": "x"}], "a") == 1);
  let g = group_by(["apple", "avocado", "banana"],
                   fn(x) { return slice(x, 0, 1); });
  assert(len(g["a"]) == 2 and len(g["b"]) == 1);
  assert(count_where([1, 2, 3, 4], fn(x) { return x % 2 == 0; }) == 2);
  # text upper via idiom chain
  assert(upper("Ciao caffè") == "CIAO CAFFè");
  # format grouped_dec
  assert(format_grouped_dec(1234567.89, 2, ".", ",") == "1.234.567,89");
  assert(format_grouped_dec(-42.5, 2, ".", ",") == "-42,50");
  assert(format_grouped_dec(1000, 0, ".", ",") == "1.000");
  # cli help desc aligned
  let h = cli_help_desc("prog", [["dir", "cartella"], "keep"],
                        [["json", "output"]]);
  assert(contains(h, "--dir <value>  cartella"));
  assert(contains(h, "--json"));
  # web helpers + duplicate route refused
  let w = web_app();
  assert(web_route(w, "GET", "/x", fn(req) { return "1"; }));
  assert(not web_route(w, "GET", "/x", fn(req) { return "2"; }));
  assert(web_route(w, "POST", "/x", fn(req) { return "3"; }));
  let req = {"headers": {"authorization": "Bearer abc",
                         "x-custom": "v"}};
  assert(web_header(req, "X-Custom") == "v");
  assert(web_header(req, "assente") == nil);
  assert(web_bearer(req) == "abc");
  assert(web_bearer({"headers": {}}) == nil);
  assert(web_error(404, "not_found")["status"] == 404);
  assert(web_error(404, "not_found")["body"] ==
         "{\"error\":\"not_found\"}");
  # data_query spec validation: defined errors, no crash/silent
  let db = sqlite_open(":memory:")["value"];
  sqlite_exec(db, "CREATE TABLE t(a TEXT, b REAL)", []);
  sqlite_exec(db, "INSERT INTO t VALUES (?,?)", ["x", 1.5]);
  let ok = data_query(db, {"from": "t", "select": [{"col": "a"}],
                           "order_by": ["b"], "order_desc": true});
  assert(ok["ok"] and ok["value"][0]["a"] == "x");
  let bad_specs = [
    {"from": "t", "select": [{"col": "a"}], "order_by": "b"},
    {"from": "t", "select": [{"col": "a"}], "order_desc": "si"},
    {"from": "t", "select": [{"col": "a"}], "oder_by": ["b"]},
    {"from": "t", "select": [{"col": "a"}], "join": nil},
    {"from": "t", "select": "a"},
    {"from": "t", "select": ["a"]},
    {"from": "t", "select": [{"col": "a"}], "limit": 1.5},
    {"from": 42, "select": [{"col": "a"}]}
  ];
  for spec in bad_specs {
    let q = data_query(db, spec);
    assert(not q["ok"] and q["error"] == "invalid_spec");
  }
  sqlite_close(db);
  print("cure-std ok");
  return 0;
}
'''

ERRORI = {
    "reserved app": ("let app = 1;\nprint(app);\n", "reserved name 'app'"),
    "reserved port": ("let port = 1;\nprint(port);\n",
                      "reserved name 'port'"),
    "method upper literal": ('print("ciao".upper());\n',
                             "use upper(s) (import text)"),
    "method append annotated": ("let xs: list = [1];\nxs.append(2);\n",
                                "use push(xs, v)"),
    "int hint": ('print(int("42"));\n', "try_parse_int"),
    "float hint": ('print(float("1.5"));\n', "parse_num"),
    "elif hint": ("let x = 1;\nif (x == 1) { print(1); } "
                  "elif (x == 2) { print(2); }\n", "use else if"),
    "std import json": ('print(parse_json("{}"));\n',
                        '"import":"std/json.n3"'),
    "std import sort": ("print(sort_num([2, 1]));\n",
                        '"import":"std/sort.n3"'),
    "result_ok import": ("import idiom;\nprint(result_ok(1));\n",
                         '"import":"std/bytes.n3"'),
    "range 1arg": ("for i in range(5) { print(i); }\n", "range(0, n)"),
    "range 3arg": ("for i in range(0, 10, 2) { print(i); }\n",
                   "no step form"),
}


def main():
    with tempfile.TemporaryDirectory() as td:
        prog = Path(td) / "cure.n3"
        prog.write_text(PROGRAMMA)
        r = subprocess.run([sys.executable, "tools/nod3.py", "run",
                            str(prog)], capture_output=True, text=True,
                           cwd=ROOT, timeout=180)
        check("programma cure std", r.returncode == 0
              and "cure-std ok" in r.stdout, r.stdout + r.stderr)

        # fs_walk / fs_mkdir_p su albero vero
        base = Path(td) / "albero"
        (base / "sub").mkdir(parents=True)
        (base / "a.txt").write_text("a")
        (base / "sub" / "b.log").write_text("b")
        prog2 = Path(td) / "fs.n3"
        prog2.write_text(f'''
import fs;
import json;
capabilities file_read, file_write;
fn main() {{
  let w = fs_walk("{base}");
  assert(w["ok"]);
  assert(to_json(w["value"])["value"] == "[\\"a.txt\\",\\"sub/b.log\\"]");
  assert(fs_mkdir_p("{base}/x/y/z")["ok"]);
  assert(fs_mkdir_p("{base}/x/y/z")["ok"]);
  assert(fs_mkdir_p("{base}/a.txt")["error"] == "exists");
  assert(fs_walk("{base}/manca")["error"] == "not_found");
  print("cure-fs ok");
  return 0;
}}
''')
        r = subprocess.run([sys.executable, "tools/nod3.py", "run",
                            str(prog2)], capture_output=True, text=True,
                           cwd=ROOT, timeout=180)
        check("fs_walk/mkdir_p", r.returncode == 0
              and "cure-fs ok" in r.stdout, r.stdout + r.stderr)

        prog3 = Path(td) / "runtime.n3"
        prog3.write_text("""
capabilities env, process;
fn main() {
  assert(try_set_env("1BAD-NAME", "x")["error"] == "invalid_env");
  assert(try_set_env("A B", "x")["error"] == "invalid_env");
  assert(try_set_env("OK_NAME_1", "v")["ok"]);
  let r = try_run(["python3", "-c", "print(\\"ciao\\")"], 5000);
  assert(r["ok"] and r["value"]["exit"] == 0);
  print("cure-runtime ok");
  return 0;
}
""")
        r = subprocess.run([sys.executable, "tools/nod3.py", "run",
                            str(prog3)], capture_output=True, text=True,
                           cwd=ROOT, timeout=180)
        check("runtime set_env/run-quote", r.returncode == 0
              and "cure-runtime ok" in r.stdout, r.stdout + r.stderr)

        for nome, (src, atteso) in ERRORI.items():
            f = Path(td) / "err.n3"
            f.write_text(src)
            r = subprocess.run([str(ROOT / "build_general/nod3c"),
                                "--check", str(f)],
                               capture_output=True, text=True, env=ENV,
                               timeout=60)
            check(f"errore {nome}", r.returncode != 0
                  and atteso in (r.stderr + r.stdout),
                  (r.stderr + r.stdout)[:300])
    print(f"{'FAIL' if falliti else 'PASS'} test_b "
          f"({len(falliti)} falliti)")
    return 1 if falliti else 0


if __name__ == "__main__":
    sys.exit(main())
