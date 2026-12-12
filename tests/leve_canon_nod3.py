#!/usr/bin/env python3
"""Leva 3 cross-check: std/canon.n3 (pure NOD3) vs tools/nod3canon.py.

Generates a NOD3 program embedding Python-computed golden hex/hash/
error vectors, compiles it with the General frontend + cc, and runs
it. The two implementations must agree byte for byte on encode,
decode-re-encode, hash, record form, float edge cases and defined
errors. Linux/local gate; native PE64 parity is not claimed here
(the parity harness reports native=SKIPPED off Windows).

    python3 tests/leve_canon_nod3.py
Exit 0 = pass.
"""
from __future__ import annotations

import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3canon as canon  # noqa: E402
from nod3canon import Record  # noqa: E402

NOD3C = ROOT / "build_general" / "nod3c"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}

# Values built identically on both sides: (NOD3 expression, Python value)
VALUES = [
    ("nil", None),
    ("true", True),
    ("false", False),
    ("0", 0),
    ("-65", -65),
    ("300", 300),
    ("9007199254740991", 2**53 - 1),
    ("0 - 9007199254740991", -(2**53 - 1)),
    ("1.5", 1.5),
    ("0 - 2.25", -2.25),
    ("0.1", 0.1),
    ("1e20", 1e20),
    ("123456789.123456789", 123456789.123456789),
    ('""', ""),
    ('"ciao"', "ciao"),
    ('"éè"', "éè"),
    ('"a\\tb\\nc"', "a\tb\nc"),
    ("list()", []),
    ("list(1, 2, 3)", [1, 2, 3]),
    ("list(1, list(2, list(3)), nil, true, 1.5)",
     [1, [2, [3]], None, True, 1.5]),
    ("mk_map1()", {"b": 1, "a": 2}),
    ("mk_map2()", {"name": "Astra", "hp": 90, "active": True,
                   "tags": ["x", "é"], "nested": {"z": None}}),
    ("mk_manifest()", {"name": "demo", "version": "1.0.0",
                       "entry": "main.n3",
                       "dependencies": {"util": "^1.2.0"}}),
]

# Decode-only vectors: re-encode must reproduce the bytes exactly.
# (includes subnormal / max double, which have no handy NOD3 literal)
DECODE_ONLY = [5e-324, 2.2250738585072014e-308,
               1.7976931348623157e308, -1e-300, 1 / 3]

# Hostile inputs: (bytes, expected error name on both sides)
H = canon.HEADER
HOSTILE = [
    (b"", "truncated"),
    (b"XXXX\x00", "bad_magic"),
    (b"N3C\x02\x00", "unsupported_version"),
    (H + b"\x00\x00", "trailing_bytes"),
    (H + b"\x09", "unknown_tag"),
    (H + b"\x03\x80\x00", "non_canonical_varint"),
    (H + b"\x03" + b"\x80" * 8 + b"\x00", "varint_too_long"),
    (H + b"\x03\x80\x80\x80\x80\x80\x80\x80\x10", "int_out_of_range"),
    (H + b"\x04\x7f\xf0" + b"\x00" * 6, "non_finite"),
    (H + b"\x04\x3f\xf0" + b"\x00" * 6, "non_canonical_float"),
    (H + b"\x05\x05ab", "truncated"),
    (H + b"\x05\x02\xc0\x80", "invalid_utf8"),
    (H + b"\x05\x03\xed\xa0\x80", "invalid_utf8"),
    (H + b"\x05\x04\xf4\x90\x80\x80", "invalid_utf8"),
    (H + b"\x06\xff\xff\xff\xff\x0f", "budget_exceeded"),
    (H + b"\x07\x02\x01b\x00\x01a\x00", "keys_not_sorted"),
    (H + b"\x07\x02\x01a\x00\x01a\x00", "keys_not_sorted"),
    (H + b"\x08\x01\x39\x00", "invalid_record_name"),
    (H + b"\x06\x01" * 200 + b"\x00", "too_deep"),
    # Declared asymmetry: NUL string is valid canon, decodes in
    # Python, but cannot exist as a NOD3 string.
    (canon.encode("\x00"), "unsupported_byte"),
]


def generate() -> str:
    lines = [
        'import "std/canon.n3";',
        'type Player { name: str; hp: num; }',
        "fn check(cond: bool, label: str) -> nil {",
        "    if (not cond) { print(\"FAIL\", label); exit(1); }",
        "    return nil;",
        "}",
        "fn mk_map1() -> map {",
        "    var m: map = map(); set(m, \"b\", 1); set(m, \"a\", 2);",
        "    return m;",
        "}",
        "fn mk_map2() -> map {",
        "    var m: map = map();",
        "    set(m, \"name\", \"Astra\"); set(m, \"hp\", 90);",
        "    set(m, \"active\", true);",
        "    set(m, \"tags\", list(\"x\", \"é\"));",
        "    var n: map = map(); set(n, \"z\", nil);",
        "    set(m, \"nested\", n);",
        "    return m;",
        "}",
        "fn mk_manifest() -> map {",
        "    var m: map = map();",
        "    set(m, \"name\", \"demo\"); set(m, \"version\", \"1.0.0\");",
        "    set(m, \"entry\", \"main.n3\");",
        "    var d: map = map(); set(d, \"util\", \"^1.2.0\");",
        "    set(m, \"dependencies\", d);",
        "    return m;",
        "}",
        "fn hex_of(v: any) -> str {",
        "    let enc: map = canon_encode(v);",
        "    if (not enc[\"ok\"]) { return enc[\"error\"]; }",
        "    let h: map = canon_hex(enc[\"value\"]);",
        "    return h[\"value\"];",
        "}",
        "fn rehex(hex: str) -> str {",
        "    let raw: map = canon_from_hex(hex);",
        "    let dec: map = canon_decode(raw[\"value\"]);",
        "    if (not dec[\"ok\"]) { return dec[\"error\"]; }",
        "    return hex_of(dec[\"value\"]);",
        "}",
        "fn main() -> int {",
    ]
    for i, (expr, value) in enumerate(VALUES):
        want = canon.encode(value).hex()
        lines.append(f'    check(hex_of({expr}) == "{want}", "encode {i}");')
        lines.append(f'    check(rehex("{want}") == "{want}", '
                     f'"decode-re-encode {i}");')
        digest = canon.canon_hash(value)
        lines.append(
            f'    check(canon_hash({expr})["value"] == "{digest}", '
            f'"hash {i}");')
    for i, value in enumerate(DECODE_ONLY):
        want = canon.encode(value).hex()
        lines.append(f'    check(rehex("{want}") == "{want}", '
                     f'"float decode {i}");')
    for i, (data, error) in enumerate(HOSTILE):
        lines.append(
            f'    check(canon_decode(canon_from_hex("{data.hex()}")'
            f'["value"])["error"] == "{error}", "hostile {i} {error}");')
    record_hex = canon.encode(
        Record("Player", {"name": "Astra", "hp": 90})).hex()
    lines += [
        "    var fields: map = map();",
        '    set(fields, "name", "Astra"); set(fields, "hp", 90);',
        "    let rec: map = canon_encode_record(\"Player\", fields);",
        f'    check(canon_hex(rec["value"])["value"] == "{record_hex}",'
        ' "record encode");',
        "    let rec_dec: map = canon_decode(rec[\"value\"]);",
        '    check(rec_dec["value"]["record"] == "Player", "record name");',
        '    check(rec_dec["value"]["fields"]["hp"] == 90, "record field");',
        # Nominal record / fn values: no reflection, defined refusal.
        '    let p: Player = Player("Astra", 90);',
        '    check(canon_encode(p)["error"] == "unsupported_value",'
        ' "record value refused");',
        "    let f: any = fn(x: num) -> num { return x; };",
        '    check(canon_encode(f)["error"] == "unsupported_value",'
        ' "fn refused");',
        # Cycle via identity, shared sublist is fine.
        "    var cyc: list = list(); push(cyc, cyc);",
        '    check(canon_encode(cyc)["error"] == "cycle", "cycle");',
        "    let shared: list = list(1, 2);",
        '    check(canon_encode(list(shared, shared))["ok"], "shared ok");',
        # Budgets and depth on encode.
        '    check(canon_encode_budget(list(1,2,3,4,5), 2, 1000)'
        '["error"] == "budget_exceeded", "node budget");',
        '    check(canon_encode_budget("xxxxxxxxxx", 100, 8)'
        '["error"] == "budget_exceeded", "byte budget");',
        "    var deep: list = list();",
        "    var i: int = 0;",
        "    while (i < 80) { deep = list(deep); i = i + 1; }",
        '    check(canon_encode(deep)["error"] == "too_deep", "deep");',
        # Invalid byte list / hex.
        '    check(canon_decode(list(78, 51, 999))["error"] =='
        ' "invalid_bytes", "invalid bytes");',
        '    check(canon_from_hex("zz")["error"] == "invalid_hex",'
        ' "invalid hex");',
        '    check(canon_from_hex("abc")["error"] == "invalid_hex",'
        ' "odd hex");',
        '    print("leve_canon_nod3 program: PASS");',
        "    return 0;",
        "}",
    ]
    return "\n".join(lines) + "\n"


def main() -> int:
    if not NOD3C.exists():
        print(f"leve_canon_nod3: FAIL nod3c missing at {NOD3C} "
              "(build it first; not a skip)")
        return 1
    cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not cc:
        print("leve_canon_nod3: FAIL no C compiler")
        return 1
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        src = tmp / "canon_cross.n3"
        src.write_text(generate(), encoding="utf-8")
        c_file, exe = tmp / "canon_cross.c", tmp / "canon_cross"
        subprocess.run([str(NOD3C), "--general", str(src), str(c_file)],
                       check=True, env=ENV, capture_output=True, text=True,
                       timeout=120)
        subprocess.run([cc, "-O1", "-std=c11", "-Wall", "-Wextra",
                        "-I", str(ROOT / "include"), str(c_file),
                        "-o", str(exe), "-lm", "-ldl"],
                       check=True, capture_output=True, text=True,
                       timeout=300)
        out = subprocess.run([str(exe)], capture_output=True, text=True,
                             timeout=60)
        print(out.stdout, end="")
        if out.returncode != 0 or "PASS" not in out.stdout:
            print(out.stderr, file=sys.stderr)
            print("leve_canon_nod3: FAIL")
            return 1
    n = len(VALUES) * 3 + len(DECODE_ONLY) + len(HOSTILE) + 11
    print(f"leve_canon_nod3: PASS ({n} cross checks, "
          f"{len(VALUES)} values, {len(HOSTILE)} hostile)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
