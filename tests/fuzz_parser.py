#!/usr/bin/env python3
"""Bounded deterministic parser fuzz (M6, tokens extended M12/M13).

Mutates valid .n3 programs from the repo with a fixed seed and feeds each
mutation to `nod3c --check`. A clean compile error (exit 1 with a
file:line:col diagnostic) is a PASS: the parser rejected garbage
gracefully. Only crashes (signal / negative returncode), timeouts, or
unexpected exit codes fail the gate. On failure the exact mutated source
is kept and printed so the case is reproducible from the seed alone.

Usage: python3 tests/fuzz_parser.py [--cases N] [--seed S] [--timeout S]
Default: 600 cases, seed 20261211, 2 s per case.
"""
from __future__ import annotations

import argparse
import os
import pathlib
import random
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
NOD3C = ROOT / "build_general" / ("nod3c.exe" if os.name == "nt" else "nod3c")

SEED_GLOBS = ("examples/general/*.n3", "examples/general_ir/*.n3",
              "std/*.n3", "tests/parity/cases/*.n3", "bench/llm/candidates/*/*.n3")
TOKENS = ["fn", "let", "var", "if", "else", "while", "return", "print",
          "capabilities", "file_read", "network", "import", "pkg:demo-greet",
          "try_tcp_connect", "try_tcp_listen", "try_tcp_accept",
          "try_read_bytes", "try_write_bytes", "try_run", "sleep_ms", "exit", "as",
          "true", "false", "nil", "and", "or", "not", "type", "main",
          "int", "str", "list", "map", "len", "push", "get", "set",
          "(", ")", "{", "}", "[", "]", ";", ",", ":", "=", "==", "<",
          ">", "+", "-", "*", "/", "%", '"x"', "0", "1", "3.5", "x", "ys"]
CHARS = '{}()[];,:=<>+-*/%"#._ abcdefnrst0123456789\n\t'


def ensure_nod3c() -> None:
    if NOD3C.exists():
        return
    cc = os.environ.get("CC") or next(
        (c for c in ("cc", "gcc", "clang", "cl") if shutil.which(c)), None)
    if not cc:
        raise SystemExit("no C11 compiler found to build nod3c (set CC)")
    NOD3C.parent.mkdir(parents=True, exist_ok=True)
    if pathlib.Path(cc).name.lower() in ("cl", "cl.exe"):
        cmd = [cc, "/nologo", "/O2", "/std:c11", "/W4",
               "/I" + str(ROOT / "include"), str(ROOT / "src/nod3c.c"),
               "/Fe:" + str(NOD3C)]
    else:
        cmd = [cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
               "-I" + str(ROOT / "include"), str(ROOT / "src/nod3c.c"),
               "-o", str(NOD3C)] + ([] if os.name == "nt" else ["-lm"])
    p = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
    if p.returncode != 0:
        raise SystemExit(f"building nod3c failed:\n{p.stdout}\n{p.stderr}")


def load_seeds() -> list[tuple[str, str]]:
    seeds = []
    for pattern in SEED_GLOBS:
        for path in sorted(ROOT.glob(pattern)):
            text = path.read_text(encoding="utf-8", errors="replace")
            if "fn main" in text:
                seeds.append((str(path.relative_to(ROOT)), text))
    return seeds


def mutate(rng: random.Random, text: str) -> str:
    """One deterministic mutation; kind chosen by the seeded RNG."""
    kind = rng.randrange(8)
    if not text:
        return text
    if kind == 0:  # truncate
        return text[: rng.randrange(len(text))]
    if kind == 1:  # delete a span
        a = rng.randrange(len(text))
        b = min(len(text), a + rng.randrange(1, 40))
        return text[:a] + text[b:]
    if kind == 2:  # insert random chars
        a = rng.randrange(len(text) + 1)
        junk = "".join(rng.choice(CHARS) for _ in range(rng.randrange(1, 12)))
        return text[:a] + junk + text[a:]
    if kind == 3:  # replace a char
        a = rng.randrange(len(text))
        return text[:a] + rng.choice(CHARS) + text[a + 1:]
    if kind == 4:  # duplicate a line
        lines = text.splitlines(keepends=True)
        i = rng.randrange(len(lines))
        lines.insert(i, lines[i])
        return "".join(lines)
    if kind == 5:  # delete a line
        lines = text.splitlines(keepends=True)
        del lines[rng.randrange(len(lines))]
        return "".join(lines)
    if kind == 6:  # swap two tokens
        words = text.split(" ")
        if len(words) < 2:
            return text
        i, j = rng.randrange(len(words)), rng.randrange(len(words))
        words[i], words[j] = words[j], words[i]
        return " ".join(words)
    # replace a token with a random language token
    words = text.split(" ")
    words[rng.randrange(len(words))] = rng.choice(TOKENS)
    return " ".join(words)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cases", type=int, default=600)
    ap.add_argument("--seed", type=int, default=20261211)
    ap.add_argument("--timeout", type=float, default=2.0)
    args = ap.parse_args()

    ensure_nod3c()
    seeds = load_seeds()
    if not seeds:
        raise SystemExit("no seed programs found")
    rng = random.Random(args.seed)
    ok = clean_error = 0
    failures: list[str] = []

    with tempfile.TemporaryDirectory(prefix="nod3-fuzz-") as tmp:
        case_file = pathlib.Path(tmp) / "case.n3"
        for i in range(args.cases):
            seed_name, seed_text = seeds[rng.randrange(len(seeds))]
            mutated = seed_text
            for _ in range(rng.randrange(1, 4)):  # 1-3 stacked mutations
                mutated = mutate(rng, mutated)
            case_file.write_text(mutated, encoding="utf-8", errors="replace")
            try:
                p = subprocess.run([str(NOD3C), "--check", str(case_file)],
                                   cwd=ROOT, capture_output=True, text=True,
                                   encoding="utf-8", errors="replace",
                                   timeout=args.timeout)
            except subprocess.TimeoutExpired:
                failures.append(f"case {i} seed={seed_name}: TIMEOUT "
                                f">{args.timeout}s\n--- source ---\n{mutated}")
                continue
            if p.returncode == 0:
                ok += 1
            elif p.returncode == 1:
                clean_error += 1
            else:
                failures.append(
                    f"case {i} seed={seed_name}: CRASH/unexpected "
                    f"exit={p.returncode}\nstdout={p.stdout!r}\n"
                    f"stderr={p.stderr!r}\n--- source ---\n{mutated}")

    print(f"fuzz: {args.cases} cases, seed={args.seed}, {len(seeds)} seed programs")
    print(f"  still-valid (exit 0): {ok}")
    print(f"  clean compile error (exit 1): {clean_error}")
    print(f"  crash/timeout/unexpected: {len(failures)}")
    if failures:
        print("\n[FAIL] parser fuzz failures (reproduce with same --seed):")
        for f in failures[:5]:
            print(f)
        return 1
    print("[PASS] parser fuzz: no crash, no timeout")
    return 0


if __name__ == "__main__":
    sys.exit(main())
