#!/usr/bin/env python3
"""Cross-block maturita2: differential tests for the de-chunked
std/json.n3 and std/csv.n3 parsers.

Valid documents are generated with Python json/csv and must
round-trip byte-identically through parse+write; malformed inputs
must keep the exact error codes of the chunked parsers
(invalid_json / too_deep / unsupported_byte / invalid_csv),
including raw control bytes, unsupported high bytes, lone
surrogates, depth limits and number-grammar edges.

Usage: python3 bench/maturita2/test_cross.py
Env: CC (default gcc) for both nod3c and generated C.
"""
from __future__ import annotations
import csv as csvmod
import io
import json
import os
import pathlib
import random
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
CC = os.environ.get("CC", "gcc")
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}

PROG = """
import json;
import csv;
fn main() {
    let a = args();
    let t = try_read_text(a[1]);
    if (not t["ok"]) { print("read_error"); return 0; }
    if (a[0] == "json") {
        let r = parse_json(t["value"]);
        if (not r["ok"]) { print("err", r["error"]); return 0; }
        let w = to_json(r["value"]);
        if (not w["ok"]) { print("werr", w["error"]); return 0; }
        print("ok", w["value"]);
        return 0;
    }
    let r = parse_csv(t["value"]);
    if (not r["ok"]) { print("err", r["error"]); return 0; }
    let w = to_csv(r["value"]);
    if (not w["ok"]) { print("werr", w["error"]); return 0; }
    print("ok", w["value"]);
    return 0;
}
"""


def build(d: pathlib.Path) -> pathlib.Path:
    nod3c = d / "nod3c"
    p = subprocess.run([CC, "-O2", "-std=c11", "-Wall", "-Wextra",
                        "-Werror", "-I" + str(ROOT / "include"),
                        str(ROOT / "src/nod3c.c"), "-lm", "-o",
                        str(nod3c)], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    src = d / "prog.n3"
    src.write_text(PROG)
    p = subprocess.run([str(nod3c), "--general", str(src),
                        str(d / "prog.c")], capture_output=True,
                       text=True, env=ENV)
    assert p.returncode == 0, p.stderr
    exe = d / "prog"
    p = subprocess.run([CC, "-O2", "-std=c11", "-Wall", "-Wextra",
                        "-Werror", "-I" + str(ROOT / "include"),
                        str(d / "prog.c"), "-lm", "-ldl", "-o",
                        str(exe)], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    return exe


def run_case(exe, d, mode, data: bytes) -> str:
    f = d / "case.bin"
    f.write_bytes(data)
    p = subprocess.run([str(exe), mode, str(f)], capture_output=True,
                       env=ENV, timeout=30)
    assert p.returncode == 0, (mode, data[:80], p.returncode,
                               p.stdout, p.stderr)
    out = p.stdout.decode("utf-8", "surrogateescape")
    assert out.endswith("\n")
    return out[:-1]


# ------------------------------------------------------------- JSON valid
WORDS = ["", "a", "Cliente numero 42", "città", "Torino", "x" * 40,
         "con \"virgolette\"", "back\\slash", "tab\tqui", "a/b",
         "emoji \U0001F600", "ünïcödé", "spazi  multipli", "!#$%",
         "line1\nline2", "cr\rqui", "~tilde", "ELE-232"]


def rand_value(rng, depth):
    kinds = ["str", "int", "bool", "nil", "float"]
    if depth < 4:
        kinds += ["list", "map", "list", "map"]
    k = rng.choice(kinds)
    if k == "str":
        return rng.choice(WORDS)
    if k == "int":
        return rng.choice([0, 1, -1, 42, -98765, 100000, 9007199254740991,
                           -9007199254740991, 123456789012345])
    if k == "float":
        return rng.choice([0.5, -0.25, 3.14159, 1e10, 1.5e-7, 123.456,
                           100.0, 0.1])
    if k == "bool":
        return rng.choice([True, False])
    if k == "nil":
        return None
    if k == "list":
        return [rand_value(rng, depth + 1)
                for _ in range(rng.randrange(0, 6))]
    return {f"k{i}_{rng.choice(['id', 'nome', 'x', 'citta'])}":
            rand_value(rng, depth + 1)
            for i in range(rng.randrange(0, 6))}


def canon(v) -> str:
    # NOD3 to_json: %.15g numbers; generated floats are chosen so
    # Python repr and %.15g agree, except integral floats (100.0
    # prints as 100) and exponents (1e+10 vs 10000000000).
    if v is None:
        return "null"
    if v is True:
        return "true"
    if v is False:
        return "false"
    if isinstance(v, int):
        return "%.15g" % float(v)
    if isinstance(v, float):
        return "%.15g" % v
    if isinstance(v, str):
        return json.dumps(v, ensure_ascii=False)
    if isinstance(v, list):
        return "[" + ",".join(canon(x) for x in v) + "]"
    return "{" + ",".join(json.dumps(k, ensure_ascii=False) + ":" +
                          canon(x) for k, x in v.items()) + "}"


def json_valid_cases():
    rng = random.Random(20261212)
    cases = []
    for _ in range(400):
        v = rand_value(rng, 0)
        text = json.dumps(v, ensure_ascii=rng.choice([True, False]),
                          separators=rng.choice([(",", ":"),
                                                 (", ", ": ")]))
        if rng.random() < 0.3:
            text = " \t\n" + text + "\r\n "
        cases.append((text.encode(), "ok " + canon(v)))
    # Duplicate keys keep last; insertion order of first wins.
    cases.append((b'{"a":1,"b":2,"a":3}', 'ok {"a":3,"b":2}'))
    # Escapes incl. surrogate pair and \u00e0.
    cases.append((rb'"\u0041\u00e0\ud83d\ude00\/\\\n\t"',
                  'ok "Aà\U0001F600/\\\\\\n\\t"'))
    cases.append((rb'"\u0009\u000a\u000d"', r'ok "\t\n\r"'))
    # Numbers: grammar edges that stay valid.
    for text, want in [(b"0", "0"), (b"-0", "0"), (b"0.0", "0"),
                       (b"1e2", "100"), (b"1E+2", "100"),
                       (b"123456789012345678901234567890",
                        "1.23456789012346e+29"),
                       (b"0.00000000000000000001", "1e-20"),
                       (b"5e-324", "4.94065645841247e-324"), (b"1e308", "1e+308"),
                       (b"-1.5e300", "-1.5e+300"),
                       (b"9007199254740993", "9.00719925474099e+15")]:
        cases.append((text, "ok " + want))
    # Depth exactly at the limit, long string, wide object.
    deep = "[" * 64 + "1" + "]" * 64
    cases.append((deep.encode(), "ok " + deep))
    long_s = '"' + "y" * 100000 + '"'
    cases.append((long_s.encode(), "ok " + long_s))
    wide = {f"key{i}": i for i in range(5000)}
    cases.append((json.dumps(wide).encode(),
                  "ok " + json.dumps(wide, separators=(",", ":"))))
    cases.append((b"true", "ok true"))
    cases.append((b" null ", "ok null"))
    cases.append((b'""', 'ok ""'))
    cases.append((b"[]", "ok []"))
    cases.append((b"{}", "ok {}"))
    return cases


def json_error_cases():
    inv = "err invalid_json"
    cases = [
        (b"", inv), (b" ", inv), (b"{", inv), (b"[", inv),
        (b'{"a"}', inv), (b'{"a":}', inv), (b'{"a":1,}', inv),
        (b"[1,]", inv), (b"[1 2]", inv), (b"{'a':1}", inv),
        (b"{a:1}", inv), (b"01", inv), (b"-01", inv), (b"+1", inv),
        (b".5", inv), (b"1.", inv), (b"1e", inv), (b"1e+", inv),
        (b"-", inv), (b"tru", inv), (b"truex", inv), (b"nul", inv),
        (b"nulll", inv), (b"fals", inv), (b"True", inv),
        (b"NaN", inv), (b"Infinity", inv), (b"1e999", inv),
        (b"1e309", inv), (b"-1e309", inv), (b"2e308", inv),
        (b'"unterminated', inv), (b'"bad \\x escape"', inv),
        (b'"\\u12"', inv), (b'"\\u12zz"', inv),
        (b'"\\ud800"', inv), (b'"\\ud800\\u0041"', inv),
        (b'"\\udc00"', inv), (b'"\\udfff"', inv),
        (b'"raw\ttab"', inv), (b'"raw\nnewline"', inv),
        (b'"raw\x01ctl"', inv), (b'"raw\x1fctl"', inv),
        (b'"del\x7f"', inv), (b'"\xc0\x80"', inv),
        (b'"\xc1\xbf"', inv), (b'"\xf5\x80"', inv),
        (b'"\xff"', inv), (b"\x01", inv), (b"[1]\x02", inv),
        (b"[1] [2]", inv), (b"1 2", inv), (b",", inv),
        (b'"\\b"', "err unsupported_byte"),
        (b'"\\f"', "err unsupported_byte"),
        (b'"\\u0000"', "err unsupported_byte"),
        (b'"\\u0001"', "err unsupported_byte"),
        (b'"\\u001f"', "err unsupported_byte"),
        (b'"\\u007f"', "err unsupported_byte"),
        (("[" * 65 + "1" + "]" * 65).encode(), "err too_deep"),
        (('{"a":' * 65 + "1" + "}" * 65).encode(), "err too_deep"),
    ]
    return cases


# -------------------------------------------------------------- CSV valid
def csv_canon(rows) -> str:
    out = []
    for row in rows:
        cells = []
        for cell in row:
            if any(ch in cell for ch in ',"\n\r'):
                cells.append('"' + cell.replace('"', '""') + '"')
            else:
                cells.append(cell)
        out.append(",".join(cells))
    return "\n".join(out)


def csv_valid_cases():
    rng = random.Random(20261213)
    pool = ["", "a", "Prodotto Cancelleria numero 0", "8901", "si",
            "con,virgola", 'con "quote"', "multi\nlinea", "cr\rqui",
            "crlf\r\nqui", " spazi ", "città", '""', ",", "ELE-232"]
    cases = []
    for _ in range(200):
        rows = [[rng.choice(pool) for _ in range(rng.randrange(1, 6))]
                for _ in range(rng.randrange(1, 8))]
        buf = io.StringIO()
        w = csvmod.writer(buf, lineterminator=rng.choice(["\n", "\r\n"]))
        w.writerows(rows)
        text = buf.getvalue()
        if rng.random() < 0.5 and text.endswith("\n"):
            text = text[:-1]
            if text.endswith("\r"):
                text = text[:-1]
        cases.append((text.encode(), "ok " + csv_canon(rows)))
    cases += [
        (b"", "ok "), (b"\n", "ok "), (b"a", "ok a"),
        (b"a\n", "ok a"), (b"a\r\n", "ok a"), (b"a\r", "ok a"),
        (b"a,,c", "ok a,,c"), (b",", "ok ,"), (b"a,", "ok a,"),
        (b"\n\n", "ok \n"), (b"a\n\nb", "ok a\n\nb"),
        (b'"a""b",c', 'ok "a""b",c'), (b'""""', 'ok """"'),
        (b'"x\ny"', 'ok "x\ny"'), (b'"x\r\ny",z', 'ok "x\r\ny",z'),
        (b"a,b\rc,d", "ok a,b\nc,d"),
    ]
    return cases


def csv_error_cases():
    inv = "err invalid_csv"
    return [(b'"unterminated', inv), (b'"a', inv), (b'a"b', inv),
            (b'"a"b', inv), (b'"a" b', inv), (b'ab"cd"', inv),
            (b'"a""', inv), (b'x,"y', inv), (b'"a",b"c', inv)]


def main():
    with tempfile.TemporaryDirectory(prefix="maturita2cross_") as t:
        d = pathlib.Path(t)
        exe = build(d)
        total = 0
        for mode, cases in [("json", json_valid_cases()),
                            ("json", json_error_cases()),
                            ("csv", csv_valid_cases()),
                            ("csv", csv_error_cases())]:
            for data, want in cases:
                got = run_case(exe, d, mode, data)
                assert got == want, (mode, data[:120], want[:120],
                                     got[:120])
                total += 1
        print(f"test_cross: {total} differential cases PASS "
              f"(json valid+error, csv valid+error)")


if __name__ == "__main__":
    main()
