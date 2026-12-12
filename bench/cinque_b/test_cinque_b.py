#!/usr/bin/env python3
"""Cinque-b gate: native JSON parser (internal __json_parse)
behind std parse_json, General + PE64 IR79 parity.

Evidence:
 1. Differential vs the former interpreted std parser (backup
    copy, renamed) on a broad corpus + seeded mutations:
    byte-identical canonical output (ok/error + to_json).
 2. Differential vs Python json.loads on the aligned subset;
    declared divergences asserted explicitly (\\b/\\f, \\u
    controls, lone surrogates, NaN/Infinity, overflow, depth).
 3. PE64 IR79 in the Unicorn dirty-stack emulator vs General:
    byte-identical stdout/exit on corpus, a generated document
    read from file, depth/dup/unicode/numbers, list cap.
 4. Hostile fuzz: seeded mutations through NOD3, raw-byte fuzz
    through a C harness on the General runtime (ASan/UBSan),
    deep nesting, huge exponents, duplicate keys, limits
    (list/map caps, agent memory budget): defined errors,
    never crash/hang.
Run: PYTHONNOUSERSITE=0 python3 bench/cinque_b/test_cinque_b.py
"""
import importlib.util, json, os, pathlib, random, re, struct
import subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
BACKUP = ROOT.parent / "backup-cinque-b"
PASS = 0


def ok(cond, label, extra=""):
    global PASS
    assert cond, f"{label}: {extra}"
    PASS += 1
    print(f"PASS {label}", flush=True)


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True,
                          timeout=kw.pop("timeout", 300), **kw)


# ---------------------------------------------------------------- corpus
VALID = [
    "null", "true", "false", "0", "-0", "1", "-1", "42", "3.14",
    "-2.5e-3", "1e10", "1E+10", "1e-10", "0.1", "0.30000000000000004",
    "123456789", "9007199254740991", "1.7976931348623157e308",
    "2.2250738585072014e-308", "5e-324", "4e-324", "1e-323",
    "0e999", "0.0e-999", "-0.000", "100000000000000000000",
    "123456789012345678901234567890", "0.1234567890123456789012345",
    "1e308", "9e307", "1.5e300", "123.456e7",
    '""', '"a"', '"hello world"', '"\\""', '"\\\\"', '"\\/"',
    '"\\n\\r\\t"', '"\\u0061\\u00e0\\u20ac"', '"\\ud83d\\ude00"',
    '"\\uD83D\\uDE00"', '"caf\\u00e9"', '"\\u0009\\u000a\\u000d"',
    '"\\u007e\\u0020"', '"àèé😀"', '"\\ud800\\udc00"',
    '"\\udbff\\udfff"', '"tab\\there"',
    "[]", "{}", "[1,2,3]", '{"a":1}', '{"a":1,"b":[true,null]}',
    "[[[[1]]]]", '{"x":{"y":{"z":[]}}}', "[ ]", "{ }",
    '  [ 1 , 2 ]  ', "\t\r\n42 \n", '{"a":1,"a":2}',
    '{"a":1,"b":9,"a":2}', '[{"id":1},{"id":2}]',
    '{"": "empty key"}', '{"\\u0061": 1, "a": 2}',
    "[0.5, -0.5, 5e-1]", '{"deep":' + "[" * 60 + "1" + "]" * 60 + "}",
    "[" * 64 + "1" + "]" * 64, "[" * 65 + "]" * 65,
    '{"a":' * 30 + "1" + "}" * 30,
    "[" + ",".join(str(i) for i in range(200)) + "]",
    "{" + ",".join(f'"k{i}":{i}' for i in range(100)) + "}",
    '"' + "x" * 5000 + '"', '"' + "\\u00e0" * 500 + '"',
]
INVALID = [  # (text, expected error)
    ("", "invalid_json"), (" ", "invalid_json"),
    ("nul", "invalid_json"), ("nullx", "invalid_json"),
    ("truex", "invalid_json"), ("True", "invalid_json"),
    ("NaN", "invalid_json"), ("Infinity", "invalid_json"),
    ("-Infinity", "invalid_json"), ("+1", "invalid_json"),
    ("01", "invalid_json"), ("00", "invalid_json"),
    ("-01", "invalid_json"), ("1.", "invalid_json"),
    (".5", "invalid_json"), ("1e", "invalid_json"),
    ("1e+", "invalid_json"), ("1e-", "invalid_json"),
    ("-", "invalid_json"), ("--1", "invalid_json"),
    ("1e999", "invalid_json"), ("2e308", "invalid_json"),
    ("1.8e308", "invalid_json"), ("9e308", "invalid_json"),
    ("[1,]", "invalid_json"), ("[,1]", "invalid_json"),
    ("[1 2]", "invalid_json"), ("[1,2", "invalid_json"),
    ("[1,2]]", "invalid_json"), ("{,}", "invalid_json"),
    ('{"a"}', "invalid_json"), ('{"a":}', "invalid_json"),
    ('{"a":1,}', "invalid_json"), ("{a:1}", "invalid_json"),
    ("{'a':1}", "invalid_json"), ('{"a":1 "b":2}', "invalid_json"),
    ('{"a"::1}', "invalid_json"), ('{"a":1]', "invalid_json"),
    ("[}", "invalid_json"), ("]", "invalid_json"),
    ("}", "invalid_json"), (",", "invalid_json"),
    (":", "invalid_json"), ('"unterminated', "invalid_json"),
    ('"bad\\x"', "invalid_json"), ('"bad\\u12"', "invalid_json"),
    ('"bad\\u12xz"', "invalid_json"), ('"\\ud800"', "invalid_json"),
    ('"\\udc00"', "invalid_json"), ('"\\ud800\\u0041"', "invalid_json"),
    ('"\\ud800x"', "invalid_json"), ('"\\ud800\\n"', "invalid_json"),
    ('"\\udfff\\ud800"', "invalid_json"),
    ('"\\b"', "unsupported_byte"), ('"\\f"', "unsupported_byte"),
    ('"\\u0000"', "unsupported_byte"),
    ('"\\u0008"', "unsupported_byte"),
    ('"\\u000b"', "unsupported_byte"),
    ('"\\u000c"', "unsupported_byte"),
    ('"\\u001f"', "unsupported_byte"),
    ('"\\u007f"', "unsupported_byte"),
    ("[" * 65 + "1" + "]" * 65, "too_deep"),
    ("[" * 66 + "]" * 66, "too_deep"),
    ("[" * 200 + "]" * 200, "too_deep"),
    ('{"a":' * 65 + "1" + "}" * 65, "too_deep"),
    ("[1,2] trailing", "invalid_json"),
    ("1 2", "invalid_json"), ("true false", "invalid_json"),
    ('"a" "b"', "invalid_json"), ("\x0b1", "invalid_json"),
    ("\x0c1", "invalid_json"), ("[1,\x0b2]", "invalid_json"),
    ('"raw\x01control"', "invalid_json"),
    ('"raw\ttab"', "invalid_json"),
    ("[1e999999999999999999]", "invalid_json"),
    ("1e-999999999999999999", None),  # underflow -> 0, valid
]
VALID += [t for t, e in INVALID if e is None]
INVALID = [(t, e) for t, e in INVALID if e is not None]
CORPUS = VALID + [t for t, _ in INVALID]


def nod3_literal(s: str) -> str:
    out = []
    for ch in s:
        if ch == '"':
            out.append('\\"')
        elif ch == "\\":
            out.append("\\\\")
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        elif ord(ch) < 32 or ord(ch) == 127:
            # No literal form for other controls: build via byte
            # table trick is impossible (unsupported byte); such
            # cases are covered by the C harness instead.
            raise ValueError(repr(s))
        else:
            out.append(ch)
    body = "".join(out)
    # Split long literals (compiler string limit) by concatenation
    # on escape-safe boundaries.
    chunks, cur = [], ""
    i = 0
    while i < len(body):
        step = 2 if body[i] == "\\" else 1
        if len(cur) + step > 200:
            chunks.append(cur); cur = ""
        cur += body[i:i + step]; i += step
    chunks.append(cur)
    return " + ".join('"' + c + '"' for c in chunks)


def build_general(tmp, prog_src, name="prog", cc="gcc", extra=()):
    prog = tmp / f"{name}.n3"
    prog.write_text(prog_src)
    env = dict(os.environ, NOD3_HOME=str(ROOT))
    r = run([str(ROOT / "build_general/nod3c"), "--general",
             str(prog), str(tmp / f"{name}.c")], env=env)
    assert r.returncode == 0, r.stdout + r.stderr
    r = run([cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
             "-I" + str(ROOT / "include"), str(tmp / f"{name}.c"),
             "-lm", "-ldl", "-o", str(tmp / name), *extra])
    assert r.returncode == 0, r.stdout + r.stderr
    return tmp / name


def corpus_program(cases, old=False):
    lines = ['import "std/json.n3";']
    if old:
        lines.append('import "oldjson.n3";')
    lines.append("""
fn show_new(s: str) -> nil {
    let r: map = parse_json(s);
    if (r["ok"]) { print("OK", to_json(r["value"])["value"]); }
    else { print("ERR", r["error"]); }
    return nil;
}""")
    if old:
        lines.append("""
fn show_old(s: str) -> nil {
    let r: map = parse_json_old(s);
    if (r["ok"]) { print("OK", to_json_old(r["value"])["value"]); }
    else { print("ERR", r["error"]); }
    return nil;
}""")
    lines.append("fn main() -> int {")
    for s in cases:
        try:
            lit = nod3_literal(s)
        except ValueError:
            continue
        lines.append(f"    show_new({lit});")
        if old:
            lines.append(f"    show_old({lit});")
    lines.append("    return 0;\n}")
    return "\n".join(lines)


def oldjson_source():
    src = (BACKUP / "std/json.n3").read_text()
    src = src.replace('import "bytes.n3";', 'import "std/bytes.n3";')
    for name in ["parse_json", "to_json", "read_json_file",
                 "write_json_atomic"]:
        src = re.sub(rf"\b{name}\b", name + "_old", src)
    src = re.sub(r"\bjson_", "oldjson_", src)
    return src


def main():
    assert BACKUP.exists(), "backup-cinque-b missing"
    rng = random.Random(20261212)
    with tempfile.TemporaryDirectory(prefix="cinque_b_") as td:
        tmp = pathlib.Path(td)
        # Build compiler from current tree.
        r = run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                 "-Werror", "-I" + str(ROOT / "include"),
                 str(ROOT / "src/nod3c.c"), "-lm", "-ldl",
                 "-o", str(ROOT / "build_general/nod3c")])
        assert r.returncode == 0, r.stderr

        # 1. Differential vs former std parser, corpus + mutations.
        (tmp / "oldjson.n3").write_text(oldjson_source())
        mutations = []
        seeds = [s for s in VALID if len(s) < 200]
        alphabet = '{}[],:"0123456789.eE+-truefalsn\\ \t'
        for _ in range(400):
            s = list(rng.choice(seeds))
            for _ in range(rng.randint(1, 3)):
                op = rng.randrange(3)
                if not s:
                    break
                i = rng.randrange(len(s))
                if op == 0:
                    s[i] = rng.choice(alphabet)
                elif op == 1:
                    s.insert(i, rng.choice(alphabet))
                else:
                    del s[i]
            mutations.append("".join(s))
        cases = CORPUS + mutations
        prog = build_general(tmp, corpus_program(cases, old=True),
                             "diff")
        r = run([str(prog)])
        assert r.returncode == 0, r.stdout[-2000:] + r.stderr
        lines = r.stdout.splitlines()
        n_cases = sum(1 for s in cases
                      if not any(ord(c) < 32 and c not in "\t\n\r"
                                 or ord(c) == 127 for c in s))
        assert len(lines) == 2 * n_cases, (len(lines), n_cases)
        bad = [(cases[i], lines[2 * i], lines[2 * i + 1])
               for i in range(n_cases)
               if lines[2 * i] != lines[2 * i + 1]]
        ok(not bad, f"differential_vs_old_std {n_cases} cases",
           repr(bad[:5]))

        # Expected errors for the invalid corpus (new parser).
        prog = build_general(tmp, corpus_program(
            [t for t, _ in INVALID]), "invalid")
        r = run([str(prog)])
        got = r.stdout.splitlines()
        exp = []
        for t, e in INVALID:
            if any(ord(c) < 32 and c not in "\t\n\r" or ord(c) == 127
                   for c in t):
                continue
            exp.append(f"ERR {e}")
        ok(got == exp, "invalid_corpus_error_codes",
           repr([(g, e) for g, e in zip(got, exp) if g != e][:5]))

        # 2. Python differential on the aligned subset.
        # Compare through one NOD3 run over VALID.
        prog = build_general(tmp, corpus_program(VALID), "valid")
        r = run([str(prog)])
        nod3_lines = r.stdout.splitlines()
        # Declared numeric divergences from Python (identical in
        # the former std parser): repeated x10 scaling rounds the
        # max double 1 ulp low, and -0 normalizes to +0.
        numeric_div = {"1.7976931348623157e308", "-0.000", "-0"}
        mism = []
        for s, line in zip(VALID, nod3_lines):
            if s in numeric_div:
                continue
            v = json.loads(s)
            def canon(x):
                if x is None:
                    return "null"
                if x is True:
                    return "true"
                if x is False:
                    return "false"
                if isinstance(x, (int, float)):
                    return format(float(x), ".15g")
                if isinstance(x, str):
                    return json.dumps(x, ensure_ascii=False)
                if isinstance(x, list):
                    return "[" + ",".join(canon(i) for i in x) + "]"
                return "{" + ",".join(
                    json.dumps(k, ensure_ascii=False) + ":" + canon(val)
                    for k, val in x.items()) + "}"
            if line != "OK " + canon(v):
                mism.append((s, line, canon(v)))
        ok(not mism, f"python_differential {len(VALID)} valid",
           repr(mism[:5]))
        # Declared divergences: Python accepts, NOD3 rejects.
        for s in ['"\\b"', '"\\u0000"', '"\\ud800"', "NaN",
                  "Infinity", "1e999", "[" * 100 + "1" + "]" * 100]:
            json.loads(s)  # must not raise
        ok(True, "python_divergences_declared")

        # 3. PE64 emulator parity.
        spec = importlib.util.spec_from_file_location(
            "peagent",
            ROOT / "tests/superare2_pe64_agent_integration.py")
        pe = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(pe)
        unified = pe.build_unified(tmp)

        def pe_compare(label, src, files=None, args=None):
            files = files or {}
            case = tmp / label
            case.mkdir(exist_ok=True)
            prog_n3 = case / "prog.n3"
            prog_n3.write_text(src)
            gen_bin = build_general(case, src, "gen")
            for name, content in files.items():
                (case / name).write_bytes(content)
            gen = run([str(gen_bin), *(args or [])], cwd=case)
            exe = case / "prog.exe"
            emit = run([str(unified),
                        "--ir79-native-auto-gc-aslr-unwind",
                        str(prog_n3), str(exe)],
                       env=dict(os.environ, NOD3_HOME=str(ROOT)))
            assert emit.returncode == 0, emit.stderr
            emu = pe.Emu(exe, files, {}, {}, args or [], b"",
                         str(case))
            code = emu.run()
            ok(gen.returncode == code and
               gen.stdout.encode() == bytes(emu.stdout),
               f"pe_parity_{label}",
               f"gen exit={gen.returncode} out={gen.stdout!r} "
               f"pe exit={code} out={bytes(emu.stdout)!r} "
               f"err={bytes(emu.stderr)!r}")

        pe_compare("corpus", corpus_program(CORPUS))
        pe_compare("mutations", corpus_program(mutations[:150]))
        rows = [{"id": f"C{i}", "nome": f"Cliente {i}",
                 "citta": "Torino", "sconto": i % 30,
                 "credito_max": 100000 + i, "attivo": i % 3 != 0,
                 "note": "x" * 40} for i in range(300)]
        doc = json.dumps(rows).encode()
        pe_compare("document", """
import "std/json.n3";
fn main() -> int {
    let r: map = read_json_file("doc.json");
    if (not r["ok"]) { print("ERR", r["error"]); return 2; }
    let v: list = r["value"];
    var total: num = 0;
    var i: int = 0;
    while (i < len(v)) {
        total = total + v[i]["credito_max"] + v[i]["sconto"];
        i = i + 1;
    }
    let back: map = to_json(v);
    let again: map = parse_json(back["value"]);
    print(len(v), total, len(back["value"]), again["ok"],
          len(again["value"]), v[299]["nome"]);
    print(gc() >= 0, len(v));
    return 0;
}
""", files={"doc.json": doc})
        pe_compare("deep_dup", """
import "std/json.n3";
fn main() -> int {
    var deep: str = "";
    var i: int = 0;
    while (i < 100) { deep = deep + "["; i = i + 1; }
    deep = deep + "1";
    i = 0;
    while (i < 100) { deep = deep + "]"; i = i + 1; }
    print(parse_json(deep)["error"]);
    var dup: str = "{";
    i = 0;
    while (i < 500) {
        if (i > 0) { dup = dup + ","; }
        dup = dup + "\\"k\\":" + str(i);
        i = i + 1;
    }
    dup = dup + "}";
    let r: map = parse_json(dup);
    print(r["ok"], len(r["value"]), r["value"]["k"]);
    return 0;
}
""")

        # 4. Limits: list cap both backends (exit 2), map cap
        # General, agent memory budget.
        cap_src = """
import "std/json.n3";
fn main() -> int {
    var parts: list = list();
    var i: int = 0;
    while (i < 1000001) { push(parts, "0"); i = i + 1; }
    let s: str = "[" + join(parts, ",") + "]";
    let r: map = parse_json(s);
    print("parsed", r["ok"], len(r["value"]));
    return 0;
}
"""
        case = tmp / "listcap"
        case.mkdir(exist_ok=True)
        gen_bin = build_general(case, cap_src, "gen")
        gen = run([str(gen_bin)], cwd=case)
        ok(gen.returncode == 2 and "list too large" in gen.stderr,
           "list_cap_general", gen.stdout + gen.stderr)
        # PE: same input via file, so the emulator spends its
        # instructions in the native parser, not in building the
        # 1M-element input string with interpreted loops.
        cap_pe_src = """
import "std/json.n3";
fn main() -> int {
    let r: map = read_json_file("big.json");
    print("parsed", r["ok"]);
    return 0;
}
"""
        (case / "prog.n3").write_text(cap_pe_src)
        emit = run([str(unified),
                    "--ir79-native-auto-gc-aslr-unwind",
                    str(case / "prog.n3"), str(case / "prog.exe")],
                   env=dict(os.environ, NOD3_HOME=str(ROOT)))
        assert emit.returncode == 0, emit.stderr
        big = ("[" + ",".join(["0"] * 1000001) + "]").encode()
        emu = pe.Emu(case / "prog.exe", {"big.json": big}, {}, {},
                     [], b"", str(case))
        code = emu.run(max_insn=20_000_000_000)
        ok(code == 2, "list_cap_pe", f"exit={code} "
           f"out={bytes(emu.stdout)!r}")

        # Chunked build: a flat 1M parts list would hit the list
        # cap first, and read_text caps at 4MB.
        map_cap = """
import "std/json.n3";
fn main() -> int {
    var s: str = "{";
    var b: int = 0;
    while (b < 101) {
        var parts: list = list();
        var i: int = 0;
        while (i < 10000) {
            push(parts, "\\"k" + str(b * 10000 + i) + "\\":0");
            i = i + 1;
        }
        if (b > 0) { s = s + ","; }
        s = s + join(parts, ",");
        b = b + 1;
    }
    s = s + "}";
    let r: map = parse_json(s);
    print("parsed", r["ok"]);
    return 0;
}
"""
        gen_bin = build_general(tmp, map_cap, "mapcap")
        gen = run([str(gen_bin)])
        # 1M-entry map exceeds the 64MB managed budget before the
        # entry cap: either defined limit is the correct outcome,
        # never a crash.
        ok(gen.returncode == 2 and
           ("map too large" in gen.stderr or
            "memory budget exceeded" in gen.stderr),
           "map_limit_general", gen.stdout + gen.stderr)

        agent_src = """
import "std/json.n3";
intent agent, ops 100000, memory_kb 2048, time_ms 30000;
capabilities;
fn main() -> int {
    var parts: list = list();
    var i: int = 0;
    while (i < 20000) { push(parts, "{\\"k\\":12345}"); i = i + 1; }
    let s: str = "[" + join(parts, ",") + "]";
    let r: map = parse_json(s);
    print("parsed", r["ok"]);
    return 0;
}
"""
        gen_bin = build_general(tmp, agent_src, "agent")
        gen = run([str(gen_bin)])
        ok(gen.returncode == 2 and
           "budget_exceeded" in gen.stderr,
           "agent_memory_budget_general",
           gen.stdout + gen.stderr)
        (tmp / "agent.n3").write_text(agent_src)
        emit = run([str(unified),
                    "--ir79-native-auto-gc-aslr-unwind",
                    str(tmp / "agent.n3"), str(tmp / "agent.exe")],
                   env=dict(os.environ, NOD3_HOME=str(ROOT)))
        assert emit.returncode == 0, emit.stderr
        emu = pe.Emu(tmp / "agent.exe", {}, {}, {}, [], b"",
                     str(tmp))
        code = emu.run()
        ok(code == 2 and b"budget_exceeded" in bytes(emu.stderr),
           "agent_memory_budget_pe",
           f"exit={code} err={bytes(emu.stderr)!r}")

        # 5. Raw-byte fuzz via C harness (ASan/UBSan): arbitrary
        # bytes incl. NUL/controls/unsupported, never crash.
        harness = tmp / "fuzz.c"
        harness.write_text(r"""
#include "nod3_general_runtime.h"
#include <stdio.h>
static unsigned long long rng = 88172645463325252ull;
static unsigned rnd(void){
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
    return (unsigned)(rng >> 32);
}
int main(void){
    static const char alphabet[] =
        "{}[],:\"0123456789.eE+-truefalsn\\ \t\n\r\x01\x1f\x7f"
        "\x80\xbf\xc0\xc1\xc2\xf4\xf5\xff\x00\x0b\x0c";
    for(int iter = 0; iter < 60000; iter++){
        size_t n = rnd() % 96;
        char* buf = n3g_str_alloc(n);
        for(size_t i = 0; i < n; i++)
            buf[i] = (rnd() % 3 == 0)
                ? (char)(rnd() % 256)
                : alphabet[rnd() % (sizeof(alphabet) - 1)];
        N3GValue r = n3g_json_parse(n3g_str_wrap(buf));
        if(r.kind != N3G_MAP){ printf("bad result\n"); return 1; }
        if(iter % 997 == 0) n3g_cleanup();
    }
    /* Structured hostile: deep, dup keys, huge exponents. */
    for(int depth = 0; depth < 5000; depth += 37){
        char* buf = n3g_str_alloc((size_t)depth * 2 + 1);
        for(int i = 0; i < depth; i++) buf[i] = '[';
        buf[depth] = '1';
        for(int i = 0; i < depth; i++) buf[depth + 1 + i] = ']';
        (void)n3g_json_parse(n3g_str_wrap(buf));
    }
    printf("fuzz ok\n");
    return 0;
}
""")
        r = run(["gcc", "-O1", "-g", "-std=c11", "-Wall", "-Wextra",
                 "-fsanitize=address,undefined",
                 "-I" + str(ROOT / "include"), str(harness),
                 "-lm", "-ldl", "-o", str(tmp / "fuzz")])
        assert r.returncode == 0, r.stderr
        r = run([str(tmp / "fuzz")], timeout=180)
        ok(r.returncode == 0 and "fuzz ok" in r.stdout,
           "raw_byte_fuzz_asan", r.stdout + r.stderr[-2000:])

    print(f"test_cinque_b: {PASS} PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
