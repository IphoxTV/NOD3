#!/usr/bin/env python3
"""Hash-native gate: native FNV-1a/SHA-1/SHA-256 (internal
__hash) behind std/hash + std/kit sha256_bytes, General + PE64
IR79 parity.

Evidence:
 1. Known vectors (NIST SHA-1/SHA-256 examples, FNV reference).
 2. Differential vs the former interpreted std/hash (backup,
    renamed) on boundary lengths 0..200 + unicode/control text:
    byte-identical result output.
 3. Differential vs Python hashlib/hmac on seeded random strings
    (supported bytes) and byte lists (all 256 values, segment
    crossings), boundary lengths included.
 4. Defined errors: invalid_byte list elements; unsupported_byte
    via raw-byte C harness (bytes no NOD3 literal can hold).
 5. PE64 IR79 in the Unicorn dirty-stack emulator vs General:
    byte-identical stdout/exit on vectors, boundaries, errors,
    HMAC, a 200 KiB file hash and a 100k-element byte list.
 6. Hostile fuzz: seeded random raw bytes through a C harness on
    the General runtime (ASan/UBSan) vs a Python oracle; large
    input (4 MiB file) vs hashlib. Never crash/hang.
Run: PYTHONNOUSERSITE=0 python3 bench/hash_native/test_hash_native.py
"""
import hashlib, hmac, importlib.util, os, pathlib, random, re
import subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
BACKUP = ROOT.parent / "backup-hash-native"
PASS = 0


def ok(cond, label, extra=""):
    global PASS
    assert cond, f"{label}: {extra}"
    PASS += 1
    print(f"PASS {label}", flush=True)


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True,
                          timeout=kw.pop("timeout", 600), **kw)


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


def lit(s: str) -> str:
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
        else:
            out.append(ch)
    body = "".join(out)
    chunks, cur, i = [], "", 0
    while i < len(body):
        step = 2 if body[i] == "\\" else 1
        if len(cur) + step > 200:
            chunks.append(cur); cur = ""
        cur += body[i:i + step]; i += step
    chunks.append(cur)
    return " + ".join('"' + c + '"' for c in chunks)


SHOW = """
fn show(r: map) -> nil {
    if (r["ok"]) { print("OK", r["value"]); }
    else { print("ERR", r["error"]); }
    return nil;
}
fn show_list(r: map) -> nil {
    if (not r["ok"]) { print("ERR", r["error"]); return nil; }
    let v: list = r["value"];
    var out: str = "";
    var i: int = 0;
    while (i < len(v)) {
        if (i > 0) { out = out + ","; }
        out = out + str(v[i]);
        i = i + 1;
    }
    print("OK", out);
    return nil;
}
"""


def py_fnv(data: bytes) -> int:
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) % 4294967296
    return h


def expected_lines(strings, byte_lists):
    lines = []
    for s in strings:
        b = s.encode()
        lines.append("OK " + hashlib.sha256(b).hexdigest())
        lines.append("OK " + hashlib.sha1(b).hexdigest())
        lines.append("OK " + str(py_fnv(b)))
        lines.append("OK " + ",".join(
            str(x) for x in hashlib.sha1(b).digest()))
    for bl in byte_lists:
        lines.append("OK " + ",".join(
            str(x) for x in hashlib.sha256(bytes(bl)).digest()))
    return lines


def corpus_program(strings, byte_lists, old=False):
    lines = ['import "std/hash.n3";', 'import "std/kit.n3";']
    if old:
        lines.append('import "oldhash.n3";')
    lines.append(SHOW)
    lines.append("fn main() -> int {")
    for s in strings:
        lines.append(f"    show(sha256({lit(s)}));")
        lines.append(f"    show(sha1({lit(s)}));")
        lines.append(f"    show(fnv1a32({lit(s)}));")
        lines.append(f"    show_list(sha1_bytes({lit(s)}));")
        if old:
            lines.append(f"    show(sha256_old({lit(s)}));")
            lines.append(f"    show(sha1_old({lit(s)}));")
            lines.append(f"    show(fnv1a32_old({lit(s)}));")
            lines.append(f"    show_list(sha1_bytes_old({lit(s)}));")
    for bi, bl in enumerate(byte_lists):
        # Build byte lists in chunks (literal/arg limits).
        lines.append(f"    var bl{bi}: list = list();")
        for ci in range(0, len(bl), 16):
            chunk = ",".join(str(x) for x in bl[ci:ci + 16])
            lines.append(f"    var part{bi}_{ci}: list = list({chunk});")
            lines.append(f"    var pi{bi}_{ci}: int = 0;")
            lines.append(f"    while (pi{bi}_{ci} < len(part{bi}_{ci})) {{"
                         f" push(bl{bi}, part{bi}_{ci}[pi{bi}_{ci}]);"
                         f" pi{bi}_{ci} = pi{bi}_{ci} + 1; }}")
        lines.append(f"    show_list(sha256_bytes(bl{bi}));")
    lines.append("    return 0;\n}")
    return "\n".join(lines)


def oldhash_source():
    src = (BACKUP / "std/hash.n3").read_text()
    src = src.replace('import "bytes.n3";', 'import "std/bytes.n3";')
    for name in ["sha256", "sha1_bytes", "sha1", "fnv1a32"]:
        src = re.sub(rf"\b{name}\b", name + "_old", src)
    src = re.sub(r"\bhash_", "oldhash_", src)
    return src


VECTORS = [
    ("", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
     "da39a3ee5e6b4b0d3255bfef95601890afd80709", 2166136261),
    ("abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
     "a9993e364706816aba3e25717850c26c9cd0d89d", 440920331),
    ("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
     "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
     "84983e441c3bd26ebaae4aa1f95129e5e54670f1", None),
    ("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmno"
     "ijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
     "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1",
     "a49b2446a02c645bf419f995b67091253a04a259", None),
    ("foobar", None, None, 3214735720),
]


def main():
    assert BACKUP.exists(), "backup-hash-native missing"
    rng = random.Random(20261212)
    with tempfile.TemporaryDirectory(prefix="hash_native_") as td:
        tmp = pathlib.Path(td)
        r = run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                 "-Werror", "-I" + str(ROOT / "include"),
                 str(ROOT / "src/nod3c.c"), "-lm", "-ldl",
                 "-o", str(ROOT / "build_general/nod3c")])
        assert r.returncode == 0, r.stderr

        # 1. Known vectors + HMAC RFC 4231-style check vs Python.
        strings = [v[0] for v in VECTORS]
        prog = build_general(tmp, corpus_program(strings, []), "vec")
        r = run([str(prog)])
        lines = r.stdout.splitlines()
        exp = expected_lines(strings, [])
        ok(r.returncode == 0 and lines == exp, "known_vectors",
           repr((lines, exp)))
        for s, sha256_hex, sha1_hex, fnv in VECTORS:
            if sha256_hex:
                assert hashlib.sha256(s.encode()).hexdigest() == sha256_hex
            if sha1_hex:
                assert hashlib.sha1(s.encode()).hexdigest() == sha1_hex
            if fnv is not None:
                assert py_fnv(s.encode()) == fnv
        ok(True, "vectors_match_published_values")

        # 2+3. Boundary + random differential vs old std and Python.
        boundary = ["a" * n for n in
                    (0, 1, 2, 54, 55, 56, 57, 63, 64, 65, 100, 119,
                     120, 127, 128, 129, 191, 192, 200)]
        boundary += ["\t\n\r ~\x7e", "àèé😀" * 20, "x" * 55 + "à",
                     "x" * 54 + "à", "y" * 119 + "€"]
        alphabet = ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                    "0123456789 \t\n.,;:!?-_àèé€😀")
        random_strings = [
            "".join(rng.choice(alphabet) for _ in range(rng.randrange(0, 300)))
            for _ in range(60)]
        strings = boundary + random_strings
        byte_lists = [[], [0], [255], list(range(256))]
        byte_lists += [[rng.randrange(256) for _ in range(n)]
                       for n in (55, 56, 64, 65, 128, 129, 300, 1000)]
        (tmp / "oldhash.n3").write_text(oldhash_source())
        prog = build_general(
            tmp, corpus_program(strings, byte_lists, old=True), "diff")
        r = run([str(prog)])
        assert r.returncode == 0, r.stdout[-2000:] + r.stderr
        lines = r.stdout.splitlines()
        # Interleaved new/old per string (4+4), then byte lists.
        new_lines, old_lines = [], []
        pos = 0
        for _ in strings:
            new_lines += lines[pos:pos + 4]
            old_lines += lines[pos + 4:pos + 8]
            pos += 8
        list_lines = lines[pos:]
        ok(new_lines == old_lines,
           f"differential_vs_old_std {len(strings)} strings",
           repr([(a, b) for a, b in zip(new_lines, old_lines)
                 if a != b][:5]))
        exp = expected_lines(strings, byte_lists)
        ok(new_lines + list_lines == exp,
           "differential_vs_python_hashlib",
           repr([(a, b) for a, b in zip(new_lines + list_lines, exp)
                 if a != b][:5]))

        # HMAC differential (native sha256_bytes inside kit).
        hmac_cases = [("key", "The quick brown fox jumps over the lazy dog"),
                      ("", ""), ("k" * 100, "msg"), ("chiave", "àèé" * 30)]
        src = ['import "std/kit.n3";', SHOW, "fn main() -> int {"]
        for k, msg in hmac_cases:
            src.append(f"    show(hmac_sha256({lit(k)}, {lit(msg)}));")
        src.append("    return 0;\n}")
        prog = build_general(tmp, "\n".join(src), "hmac")
        r = run([str(prog)])
        exp = ["OK " + hmac.new(k.encode(), msg.encode(),
                                hashlib.sha256).hexdigest()
               for k, msg in hmac_cases]
        ok(r.stdout.splitlines() == exp, "hmac_vs_python",
           repr((r.stdout, exp)))

        # 4. Defined errors: invalid_byte elements.
        src = ['import "std/kit.n3";', SHOW, "fn main() -> int {"]
        for expr in ("list(256)", "list(-1)", "list(1.5)", 'list("a")',
                     "list(true)", "list(nil)", "list(list(1))",
                     "list(0, 255, 300)"):
            src.append(f"    show_list(sha256_bytes({expr}));")
        src.append("    return 0;\n}")
        prog = build_general(tmp, "\n".join(src), "errs")
        r = run([str(prog)])
        ok(r.stdout.splitlines() == ["ERR invalid_byte"] * 8,
           "invalid_byte_errors", repr(r.stdout))

        # 5. PE64 emulator parity.
        spec = importlib.util.spec_from_file_location(
            "peagent", ROOT / "tests/superare2_pe64_agent_integration.py")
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
            emu = pe.Emu(exe, files, {}, {}, args or [], b"", str(case))
            code = emu.run(max_insn=20_000_000_000)
            gen_lines = gen.stdout.splitlines()
            pe_lines = bytes(emu.stdout).decode(
                errors="replace").splitlines()
            diff = [(i, a, b) for i, (a, b) in
                    enumerate(zip(gen_lines, pe_lines)) if a != b]
            ok(gen.returncode == code and
               gen.stdout.encode() == bytes(emu.stdout),
               f"pe_parity_{label}",
               f"gen exit={gen.returncode} pe exit={code} "
               f"lines gen={len(gen_lines)} pe={len(pe_lines)} "
               f"first_diff={diff[:3]} "
               f"err={bytes(emu.stderr)[:500]!r}")

        pe_src = ['import "std/hash.n3";', 'import "std/kit.n3";', SHOW,
                  "fn make_list(n: int, seed: int) -> list {",
                  "    var bl: list = list();",
                  "    var i: int = 0;",
                  "    while (i < n) { push(bl, (i * 37 + seed) % 256);"
                  " i = i + 1; }",
                  "    return bl;",
                  "}",
                  "fn main() -> int {"]
        for s in boundary + random_strings[:10]:
            pe_src.append(f"    show(sha256({lit(s)}));")
            pe_src.append(f"    show(sha1({lit(s)}));")
            pe_src.append(f"    show(fnv1a32({lit(s)}));")
            pe_src.append(f"    show_list(sha1_bytes({lit(s)}));")
        for n in (0, 1, 55, 56, 64, 65, 128, 129, 300, 1000):
            pe_src.append(f"    show_list(sha256_bytes(make_list({n}, 7)));")
        pe_src.append("    return 0;\n}")
        pe_compare("corpus", "\n".join(pe_src))
        pe_compare("errors_hmac", "\n".join(
            ['import "std/hash.n3";', 'import "std/kit.n3";', SHOW,
             "fn main() -> int {",
             '    show_list(sha256_bytes(list(256)));',
             '    show_list(sha256_bytes(list(1.5)));',
             '    show_list(sha256_bytes(list("a")));',
             '    show(hmac_sha256("key", "msg"));',
             '    show(sha256("àèé"));',
             "    return 0;\n}"]))
        big = (b"2026-12-12T10:00:00 INFO svc3 event 42 handled\n"
               * 5000)[:200_000]
        pe_compare("bigfile", """
import "std/hash.n3";
import "std/kit.n3";
fn main() -> int {
    let data: str = read_text("big.txt");
    print(len(data), sha256(data)["value"], sha1(data)["value"],
          fnv1a32(data)["value"]);
    var bl: list = list();
    var i: int = 0;
    while (i < 100000) { push(bl, i % 256); i = i + 1; }
    let r: map = sha256_bytes(bl);
    print(r["ok"], len(r["value"]), r["value"][0], r["value"][31]);
    print(gc() >= 0, sha256(data)["value"]);
    return 0;
}
""", files={"big.txt": big})
        # Capability coherence: pure hash under a file_read-only
        # declaration (no capability is consulted for hashing).
        pe_compare("capabilities", """
import "std/hash.n3";
capabilities file_read ".";
fn main() -> int {
    print(sha256("abc")["value"], fnv1a32("abc")["value"]);
    return 0;
}
""")

        # Agent budgets: one native call for ops (tight ops
        # budget over a 200 KiB hash passes on both backends;
        # the interpreted hash charged per statement).
        pe_compare("agent", """
import "std/hash.n3";
intent agent, time_ms 10000, ops 100000, memory_kb 32768, output_bytes 10000;
capabilities file_read ".";
fn main() -> int {
    let data: str = read_text("big.txt");
    print(len(data), sha256(data)["value"]);
    return 0;
}
""", files={"big.txt": b"a" * 200000})

        # 6a. Raw-byte fuzz via C harness (ASan/UBSan) vs oracle.
        harness = tmp / "harness.c"
        harness.write_text(r"""
#include "nod3_general_runtime.h"
#include <stdio.h>
#include <stdlib.h>
int main(void){
    /* stdin: repeated records [kind:1][len:2 LE][bytes] */
    unsigned char hdr[3];
    while(fread(hdr,1,3,stdin)==3){
        int kind=hdr[0];
        size_t n=hdr[1]|((size_t)hdr[2]<<8);
        unsigned char* data=(unsigned char*)malloc(n?n:1);
        if(n&&fread(data,1,n,stdin)!=n)return 3;
        N3GValue input;
        if(kind==4){
            input=n3g_list_cap(n);
            for(size_t i=0;i<n;i++)
                n3g_push(input,n3g_num((double)data[i]));
        }else{
            char* s=n3g_str_alloc(n);
            memcpy(s,data,n);
            input=n3g_nil();input.kind=N3G_STRING;input.as.str=s;
        }
        N3GValue r=n3g_hash(input,kind);
        N3GValue okv=n3g_get(r,n3g_str("ok"));
        if(!okv.as.boolean){
            N3GValue e=n3g_get(r,n3g_str("error"));
            printf("ERR %s\n",e.as.str);
        }else{
            N3GValue v=n3g_get(r,n3g_str("value"));
            if(kind==0)printf("OK %.0f\n",v.as.number);
            else if(kind==2||kind==4){
                printf("OK ");
                for(size_t i=0;i<v.as.list->len;i++)
                    printf("%s%.0f",i?",":"",v.as.list->data[i].as.number);
                printf("\n");
            }else printf("OK %s\n",v.as.str);
        }
        free(data);
    }
    return 0;
}
""")
        r = run(["gcc", "-O1", "-g", "-std=c11", "-Wall", "-Wextra",
                 "-Werror", "-fsanitize=address,undefined",
                 "-I" + str(ROOT / "include"), str(harness),
                 "-lm", "-ldl", "-o", str(tmp / "harness")])
        assert r.returncode == 0, r.stdout + r.stderr
        supported = lambda c: (c in (9, 10, 13) or 32 <= c <= 126
                               or 128 <= c <= 191 or 194 <= c <= 244)
        records, exp = [], []
        for _ in range(2000):
            kind = rng.randrange(5)
            n = rng.choice([0, 1, 2, 55, 56, 57, 64, 65, 128,
                            rng.randrange(0, 200)])
            data = bytes(rng.randrange(256) for _ in range(n))
            records.append(bytes([kind, n & 255, n >> 8]) + data)
            if kind != 4 and not all(supported(c) for c in data):
                exp.append("ERR unsupported_byte")
            elif kind == 0:
                exp.append("OK " + str(py_fnv(data)))
            elif kind == 1:
                exp.append("OK " + hashlib.sha256(data).hexdigest())
            elif kind == 2:
                exp.append("OK " + ",".join(
                    str(x) for x in hashlib.sha1(data).digest()))
            elif kind == 3:
                exp.append("OK " + hashlib.sha1(data).hexdigest())
            else:
                exp.append("OK " + ",".join(
                    str(x) for x in hashlib.sha256(data).digest()))
        proc = subprocess.run([str(tmp / "harness")],
                              input=b"".join(records),
                              capture_output=True, timeout=300)
        got = proc.stdout.decode().splitlines()
        ok(proc.returncode == 0 and got == exp,
           "raw_byte_fuzz_asan_2000",
           f"exit={proc.returncode} err={proc.stderr[:500]!r} "
           f"mismatch={[(a,b) for a,b in zip(got,exp) if a!=b][:5]}")

        # 6b. Large input: 4 MiB file (read_text cap) vs hashlib.
        data4 = (b"abcdefgh" * (4 * 1024 * 1024 // 8))
        (tmp / "big4.txt").write_bytes(data4)
        prog = build_general(tmp, """
import "std/hash.n3";
fn main() -> int {
    let data: str = read_text("big4.txt");
    print(len(data), sha256(data)["value"], fnv1a32(data)["value"]);
    return 0;
}
""", "big4")
        r = run([str(prog)], cwd=tmp)
        exp = (f"{len(data4)} {hashlib.sha256(data4).hexdigest()} "
               f"{py_fnv(data4)}")
        ok(r.stdout.strip() == exp, "large_input_4mib",
           repr((r.stdout, exp)))

        # 6c. Freestanding runtime variant (arena, no copying
        # n3g_str): same digests through build-freestanding.
        fs_src = tmp / "hash_fs.n3"
        fs_src.write_text(
            'import "std/hash.n3";\ncapabilities;\n'
            "fn main() -> int {\n"
            '    print(sha256("abc")["value"], sha1("abc")["value"],'
            ' fnv1a32("foobar")["value"]);\n'
            "    return 0;\n}\n")
        r = run([sys.executable, str(ROOT / "tools/nod3_embedded.py"),
                 "build-freestanding", str(fs_src), "--arena",
                 "262144", "--out", str(tmp / "hash_fs")])
        assert r.returncode == 0, r.stdout + r.stderr
        r = run([str(tmp / "hash_fs")])
        exp = (hashlib.sha256(b"abc").hexdigest() + " " +
               hashlib.sha1(b"abc").hexdigest() + " 3214735720")
        ok(r.stdout.strip() == exp, "freestanding_digests",
           repr((r.stdout, exp)))

    print(f"ALL PASS ({PASS} checks)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
