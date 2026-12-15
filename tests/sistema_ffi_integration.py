#!/usr/bin/env python3
"""FFI front integration tests: handle / bytes / out handle / i32 /
f32 in typed native declarations, tools/nod3ffi.py header
verification, and real ALSA playback through the declarations.

Covers, end to end on General C11:
  1. handle return/parameter (fopen/fwrite/fclose) and bytes
     parameter (input-only copy, explicit length);
  2. out handle (lone out + nil return = the handle; declared
     return + out = list), i32 sign, f32 width;
  3. compile-time rejections: bytes return, out non-handle, bytes
     for a known output buffer (fread), handle/i32/f32 against a
     known non-pointer/non-int/non-float signature, agent refusal;
  4. runtime boundary validation: forged handle values, non-byte
     elements, i32 overflow -- defined errors, exit 2, no crash;
  5. a custom library built in tmp from its own header: nod3ffi
     generates the declarations, --check verifies them, and a
     deliberately wrong signature is caught by --check with
     file:line + repair before anything runs;
  6. no-header mitigations: runtime fault guard on unverified
     declarations (native_call_fault exit 2, not a segfault;
     NOD3_NATIVE_NO_GUARD=1 restores the raw crash) and
     nod3ffi --audit classification + ELF .dynsym metadata
     (object-as-function caught without loading the library);
  7. ALSA playback on the "null" plugin device (real frames, no
     hardware) and the defined error for an absent device. When
     libasound is absent this section is a SKIP with evidence.

Usage: python3 tests/sistema_ffi_integration.py
Exit 0 = all checks passed (skips allowed, printed).
"""
from __future__ import annotations

import os
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3 as runner  # noqa: E402

FAILURES: list[str] = []
SKIPS: list[str] = []
CHECKS = 0


def check(name: str, condition: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    if condition:
        print(f"  ok   {name}")
    else:
        FAILURES.append(name)
        print(f"  FAIL {name} {detail}")


def skip(name: str, why: str) -> None:
    SKIPS.append(name)
    print(f"  SKIP {name}: {why}")


def build(tmp: pathlib.Path, name: str, source: str) -> pathlib.Path:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    generated = tmp / f"{name}.c"
    proc = subprocess.run(
        [str(runner.NOD3C), "--general", str(src), str(generated)],
        capture_output=True, text=True, env=runner.ENV)
    if proc.returncode != 0:
        raise RuntimeError(f"{name}: nod3c failed:\n{proc.stderr}")
    program = tmp / (name + runner.EXE)
    cc = runner.find_cc()
    assert cc and runner.cc_compile(cc, generated, program) == 0, name
    return program


def run_program(tmp, name, source, env_extra=None, args=()):
    program = build(tmp, name, source)
    env = dict(os.environ)
    if env_extra:
        env.update(env_extra)
    proc = subprocess.run([str(program), *args], capture_output=True,
                          text=True, cwd=tmp, timeout=30, env=env)
    return proc.returncode, proc.stdout, proc.stderr


def compile_error(tmp, name, source) -> str:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    proc = subprocess.run([str(runner.NOD3C), "--check", str(src)],
                          capture_output=True, text=True,
                          env=runner.ENV)
    return proc.stderr if proc.returncode != 0 else ""


def test_handle_bytes(tmp):
    print("handle/bytes:")
    rc, out, err = run_program(tmp, "ffi_handle", """
capabilities native, file_write ".";
native fn c_fopen(path: str, mode: str) -> handle from "c" symbol "fopen";
native fn c_fwrite(buf: bytes, size: int, n: int, f: handle) -> int from "c" symbol "fwrite";
native fn c_fclose(f: handle) -> i32 from "c" symbol "fclose";
fn main() -> int {
    let h: handle = c_fopen("out.bin", "wb");
    print("nonzero", h != 0);
    let data: bytes = [104, 105, 0, 255, 10];
    print("written", c_fwrite(data, 1, len(data), h));
    print("close", c_fclose(h));
    let missing: handle = c_fopen("no/such/dir/x.bin", "wb");
    print("null on failure", missing == 0);
    return 0;
}
""")
    data = (tmp / "out.bin").read_bytes() if (tmp / "out.bin").exists() \
        else b""
    check("fopen handle + fwrite bytes + fclose i32",
          rc == 0 and out == "nonzero true\nwritten 5\nclose 0\n"
                             "null on failure true\n"
          and data == bytes([104, 105, 0, 255, 10]),
          f"rc={rc} out={out!r} err={err!r} data={data!r}")

    # Empty bytes: non-null buffer, zero-length write is defined.
    rc, out, err = run_program(tmp, "ffi_bytes_empty", """
capabilities native, file_write ".";
native fn c_fopen(path: str, mode: str) -> handle from "c" symbol "fopen";
native fn c_fwrite(buf: bytes, size: int, n: int, f: handle) -> int from "c" symbol "fwrite";
native fn c_fclose(f: handle) -> i32 from "c" symbol "fclose";
fn main() -> int {
    let h: handle = c_fopen("empty.bin", "wb");
    let data: bytes = [];
    print(c_fwrite(data, 1, 0, h), c_fclose(h));
    return 0;
}
""")
    check("empty bytes write", rc == 0 and out == "0 0\n",
          f"rc={rc} out={out!r} err={err!r}")


def test_compile_rejections(tmp):
    print("compile-time rejections:")
    cases = [
        ("bytes return rejected",
         'native fn f() -> bytes from "c" symbol "getenv";',
         "bytes return is not supported"),
        ("out non-handle rejected",
         'native fn f(x: out int) -> i32 from "c" symbol "abs";',
         "out parameter must be 'out handle'"),
        ("bytes for known output buffer (fread) rejected",
         'native fn f(buf: bytes, size: int, n: int, s: handle)'
         ' -> int from "c" symbol "fread";',
         "output buffer"),
        ("handle against known double parameter rejected",
         'native fn f(x: handle) -> num from "m" symbol "sin";',
         "signature mismatch"),
        ("i32 against known pointer return rejected",
         'native fn f(p: str, m: str) -> i32 from "c"'
         ' symbol "fopen";',
         "signature mismatch"),
        ("f32 against known double rejected",
         'native fn f(x: f32) -> f32 from "m" symbol "sin";',
         "signature mismatch"),
        ("handle return against known int rejected",
         'native fn f(s: str) -> handle from "c" symbol "atoi";',
         "signature mismatch"),
    ]
    for idx, (name, decl, needle) in enumerate(cases):
        err = compile_error(
            tmp, f"ffi_reject_{idx}",
            "capabilities native;\n" + decl +
            "\nfn main() -> int { return 0; }\n")
        check(name, needle in err, err)

    err = compile_error(tmp, "ffi_agent", """
intent agent;
capabilities native;
native fn c_fopen(path: str, mode: str) -> handle from "c" symbol "fopen";
fn main() -> int { return 0; }
""")
    check("agent refuses native (handle decl included)",
          "refuses native" in err, err)


def test_runtime_validation(tmp):
    print("runtime boundary validation:")
    cases = [
        ("handle from str value",
         'let v: any = "x"; print(c_fclose(v));',
         "native handle argument invalid"),
        ("handle negative other than -1",
         'let v: any = 0 - 5; print(c_fclose(v));',
         "native handle argument invalid"),
        ("handle non-integer",
         'let v: any = 1.5; print(c_fclose(v));',
         "native handle argument invalid"),
        ("bytes element 256",
         "print(c_sum([1, 256], [1, 2], 2));",
         "not a byte 0-255"),
        ("bytes element str",
         'print(c_sum([1, "x"], [1, 2], 2));',
         "not a byte 0-255"),
        ("bytes not a list",
         'let v: any = "xy"; print(c_sum(v, [1, 2], 2));',
         "must be a list of bytes"),
        ("i32 parameter overflow",
         "print(c_abs_i32(3000000000));",
         "out of range for C int"),
    ]
    header = """
capabilities native;
native fn c_fclose(f: handle) -> i32 from "c" symbol "fclose";
native fn c_sum(a: bytes, b: bytes, n: int) -> i32 from "c" symbol "memcmp";
native fn c_abs_i32(x: i32) -> i32 from "c" symbol "abs";
fn main() -> int {
"""
    for idx, (name, body, needle) in enumerate(cases):
        rc, out, err = run_program(
            tmp, f"ffi_valid_{idx}",
            header + "    " + body + "\n    return 0;\n}\n")
        check(name, rc == 2 and needle in err,
              f"rc={rc} out={out!r} err={err!r}")


CUSTOM_HEADER = """
#ifndef FFI_TEST_H
#define FFI_TEST_H
#include <stddef.h>
typedef struct ffi_box ffi_box;
typedef enum { FFI_A = 0, FFI_B = 1 } ffi_mode;
ffi_box* ffi_box_new(int seed);
int ffi_box_add(ffi_box* box, int delta);
long ffi_box_sum(const unsigned char* data, size_t len);
int ffi_box_open(ffi_box** out, const char* name, ffi_mode mode);
int ffi_box_make(ffi_box** out);
void ffi_box_make_void(ffi_box** out);
float ffi_half(float x);
const char* ffi_version(void);
int ffi_neg(void);
void ffi_box_free(ffi_box* box);
void* ffi_sign_extended_handle(void);
int ffi_is_sign_extended_handle(void* p);
int ffi_printf_like(const char* fmt, ...);
struct ffi_point { int x; int y; };
int ffi_point_sum(struct ffi_point p);
#endif
"""

CUSTOM_C = """
#include "ffi_test.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
struct ffi_box { int value; };
ffi_box* ffi_box_new(int seed) {
    ffi_box* b = (ffi_box*)malloc(sizeof(ffi_box));
    if (b) b->value = seed;
    return b;
}
int ffi_box_add(ffi_box* box, int delta) {
    if (!box) return -1;
    box->value += delta;
    return box->value;
}
long ffi_box_sum(const unsigned char* data, size_t len) {
    long s = 0;
    for (size_t i = 0; i < len; ++i) s += data[i];
    return s;
}
int ffi_box_open(ffi_box** out, const char* name, ffi_mode mode) {
    if (!name || strcmp(name, "bad") == 0) { *out = NULL; return -2; }
    *out = ffi_box_new(mode == FFI_B ? 100 : 7);
    return *out ? 0 : -3;
}
int ffi_box_make(ffi_box** out) { *out = ffi_box_new(42); return 0; }
void ffi_box_make_void(ffi_box** out) { *out = ffi_box_new(42); }
float ffi_half(float x) { return x / 2.0f; }
const char* ffi_version(void) { return "ffi-test-1"; }
int ffi_neg(void) { return -7; }
void ffi_box_free(ffi_box* box) { free(box); }
/* Windows x64 kernel handles (HWND/HDC) are 32-bit values
   sign-extended to 64 bits: with the top bit set the pointer is
   0xFFFFFFFFxxxxxxxx, outside the exactly-representable integer
   range. GetDC on the real PC returned exactly such an HDC and
   the old handle encoding rejected it ("type mismatch: expected
   handle"). These two functions reproduce that shape anywhere. */
void* ffi_sign_extended_handle(void) {
    return (void*)(uintptr_t)0xFFFFFFFF9ABCDEF0ULL;
}
int ffi_is_sign_extended_handle(void* p) {
    return p == (void*)(uintptr_t)0xFFFFFFFF9ABCDEF0ULL ? 1 : 0;
}
"""


def test_custom_library(tmp):
    print("custom library + nod3ffi:")
    cc = runner.find_cc()
    if not cc:
        skip("custom library", "no C compiler")
        return
    (tmp / "ffi_test.h").write_text(CUSTOM_HEADER, encoding="utf-8")
    (tmp / "ffi_test.c").write_text(CUSTOM_C, encoding="utf-8")
    lib = tmp / "libffi_test.so"
    proc = subprocess.run(
        [*cc, "-shared", "-fPIC", "-O2", "-o", str(lib),
         str(tmp / "ffi_test.c")],
        capture_output=True, text=True)
    check("custom library builds", proc.returncode == 0, proc.stderr)
    if proc.returncode != 0:
        return

    gen = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3ffi.py"),
         str(tmp / "ffi_test.h"), "--lib", "ffi_test"],
        capture_output=True, text=True)
    decls = gen.stdout
    check("nod3ffi generates handle/bytes/out/i32/f32 declarations",
          gen.returncode == 0
          and "ffi_box_new(seed: i32) -> handle" in decls
          and "ffi_box_sum(data: bytes, len_arg: int) -> int" in decls
          and "out handle" in decls
          and "ffi_half(x: f32) -> f32" in decls
          and "# skipped ffi_printf_like: parameter 2: variadic"
              in decls
          and "# skipped ffi_point_sum" in decls,
          decls + gen.stderr)

    # The generated declarations are the program's declarations.
    body = decls.split("capabilities native;\n", 1)[1]
    body = "\n".join(line for line in body.splitlines()
                     if not line.startswith("#"))
    source = "capabilities native;\n" + body + """
fn main() -> int {
    let box: handle = ffi_box_new(10);
    print("add", ffi_box_add(box, 5));
    print("sum", ffi_box_sum([1, 2, 250], 3));
    let opened: list = ffi_box_open("good", 1);
    print("open", opened[0], opened[1] != 0,
          ffi_box_add(opened[1], 1));
    let bad: list = ffi_box_open("bad", 0);
    print("open bad", bad[0], bad[1] == 0);
    print("half", ffi_half(5), "neg", ffi_neg(),
          "version", ffi_version());
    let lone: handle = ffi_box_make_void();
    print("lone out", lone != 0, ffi_box_add(lone, 0));
    ffi_box_free(box);
    ffi_box_free(opened[1]);
    ffi_box_free(lone);
    let se: handle = ffi_sign_extended_handle();
    let se2: handle = ffi_sign_extended_handle();
    print("sign-extended", se != 0, se == se2,
          ffi_is_sign_extended_handle(se));
    return 0;
}
"""
    env = {"LD_LIBRARY_PATH": str(tmp)}
    rc, out, err = run_program(tmp, "ffi_custom", source,
                               env_extra=env)
    check("generated declarations run against the custom library",
          rc == 0 and out == "add 15\nsum 253\nopen 0 true 101\n"
                             "open bad -2 true\nhalf 2.5 neg -7 "
                             "version ffi-test-1\nlone out true 42\n"
                             "sign-extended true true 1\n",
          f"rc={rc} out={out!r} err={err!r}")

    # --check on the exact program that just ran (the lone-out
    # nil-return shape is exercised by ffi_box_make_void above).
    prog = tmp / "ffi_custom.n3"
    ok = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3ffi.py"),
         "--check", str(tmp / "ffi_test.h"), str(prog),
         "--lib", "ffi_test"],
        capture_output=True, text=True)
    check("nod3ffi --check verifies the running program",
          ok.returncode == 0 and "verified" in ok.stdout,
          ok.stdout + ok.stderr)

    # A wrong signature is caught before compile/run, with repair.
    wrong = tmp / "ffi_wrong.n3"
    wrong.write_text(
        "capabilities native;\n"
        'native fn ffi_box_sum(data: str, len: int) -> int '
        'from "ffi_test" symbol "ffi_box_sum";\n'
        'native fn ffi_neg(x: int) -> int '
        'from "ffi_test" symbol "ffi_neg";\n'
        'native fn nope() -> int from "ffi_test" '
        'symbol "ffi_nope";\n'
        "fn main() -> int { return 0; }\n", encoding="utf-8")
    bad = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3ffi.py"),
         "--check", str(tmp / "ffi_test.h"), str(wrong),
         "--lib", "ffi_test"],
        capture_output=True, text=True)
    check("nod3ffi --check catches wrong signatures pre-run",
          bad.returncode == 1
          and "ffi_wrong.n3:2:" in bad.stdout
          and "signature mismatch" in bad.stdout
          and "replace_declaration" in bad.stdout
          and "ffi_wrong.n3:4:" in bad.stdout
          and "not" in bad.stdout and "declared in" in bad.stdout,
          bad.stdout + bad.stderr)



def test_no_header_mitigations(tmp):
    print("no-header mitigations (guard + audit + metadata):")
    if os.name != "posix":
        skip("fault guard + ELF metadata audit",
             "POSIX/ELF evidence only; Windows VEH path unexecuted")
        return
    src = tmp / "boom.c"
    src.write_text(
        "int boom_data = 7;\n"
        "int boom_ok(int x) { return x + 1; }\n"
        "int boom_deref(void) {"
        " return *(volatile int*)0; }\n", encoding="utf-8")
    cc = runner.find_cc()
    proc = subprocess.run(
        [*cc, "-shared", "-fPIC", str(src), "-o",
         str(tmp / "libboom.so")], capture_output=True, text=True)
    check("custom libboom builds", proc.returncode == 0,
          proc.stderr)
    env = {"LD_LIBRARY_PATH": str(tmp)}
    rc, out, err = run_program(tmp, "ffi_boom", """
capabilities native;
native fn boom_deref() -> int from "boom" symbol "boom_deref";
fn main() -> int { print(boom_deref()); return 0; }
""", env_extra=env)
    check("unverified fault contained as native_call_fault exit 2",
          rc == 2 and "native_call_fault" in err
          and "boom_deref" in err,
          f"rc={rc} out={out!r} err={err!r}")
    rc, out, err = run_program(
        tmp, "ffi_boom", """
capabilities native;
native fn boom_deref() -> int from "boom" symbol "boom_deref";
fn main() -> int { print(boom_deref()); return 0; }
""", env_extra={**env, "NOD3_NATIVE_NO_GUARD": "1"})
    check("NOD3_NATIVE_NO_GUARD=1 restores the raw crash",
          rc == -11, f"rc={rc} out={out!r} err={err!r}")
    rc, out, err = run_program(tmp, "ffi_boom_ok", """
capabilities native;
native fn boom_ok(x: int) -> int from "boom" symbol "boom_ok";
fn main() -> int { print(boom_ok(41)); return 0; }
""", env_extra=env)
    check("unverified correct signature still runs under guard",
          rc == 0 and out == "42\n",
          f"rc={rc} out={out!r} err={err!r}")

    audit_prog = tmp / "ffi_audit.n3"
    audit_prog.write_text(
        "capabilities native;\n"
        'native fn c_hypot(x: num, y: num) -> num from "m" '
        'symbol "hypot";\n'
        'native fn boom_ok(x: int) -> int from "boom" '
        'symbol "boom_ok";\n'
        'native fn boom_data() -> int from "boom" '
        'symbol "boom_data";\n'
        'native fn boom_nope() -> int from "boom" '
        'symbol "boom_nope";\n'
        "fn main() -> int { return 0; }\n", encoding="utf-8")
    audit_env = dict(os.environ, **env)
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3ffi.py"),
         "--audit", "--json", str(audit_prog)],
        capture_output=True, text=True, env=audit_env)
    import json as _json
    rows = {}
    try:
        rows = {r["symbol"]: r for r in
                _json.loads(proc.stdout)["declarations"]}
    except Exception:
        pass
    check("audit classifies verified-known vs unverified",
          proc.returncode == 0 and rows.get("hypot", {})
          .get("verified_known") is True
          and rows.get("boom_ok", {}).get("verified_known")
          is False
          and rows.get("boom_ok", {}).get("probe") == "present"
          and rows.get("boom_nope", {}).get("probe") == "missing",
          proc.stdout + proc.stderr)
    check("audit ELF metadata: FUNC vs OBJECT vs absent",
          rows.get("boom_ok", {}).get("metadata", {})
          .get("symbol_type") == "FUNC"
          and rows.get("boom_data", {}).get("metadata", {})
          .get("symbol_type") == "OBJECT"
          and any("data OBJECT" in risk for risk in
                  rows.get("boom_data", {}).get("risks", []))
          and rows.get("boom_nope", {}).get("metadata", {})
          .get("state") == "absent",
          proc.stdout + proc.stderr)
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3ffi.py"),
         "--audit", "--strict", str(audit_prog)],
        capture_output=True, text=True, env=audit_env)
    check("audit --strict fails on unverified/object/missing",
          proc.returncode == 1 and "STRICT FAIL" in proc.stdout,
          proc.stdout + proc.stderr)
    known_prog = tmp / "ffi_audit_known.n3"
    known_prog.write_text(
        "capabilities native;\n"
        'native fn c_hypot(x: num, y: num) -> num from "m" '
        'symbol "hypot";\n'
        "fn main() -> int { return 0; }\n", encoding="utf-8")
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3ffi.py"),
         "--audit", "--strict", str(known_prog)],
        capture_output=True, text=True, env=audit_env)
    check("audit --strict passes verified-known only",
          proc.returncode == 0, proc.stdout + proc.stderr)


def test_alsa(tmp):
    print("ALSA playback:")
    example = ROOT / "examples" / "general" / "native_audio.n3"
    # Build the example through the normal runner path once, then
    # run it on the null plugin device and on an absent device.
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3.py"), "run",
         str(example), "--", "null"],
        capture_output=True, text=True, cwd=ROOT, timeout=120)
    if "native_library_unavailable" in proc.stderr:
        skip("ALSA null playback", "libasound absent on this machine")
        return
    check("ALSA null device plays real frames",
          proc.returncode == 0
          and "played 11025 frames on null drain 0 close 0"
              in proc.stdout,
          f"rc={proc.returncode} out={proc.stdout!r} "
          f"err={proc.stderr!r}")
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3.py"), "run",
         str(example), "--", "nod3_no_such_device_xyz"],
        capture_output=True, text=True, cwd=ROOT, timeout=120)
    check("absent ALSA device is a defined error, exit 2",
          proc.returncode == 2
          and "audio device unavailable" in proc.stdout
          and "alsa error -" in proc.stdout,
          f"rc={proc.returncode} out={proc.stdout!r} "
          f"err={proc.stderr!r}")


def main() -> int:
    if runner.ensure_compiler() != 0:
        return 2
    with tempfile.TemporaryDirectory(prefix="nod3_ffi_") as tmp_name:
        tmp = pathlib.Path(tmp_name)
        test_handle_bytes(tmp)
        test_compile_rejections(tmp)
        test_runtime_validation(tmp)
        test_custom_library(tmp)
        test_no_header_mitigations(tmp)
        test_alsa(tmp)
    print(f"\nsistema ffi: {CHECKS} checks, {len(FAILURES)} "
          f"failures, {len(SKIPS)} skips")
    if FAILURES:
        print("FAIL:", ", ".join(FAILURES))
        return 1
    print("[PASS] sistema ffi integration")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
