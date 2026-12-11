#!/usr/bin/env python3
"""NOD3 universal runner.

One command on Linux, macOS and Windows:

    python tools/nod3.py check program.n3     # validate only (fast, no C compiler)
    python tools/nod3.py build program.n3     # -> build_general/program[.exe]
    python tools/nod3.py run   program.n3 [args...]

The NOD3 compiler itself is built once into build_general/ and reused
until its sources change. A C11 compiler is required for build/run:
cc/gcc/clang on Unix, cl (MSVC) or gcc/clang on Windows.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build_general"
EXE = ".exe" if os.name == "nt" else ""
NOD3C = BUILD / f"nod3c{EXE}"
COMPILER_SOURCES = [ROOT / "src" / "nod3c.c",
                    ROOT / "src" / "nod3_general_frontend.h"]


def find_cc() -> list[str] | None:
    env = os.environ.get("CC")
    candidates = [env] if env else []
    candidates += ["cc", "gcc", "clang"] if os.name != "nt" else ["cl", "gcc", "clang", "cc"]
    for name in candidates:
        if name and shutil.which(name):
            return [name]
    return None


def cc_compile(cc: list[str], source: Path, output: Path) -> int:
    if Path(cc[0]).name.lower() in ("cl", "cl.exe"):
        cmd = cc + ["/nologo", "/O2", "/std:c11", f"/I{ROOT / 'include'}",
                    str(source), f"/Fe:{output}"]
    else:
        cmd = cc + ["-O2", "-std=c11", "-Wall", "-Wextra",
                    f"-I{ROOT / 'include'}", str(source), "-o", str(output)]
        if os.name != "nt":
            cmd.append("-lm")
    return subprocess.run(cmd).returncode


def ensure_compiler() -> int:
    BUILD.mkdir(exist_ok=True)
    stale = (not NOD3C.exists() or
             any(s.stat().st_mtime > NOD3C.stat().st_mtime
                 for s in COMPILER_SOURCES if s.exists()))
    if not stale:
        return 0
    cc = find_cc()
    if not cc:
        print("nod3: no C11 compiler found (need cc/gcc/clang, or cl on Windows)",
              file=sys.stderr)
        return 2
    print(f"nod3: building compiler with {cc[0]} ...", file=sys.stderr)
    return cc_compile(cc, ROOT / "src" / "nod3c.c", NOD3C)


def main(argv: list[str]) -> int:
    if len(argv) < 3 or argv[1] not in ("check", "build", "run"):
        print(__doc__.strip(), file=sys.stderr)
        return 2
    command, source = argv[1], Path(argv[2])
    if not source.exists():
        print(f"nod3: source not found: {source}", file=sys.stderr)
        return 2
    if ensure_compiler() != 0:
        return 2
    if command == "check":
        return subprocess.run([str(NOD3C), "--check", str(source)]).returncode
    BUILD.mkdir(exist_ok=True)
    generated = BUILD / (source.stem + ".c")
    rc = subprocess.run([str(NOD3C), "--general", str(source), str(generated)]).returncode
    if rc != 0:
        return rc
    cc = find_cc()
    if not cc:
        print("nod3: no C11 compiler found", file=sys.stderr)
        return 2
    program = BUILD / (source.stem + EXE)
    rc = cc_compile(cc, generated, program)
    if rc != 0:
        return rc
    print(f"nod3: built {program}", file=sys.stderr)
    if command == "build":
        return 0
    return subprocess.run([str(program), *argv[3:]]).returncode


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
