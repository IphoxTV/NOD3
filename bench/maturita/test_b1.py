#!/usr/bin/env python3
"""Test blocco maturita b1: perf std json/csv.

Verifica che la riscrittura lineare di std/json.n3 e std/csv.n3
(chunk <=1024B, run-slice + join) abbia semantica ed errori
identici alla versione precedente (backup in
~/workspace/nod3/backup-maturita/b1/, o --old-dir) e coerenti con
gli oracle Python json/csv dove le semantiche coincidono.

Uso (dalla radice del repo):
    python3 bench/maturita/test_b1.py            # fuzz + regressione
    python3 bench/maturita/test_b1.py --bench    # + misure prima/dopo
    python3 bench/maturita/test_b1.py --gestionale  # + autotest gestionale

Il driver NOD3 generato riceve i casi in un file separati dal
sentinella ~~B1CASE~~ (mai presente nei casi) e stampa record
length-prefixed, cosi' byte di controllo/DEL/non-ASCII nei casi e
nei valori CSV sopravvivono al confronto byte a byte.
"""
import argparse
import csv as pycsv
import io
import json as pyjson
import math
import os
import random
import shutil
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
TMP = os.path.join(ROOT, "bench", "maturita", ".b1tmp")
SENTINEL = b"~~B1CASE~~"
OLD_DIR_DEFAULT = os.path.expanduser("~/workspace/nod3/backup-maturita/b1")

DRIVER = r'''
import json;
import csv;
capabilities file_read "bench/maturita", file_write "bench/maturita";

fn enc(s: str) -> str { return str(len(s)) + ":" + s; }

fn main() {
  let a = args();
  let mode: str = a[0];
  let content: str = try_read_text(a[1])["value"];
  let cases: list = split(content, "~~B1CASE~~");
  var i: int = 0;
  while (i < len(cases)) {
    let c: str = cases[i];
    if (mode == "json") {
      let r: map = parse_json(c);
      if (r["ok"]) {
        let out: map = to_json(r["value"]);
        if (out["ok"]) { print(enc("OK") + enc(out["value"]) + enc("")); }
        else { print(enc("TOJSON_ERR") + enc(out["error"]) + enc("")); }
      } else {
        print(enc("ERR") + enc(r["error"]) + enc(""));
      }
    } else if (mode == "csv") {
      let r: map = parse_csv(c);
      if (r["ok"]) {
        var parts: list = list();
        push(parts, str(len(r["value"])) + ";");
        var ri: int = 0;
        while (ri < len(r["value"])) {
          push(parts, str(len(r["value"][ri])) + ";");
          var fi: int = 0;
          while (fi < len(r["value"][ri])) {
            push(parts, enc(r["value"][ri][fi]));
            fi = fi + 1;
          }
          ri = ri + 1;
        }
        let out: map = to_csv(r["value"]);
        var payload2: str = "";
        if (out["ok"]) { payload2 = out["value"]; }
        else { payload2 = "TOCSV_ERR:" + out["error"]; }
        print(enc("OK") + enc(join(parts, "")) + enc(payload2));
      } else {
        print(enc("ERR") + enc(r["error"]) + enc(""));
      }
    } else if (mode == "tojson_str") {
      let out: map = to_json(c);
      if (out["ok"]) { print(enc("OK") + enc(out["value"]) + enc("")); }
      else { print(enc("ERR") + enc(out["error"]) + enc("")); }
    }
    i = i + 1;
  }
  return 0;
}
'''

BENCH_DRIVER = r'''
import json;
import csv;
capabilities file_read "bench/maturita", file_write "bench/maturita";
fn main() {
  let a = args();
  let s: str = try_read_text(a[1])["value"];
  let t0 = monotonic();
  if (a[0] == "parse_json") {
    let r: map = parse_json(s);
    print("ok", r["ok"], "ms", floor((monotonic() - t0) * 1000));
  } else if (a[0] == "roundtrip_json") {
    let r: map = parse_json(s);
    let t1 = monotonic();
    let out: map = to_json(r["value"]);
    print("parse_ms", floor((t1 - t0) * 1000),
          "tojson_ms", floor((monotonic() - t1) * 1000),
          "outlen", len(out["value"]));
  } else if (a[0] == "parse_csv") {
    let r: map = parse_csv(s);
    print("ok", r["ok"], "rows", len(r["value"]),
          "ms", floor((monotonic() - t0) * 1000));
  } else if (a[0] == "roundtrip_csv") {
    let r: map = parse_csv(s);
    let t1 = monotonic();
    let out: map = to_csv(r["value"]);
    print("parse_ms", floor((t1 - t0) * 1000),
          "tocsv_ms", floor((monotonic() - t1) * 1000),
          "outlen", len(out["value"]));
  }
  return 0;
}
'''


def build_driver(name, source, old_dir=None):
    """Build a driver; if old_dir, import json/csv from there."""
    d = os.path.join(TMP, name)
    os.makedirs(d, exist_ok=True)
    src = source
    if old_dir:
        for f in ("json.n3", "csv.n3"):
            shutil.copy(os.path.join(old_dir, f), os.path.join(d, f))
        shutil.copy(os.path.join(ROOT, "std", "bytes.n3"),
                    os.path.join(d, "bytes.n3"))
        src = src.replace("import json;", 'import "json.n3";')
        src = src.replace("import csv;", 'import "csv.n3";')
    path = os.path.join(d, name + ".n3")
    with open(path, "w") as fh:
        fh.write(src)
    rel = os.path.relpath(path, ROOT)
    r = subprocess.run([sys.executable, "tools/nod3.py", "build", rel],
                       cwd=ROOT, capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stdout, r.stderr)
        raise SystemExit(f"build {name} fallita")
    return os.path.join(ROOT, "build_general", name)


def parse_records(data: bytes, n: int):
    """Parse n records of 3 length-prefixed fields each."""
    recs = []
    pos = 0
    for _ in range(n):
        fields = []
        for _ in range(3):
            colon = data.index(b":", pos)
            ln = int(data[pos:colon])
            start = colon + 1
            fields.append(data[start:start + ln])
            pos = start + ln
        recs.append(tuple(fields))
        if pos < len(data) and data[pos:pos + 1] == b"\n":
            pos += 1
    return recs


def run_cases(exe, mode, cases):
    path = os.path.join(TMP, "cases.bin")
    with open(path, "wb") as fh:
        fh.write(SENTINEL.join(cases))
    rel = os.path.relpath(path, ROOT)
    r = subprocess.run([exe, mode, rel], cwd=ROOT, capture_output=True)
    if r.returncode != 0:
        raise SystemExit(f"driver {exe} {mode} exit {r.returncode}: "
                         f"{r.stderr[:400]!r}")
    return parse_records(r.stdout, len(cases))


FAILURES = []


def check(cond, label, detail=""):
    if not cond:
        FAILURES.append((label, detail))
        print(f"FAIL {label} {detail[:300]}")


def differential(new_exe, old_exe, mode, cases, label):
    cases = [c for c in cases if SENTINEL not in c and b"\x00" not in c]
    new = run_cases(new_exe, mode, cases)
    old = run_cases(old_exe, mode, cases)
    bad = 0
    for i, (a, b) in enumerate(zip(new, old)):
        if a != b:
            bad += 1
            if bad <= 5:
                print(f"DIFF {label}[{i}] case={cases[i][:120]!r}\n"
                      f"  new={a}\n  old={b}")
    check(bad == 0, f"differential {label}",
          f"{bad}/{len(cases)} diversi")
    print(f"{label}: {len(cases)} casi, {bad} diff vs vecchio")
    return cases, new


# ---------- corpus JSON ----------

def rand_json_value(rng, depth=0):
    choices = ["str", "num", "bool", "nil"]
    if depth < 4:
        choices += ["list", "map", "list", "map"]
    kind = rng.choice(choices)
    if kind == "str":
        alphabet = ("abcXYZ 019\"\\/àèé€\t\n\r"
                    "Prodotto Cancelleria numero")
        return "".join(rng.choice(alphabet)
                       for _ in range(rng.randrange(0, 25)))
    if kind == "num":
        return rng.choice([
            rng.randrange(-10**6, 10**6), rng.random() * 1000 - 500,
            0, -0.0, 1e20, 1.5e-7, 123456789012345, 3.14159265358979,
            rng.randrange(0, 100), 2.5, -17.25])
    if kind == "bool":
        return rng.choice([True, False])
    if kind == "nil":
        return None
    if kind == "list":
        return [rand_json_value(rng, depth + 1)
                for _ in range(rng.randrange(0, 6))]
    return {rng.choice(["sku", "nome", "prezzo", "a", "chiave lunga",
                        "àè", "x"] ) + str(rng.randrange(3)):
            rand_json_value(rng, depth + 1)
            for _ in range(rng.randrange(0, 5))}


def json_corpus(rng):
    valid, values = [], []
    for _ in range(300):
        v = rand_json_value(rng)
        values.append(v)
        txt = pyjson.dumps(v, ensure_ascii=rng.choice([True, False]),
                           separators=rng.choice([(",", ":"),
                                                  (", ", " : ")]))
        if rng.random() < 0.3:
            txt = " \t\n" + txt + "\r\n "
        valid.append(txt.encode())
    # mutazioni di testi validi
    alphabet = b'{}[]",:0123456789.eE+-truefalsn\\/ \t\n\r'
    mut = []
    for base in valid[:200]:
        for _ in range(3):
            b = bytearray(base)
            for _ in range(rng.randrange(1, 4)):
                if not b:
                    break
                op = rng.randrange(3)
                i = rng.randrange(len(b))
                if op == 0:
                    b[i] = rng.choice(alphabet)
                elif op == 1:
                    b.insert(i, rng.choice(alphabet))
                else:
                    del b[i]
            mut.append(bytes(b))
    # mutazioni con byte ostili (solo differenziale, oracle Python salta)
    hostile = b'"\\/\x01\x08\x0b\x0c\x1f\x7f\xc0\xc3\xa0\xff\x80\xf5'
    for base in valid[:60]:
        b = bytearray(base)
        for _ in range(rng.randrange(1, 4)):
            if b:
                b[rng.randrange(len(b))] = rng.choice(hostile)
        mut.append(bytes(b))
    curated = [
        b"", b" ", b"null", b"true", b"false", b"nul", b"truex",
        b"True", b"NaN", b"Infinity", b"-Infinity", b"+1", b".5",
        b"1.", b"1e", b"1e+", b"1e-", b"01", b"-01", b"00", b"-0",
        b"0", b"0.0", b"1e999", b"-1e999", b"1e-999", b"1E5",
        b"123456789012345678901234567890", b"0.12345678901234567890123",
        b"9007199254740993", b"1e308", b"1.7976931348623157e308",
        b"2e308", b"[]", b"[1,]", b"[,1]", b"[1 2]", b"{}",
        b'{"a":1,}', b'{"a" 1}', b'{a:1}', b"{'a':1}",
        b'{"a":1,"a":2}', b'"abc', b'"a\\x"', b'"a\\b"', b'"a\\f"',
        b'"a\\n\\r\\t\\\\\\"\\/"', b'"\\u00e0"', b'"\\u0000"',
        b'"\\u001f"', b'"\\u0009"', b'"\\u007f"', b'"\\ud83d\\ude00"',
        b'"\\ud83d"', b'"\\ude00"', b'"\\ud83d\\u0041"',
        b'"\\ud83dx"', b'"\\u00g0"', b'"\\u041"', b'"a\tb"',
        b'"a\x01b"', b'"a\x7fb"', b'"a\xc0b"', b'"a\xffb"',
        b'"\xc3\xa0\xe2\x82\xac"', b"[" * 64 + b"1" + b"]" * 64,
        b"[" * 65 + b"1" + b"]" * 65,
        b"[" * 100 + b"1" + b"]" * 100,
        b'{"a":' * 65 + b"1" + b"}" * 65,
        b"1 2", b"[1]]", b"[[1]", b'"\\ud800\\udc00"',
        b'"\\udbff\\udfff"', b"3.0", b"-123.456e+7", b"0e999",
        b"0.0e-999", b"100000000000000000000000000000000000000",
    ]
    # confini chunk: stringhe/numeri/escape a cavallo di 512/1024/2048
    boundary = []
    for pad in (500, 510, 511, 512, 513, 1000, 1020, 1023, 1024,
                1025, 2040, 2048, 3000):
        boundary.append(b'["' + b"a" * pad + b'\\u00e0' + b"b" * 40 +
                        b'", ' + b"1" * 30 + b", true]")
        boundary.append(b'{"k' + b"x" * pad + b'": "' + b"y" * pad +
                        b'"}')
        boundary.append(b"[" + b",".join(b"%d" % i
                                         for i in range(pad // 2)) + b"]")
        boundary.append(b'"' + b" " * pad + b'"')
        boundary.append(b"[" + b" " * pad + b"1]")
    return valid, values, mut, curated, boundary


def python_json_oracle(cases, records, label):
    """Dove le semantiche coincidono: Python ok <=> NOD3 ok."""
    checked = skipped = 0
    for case, rec in zip(cases, records):
        # divergenze dichiarate: \b \f, \u di controlli/DEL,
        # NaN/Infinity, byte non-ASCII grezzi, profondita' > 64
        if (b"\\b" in case or b"\\f" in case or b"NaN" in case or
                b"Infinity" in case or b"\\u00" in case.lower() or
                b"\\ud" in case.lower() or
                case.count(b"[") + case.count(b"{") > 64 or
                any(x >= 127 or (x < 32 and x not in (9, 10, 13))
                    for x in case)):
            skipped += 1
            continue
        try:
            pyjson.loads(case.decode("ascii"),
                         parse_constant=_reject_constant)
            py_ok = True
        except Exception:
            py_ok = False
        nod_ok = rec[0] == b"OK"
        # overflow numerico: Python da' inf, NOD3 invalid_json
        if py_ok and not nod_ok and b"e" in case.lower():
            skipped += 1
            continue
        checked += 1
        check(py_ok == nod_ok, f"oracle json {label}",
              f"case={case[:100]!r} python_ok={py_ok} nod3={rec}")
    print(f"oracle json {label}: {checked} confrontati, "
          f"{skipped} saltati (divergenze dichiarate)")


def _reject_constant(x):
    raise ValueError(x)


def values_equal(a, b):
    if isinstance(a, bool) or isinstance(b, bool):
        return a is b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        if a == b:
            return True
        return math.isclose(a, b, rel_tol=1e-12, abs_tol=1e-12)
    if type(a) is not type(b):
        return False
    if isinstance(a, list):
        return len(a) == len(b) and all(
            values_equal(x, y) for x, y in zip(a, b))
    if isinstance(a, dict):
        return a.keys() == b.keys() and all(
            values_equal(a[k], b[k]) for k in a)
    return a == b


# ---------- corpus CSV ----------

def spec_to_csv(rows):
    out = []
    for row in rows:
        cells = []
        for cell in row:
            if any(ch in cell for ch in ',"\r\n'):
                cells.append('"' + cell.replace('"', '""') + '"')
            else:
                cells.append(cell)
        out.append(",".join(cells))
    return "\n".join(out)


def csv_corpus(rng):
    valid, rows_list = [], []
    alphabet = "abcXYZ 019àèé.-_"
    for _ in range(250):
        rows = []
        for _ in range(rng.randrange(0, 6)):
            row = []
            for _ in range(rng.randrange(1, 5)):
                cell = "".join(rng.choice(alphabet)
                               for _ in range(rng.randrange(0, 15)))
                if rng.random() < 0.25:
                    cell += rng.choice([",", '"', "\n", "\r\n", 'a"b',
                                        ",\n", " "])
                row.append(cell)
            rows.append(row)
        # ambiguita' dichiarata to_csv/parse_csv: una riga vuota
        # finale ([""]) non sopravvive al round-trip testuale
        if rows and rows[-1] == [""]:
            rows[-1] = ["x"]
        rows_list.append(rows)
        valid.append(spec_to_csv(rows).encode())
    alphabet_b = b'ab,"\r\n 019\x01\x7f\xc3\xa0'
    mut = []
    for base in valid[:150]:
        for _ in range(3):
            b = bytearray(base)
            for _ in range(rng.randrange(1, 4)):
                if not b:
                    break
                op = rng.randrange(3)
                i = rng.randrange(len(b))
                if op == 0:
                    b[i] = rng.choice(alphabet_b)
                elif op == 1:
                    b.insert(i, rng.choice(alphabet_b))
                else:
                    del b[i]
            mut.append(bytes(b))
    curated = [
        b"", b"\n", b"\r", b"\r\n", b"a", b"a\n", b"a\r\n", b"a\r",
        b"a\n\n", b"a\r\rb", b",", b"a,", b",a", b",\n", b"a,,b",
        b'"a"', b'""', b'""""', b'"a""b"', b'"a', b'"a"x', b'"a" ',
        b'a"b', b' "a"', b'"a,b"', b'"a\nb"', b'"a\r\nb"', b"a,b\r\nc,d",
        b"a,b\rc,d", b" a , b ", b'"a",', b'"a"\n"b"', b"\n\n\n",
        b"a\nb\n", b'"\n"', b'"\r"', b'"""a"""', b'"a"""', b'""""a',
        b"a\x01b,c", b"a\x7fb", b"\xc3\xa0,\xe2\x82\xac",
    ]
    boundary = []
    for pad in (500, 511, 512, 513, 1020, 1023, 1024, 1025, 2048):
        boundary.append(b"a" * pad + b",b\n" + b"c" * pad + b",d")
        boundary.append(b'"' + b"a" * pad + b'""' + b"b" * 30 +
                        b'",x')
        boundary.append(b"a" * pad + b"\r\nb,c")
        boundary.append(b"a" * pad + b"\rb,c")
        boundary.append(b",".join(b"f%d" % i for i in range(pad // 2)))
        boundary.append(b'"' + b"a\n" * (pad // 2) + b'"')
    return valid, rows_list, mut, curated, boundary


def decode_csv_payload(payload: bytes):
    pos = 0

    def read_int():
        nonlocal pos
        semi = payload.index(b";", pos)
        v = int(payload[pos:semi])
        pos = semi + 1
        return v

    rows = []
    for _ in range(read_int()):
        row = []
        for _ in range(read_int()):
            colon = payload.index(b":", pos)
            ln = int(payload[pos:colon])
            start = colon + 1
            row.append(payload[start:start + ln])
            pos = start + ln
        rows.append(row)
    return rows


def python_csv_oracle(valid, rows_list, records):
    checked = 0
    for case, rows, rec in zip(valid, rows_list, records):
        check(rec[0] == b"OK", "csv valid ok", f"{case[:80]!r} {rec}")
        got = [[c.decode() for c in row]
               for row in decode_csv_payload(rec[1])]
        check(got == rows, "csv roundtrip righe",
              f"{case[:80]!r} got={got} want={rows}")
        check(rec[2].decode() == spec_to_csv(rows), "to_csv spec",
              f"{case[:80]!r}")
        # oracle csv module: solo casi senza righe vuote (Python da'
        # [] per riga vuota, spec NOD3 [""]) e senza \r isolati
        if rows and all(r != [""] for r in rows) and b"\r" not in case:
            py_rows = list(pycsv.reader(io.StringIO(case.decode(),
                                                     newline="")))
            check(py_rows == rows, "oracle csv module",
                  f"{case[:80]!r} py={py_rows} want={rows}")
            checked += 1
    print(f"oracle csv: {len(valid)} validi, {checked} anche vs "
          f"csv module")


# ---------- bench ----------

def bench_one(exe, mode, rel_path, reps=5):
    best = None
    out = ""
    for _ in range(reps):
        r = subprocess.run([exe, mode, rel_path], cwd=ROOT,
                           capture_output=True, text=True)
        out = r.stdout.strip()
        ms = {}
        toks = out.replace("=", " ").split()
        for i, t in enumerate(toks[:-1]):
            if t in ("ms", "parse_ms", "tojson_ms", "tocsv_ms"):
                ms[t] = int(toks[i + 1])
        if best is None or sum(ms.values()) < sum(best.values()):
            best = ms
    return best, out


def run_bench(new_exe, old_exe):
    print("\n== bench (min di 5, ms interni al processo) ==")
    datasets = [
        ("roundtrip_json", "bench/maturita/dati/medio_ordini.json"),
        ("roundtrip_json", "bench/maturita/lavoro/stato_grande.json"),
        ("roundtrip_csv", "bench/maturita/dati/medio_prodotti.csv"),
        ("roundtrip_csv", "bench/maturita/dati/grande_prodotti.csv"),
    ]
    for mode, rel in datasets:
        size = os.path.getsize(os.path.join(ROOT, rel))
        new_ms, out = bench_one(new_exe, mode, rel)
        print(f"NUOVO {mode} {rel} ({size} B): {new_ms}  [{out}]")
        # vecchio: solo medio + csv grande (json grande ~170 s di
        # solo parse; il to_json vecchio su 176 KB e' quadratico
        # per concatenazione e richiederebbe minuti: per il json
        # medio si misura il solo parse)
        if "stato_grande" not in rel:
            old_mode = "parse_json" if mode == "roundtrip_json" else mode
            old_ms, out = bench_one(old_exe, old_mode, rel, reps=1)
            print(f"VECCHIO {old_mode} {rel}: {old_ms}  [{out}]")
        # riferimento Python sullo stesso file
        data = open(os.path.join(ROOT, rel), "rb").read()
        best = None
        for _ in range(5):
            t = time.perf_counter()
            if mode == "roundtrip_json":
                v = pyjson.loads(data)
                pyjson.dumps(v, separators=(",", ":"),
                             ensure_ascii=False)
            else:
                rows = list(pycsv.reader(io.StringIO(
                    data.decode(), newline="")))
                buf = io.StringIO()
                pycsv.writer(buf, lineterminator="\n").writerows(rows)
            dt = (time.perf_counter() - t) * 1000
            best = dt if best is None else min(best, dt)
        print(f"PYTHON {mode} {rel}: {best:.1f} ms (parse+write)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bench", action="store_true")
    ap.add_argument("--gestionale", action="store_true")
    ap.add_argument("--old-dir", default=OLD_DIR_DEFAULT)
    ap.add_argument("--keep", action="store_true")
    args = ap.parse_args()
    rng = random.Random(20261212)
    os.makedirs(TMP, exist_ok=True)
    try:
        new_exe = build_driver("b1_driver_new", DRIVER)
        old_exe = build_driver("b1_driver_old", DRIVER,
                               old_dir=args.old_dir)

        valid, values, mut, curated, boundary = json_corpus(rng)
        cases, recs = differential(new_exe, old_exe, "json",
                                   valid, "json validi")
        for v, rec in zip(values, recs):
            check(rec[0] == b"OK", "json valido ok", f"{v!r:.80} {rec}")
            if rec[0] == b"OK":
                got = pyjson.loads(rec[1].decode())
                check(values_equal(got, v), "json valore vs Python",
                      f"want={v!r:.120} got={got!r:.120}")
        cases, recs = differential(new_exe, old_exe, "json",
                                   mut, "json mutazioni")
        python_json_oracle(cases, recs, "mutazioni")
        cases, recs = differential(new_exe, old_exe, "json",
                                   curated, "json curati")
        python_json_oracle(cases, recs, "curati")
        differential(new_exe, old_exe, "json", boundary,
                     "json confini chunk")

        # to_json di stringhe grezze (escape / unsupported_byte)
        raw_strs = [b"", b"abc", b'a"b\\c\td\ne\rf', b"\x01\x02",
                    b"\x7f", b"\xc3\xa0\xe2\x82\xac", b"\xc0\xff",
                    b" " * 3000, b"a" * 5000 + b'"' + b"b" * 3000,
                    bytes(range(1, 128))]
        differential(new_exe, old_exe, "tojson_str", raw_strs,
                     "to_json stringhe grezze")

        valid, rows_list, mut, curated, boundary = csv_corpus(rng)
        cases, recs = differential(new_exe, old_exe, "csv",
                                   valid, "csv validi")
        python_csv_oracle(valid, rows_list, recs)
        differential(new_exe, old_exe, "csv", mut, "csv mutazioni")
        differential(new_exe, old_exe, "csv", curated, "csv curati")
        differential(new_exe, old_exe, "csv", boundary,
                     "csv confini chunk")

        # regressione: casi parity std
        for case in ("std/parity_json_case.n3",
                     "std/parity_csv_case.n3"):
            r = subprocess.run([sys.executable, "tools/nod3.py", "run",
                                case], cwd=ROOT, capture_output=True,
                               text=True)
            check(r.returncode == 0, f"parity {case}",
                  r.stdout + r.stderr)
            print(f"parity {case}: exit {r.returncode}")

        if args.gestionale:
            r = subprocess.run([sys.executable, "tools/nod3.py",
                                "build",
                                "bench/maturita/gestionale.n3"],
                               cwd=ROOT, capture_output=True, text=True)
            check(r.returncode == 0, "gestionale build",
                  r.stdout + r.stderr)
            r = subprocess.run(["./build_general/gestionale",
                                "autotest"], cwd=ROOT,
                               capture_output=True, text=True)
            check(r.returncode == 0, "gestionale autotest",
                  r.stdout[-500:] + r.stderr)
            print("gestionale autotest:", r.stdout.strip()[-200:])

        if args.bench:
            bench_new = build_driver("b1_bench_new", BENCH_DRIVER)
            bench_old = build_driver("b1_bench_old", BENCH_DRIVER,
                                     old_dir=args.old_dir)
            run_bench(bench_new, bench_old)
    finally:
        if not args.keep:
            shutil.rmtree(TMP, ignore_errors=True)
    if FAILURES:
        print(f"\n{len(FAILURES)} FALLIMENTI")
        return 1
    print("\nTUTTO OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
