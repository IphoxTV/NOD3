#!/usr/bin/env python3
"""Maturita blocco C: idiom result/list helpers, sort_by str keys,
gestionale/examples token budgets, T04/T06/T07/T09 re-measure.

Run from repo root: python3 bench/maturita2/test_c.py
Small NOD3 programs run via tools/nod3.py; token counts use the same
regex as bench/maturita/misura.py (\\w+|[^\\w\\s]).
"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
passed = failed = 0


def check(name, cond, detail=""):
    global passed, failed
    if cond:
        passed += 1
        print(f"PASS {name} {detail}")
    else:
        failed += 1
        print(f"FAIL {name} {detail}")


def run_nod3(src, cwd=None):
    with tempfile.TemporaryDirectory() as td:
        f = pathlib.Path(td) / "p.n3"
        f.write_text(src)
        r = subprocess.run(
            [sys.executable, str(ROOT / "tools/nod3.py"), "run", str(f)],
            capture_output=True, text=True, env=ENV,
            cwd=cwd or td, timeout=180)
        stdout = "".join(l for l in r.stdout.splitlines(True)
                         if not l.startswith("[NOD3 General]"))
        return r.returncode, stdout, r.stderr


def tokens(text):
    return len(re.findall(r"\w+|[^\w\s]", text))


# --- idiom: result propagation ---------------------------------------
rc, out, err = run_nod3(r'''
import idiom;
let bad = {"ok": false, "value": nil, "error": "boom"};
let good = {"ok": true, "value": 2, "error": nil};
// error passes through unchanged, f is not called on failure
print(ok_map(bad, fn(x) { return x + 1; })["error"]);
print(ok_map(good, fn(x) { return x + 1; })["value"]);
print(ok_then(bad, fn(x) { return good; })["error"]);
print(ok_then(good, fn(x) {
    return {"ok": true, "value": x * 10, "error": nil};
})["value"]);
// chain: read -> parse, first failure wins with its context
fn load_int(p) {
    return ok_then(try_read_text(p), fn(t) {
        return try_parse_int(trim(t));
    });
}
print(load_int("nope.txt")["ok"]);
print(err_prefix(bad, "ctx: ")["error"]);
print(err_prefix(good, "ctx: ")["value"]);
print(first_err([good, bad])["error"], first_err([good, good]));
let collected = all_ok([good, {"ok": true, "value": 3, "error": nil}]);
print(collected["ok"], collected["value"][0], collected["value"][1]);
print(all_ok([good, bad])["error"]);
''')
check("idiom-result", rc == 0 and out == (
    "boom\n3\nboom\n20\nfalse\nctx: boom\n2\nboom nil\n"
    "true 2 3\nboom\n"), f"rc={rc} out={out!r} err={err[-300:]!r}")

# --- idiom: list verbs + sort_by str keys + sort_with stability ------
rc, out, err = run_nod3(r'''
import idiom;
print(join_str(sort_by(["bb", "a", "ccc"], fn(s) { return s; }), ","));
print(join_str(sort_by(["bb", "a", "ccc"], fn(s) { return len(s); }), ","));
let rows = [["ana", 9], ["bob", 7], ["cy", 9], ["di", 3]];
let by_score = sort_with(rows, fn(a, b) { return cmp_num(b[1], a[1]); });
print(by_score[0][0], by_score[1][0], by_score[2][0], by_score[3][0]);
print(find_by([1, 2, 3], fn(x) { return x > 1; }),
      find_by([1], fn(x) { return x > 1; }));
let idx = index_by(rows, fn(r) { return r[0]; });
print(idx["bob"][1], len(keys(idx)));
print(join_str(extend_list([1], [2, 3]), ","),
      join_str(sorted_keys({"b": 1, "a": 2}), ","),
      sum_field([{"v": 2}, {"v": 3}], "v"));
print(cmp_num(1, 2), cmp_num(2, 2), cmp_str("b", "a"));
''')
check("idiom-list", rc == 0 and out == (
    "a,bb,ccc\na,bb,ccc\nana cy bob di\n2 nil\n7 4\n1,2,3 a,b 5\n"
    "-1 0 1\n"), f"rc={rc} out={out!r} err={err[-300:]!r}")

# --- gestionale token/line budget (misura.py counting) ---------------
def count_code(paths, comment):
    righe = codice = tok = 0
    for p in paths:
        text = p.read_text(encoding="utf-8")
        tok += tokens(text)
        for line in text.splitlines():
            righe += 1
            if line.strip() and not line.strip().startswith(comment):
                codice += 1
    return righe, codice, tok


base = ROOT / "bench/maturita"
nod = [base / "gestionale.n3"] + sorted((base / "moduli").glob("*.n3"))
pyt = [base / "python/gestionale.py"] + sorted(
    p for p in (base / "python/moduli").glob("*.py")
    if p.name != "__init__.py")
nr, nc, nt = count_code(nod, "//")
pr, pc, pt = count_code(pyt, "#")
print(f"gestionale NOD3 {nr} righe/{nc} codice/{nt} token; "
      f"Python {pr}/{pc}/{pt}; token ratio {nt/pt:.3f}")
# before blocco C: 2163/1959/21988 (ratio 1.202)
check("gestionale-token", nt <= 20100 and nt / pt <= 1.10,
      f"token={nt} ratio={nt/pt:.3f}")
check("gestionale-righe", nr < pr and nc <= pc * 1.02,
      f"righe={nr}<{pr} codice={nc} vs {pc}")
gest = "\n".join(p.read_text() for p in nod)
check("gestionale-no-set", len(re.findall(r"\bset\(", gest)) == 0)
check("gestionale-idiom-used",
      all(gest.count(v + "(") > 0 for v in
          ["ok_then", "ok_map", "err_prefix", "first_err", "sort_with",
           "sort_by", "find_by", "index_by", "extend_list", "add_key",
           "merge_maps", "count_by", "sorted_keys", "sum_field"]))

# --- examples/general alignment --------------------------------------
ex_files = sorted((ROOT / "examples/general").rglob("*.n3"))
ex = "\n".join(p.read_text() for p in ex_files)
ex_tok = tokens(ex)
print(f"examples/general {len(ex_files)} file, {ex_tok} token "
      f"(prima 16381)")
check("examples-token", ex_tok <= 15400, f"token={ex_tok}")
check("examples-no-set-whilelen",
      len(re.findall(r"\bset\(", ex)) == 0
      and len(re.findall(r"while \(\w+ < len", ex)) == 0)

# --- T04/T06/T07/T09 re-measure (ATTRITI-C appendix tasks) -----------
TASKS = {
    "T04": (
        'import idiom;\nlet cfg = merge_maps({"host": "localhost", '
        '"port": 80, "debug": false}, {"port": 8080});\n'
        'print(cfg["host"], cfg["port"], cfg["debug"]);',
        'cfg = {**{"host": "localhost", "port": 80, "debug": False}, '
        '**{"port": 8080}}\nprint(cfg["host"], cfg["port"], cfg["debug"])',
        1.49),
    "T06": (
        'import idiom;\nprint(sum_num(map_list(filter_list('
        '[1,2,3,4,5,6], fn(x) { return x % 2 == 0; }), '
        'fn(x) { return x * x; })));',
        'print(sum(x*x for x in [1,2,3,4,5,6] if x % 2 == 0))',
        1.76),
    "T07": (
        'import idiom;\nfn load_int(p) {\n'
        '    return ok_then(try_read_text(p), fn(t) {\n'
        '        return try_parse_int(trim(t));\n    });\n}\n'
        'let r = load_int("nope.txt");\n'
        'if (r["ok"]) { print(r["value"]); } '
        'else { print("errore:", r["error"]); }',
        'def load_int(p):\n    with open(p) as f:\n'
        '        return int(f.read().strip())\ntry:\n'
        '    print(load_int("nope.txt"))\nexcept FileNotFoundError:\n'
        '    print("errore: not_found")',
        2.04),
    "T09": (
        'let nomi = ["ana", "bob", "cy"];\nlet punti = [9, 7, 9];\n'
        'for i, nome in nomi { print(i + 1, nome, punti[i]); }',
        'nomi = ["ana", "bob", "cy"]\npunti = [9, 7, 9]\n'
        'for i, nome in enumerate(nomi):\n'
        '    print(i + 1, nome, punti[i])',
        2.43),
}
for name, (nod_src, py_src, before) in TASKS.items():
    ratio = tokens(nod_src) / tokens(py_src)
    print(f"{name} token NOD3 {tokens(nod_src)} Python {tokens(py_src)} "
          f"ratio {ratio:.2f} (prima {before})")
    check(f"{name}-ratio", ratio <= before, f"ratio={ratio:.2f}")
    rc, out, err = run_nod3(nod_src)
    check(f"{name}-runs", rc == 0 and out != "",
          f"rc={rc} out={out!r} err={err[-200:]!r}")

print(f"test_c: {passed} passed, {failed} failed")
sys.exit(1 if failed else 0)
