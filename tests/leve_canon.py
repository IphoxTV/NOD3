#!/usr/bin/env python3
"""Leva 3 gate: canonical binary form N3C1 (tools/nod3canon.py).

Round-trip exactness, determinism, golden vectors, defined errors on
hostile/truncated/extra/depth/budget inputs, seeded mutation fuzz
(0 crash/hang; any accepted input re-encodes to itself), manifest and
program-source token forms. Cross-implementation checks against
std/canon.n3 live in tests/leve_canon_nod3.py.

    python3 tests/leve_canon.py
Exit 0 = all pass. Prints the check count.
"""
from __future__ import annotations

import hashlib
import json
import math
import pathlib
import random
import struct
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3canon as canon  # noqa: E402
from nod3canon import CanonError, Record  # noqa: E402

CHECKS = 0


def check(cond, label):
    global CHECKS
    CHECKS += 1
    if not cond:
        raise AssertionError(label)


def expect_error(code, fn, label):
    global CHECKS
    CHECKS += 1
    try:
        fn()
    except CanonError as exc:
        if exc.code != code:
            raise AssertionError(f"{label}: want {code}, got {exc.code}")
        return
    raise AssertionError(f"{label}: want CanonError {code}, got success")


def same(a, b) -> bool:
    """Exact equality incl. float bits and Record shape."""
    if type(a) is not type(b):
        return False
    if isinstance(a, float):
        return struct.pack(">d", a) == struct.pack(">d", b)
    if isinstance(a, list):
        return len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    if isinstance(a, dict):
        return a.keys() == b.keys() and all(same(a[k], b[k]) for k in a)
    if isinstance(a, Record):
        return a.name == b.name and same(a.fields, b.fields)
    return a == b


# ------------------------------------------------------------ golden form
GOLDEN = [
    (None, "4e33430100"),
    (False, "4e33430101"),
    (True, "4e33430102"),
    (0, "4e3343010300"),
    (1, "4e3343010301"),
    (-1, "4e334301037f"),
    (63, "4e334301033f"),
    (64, "4e33430103c000"),
    (-64, "4e3343010340"),
    (-65, "4e33430103bf7f"),
    (300, "4e33430103ac02"),
    (-300, "4e33430103d47d"),
    (2**53 - 1, "4e33430103ffffffffffffff0f"),
    (-(2**53 - 1), "4e334301038180808080808070"),
    (1.5, "4e334301043ff8000000000000"),
    (-2.25, "4e33430104c002000000000000"),
    (1e20, "4e334301044415af1d78b58c40"),
    ("", "4e3343010500"),
    ("ciao", "4e33430105046369616f"),
    ("é", "4e3343010502c3a9"),
    ([], "4e3343010600"),
    ([1, 2, 3], "4e3343010603030103020303"),
    ({}, "4e3343010700"),
    ({"b": 1, "a": 2}, "4e33430107020161030201620301"),
    (Record("Player", {"name": "Astra", "hp": 90, "active": True}),
     "4e3343010806506c6179657203066163746976650202687003da00046e616d65"
     "05054173747261"),
]
for value, hex_form in GOLDEN:
    data = canon.encode(value)
    check(data.hex() == hex_form, f"golden encode {value!r}")
    check(same(canon.decode(bytes.fromhex(hex_form)), value),
          f"golden decode {value!r}")
    check(canon.canon_hash(value) ==
          hashlib.sha256(bytes.fromhex(hex_form)).hexdigest(),
          f"golden hash {value!r}")

# Canonical merges: 1 == 1.0 == -0.0 form; map order irrelevant.
check(canon.encode(1) == canon.encode(1.0), "int/float merge")
check(canon.encode(0) == canon.encode(-0.0), "-0.0 merge")
check(canon.encode({"b": 1, "a": {"y": 2, "x": 3}}) ==
      canon.encode({"a": {"x": 3, "y": 2}, "b": 1}), "map order")
check(canon.encode((1, 2)) == canon.encode([1, 2]), "tuple as list")
check(canon.decode(canon.encode(1.0)) == 1, "decode integral as int")
# Keys sort by UTF-8 bytes, not codepoints-of-JSON or insertion.
check(canon.decode(canon.encode({"é": 1, "z": 2, "aa": 3})) ==
      {"aa": 3, "z": 2, "é": 1}, "utf8 key order")

# ------------------------------------------------------- random round-trip
rng = random.Random(20261212)
WORDS = ["", "a", "name", "hp", "éè", "日本語", "x" * 40, "a b", "\t\n\"\\",
         "control", "emoji🛋️"]


def random_value(depth=0):
    kinds = ["nil", "bool", "int", "float", "str"]
    if depth < 5:
        kinds += ["list", "map", "record"]
    kind = rng.choice(kinds)
    if kind == "nil":
        return None
    if kind == "bool":
        return rng.choice([True, False])
    if kind == "int":
        return rng.choice([0, 1, -1, rng.randint(-10**6, 10**6),
                           rng.randint(-(2**53 - 1), 2**53 - 1),
                           2**53 - 1, -(2**53 - 1)])
    if kind == "float":
        return rng.choice([rng.uniform(-1e6, 1e6), 0.1, -0.5, 1e20,
                           5e-324, 1.7976931348623157e308, 2.5e-10])
    if kind == "str":
        return rng.choice(WORDS) + rng.choice(WORDS)
    if kind == "list":
        return [random_value(depth + 1) for _ in range(rng.randint(0, 6))]
    if kind == "map":
        return {rng.choice(WORDS) + str(i): random_value(depth + 1)
                for i in range(rng.randint(0, 5))}
    return Record(rng.choice(["Player", "Battle", "X_1"]),
                  {"f" + str(i): random_value(depth + 1)
                   for i in range(rng.randint(0, 4))})


for trial in range(3000):
    value = random_value()
    data = canon.encode(value)
    back = canon.decode(data)
    check(same(back, value), f"round-trip #{trial}: {value!r}")
    check(canon.encode(back) == data, f"fixed point #{trial}")

# Float bit-exactness on the hard cases (subnormal, max, min normal).
for f in [5e-324, 2.2250738585072014e-308, 1.7976931348623157e308,
          0.1, 1 / 3, -1e-300, 123456789.123456789]:
    check(same(canon.decode(canon.encode(f)), f), f"float bits {f!r}")

# ------------------------------------------------------------ encode errors
expect_error("int_out_of_range", lambda: canon.encode(2**53), "int 2^53")
expect_error("int_out_of_range", lambda: canon.encode(-(2**53)), "int -2^53")
expect_error("non_finite", lambda: canon.encode(float("inf")), "inf")
expect_error("non_finite", lambda: canon.encode(float("nan")), "nan")
expect_error("unsupported_type", lambda: canon.encode({1, 2}), "set")
expect_error("unsupported_type", lambda: canon.encode(b"bytes"), "bytes")
expect_error("invalid_key", lambda: canon.encode({1: "x"}), "int key")
expect_error("invalid_string", lambda: canon.encode("\ud800"), "surrogate")
expect_error("invalid_record_name",
             lambda: canon.encode(Record("9bad", {})), "record name")
expect_error("invalid_record_name",
             lambda: canon.encode(Record("", {})), "record empty name")
cyclic = []
cyclic.append(cyclic)
expect_error("cycle", lambda: canon.encode(cyclic), "cycle list")
cyclic_map = {}
cyclic_map["self"] = cyclic_map
expect_error("cycle", lambda: canon.encode(cyclic_map), "cycle map")
shared = [1, 2]                      # DAG sharing is not a cycle
check(canon.decode(canon.encode([shared, shared])) == [[1, 2], [1, 2]],
      "shared sublist ok")
deep = current = []
for _ in range(80):
    nxt = []
    current.append(nxt)
    current = nxt
expect_error("too_deep", lambda: canon.encode(deep), "encode depth 80")
expect_error("budget_exceeded",
             lambda: canon.encode(list(range(100)), max_nodes=10),
             "encode node budget")
expect_error("budget_exceeded",
             lambda: canon.encode("x" * 1000, max_bytes=100),
             "encode byte budget")

# ------------------------------------------------------------ decode errors
H = canon.HEADER
HOSTILE = [
    ("truncated", b"", "empty"),
    ("truncated", b"N3C", "short header"),
    ("bad_magic", b"XXXX\x00", "magic"),
    ("unsupported_version", b"N3C\x02\x00", "version 2"),
    ("truncated", H, "header only"),
    ("trailing_bytes", H + b"\x00\x00", "extra byte"),
    ("unknown_tag", H + b"\x09", "tag 0x09"),
    ("unknown_tag", H + b"\xff", "tag 0xff"),
    ("truncated", H + b"\x03", "int no payload"),
    ("truncated", H + b"\x03\x80", "int unterminated varint"),
    ("non_canonical_varint", H + b"\x03\x80\x00", "int 0 long form"),
    ("non_canonical_varint", H + b"\x03\xff\x7f", "int -1 long form"),
    ("varint_too_long", H + b"\x03" + b"\x80" * 8 + b"\x00", "int 9 bytes"),
    ("int_out_of_range", H + b"\x03\x80\x80\x80\x80\x80\x80\x80\x10",
     "int 2^53"),
    ("truncated", H + b"\x04\x3f\xf8", "float short"),
    ("non_finite", H + b"\x04\x7f\xf0" + b"\x00" * 6, "float +inf bits"),
    ("non_finite", H + b"\x04\x7f\xf8" + b"\x00" * 6, "float nan bits"),
    ("non_canonical_float", H + b"\x04\x3f\xf0" + b"\x00" * 6,
     "float 1.0 must be int tag"),
    ("non_canonical_float", H + b"\x04" + b"\x00" * 8, "float 0.0 bits"),
    ("truncated", H + b"\x05\x05ab", "str declares 5, has 2"),
    ("non_canonical_varint", H + b"\x05\x81\x00a", "str len long form"),
    ("varint_too_long", H + b"\x05" + b"\xff" * 9 + b"\x7f", "len varint"),
    ("invalid_utf8", H + b"\x05\x01\xff", "str 0xff"),
    ("invalid_utf8", H + b"\x05\x02\xc0\x80", "str overlong NUL"),
    ("invalid_utf8", H + b"\x05\x03\xed\xa0\x80", "str surrogate"),
    ("invalid_utf8", H + b"\x05\x04\xf4\x90\x80\x80", "str > U+10FFFF"),
    ("invalid_utf8", H + b"\x05\x02\xc3\x28", "str bad continuation"),
    ("budget_exceeded", H + b"\x06\xff\xff\xff\xff\x0f", "list count huge"),
    ("truncated", H + b"\x06\x02\x00\x03", "list item payload missing"),
    ("keys_not_sorted", H + b"\x07\x02\x01b\x00\x01a\x00", "keys b,a"),
    ("keys_not_sorted", H + b"\x07\x02\x01a\x00\x01a\x00", "duplicate key"),
    ("invalid_utf8", H + b"\x07\x01\x01\xff\x00", "key invalid utf8"),
    ("invalid_record_name", H + b"\x08\x01\x39\x00", "record name '9'"),
    ("budget_exceeded", H + b"\x07\xff\xff\xff\xff\x0f", "map count huge"),
]
for code, data, label in HOSTILE:
    expect_error(code, lambda d=data: canon.decode(d), f"hostile {label}")

# Depth bomb: 200 nested one-element lists, then nil.
bomb = H + b"\x06\x01" * 200 + b"\x00"
expect_error("too_deep", lambda: canon.decode(bomb), "depth bomb")
# Depth boundary matches the encoder: 65 nested lists ok, 66 refused.
for depth, ok in [(65, True), (66, False)]:
    value = current = []
    for _ in range(depth - 1):
        nxt = []
        current.append(nxt)
        current = nxt
    if ok:
        check(canon.decode(canon.encode(value)) is not None,
              f"depth {depth} ok")
    else:
        expect_error("too_deep", lambda v=value: canon.encode(v),
                     f"depth {depth} encode")
        expect_error("too_deep",
                     lambda d=depth: canon.decode(
                         H + b"\x06\x01" * (d - 1) + b"\x06\x00"),
                     f"depth {depth} decode")
expect_error("budget_exceeded",
             lambda: canon.decode(canon.encode(list(range(100))),
                                  max_nodes=10),
             "decode node budget")
expect_error("budget_exceeded",
             lambda: canon.decode(canon.encode("x" * 1000), max_bytes=100),
             "decode byte budget")

# Every proper prefix of a valid encoding is a defined refusal.
sample = canon.encode({"name": "Astra", "hp": [90, 1.5, None, True],
                       "rec": Record("P", {"x": "é"})})
for cut in range(len(sample)):
    try:
        canon.decode(sample[:cut])
        raise AssertionError(f"prefix {cut} accepted")
    except CanonError:
        CHECKS += 1
expect_error("trailing_bytes", lambda: canon.decode(sample + b"\x00"),
             "sample + extra")

# ------------------------------------------------------------- mutation fuzz
# Seeded byte mutations / truncations / extensions of valid encodings.
# Invariant: CanonError, or success whose re-encode is the mutated
# input itself (canonical fixed point). No other exception, no hang
# (the suite finishing is the hang evidence; budgets bound the work).
seeds = [canon.encode(random_value()) for _ in range(40)]
seeds.append(sample)
fuzz_rng = random.Random(987654321)
accepted = refused = 0
for trial in range(30000):
    data = bytearray(fuzz_rng.choice(seeds))
    op = fuzz_rng.randrange(4)
    if op == 0 and data:                    # flip one byte
        data[fuzz_rng.randrange(len(data))] = fuzz_rng.randrange(256)
    elif op == 1 and data:                  # truncate
        data = data[:fuzz_rng.randrange(len(data))]
    elif op == 2:                           # append junk
        data += bytes(fuzz_rng.randrange(256)
                      for _ in range(fuzz_rng.randint(1, 4)))
    elif data:                              # flip several bytes
        for _ in range(fuzz_rng.randint(2, 5)):
            data[fuzz_rng.randrange(len(data))] = fuzz_rng.randrange(256)
    try:
        value = canon.decode(bytes(data))
    except CanonError:
        refused += 1
        continue
    accepted += 1
    check(canon.encode(value) == bytes(data),
          f"fuzz #{trial}: accepted non-canonical input {bytes(data).hex()}")
print(f"fuzz: 30000 mutations, {accepted} accepted (all fixed-point), "
      f"{refused} defined refusals, 0 crash")

# Pure random garbage must also only ever refuse or fixed-point.
for trial in range(5000):
    data = bytes(fuzz_rng.randrange(256)
                 for _ in range(fuzz_rng.randint(0, 40)))
    try:
        value = canon.decode(data)
    except CanonError:
        continue
    check(canon.encode(value) == data, f"garbage #{trial} fixed point")
print("fuzz: 5000 random garbage inputs, 0 crash")

# ----------------------------------------------------- manifest + source
manifest_a = {"name": "demo", "version": "1.0.0", "entry": "main.n3",
              "dependencies": {"util": "^1.2.0"},
              "files": {"main.n3": "a" * 64, "lib.n3": "b" * 64}}
manifest_b = json.loads(json.dumps(manifest_a, indent=4, sort_keys=True))
check(canon.manifest_hash(manifest_a) == canon.manifest_hash(manifest_b),
      "manifest hash formatting-free")
changed = dict(manifest_a, version="1.0.1")
check(canon.manifest_hash(changed) != canon.manifest_hash(manifest_a),
      "manifest hash sensitive to content")
expect_error("unsupported_type", lambda: canon.manifest_hash([1]),
             "manifest not object")

src_a = 'fn main() -> int { print("hi\\n", 1); return 0; } # done\n'
src_b = ('fn  main ( ) -> int {\n  // greeting\n'
         '  print( "hi\\n" , 1.0 ) ;\n  return 0;\n}\n')
check(canon.source_hash(src_a) == canon.source_hash(src_b),
      "source hash formatting/comment/1-vs-1.0 free")
check(canon.source_hash(src_a) !=
      canon.source_hash(src_a.replace("main", "main2")),
      "source hash sensitive to identifiers")
check(canon.source_tokens('let s: str = "a#b"; // "x"') ==
      [["id", "let"], ["id", "s"], ["punct", ":"],
       ["id", "str"], ["punct", "="], ["str", "a#b"], ["punct", ";"]],
      "source tokens: # inside string, comment dropped")
expect_error("invalid_source",
             lambda: canon.source_tokens('print("a\\q");'), "bad escape")
# The demo program tokenizes and round-trips through canon.
demo_src = (ROOT / "examples/general/canon_demo.n3").read_text("utf-8")
tokens = canon.source_tokens(demo_src)
check(canon.decode(canon.encode(tokens)) == tokens, "demo tokens canon")

# --------------------------------------------------------------------- CLI
with tempfile.TemporaryDirectory() as tmp:
    tmp = pathlib.Path(tmp)
    (tmp / "m.json").write_text(json.dumps(manifest_a, indent=2))
    out = subprocess.run([sys.executable, str(ROOT / "tools/nod3canon.py"),
                          "manifest", str(tmp / "m.json")],
                         capture_output=True, text=True, timeout=30)
    check(out.returncode == 0 and
          canon.manifest_hash(manifest_a) in out.stdout, "CLI manifest")
    subprocess.run([sys.executable, str(ROOT / "tools/nod3canon.py"),
                    "encode-json", str(tmp / "m.json"),
                    "-o", str(tmp / "m.n3c")], check=True, timeout=30)
    check((tmp / "m.n3c").read_bytes() == canon.encode(manifest_a),
          "CLI encode-json bytes")
    out = subprocess.run([sys.executable, str(ROOT / "tools/nod3canon.py"),
                          "verify", str(tmp / "m.n3c"), "--hash",
                          canon.manifest_hash(manifest_a)],
                         capture_output=True, text=True, timeout=30)
    check(out.returncode == 0, "CLI verify ok")
    out = subprocess.run([sys.executable, str(ROOT / "tools/nod3canon.py"),
                          "verify", str(tmp / "m.n3c"), "--hash", "0" * 64],
                         capture_output=True, text=True, timeout=30)
    check(out.returncode == 1, "CLI verify mismatch exit 1")
    (tmp / "bad.n3c").write_bytes(H + b"\x09")
    out = subprocess.run([sys.executable, str(ROOT / "tools/nod3canon.py"),
                          "decode", str(tmp / "bad.n3c")],
                         capture_output=True, text=True, timeout=30)
    check(out.returncode == 1 and "unknown_tag" in out.stderr,
          "CLI decode hostile")
    out = subprocess.run([sys.executable, str(ROOT / "tools/nod3canon.py"),
                          "source", str(ROOT / "examples/general/canon_demo.n3")],
                         capture_output=True, text=True, timeout=30)
    check(out.returncode == 0 and canon.source_hash(demo_src) in out.stdout,
          "CLI source")

print(f"leve_canon: PASS ({CHECKS} checks)")
