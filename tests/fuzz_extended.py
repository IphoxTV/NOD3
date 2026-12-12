#!/usr/bin/env python3
"""Extended deterministic fuzz (M12).

Three bounded, seeded surfaces beyond tests/fuzz_parser.py:

1. Parser: more mutations, a second seed, and seed programs that
   include the M8-M11 std modules, capability declarations and pkg:
   imports (via fuzz_parser.load_seeds/mutate, whose token set was
   extended in M12). Clean exit 0/1 only; crash/timeout fails.
2. Runtime input: random byte strings fed to the std data parsers
   (parse_json, parse_csv, regex_search with a random pattern,
   base64_decode, hex_decode, parse_num, parse_iso, to_json/to_csv
   round-trips). Every call must return a defined result map; the
   program must exit 0 and print only ok/error codes. No crash, no
   hang (per-run timeout).
3. HTTP response parser: random response bytes served by a local
   fixture socket to std/http.n3 http_get. Every response must yield
   a defined result (ok with a status, or a named error) within the
   timeout; never a hang or crash.

Usage: python3 tests/fuzz_extended.py [--parser-cases N]
       [--input-cases N] [--http-cases N] [--seed S]
Defaults: 3000 parser, 600 input, 200 HTTP, seed 20261212.
"""
from __future__ import annotations

import argparse
import os
import pathlib
import random
import socket
import subprocess
import sys
import tempfile
import threading

ROOT = pathlib.Path(__file__).resolve().parents[1]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}  # CI #22: deterministic std lookup
sys.path.insert(0, str(ROOT / "tests"))
import fuzz_parser  # noqa: E402

NOD3C = fuzz_parser.NOD3C
EXE = ".exe" if os.name == "nt" else ""

INPUT_PROGRAM = r'''
import "std/json.n3";
import "std/csv.n3";
import "std/regex.n3";
import "std/encoding.n3";
import "std/format.n3";
import "std/datetime.n3";

fn code(r: map) -> str {
    if (r["ok"]) { return "ok"; }
    return r["error"];
}

fn main() -> int {
    let input_r: map = try_read_text("input.txt");
    if (not input_r["ok"]) { print("input", input_r["error"]); return 0; }
    let text: str = input_r["value"];
    let pat_r: map = try_read_text("pattern.txt");
    var pat: str = "[0-9]+";
    if (pat_r["ok"]) { pat = pat_r["value"]; }
    let parsed: map = parse_json(text);
    print("json", code(parsed));
    if (parsed["ok"]) { print("to_json", code(to_json(parsed["value"]))); }
    let csv: map = parse_csv(text);
    print("csv", code(csv));
    if (csv["ok"]) { print("to_csv", code(to_csv(csv["value"]))); }
    print("regex", code(regex_search(pat, text)));
    print("regex_replace", code(regex_replace(pat, text, "#")));
    print("base64", code(base64_decode(text)));
    print("hex", code(hex_decode(text)));
    print("parse_num", code(parse_num(text)));
    print("parse_iso", code(parse_iso(text)));
    return 0;
}
'''

HTTP_PROGRAM = r'''
import "std/http.n3";
capabilities network;
fn main() -> int {
    let argv: list = args();
    let r: map = http_get("http://127.0.0.1:" + argv[0] + "/", 2000);
    if (r["ok"]) {
        let v: map = r["value"];
        print("ok", v["status"], len(v["body"]));
    } else {
        print("error", r["error"]);
    }
    return 0;
}
'''

INPUT_TEMPLATES = [
    b'{"name":"Astra","scores":[10,7,13],"active":true,"x":null}',
    b'[1,2.5,-3,"a\\u00e9",[true,false],{"k":"v"}]',
    b'name,score\nAstra,10\n"Borin, Jr.",7\nCamila,"13"',
    b'a,b,c\r\n1,"x\ny",3\r\n,,',
    b'2026-12-11T23:59:59Z',
    b'-1234.5678e+10',
    b'aGVsbG8gd29ybGQ=',
    b'deadBEEF0123',
    b'order 4217 shipped in 3 days',
]
INPUT_ALPHABET = b'{}[]",:0123456789.eE+-truefalsn\\/ \t\n\r\'#@$%()<>|*?abcXYZ_'
PATTERN_ALPHABET = b'abcXYZ012.*+?()[]{}|^$\\dws-,# '
HTTP_PIECES = [b"HTTP/1.1 200 OK\r\n", b"HTTP/1.0 404 Nope\n", b"GARBAGE\r\n",
               b"Content-Length: 5\r\n", b"Content-Length: 999999\r\n",
               b"Content-Length: x\r\n", b"Transfer-Encoding: chunked\r\n",
               b"Location: http://127.0.0.1/\r\n", b"\r\n", b"hello",
               b"5\r\nhello\r\n0\r\n\r\n", b"zz\r\n", b"\x00\x01\x02",
               b"A" * 500, b"HTTP/1.1 301 Moved\r\n", b":\r\n", b"\n\n"]


def build_program(source: str, tmp: pathlib.Path, name: str) -> pathlib.Path:
    src = tmp / f"{name}.n3"
    src.write_text(source)
    generated = tmp / f"{name}.c"
    gen = subprocess.run([str(NOD3C), "--general", str(src), str(generated)],
                         cwd=ROOT, env=ENV, capture_output=True, text=True, timeout=60)
    if gen.returncode != 0:
        raise SystemExit(f"codegen failed for {name}:\n{gen.stderr}")
    program = tmp / f"{name}{EXE}"
    cc = os.environ.get("CC") or "gcc"
    cmd = [cc, "-O2", "-std=c11", f"-I{ROOT / 'include'}",
           str(generated), "-o", str(program)]
    if os.name != "nt":
        cmd.append("-lm")
    build = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    if build.returncode != 0:
        raise SystemExit(f"C build failed for {name}:\n{build.stderr}")
    return program


def fuzz_parser_extended(cases: int, seed: int) -> tuple[int, int, list[str]]:
    seeds = fuzz_parser.load_seeds()
    rng = random.Random(seed)
    ok = clean = 0
    failures: list[str] = []
    with tempfile.TemporaryDirectory(prefix="nod3-fuzzx-") as tmp_name:
        case_file = pathlib.Path(tmp_name) / "case.n3"
        for i in range(cases):
            seed_name, seed_text = seeds[rng.randrange(len(seeds))]
            mutated = seed_text
            for _ in range(rng.randrange(1, 5)):  # 1-4 stacked mutations
                mutated = fuzz_parser.mutate(rng, mutated)
            case_file.write_text(mutated, encoding="utf-8", errors="replace")
            try:
                p = subprocess.run([str(NOD3C), "--check", str(case_file)],
                                   cwd=ROOT, env=ENV, capture_output=True, text=True,
                                   encoding="utf-8", errors="replace",
                                   timeout=2.0)
            except subprocess.TimeoutExpired:
                failures.append(f"parser case {i} seed={seed_name}: TIMEOUT")
                continue
            if p.returncode == 0:
                ok += 1
            elif p.returncode == 1:
                clean += 1
            else:
                failures.append(
                    f"parser case {i} seed={seed_name}: exit={p.returncode} "
                    f"stderr={p.stderr[:200]!r}")
    print(f"parser-extended: {cases} cases, seed={seed}, "
          f"{len(seeds)} seed programs, still-valid={ok}, "
          f"clean-error={clean}, failures={len(failures)}")
    return ok, clean, failures


def fuzz_runtime_input(cases: int, seed: int, tmp: pathlib.Path) -> list[str]:
    program = build_program(INPUT_PROGRAM, tmp, "fuzz_input")
    rng = random.Random(seed + 1)
    failures: list[str] = []
    outcomes: dict[str, int] = {}
    run_dir = tmp / "input_run"
    run_dir.mkdir()
    for i in range(cases):
        if i % 2 == 0:
            # mutate a valid template so ok paths are exercised too
            data = bytearray(rng.choice(INPUT_TEMPLATES))
            for _ in range(rng.randrange(0, 6)):
                if not data:
                    break
                pos = rng.randrange(len(data))
                op = rng.randrange(3)
                if op == 0:
                    data[pos] = rng.choice(INPUT_ALPHABET)
                elif op == 1:
                    del data[pos]
                else:
                    data.insert(pos, rng.choice(INPUT_ALPHABET))
            data = bytes(data)
        else:
            n = rng.randrange(0, 220)
            data = bytes(rng.choice(INPUT_ALPHABET) for _ in range(n))
        if i % 17 == 0:  # occasional binary / NUL input
            data = data[:10] + b"\x00\xff\xfe" + data[10:]
        pat = bytes(rng.choice(PATTERN_ALPHABET)
                    for _ in range(rng.randrange(0, 24)))
        (run_dir / "input.txt").write_bytes(data)
        (run_dir / "pattern.txt").write_bytes(pat)
        try:
            p = subprocess.run([str(program)], cwd=run_dir,
                               capture_output=True, text=True, timeout=5.0)
        except subprocess.TimeoutExpired:
            failures.append(f"input case {i}: TIMEOUT data={data!r} pat={pat!r}")
            continue
        if p.returncode != 0:
            failures.append(f"input case {i}: exit={p.returncode} "
                            f"stderr={p.stderr[:200]!r} data={data!r} pat={pat!r}")
            continue
        for line in p.stdout.splitlines():
            parts = line.split(" ", 1)
            if len(parts) == 2:
                outcomes[parts[1]] = outcomes.get(parts[1], 0) + 1
    print(f"runtime-input: {cases} cases, failures={len(failures)}, "
          f"outcome codes={dict(sorted(outcomes.items()))}")
    return failures


def fuzz_http(cases: int, seed: int, tmp: pathlib.Path) -> list[str]:
    program = build_program(HTTP_PROGRAM, tmp, "fuzz_http")
    rng = random.Random(seed + 2)
    responses = []
    for _ in range(cases):
        pieces = [rng.choice(HTTP_PIECES) for _ in range(rng.randrange(0, 7))]
        responses.append(b"".join(pieces))
    server = socket.socket()
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("127.0.0.1", 0))
    server.listen(8)
    server.settimeout(30)
    port = server.getsockname()[1]
    served = [0]

    def serve() -> None:
        for response in responses:
            try:
                conn, _ = server.accept()
            except (socket.timeout, OSError):
                return
            with conn:
                conn.settimeout(5)
                try:
                    conn.recv(65536)
                except OSError:
                    pass
                try:
                    if response:
                        conn.sendall(response)
                except OSError:
                    pass
                served[0] += 1

    thread = threading.Thread(target=serve, daemon=True)
    thread.start()
    failures: list[str] = []
    outcomes: dict[str, int] = {}
    for i in range(cases):
        try:
            p = subprocess.run([str(program), str(port)], cwd=tmp,
                               capture_output=True, text=True, timeout=10.0)
        except subprocess.TimeoutExpired:
            failures.append(f"http case {i}: TIMEOUT response={responses[i]!r}")
            break
        if p.returncode != 0:
            failures.append(f"http case {i}: exit={p.returncode} "
                            f"stderr={p.stderr[:200]!r} response={responses[i]!r}")
            continue
        line = p.stdout.strip()
        outcomes[line.split(" ")[0] if line else "<empty>"] = \
            outcomes.get(line.split(" ")[0] if line else "<empty>", 0) + 1
        if not (line.startswith("ok ") or line.startswith("error ")):
            failures.append(f"http case {i}: undefined output {line!r}")
    server.close()
    thread.join(timeout=5)
    print(f"http-response: {cases} cases, served={served[0]}, "
          f"failures={len(failures)}, outcomes={outcomes}")
    return failures


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--parser-cases", type=int, default=3000)
    ap.add_argument("--input-cases", type=int, default=600)
    ap.add_argument("--http-cases", type=int, default=200)
    ap.add_argument("--seed", type=int, default=20261212)
    args = ap.parse_args()
    fuzz_parser.ensure_nod3c()
    failures: list[str] = []
    _, _, f = fuzz_parser_extended(args.parser_cases, args.seed)
    failures += f
    with tempfile.TemporaryDirectory(prefix="nod3-fuzzx-build-") as tmp_name:
        tmp = pathlib.Path(tmp_name)
        failures += fuzz_runtime_input(args.input_cases, args.seed, tmp)
        failures += fuzz_http(args.http_cases, args.seed, tmp)
    if failures:
        print(f"\n[FAIL] extended fuzz: {len(failures)} failure(s)")
        for failure in failures[:10]:
            print(" ", failure)
        return 1
    print("[PASS] extended fuzz: no crash, no hang, defined errors only")
    return 0


if __name__ == "__main__":
    sys.exit(main())
