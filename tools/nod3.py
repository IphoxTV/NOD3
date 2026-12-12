#!/usr/bin/env python3
"""NOD3 universal runner.

One command on Linux, macOS and Windows:

    python tools/nod3.py check program.n3     # validate only (fast, no C compiler)
    python tools/nod3.py build program.n3     # -> build_general/program[.exe]
    python tools/nod3.py run   program.n3 [args...]
    python tools/nod3.py wasm  program.n3     # -> build_general/program.wasm (WASI)
    python tools/nod3.py pkg   ...            # packages: see PACKAGES.md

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
# CI #22: std imports resolve deterministically from any cwd.
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
COMPILER_SOURCES = [ROOT / "src" / "nod3c.c",
                    ROOT / "src" / "nod3_general_frontend.h",
                    ROOT / "src" / "nod3_capabilities.h",
                    ROOT / "src" / "nod3_closure_desugar.h",
                    ROOT / "include" / "nod3_general_runtime.h"]


def find_cc() -> list[str] | None:
    env = os.environ.get("CC")
    candidates = [env] if env else []
    candidates += ["cc", "gcc", "clang"] if os.name != "nt" else ["cl", "gcc", "clang", "cc"]
    for name in candidates:
        if name and shutil.which(name):
            return [name]
    return None


def needs_dl(source: Path) -> bool:
    """M14 capability packs: generated C carries a link marker when
    the program uses native declarations / HTTPS / SQLite packs.
    -ldl is only needed on Linux with glibc < 2.34 (dlopen moved
    into libc); adding it where the marker exists is harmless on
    newer glibc and keeps one code path."""
    try:
        with source.open("rb") as fh:
            return b"NOD3-LINK: dl" in fh.read(4096)
    except OSError:
        return False


def cc_compile(cc: list[str], source: Path, output: Path) -> int:
    if Path(cc[0]).name.lower() in ("cl", "cl.exe"):
        cmd = cc + ["/nologo", "/O2", "/std:c11", f"/I{ROOT / 'include'}",
                    str(source), f"/Fe:{output}"]
    else:
        cmd = cc + ["-O2", "-std=c11", "-Wall", "-Wextra",
                    f"-I{ROOT / 'include'}", str(source), "-o", str(output)]
        if os.name != "nt":
            cmd.append("-lm")
            if sys.platform.startswith("linux") and needs_dl(source):
                cmd.append("-ldl")
        else:
            cmd.append("-lws2_32")  # M10 sockets (MSVC: runtime pragma)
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


def wasm_build(source: Path) -> int:
    """General C11 -> WebAssembly/WASI. Needs emcc or clang+wasi-libc
    sysroot (tools/wasm_target.py); without one this is a defined
    error with probe evidence, never a fake .wasm."""
    sys.path.insert(0, str(ROOT / "tools"))
    import wasm_target
    toolchain = wasm_target.detect_toolchain()
    if toolchain is None:
        print("nod3: no WebAssembly toolchain found", file=sys.stderr)
        for line in wasm_target.evidence():
            print(f"nod3:   {line}", file=sys.stderr)
        print("nod3: install wasi-sdk or Emscripten, see BUILDING.md",
              file=sys.stderr)
        return 2
    if ensure_compiler() != 0:
        return 2
    BUILD.mkdir(exist_ok=True)
    generated = BUILD / (source.stem + ".c")
    rc = subprocess.run([str(NOD3C), "--general", str(source),
                         str(generated)], env=ENV).returncode
    if rc != 0:
        return rc
    program = BUILD / (source.stem + ".wasm")
    cmd = wasm_target.build_wasm(toolchain, generated, program)
    print(f"nod3: building wasm with {toolchain['describe']} ...",
          file=sys.stderr)
    rc = subprocess.run(cmd).returncode
    if rc == 0:
        print(f"nod3: built {program}", file=sys.stderr)
    return rc


def main(argv: list[str]) -> int:
    if len(argv) >= 2 and argv[1] == "pkg":
        sys.path.insert(0, str(ROOT / "tools"))
        import nod3pkg
        return nod3pkg.main(["nod3pkg", *argv[2:]])
    if len(argv) < 3 or argv[1] not in ("check", "build", "run", "wasm"):
        print(__doc__.strip(), file=sys.stderr)
        return 2
    command, source = argv[1], Path(argv[2])
    if not source.exists():
        print(f"nod3: source not found: {source}", file=sys.stderr)
        return 2
    if command == "wasm":
        return wasm_build(source)
    if ensure_compiler() != 0:
        return 2
    if command == "check":
        return subprocess.run([str(NOD3C), "--check", str(source)], env=ENV).returncode
    BUILD.mkdir(exist_ok=True)
    generated = BUILD / (source.stem + ".c")
    rc = subprocess.run([str(NOD3C), "--general", str(source), str(generated)], env=ENV).returncode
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
