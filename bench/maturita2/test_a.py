#!/usr/bin/env python3
"""Blocco A maturita2: runtime error positions, stored-length strings,
hash maps. Differential tests vs a Python oracle + 25 runtime-error
probes (file:line) + benchmarks (same harness before/after).

Usage:
  python3 bench/maturita2/test_a.py           # correctness tests
  python3 bench/maturita2/test_a.py --bench   # JSON bench medians
Env: CC (default gcc) for both nod3c and generated C.
"""
from __future__ import annotations
import json, os, pathlib, random, resource, statistics, subprocess, sys, tempfile, time

ROOT = pathlib.Path(__file__).resolve().parents[2]
CC = os.environ.get("CC", "gcc")
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}


def build_compiler(d: pathlib.Path) -> pathlib.Path:
    exe = d / "nod3c"
    p = subprocess.run([CC, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-I" + str(ROOT / "include"), str(ROOT / "src/nod3c.c"),
                        "-lm", "-o", str(exe)], capture_output=True, text=True)
    assert p.returncode == 0, ("nod3c build", p.stderr)
    return exe


def compile_prog(nod3c, d, name, src):
    s = d / (name + ".n3"); c = d / (name + ".c"); exe = d / (name + ".exe")
    s.write_text(src, encoding="utf-8")
    p = subprocess.run([str(nod3c), "--general", str(s), str(c)],
                       capture_output=True, text=True, env=ENV)
    assert p.returncode == 0, (name, "nod3c", p.stdout, p.stderr)
    p = subprocess.run([CC, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-I" + str(ROOT / "include"), str(c), "-lm", "-ldl",
                        "-o", str(exe)], capture_output=True, text=True)
    assert p.returncode == 0, (name, "cc", p.stderr)
    return exe


def run(exe, args=(), cwd=None):
    return subprocess.run([str(exe), *args], capture_output=True, text=True,
                          env=ENV, cwd=cwd, timeout=120)


def timed(exe, args=(), reps=5):
    """Median wall seconds; CPU seconds of the last run appended to
    the output string is avoided -- CPU medians are recorded in the
    module-level CPU dict keyed by exe name, because the shared VM
    runs other blocks in parallel and wall time alone is not a fair
    before/after comparison."""
    ts, cpus, out = [], [], None
    for _ in range(reps):
        r0 = resource.getrusage(resource.RUSAGE_CHILDREN)
        t0 = time.perf_counter()
        p = run(exe, args)
        ts.append(time.perf_counter() - t0)
        r1 = resource.getrusage(resource.RUSAGE_CHILDREN)
        cpus.append((r1.ru_utime - r0.ru_utime) +
                    (r1.ru_stime - r0.ru_stime))
        assert p.returncode == 0, (exe, args, p.stdout, p.stderr)
        out = p.stdout.strip()
    CPU[pathlib.Path(exe).name] = statistics.median(cpus)
    return statistics.median(ts), out


CPU = {}


# ---------------------------------------------------------------- bench
LOOP = """
fn main() -> int {
    let a = args();
    let r = try_parse_int(a[0]);
    var n: int = r["value"];
    var totale: int = 0;
    var i: int = 1;
    while (i <= n) {
        totale = totale + i;
        i = i + 1;
    }
    print(totale);
    return 0;
}
"""
LOOP_NATIVE = """
fn main() -> int {
    let a = args();
    let r = try_parse_int(a[0]);
    var n: int = r["value"];
    var totale: int = 0;
    var i: int = 1;
    while (i <= n) {
        totale = totale + i + i;
        i = i + 1;
    }
    print(totale);
    return 0;
}
"""
FIB = """
fn fib(n: int) -> int {
    if (n <= 1) { return n; }
    return fib(n - 1) + fib(n - 2);
}
fn main() -> int {
    let a = args();
    let r = try_parse_int(a[0]);
    var n: int = r["value"];
    print(fib(n));
    return 0;
}
"""
PARSE_JSON = """
import json;
fn main() {
    let a = args();
    let letto = try_read_text(a[0]);
    let rr = try_parse_int(a[1]);
    var reps: int = rr["value"];
    var r: map = map();
    var i: int = 0;
    while (i < reps) {
        r = parse_json(letto["value"]);
        i = i + 1;
    }
    print(r["ok"], len(r["value"]));
    return 0;
}
"""
MAP_SCALE = """
fn main() {
    let a = args();
    let rk = try_parse_int(a[0]);
    var k: int = rk["value"];
    let rr = try_parse_int(a[1]);
    var reps: int = rr["value"];
    var chiavi: list = list();
    var i: int = 0;
    while (i < k) { push(chiavi, "chiave_" + str(i)); i = i + 1; }
    var t0 = monotonic();
    var m: map = map();
    var rep: int = 0;
    while (rep < reps) {
        m = map();
        i = 0;
        while (i < k) { m = set(m, chiavi[i], i); i = i + 1; }
        rep = rep + 1;
    }
    var t1 = monotonic();
    var somma: int = 0;
    rep = 0;
    while (rep < reps) {
        i = 0;
        while (i < k) { somma = somma + m[chiavi[i]]; i = i + 1; }
        rep = rep + 1;
    }
    var t2 = monotonic();
    rep = 0;
    while (rep < reps) {
        i = 0;
        while (i < k) { m = set(m, chiavi[i], i + 1); i = i + 1; }
        rep = rep + 1;
    }
    var t3 = monotonic();
    var assenti: int = 0;
    rep = 0;
    while (rep < reps) {
        i = 0;
        while (i < k) {
            if (has(m, "assente_" + str(i))) { assenti = assenti + 1; }
            i = i + 1;
        }
        rep = rep + 1;
    }
    var t4 = monotonic();
    print("insert", t1 - t0, "lookup", t2 - t1, "overwrite", t3 - t2,
          "missing_has", t4 - t3, "somma", somma, "len", len(m),
          "assenti", assenti, "mem", memory_used());
    return 0;
}
"""
LEN_SLICE = """
fn main() {
    let a = args();
    let rn = try_parse_int(a[0]);
    var reps: int = rn["value"];
    var parti: list = list();
    var i: int = 0;
    while (i < 5000) {
        push(parti, "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz0123456789ab");
        i = i + 1;
    }
    let s: str = join(parti, "");
    var t0 = monotonic();
    var somma: int = 0;
    i = 0;
    while (i < reps) { somma = somma + len(s); i = i + 1; }
    var t1 = monotonic();
    var pezzi: int = 0;
    i = 0;
    while (i < reps) { pezzi = pezzi + len(slice(s, 250000, 250010)); i = i + 1; }
    var t2 = monotonic();
    print("len_s", t1 - t0, "slice_s", t2 - t1, "somma", somma,
          "pezzi", pezzi, "slen", len(s));
    return 0;
}
"""
CHURN = """
fn main() {
    let a = args();
    let rn = try_parse_int(a[0]);
    var n: int = rn["value"];
    var i: int = 0;
    var ultimo: map = map();
    while (i < n) {
        var m: map = map();
        var j: int = 0;
        while (j < 20) {
            m = set(m, "k" + str(j), "valore_" + str(i) + "_" + str(j));
            j = j + 1;
        }
        ultimo = m;
        i = i + 1;
    }
    let liberati = gc();
    print("mem", memory_used(), "k19", ultimo["k19"], "len", len(ultimo));
    return 0;
}
"""


def make_big_json(path: pathlib.Path) -> int:
    rows = []
    i = 0
    size = 2
    while size < 1_490_000:
        row = {"id": f"C{i}", "nome": f"Cliente numero {i}",
               "citta": "Torino", "sconto": i % 30,
               "credito_max": 100000 + i, "attivo": i % 3 != 0,
               "note": "x" * 40}
        rows.append(row)
        size += len(json.dumps(row)) + 2
        i += 1
    text = json.dumps(rows)
    path.write_text(text)
    return len(text)


def bench():
    with tempfile.TemporaryDirectory(prefix="maturita2a_") as t:
        d = pathlib.Path(t)
        nod3c = build_compiler(d)
        out = {"cc": CC}
        loop = compile_prog(nod3c, d, "loop", LOOP)
        out["loop10m_s"], out["loop10m_out"] = timed(loop, ["10000000"], 7)
        ln = compile_prog(nod3c, d, "loop_native", LOOP_NATIVE)
        out["loop_native10m_s"], out["loop_native_out"] = timed(
            ln, ["10000000"], 7)
        fib = compile_prog(nod3c, d, "fib", FIB)
        out["fib25_s"], out["fib25_out"] = timed(fib, ["25"], 7)
        big = d / "big.json"
        out["json_bytes"] = make_big_json(big)
        pj = compile_prog(nod3c, d, "parse_json", PARSE_JSON)
        tot, out["parse_json_out"] = timed(pj, [str(big), "5"], 5)
        out["parse_json_s"] = tot / 5
        text = big.read_text()
        ts = []
        for _ in range(5):
            t0 = time.perf_counter(); json.loads(text)
            ts.append(time.perf_counter() - t0)
        out["python_json_s"] = statistics.median(ts)
        grande = ROOT / "bench/maturita/dati/grande_ordini.json"
        out["grande_ordini_bytes"] = grande.stat().st_size
        tot, out["parse_grande_out"] = timed(pj, [str(grande), "5"], 5)
        out["parse_grande_s"] = tot / 5
        ms = compile_prog(nod3c, d, "map_scale", MAP_SCALE)
        out["map"] = {}
        for k in (100, 1000, 10000):
            reps = max(2, 30000 // k)
            _, line = timed(ms, [str(k), str(reps)], 3)
            parts = line.split()
            kv = {parts[i]: parts[i + 1] for i in range(0, len(parts), 2)}
            ops = k * reps
            out["map"][str(k)] = {
                "reps": reps,
                **{f"{ph}_ns_op": float(kv[ph]) * 1e9 / ops
                   for ph in ("insert", "lookup", "overwrite",
                              "missing_has")},
                "somma": kv["somma"], "len": kv["len"],
                "mem": kv["mem"]}
        ls = compile_prog(nod3c, d, "len_slice", LEN_SLICE)
        _, line = timed(ls, ["2000"], 3)
        out["len_slice"] = line
        ch = compile_prog(nod3c, d, "churn", CHURN)
        out["churn20k_s"], out["churn_out"] = timed(ch, ["20000"], 3)
        out["cpu_s"] = CPU
        print(json.dumps(out, indent=1))


# ---------------------------------------------------------------- tests
# 25 runtime-error probes: (name, source, expected error line, needle)
# Line numbers count from 1 in each source string below.
ERROR_PROBES = [
    ("div_zero", "fn main() {\n    var x: int = 10;\n    print(x / (x - 10));\n    return 0;\n}\n", 3, "division by zero"),
    ("mod_zero", "fn main() {\n    var x: int = 10;\n    print(x % (x - 10));\n    return 0;\n}\n", 3, "modulo by zero"),
    ("index_oob", "fn main() {\n    let a: list = list(1, 2);\n    var i: int = 5;\n    print(a[i]);\n    return 0;\n}\n", 4, "list index out of bounds"),
    ("index_neg", "fn main() {\n    let a: list = list(1, 2);\n    var i: int = 0 - 1;\n    print(a[i]);\n    return 0;\n}\n", 4, "invalid index"),
    ("map_key_num", "fn main() {\n    var m: map = map();\n    print(m[3]);\n    return 0;\n}\n", 3, "expected a string"),
    ("record_field", "type P { nome: str; eta: int; }\nfn main() {\n    let xs: list = list(P(\"a\", 3));\n    var p: any = xs[0];\n    print(p.cognome);\n    return 0;\n}\n", 5, "unknown record field"),
    ("read_missing", "fn main() {\n    print(read_text(\"non_esiste_xyz.txt\"));\n    return 0;\n}\n", 2, "cannot open file"),
    ("sqrt_neg", "fn main() {\n    var x: num = 0 - 1;\n    print(sqrt(x));\n    return 0;\n}\n", 3, "sqrt negative"),
    ("for_string", "fn main() {\n    for c in \"ab\" {\n        print(c);\n    }\n    return 0;\n}\n", 2, "indexing requires list or map"),
    ("push_num", "fn main() {\n    var x: any = 3;\n    push(x, 1);\n    return 0;\n}\n", 3, "push requires list"),
    ("assert_msg", "fn main() {\n    assert(false, \"boom atteso\");\n    return 0;\n}\n", 2, "boom atteso"),
    ("range_inv", "fn main() {\n    print(range(5, 2));\n    return 0;\n}\n", 2, "range bounds error"),
    ("slice_oob", "fn main() {\n    print(slice(\"abc\", 0, 9));\n    return 0;\n}\n", 2, "slice bounds error"),
    ("join_num", "fn main() {\n    print(join(list(1, 2), \",\"));\n    return 0;\n}\n", 2, "join requires a list of strings"),
    ("pow_over", "fn main() {\n    print(pow(10, 400));\n    return 0;\n}\n", 2, "pow overflow"),
    ("len_num", "fn main() {\n    var x: any = 3;\n    print(len(x));\n    return 0;\n}\n", 3, "len requires"),
    ("str_plus_num", "fn main() {\n    var s: any = \"n=\";\n    var n: any = 3;\n    print(s + n);\n    return 0;\n}\n", 4, "expected a number"),
    ("nested", "fn inner() -> int {\n    var x: int = 0;\n    return 10 / x;\n}\nfn middle() -> int {\n    return inner();\n}\nfn main() {\n    print(middle());\n    return 0;\n}\n", 3, "division by zero"),
    ("recursion", "fn f(n: int) -> int {\n    if (n > 1000000) { return n; }\n    return f(n + 1);\n}\nfn main() {\n    print(f(0));\n    return 0;\n}\n", 3, "recursion depth exceeded"),
    ("main_return_str", "fn main() {\n    return \"ciao\";\n}\n", 2, "main must return"),
    ("int_bound", "fn main() -> int {\n    let b: int = 9007199254740991;\n    var x: int = b + 1;\n    print(x);\n    return 0;\n}\n", 3, "type mismatch: expected int"),
    ("while_cond_div", "fn main() {\n    var n: int = 3;\n    while (10 / (n - 3) > 0) {\n        n = n - 1;\n    }\n    return 0;\n}\n", 3, "division by zero"),
    ("call_non_fn", "fn main() {\n    var f: any = 3;\n    print(f(1));\n    return 0;\n}\n", 3, "expected fn"),
    ("type_mismatch_param", "fn g(x: int) -> int {\n    return x;\n}\nfn main() {\n    var s: any = \"a\";\n    print(g(s));\n    return 0;\n}\n", 6, "type mismatch"),
    ("missing_return", "fn g() -> int {\n    var x: int = 0;\n    if (x > 0) { return x; }\n}\nfn main() {\n    print(g());\n    return 0;\n}\n", 3, "missing return"),
]


def test_error_probes(nod3c, d):
    ok = 0
    for name, src, line, needle in ERROR_PROBES:
        exe = compile_prog(nod3c, d, "err_" + name, src)
        p = run(exe, cwd=d)
        want = f"err_{name}.n3:{line}"
        assert p.returncode == 2, (name, p.returncode, p.stdout, p.stderr)
        assert needle in p.stderr, (name, needle, p.stderr)
        assert want in p.stderr, (name, "want", want, "got", p.stderr)
        ok += 1
    # nested trace: every frame carries its own file:line
    exe = compile_prog(nod3c, d, "err_trace", ERROR_PROBES[17][1])
    p = run(exe, cwd=d)
    for frag in ("inner()", "err_trace.n3:3", "middle()", "err_trace.n3:6",
                 "main()", "err_trace.n3:9"):
        assert frag in p.stderr, ("trace", frag, p.stderr)
    # imported module error points into the module file
    (d / "modulo_err.n3").write_text(
        "fn esplodi() -> int {\n    var x: int = 0;\n    return 1 / x;\n}\n")
    exe = compile_prog(nod3c, d, "err_import",
                       "import \"modulo_err.n3\";\nfn main() {\n"
                       "    print(esplodi());\n    return 0;\n}\n")
    p = run(exe, cwd=d)
    assert p.returncode == 2 and "modulo_err.n3:3" in p.stderr \
        and "err_import.n3:3" in p.stderr, ("import", p.stderr)
    print(f"error probes {ok}/{len(ERROR_PROBES)} + trace + import OK")


MAP_DIFF = """
fn main() {
    var m: map = map();
    var stato: int = 123456789;
    var i: int = 0;
    while (i < 3000) {
        stato = (stato * 65539 + 12345) % 2147483648;
        var k: int = stato % 400;
        var chiave: str = "k" + str(k);
        var op: int = stato % 4;
        if (op == 0) {
            m = set(m, chiave, i);
        } else if (op == 1) {
            print("get", chiave, m[chiave]);
        } else if (op == 2) {
            print("has", chiave, has(m, chiave));
        } else {
            m = set(m, chiave, i * 2);
            print("setget", chiave, m[chiave], len(m));
        }
        i = i + 1;
    }
    print("keys", join(keys(m), ","));
    print("len", len(m));
    return 0;
}
"""


def map_oracle():
    m = {}
    stato = 123456789
    out = []
    for i in range(3000):
        stato = (stato * 65539 + 12345) % 2147483648
        chiave = f"k{stato % 400}"
        op = stato % 4
        if op == 0:
            m[chiave] = i
        elif op == 1:
            v = m.get(chiave)
            out.append(f"get {chiave} {'nil' if v is None else v}")
        elif op == 2:
            out.append(f"has {chiave} {'true' if chiave in m else 'false'}")
        else:
            m[chiave] = i * 2
            out.append(f"setget {chiave} {m[chiave]} {len(m)}")
    out.append("keys " + ",".join(m.keys()))
    out.append(f"len {len(m)}")
    return "\n".join(out) + "\n"


STR_DIFF = """
fn main() {
    var stato: int = 987654321;
    var i: int = 0;
    while (i < 500) {
        stato = (stato * 65539 + 12345) % 2147483648;
        var n: int = stato % 60;
        var parti: list = list();
        var j: int = 0;
        while (j < n) {
            stato = (stato * 65539 + 12345) % 2147483648;
            push(parti, slice("abcXYZ019 _", stato % 11, stato % 11 + 1));
            j = j + 1;
        }
        var s: str = join(parti, "");
        var a: int = stato % 30;
        var b: int = a + stato % 30;
        if (b > len(s)) { b = len(s); }
        if (a > b) { a = b; }
        print(len(s), slice(s, a, b), lower(s), s + "!", s == s,
              contains(s, "X"), s < s + "a");
        i = i + 1;
    }
    let u: str = "città";
    print(len(u), u);
    return 0;
}
"""


def str_oracle():
    # NOTE: the \\u escape above is not NOD3 syntax; replaced below.
    raise AssertionError("unused")


def test_differential(nod3c, d):
    exe = compile_prog(nod3c, d, "map_diff", MAP_DIFF)
    p = run(exe)
    assert p.returncode == 0, p.stderr
    assert p.stdout == map_oracle(), "map differential vs Python oracle"
    # string differential: oracle recomputed in Python with same LCG
    src = STR_DIFF
    exe = compile_prog(nod3c, d, "str_diff", src)
    p = run(exe)
    assert p.returncode == 0, p.stderr
    stato = 987654321
    out = []
    alpha = "abcXYZ019 _"
    for _ in range(500):
        stato = (stato * 65539 + 12345) % 2147483648
        n = stato % 60
        parti = []
        for _ in range(n):
            stato = (stato * 65539 + 12345) % 2147483648
            parti.append(alpha[stato % 11])
        s = "".join(parti)
        a = stato % 30
        b = a + stato % 30
        if b > len(s):
            b = len(s)
        if a > b:
            a = b
        out.append(f"{len(s)} {s[a:b]} {s.lower()} {s}! true "
                   f"{'true' if 'X' in s else 'false'} true")
    out.append(f"{len('città'.encode())} città")
    assert p.stdout == "\n".join(out) + "\n", "string differential"
    # insertion order + overwrite position + missing key, large map
    src = """
fn main() {
    var m: map = map();
    var i: int = 0;
    while (i < 5000) { m = set(m, "k" + str(i), i); i = i + 1; }
    m = set(m, "k10", 999);
    m = set(m, "nuova", 1);
    let ks: list = keys(m);
    print(len(m), ks[0], ks[10], ks[4999], ks[5000], m["k10"],
          m["assente"], has(m, "k4999"), has(m, "assente"));
    let liberati = gc();
    print(len(m), m["k4999"], ks[10]);
    return 0;
}
"""
    exe = compile_prog(nod3c, d, "map_order", src)
    p = run(exe)
    assert p.stdout == "5001 k0 k10 k4999 nuova 999 nil true false\n" \
                       "5001 4999 k10\n", p.stdout + p.stderr
    # JSON roundtrip-ish differential on generated structure
    rnd = random.Random(42)
    data = [{"id": i, "nome": f"n{i}", "valori": [rnd.random() for _ in range(3)],
             "attivo": i % 2 == 0, "extra": None} for i in range(200)]
    (d / "diff.json").write_text(json.dumps(data))
    exe = compile_prog(nod3c, d, "json_diff", """
import json;
fn main() {
    let a = args();
    let letto = try_read_text(a[0]);
    let r = parse_json(letto["value"]);
    let v: list = r["value"];
    var somma: int = 0;
    var i: int = 0;
    while (i < len(v)) {
        somma = somma + v[i]["id"];
        if (v[i]["attivo"]) { somma = somma + 1; }
        i = i + 1;
    }
    print(r["ok"], len(v), somma, v[199]["nome"], v[0]["extra"]);
    return 0;
}
""")
    p = run(exe, [str(d / "diff.json")])
    somma = sum(x["id"] + (1 if x["attivo"] else 0) for x in data)
    assert p.stdout == f"true 200 {somma} n199 nil\n", p.stdout + p.stderr
    print("differential map/str/json vs Python oracle OK")


def main():
    if "--bench" in sys.argv:
        bench()
        return
    with tempfile.TemporaryDirectory(prefix="maturita2a_") as t:
        d = pathlib.Path(t)
        nod3c = build_compiler(d)
        test_error_probes(nod3c, d)
        test_differential(nod3c, d)
    print("test_a OK")


if __name__ == "__main__":
    main()
