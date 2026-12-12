#!/usr/bin/env python3
"""Blocco A (maturita3): residui maturita2.

1. JSON ~48x Python -> interned empty/1-byte strings in the
   runtime (slice/literal/split/lower/concat/join results of
   length <=1 allocate nothing) + range classification in
   std/json.n3 instead of contains() over a 94-byte table.
2. Token +8,5% -> f-string interpolation and the result
   propagation operator '?' (both desugar to core tokens,
   shared General/PE64; no new builtin).
3. Native loop +37% error-position stores -> line store only
   where an error can occur (pure native statements and
   same-line statements elide it) + count-loop idiom extended
   to factor terms (acc+i+i, acc+K*i, compound forms).

Differential/semantic tests vs a Python oracle where one
exists; error probes check exact file:line after elision.
Usage: python3 bench/maturita3_a/test_a.py
Env: CC (default gcc) for both nod3c and generated C.
"""
from __future__ import annotations
import json
import os
import pathlib
import random
import re
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
CC = os.environ.get("CC", "gcc")
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
CHECKS = 0


def check(cond, label, extra=""):
    global CHECKS
    CHECKS += 1
    assert cond, (label, extra)


class Harness:
    def __init__(self, d: pathlib.Path):
        self.d = d
        self.nod3c = d / "nod3c"
        p = subprocess.run(
            [CC, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
             "-I" + str(ROOT / "include"), str(ROOT / "src/nod3c.c"),
             "-lm", "-o", str(self.nod3c)],
            capture_output=True, text=True)
        assert p.returncode == 0, ("nod3c build", p.stderr)
        self.n = 0

    def build(self, src: str):
        self.n += 1
        s = self.d / f"p{self.n}.n3"
        c = self.d / f"p{self.n}.c"
        exe = self.d / f"p{self.n}.exe"
        s.write_text(src, encoding="utf-8")
        p = subprocess.run([str(self.nod3c), "--general", str(s), str(c)],
                           capture_output=True, text=True, env=ENV)
        if p.returncode != 0:
            return None, p
        p = subprocess.run(
            [CC, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
             "-I" + str(ROOT / "include"), str(c), "-lm", "-ldl",
             "-o", str(exe)], capture_output=True, text=True)
        assert p.returncode == 0, ("cc", p.stderr)
        return exe, p

    def run_ok(self, src: str, args=()):
        exe, p = self.build(src)
        check(exe is not None, "compile", p.stderr + src)
        r = subprocess.run([str(exe), *args], capture_output=True,
                           text=True, env=ENV, timeout=60)
        check(r.returncode == 0, "run", r.stderr + src)
        return r.stdout

    def run_err(self, src: str):
        exe, p = self.build(src)
        check(exe is not None, "compile-err-probe", p.stderr + src)
        return subprocess.run([str(exe)], capture_output=True,
                              text=True, env=ENV, timeout=60)

    def compile_err(self, src: str, needle: str):
        exe, p = self.build(src)
        check(exe is None and needle in (p.stderr + p.stdout),
              "compile error expected", needle + " :: " + p.stderr)


def test_singletons(h: Harness):
    # Every byte that can appear in a string: slice/literal/
    # split/lower/concat/join/str results of length <=1 must be
    # value-identical to the Python oracle, survive gc(), work
    # as map keys, and charge nothing to memory_used().
    out = h.run_ok("""
fn main() {
    let s: str = "abcdefghijklmnopqrstuvwxyz0123456789";
    var somma: int = 0;
    var i: int = 0;
    let prima: int = memory_used();
    while (i < 200000) {
        let c: str = slice(s, i % 36, i % 36 + 1);
        if (c >= "a" and c <= "z") { somma = somma + 1; }
        i = i + 1;
    }
    print(somma, memory_used() - prima);
    let m = {};
    m[slice("xyz", 1, 2)] = 7;
    print(m["y"], m[slice("ayb", 1, 2)], has(m, "y"));
    print(lower("A"), lower(""), lower("Zz"), split("a,b,,c", ","));
    print(join(["x"], "-"), join(["", ""], "-"), join([], "-"),
          join(["", "q"], ""), "" + "k", "k" + "", "" + "");
    print(str(5), len(slice("abc", 2, 2)), slice("abc", 0, 1) == "a");
    var parti = [];
    i = 0;
    while (i < 5000) { push(parti, slice(s, i % 36, i % 36 + 1)); i = i + 1; }
    gc();
    print(parti[0], parti[35], parti[36], len(join(parti, "")));
    return 0;
}
""")
    lines = out.strip().split("\n")
    expect_letters = sum(1 for i in range(200000) if i % 36 < 26)
    check(lines[0] == f"{expect_letters} 0", "singleton no charge", lines[0])
    check(lines[1] == "7 7 true", "singleton map key", lines[1])
    check(lines[2] == "a  zz <list:4>", "lower/split", lines[2])
    check(lines[3] == "x -  q k k ", "join/concat singleton", lines[3])
    check(lines[4] == "5 0 true", "str/empty slice", lines[4])
    check(lines[5] == "a 9 a 5000", "singleton survives gc", lines[5])


def test_json_differential(h: Harness):
    # Random valid JSON vs Python oracle (canonical re-dump),
    # plus the error-code edges the range classification could
    # plausibly break: raw controls, DEL, quote/backslash in
    # strings, unsupported high bytes, EOF in string.
    rng = random.Random(20261212)
    docs = []
    for _ in range(120):
        def val(depth=0):
            r = rng.random()
            if depth > 3 or r < 0.35:
                return rng.choice([1, -2.5, 0, True, False, None,
                                   "testo", "con \"virgolette\"",
                                   "back\\slash", "tab\te nl\n",
                                   "città", "", "a" * 50])
            if r < 0.65:
                return [val(depth + 1) for _ in range(rng.randrange(5))]
            return {f"k{i}": val(depth + 1)
                    for i in range(rng.randrange(5))}
        docs.append(json.dumps(val(), ensure_ascii=False))
    bad = ['{"a": "x\x01y"}', '{"a": "x\x7fy"}', '"unterminated',
           '{"a":1,}', '[1 2]', '{"a" 1}', 'tru', '01', '1.',
           '"bad \\q escape"', '"\\ud800"', '"\\u0001"',
           '[' * 66 + ']' * 66, '{"a": "é"}', '  {  }  ', '[]',
           '"\\ud83d\\ude00"', '1e999', '-0.5e2']
    prog = """
import json;
fn main() {
    let a = args();
    let t = try_read_text(a[0]);
    let r = parse_json(t["value"]);
    if (not r["ok"]) { print("err", r["error"]); return 0; }
    let w = to_json(r["value"]);
    if (not w["ok"]) { print("werr", w["error"]); return 0; }
    print("ok", w["value"]);
    return 0;
}
"""
    exe, p = h.build(prog)
    check(exe is not None, "json prog compile", p.stderr)
    for doc in docs + bad:
        f = h.d / "doc.json"
        f.write_text(doc, encoding="utf-8")
        r = subprocess.run([str(exe), str(f)], capture_output=True,
                           text=True, env=ENV, timeout=60)
        check(r.returncode == 0, "json run", r.stderr)
        got = r.stdout.strip()
        try:
            want = "ok " + json.dumps(json.loads(doc),
                                        ensure_ascii=False,
                                        separators=(",", ":"))
            # NOD3 numbers are doubles printed %.15g: 1 -> "1",
            # -2.5 -> "-2.5"; Python dumps 1.0 for float input.
            want = want.replace(".0,", ",").replace(".0]", "]") \
                       .replace(".0}", "}")
            if want.endswith(".0"):
                want = want[:-2]
        except Exception:
            want = None
        if doc in ('"\\ud800"', '1e999'):
            # Python json accepts lone surrogates / inf; NOD3
            # rejects both by declared design.
            check(got == "err invalid_json", "json strict", doc + got)
        elif doc in ('{"a": "x\x01y"}', '{"a": "x\x7fy"}'):
            check(got == "err invalid_json", "json control", doc + got)
        elif doc == '"\\u0001"':
            check(got == "err unsupported_byte", "json u0001", got)
        elif doc == '[' * 66 + ']' * 66:
            check(got == "err too_deep", "json deep", got)
        elif want is None:
            check(got.startswith("err "), "json invalid", doc + " " + got)
        else:
            check(got == want, "json roundtrip", doc + " " + got + " " + want)


def test_fstring(h: Harness):
    out = h.run_ok("""
fn main() {
    let nome: str = "Torino";
    let n: int = 3;
    let m = {"k": 9};
    print(f"citta {nome} n={n} doppio={n * 2} {{ok}} {true} {nil}");
    print(f"{f"interno {n}"} esterno {m["k"]} {1.5} {[1, 2]}");
    print(f"");
    print(f"{n}");
    print(f"esc \\n \\t \\\\ \\" \\{x\\}");
    var f: int = 5;
    print(f + 1);
    print("plain {not interp}");
    return 0;
}
""")
    lines = out.split("\n")
    check(lines[0] == "citta Torino n=3 doppio=6 {ok} true nil",
          "fstring basic", lines[0])
    check(lines[1] == "interno 3 esterno 9 1.5 <list>",
          "fstring nested", lines[1])
    check(lines[2] == "" and lines[3] == "3", "fstring empty/single")
    check(lines[4] == 'esc ', "fstring escapes line1", repr(lines[4]))
    check("x}" in out and "6" in lines, "fstring brace escape/var f")
    check(lines[-2] == "plain {not interp}", "plain string untouched")
    h.compile_err('fn main() { print(f"a {"); return 0; }',
                  "malformed f-string")
    h.compile_err('fn main() { print(f"a {} b"); return 0; }',
                  "empty interpolation")
    h.compile_err('fn main() { print(f"a } b"); return 0; }',
                  "malformed f-string")
    h.compile_err('fn main() { let x = f"{sconosciuta}"; return 0; }',
                  "sconosciuta")


def test_question(h: Harness):
    out = h.run_ok("""
fn leggi(ok: bool) -> map {
    if (ok) { return {"ok": true, "value": 41, "error": nil}; }
    return {"ok": false, "value": nil, "error": "boom"};
}
fn lavoro(ok: bool) -> map {
    let v = leggi(ok)?;
    var w: int = leggi(true)?;
    w = leggi(ok)?;
    return {"ok": true, "value": v + w, "error": nil};
}
fn catena() -> map {
    let a = leggi(true)?;
    let b = leggi(true)?;
    return {"ok": true, "value": a + b, "error": nil};
}
fn main() {
    print(lavoro(true)["value"], lavoro(false)["error"],
          catena()["value"]);
    let f = fn(ok) {
        let v = leggi(ok)?;
        return {"ok": true, "value": v * 2, "error": nil};
    };
    print(f(true)["value"], f(false)["error"]);
    return 0;
}
""")
    check(out.strip().split("\n") == ["82 boom 82", "82 boom"],
          "? propagation", out)
    # bare form: value discarded, error still propagates
    out = h.run_ok("""
fn scrivi(ok: bool) -> map {
    if (ok) { return {"ok": true, "value": nil, "error": nil}; }
    return {"ok": false, "value": nil, "error": "disco pieno"};
}
fn lavoro(ok: bool) -> map {
    scrivi(ok)?;
    return {"ok": true, "value": "fatto", "error": nil};
}
fn main() {
    print(lavoro(true)["value"], lavoro(false)["error"]);
    return 0;
}
""")
    check(out.strip() == "fatto disco pieno", "? bare", out)
    # non-result operand: defined runtime error, exact line
    r = h.run_err("""
fn f() -> map {
    let x = 42?;
    return {"ok": true, "value": x, "error": nil};
}
fn main() { print(f()); return 0; }
""")
    check(r.returncode == 2 and "? requires result map" in r.stderr
          and ":3)" in r.stderr, "? non-result", r.stderr)
    r = h.run_err("""
fn f() -> map {
    let x = {"ok": "si", "value": 1}?;
    return {"ok": true, "value": x, "error": nil};
}
fn main() { print(f()); return 0; }
""")
    check(r.returncode == 2 and "? requires result map" in r.stderr,
          "? ok not bool", r.stderr)
    # unsupported positions: compile error with hint
    h.compile_err("""
fn g() -> map { return {"ok": true, "value": 1, "error": nil}; }
fn main() { print(g()? + 1); return 0; }
""", "'?' propagates a result only")
    h.compile_err("""
fn g() -> map { return {"ok": true, "value": 1, "error": nil}; }
fn main() { let a = [0]; a[0] = g()?; return 0; }
""", "'?' propagates a result only")


def test_tick_elision(h: Harness):
    # Error line stays exact when pure/same-line statements
    # before it elide their line store.
    r = h.run_err("""
fn main() -> int {
    var totale: int = 9007199254740991;
    var i: int = 1;
    var puro: int = 0;
    while (i <= 3) {
        puro = i;
        totale = totale + i + i;
        i = i + 1;
    }
    print(totale, puro);
    return 0;
}
""")
    check(r.returncode == 2 and ":8)" in r.stderr,
          "pure elision keeps line", r.stderr)
    # count-loop factor forms: values vs closed form, and the
    # guard-fallback error attributed to the while line
    # (declared approximation, same as the factor-1 idiom).
    out = h.run_ok("""
fn somma(n: int) -> int {
    var totale: int = 0;
    var i: int = 1;
    while (i <= n) {
        totale = totale + i + i;
        i = i + 1;
    }
    return totale;
}
fn somma_k(n: int) -> int {
    var totale: int = 0;
    var i: int = 0;
    while (i < n) {
        totale += 3 * i;
        i = i + 2;
    }
    return totale;
}
fn somma_sub(n: int) -> int {
    var totale: int = 1000000;
    var i: int = 1;
    while (i <= n) {
        totale = totale - i * 2;
        i = i + 1;
    }
    return totale;
}
fn main() {
    print(somma(100), somma_k(10), somma_sub(100));
    return 0;
}
""")
    # somma: 2*5050; somma_k: 3*(0+2+4+6+8); sub: 1e6-2*5050
    check(out.strip() == "10100 60 989900", "count loop factor", out)
    r = h.run_err("""
fn main() -> int {
    var totale: int = 9007199254740989;
    var i: int = 1;
    var n: int = 3;
    while (i <= n) {
        totale = totale + i + i;
        i = i + 1;
    }
    print(totale);
    return 0;
}
""")
    check(r.returncode == 2 and ":6)" in r.stderr,
          "count loop fallback line=while", r.stderr)
    # generated C: no line store inside the proven loop body
    exe, p = h.build("""
fn f(n: int) -> int {
    var totale: int = 0;
    var i: int = 1;
    while (i <= n) {
        totale = totale + i + i;
        i = i + 1;
    }
    return totale;
}
fn main() { print(f(10)); return 0; }
""")
    check(exe is not None, "count loop compile", p.stderr)
    c_src = (h.d / f"p{h.n}.c").read_text()
    check("n3g_count_loop_ok_k" in c_src, "count loop guard emitted")
    body = c_src[c_src.index("n3g_count_loop_ok_k"):]
    check("tick_at" not in body.split("return")[0],
          "no tick in proven loop", body[:400])


def test_token_budget():
    # Gestionale token count with the misura.py regex: the
    # f-string/? conversion must not regress the +8,5% residue.
    def tok(paths):
        return sum(len(re.findall(r"\w+|[^\w\s]",
                                  p.read_text(encoding="utf-8")))
                   for p in paths)
    n3 = [ROOT / "bench/maturita/gestionale.n3"] + sorted(
        (ROOT / "bench/maturita/moduli").glob("*.n3"))
    py = [ROOT / "bench/maturita/python/gestionale.py"] + sorted(
        (ROOT / "bench/maturita/python/moduli").glob("*.py"))
    n_tok, p_tok = tok(n3), tok(py)
    print(f"token gestionale: NOD3 {n_tok} vs Python {p_tok} "
          f"({(n_tok / p_tok - 1) * 100:+.1f}%)")
    check(n_tok < 19860, "token improved vs maturita2 19860", str(n_tok))
    # propagation snippet: ? vs manual unwrap
    manual = ('let r = leggi(p); if (not r["ok"]) { return r; } '
              'let v = r["value"];')
    sugar = 'let v = leggi(p)?;'
    mt = len(re.findall(r"\w+|[^\w\s]", manual))
    st = len(re.findall(r"\w+|[^\w\s]", sugar))
    check(st * 2 < mt, "? token halving", f"{st} vs {mt}")


def main():
    with tempfile.TemporaryDirectory(prefix="maturita3a_") as t:
        h = Harness(pathlib.Path(t))
        test_singletons(h)
        test_json_differential(h)
        test_fstring(h)
        test_question(h)
        test_tick_elision(h)
    test_token_budget()
    print(f"test_a maturita3: {CHECKS} checks PASS")


if __name__ == "__main__":
    main()
