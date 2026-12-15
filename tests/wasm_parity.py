#!/usr/bin/env python3
"""M11 WebAssembly/WASI parity harness.

Builds parity-corpus programs through the General C11 backend to
.wasm (emcc standalone-WASI, or clang + wasi-libc sysroot) and runs
them under wasmtime/wasmer/Node WASI, comparing stdout, exit code and
declared output files against tests/parity/manifest.json.

Cases excluded, with reasons (declared in docs/TARGETS.md): network/HTTP
fixture cases and system_run (WASI preview 1 has no sockets/process:
try_tcp_* = network_unsupported, try_run = process_unsupported), and
unicode_filename (host-filesystem encoding case), and
std_sqlite_pack (M14 runtime-loaded system library; WASI has no
dlopen, sqlite_unavailable by design). Everything else --
core language, closures, std data/system modules, file I/O under the
preopened workdir, env/args/stdin, package import -- must match.

When no toolchain or no runtime is present this prints the probe
evidence and a defined SKIP (exit 0; SKIPPED is not PASS, same rule
as the native parity side). --require turns SKIP into exit 1.

Usage: python3 tests/wasm_parity.py [--require]
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import wasm_target  # noqa: E402

EXCLUDED = {
    "network_errors": "WASI preview 1 has no sockets (network_unsupported)",
    "network_tcp": "WASI preview 1 has no sockets (network_unsupported)",
    "std_http": "WASI preview 1 has no sockets (network_unsupported)",
    "network_server": "WASI preview 1 has no sockets (network_unsupported)",
    "network_server_errors": "WASI preview 1 has no sockets (network_unsupported)",
    "std_http_server": "WASI preview 1 has no sockets (network_unsupported)",
    "system_run": "WASI preview 1 has no processes (process_unsupported)",
    "unicode_filename": "host filesystem filename-encoding case",
    # M14 packs: SQLite/TLS/native load system libraries at runtime;
    # WASI preview 1 has no dlopen, so sqlite_available() is false
    # there by design (defined unavailable, docs/sqlite.md). The
    # array pack (std_ml_pack) is pure C11 and must PASS.
    "std_sqlite_pack": "WASI preview 1 has no dlopen (sqlite_unavailable)",
}
NOD3C = ROOT / "build_general" / ("nod3c.exe" if os.name == "nt" else "nod3c")


def ensure_nod3c() -> None:
    sources = [ROOT / "src/nod3c.c", *sorted((ROOT / "src").glob("*.h")),
               *sorted((ROOT / "include").glob("*.h"))]
    if NOD3C.exists() and all(
            s.stat().st_mtime <= NOD3C.stat().st_mtime for s in sources):
        return
    cc = os.environ.get("CC") or next(
        (c for c in ("cc", "gcc", "clang") if shutil.which(c)), None)
    if not cc:
        raise RuntimeError("no host C11 compiler to build nod3c")
    NOD3C.parent.mkdir(parents=True, exist_ok=True)
    cmd = [cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
           f"-I{ROOT / 'include'}", str(ROOT / "src/nod3c.c"),
           "-o", str(NOD3C)]
    if os.name != "nt":
        cmd.append("-lm")
    subprocess.run(cmd, check=True)


def normalize(text: str) -> str:
    return text.replace("\r\n", "\n").replace("\r", "\n")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--require", action="store_true",
                    help="exit 1 instead of SKIP when toolchain absent")
    args = ap.parse_args()

    toolchain = wasm_target.detect_toolchain()
    runtime = wasm_target.detect_runtime()
    if toolchain is None or runtime is None:
        print("WASM parity: SKIPPED (not PASS) -- missing "
              + ("toolchain" if toolchain is None else "runtime"))
        for line in wasm_target.evidence():
            print(f"  evidence: {line}")
        print("  to run for real: install wasi-sdk (or Emscripten) and "
              "wasmtime/Node, see BUILDING.md 'WebAssembly'.")
        return 1 if args.require else 0

    print(f"toolchain: {toolchain['describe']}")
    print(f"runtime:   {runtime['describe']}")
    ensure_nod3c()
    manifest = json.loads(
        (ROOT / "tests/parity/manifest.json").read_text(encoding="utf-8"))
    cases = manifest["cases"]
    passed = failed = skipped = 0
    with tempfile.TemporaryDirectory(prefix="nod3_wasm_") as tmp:
        base = Path(tmp)
        for case in cases:
            if case["id"] in EXCLUDED or case.get("fixture_server"):
                skipped += 1
                print(f"{case['id']:28} SKIPPED ({EXCLUDED.get(case['id'], 'fixture server')})")
                continue
            work = base / case["id"]
            run_dir = work / "run"
            run_dir.mkdir(parents=True)
            for name, content in (case.get("fixtures") or {}).items():
                target = run_dir / name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text(content, encoding="utf-8")
            source = (ROOT / case["file"]).resolve()
            c_file, wasm = work / "program.c", work / "program.wasm"
            p = subprocess.run([str(NOD3C), "--general", str(source),
                                str(c_file)], text=True,
                               capture_output=True, timeout=60)
            if p.returncode != 0:
                failed += 1
                print(f"{case['id']:28} FAIL nod3c: {p.stderr.strip()}")
                continue
            cmd = wasm_target.build_wasm(toolchain, c_file, wasm)
            p = subprocess.run(cmd, text=True, capture_output=True,
                               timeout=180)
            if p.returncode != 0 or not wasm.exists():
                failed += 1
                print(f"{case['id']:28} FAIL wasm build: "
                      f"{p.stderr.strip()[:400]}")
                continue
            env = dict(os.environ)
            env.update(case.get("env") or {})
            try:
                p = wasm_target.run_wasm(runtime, wasm, run_dir,
                                         case.get("args") or [],
                                         case.get("stdin"), env)
            except subprocess.TimeoutExpired:
                failed += 1
                print(f"{case['id']:28} FAIL timeout")
                continue
            files_ok = all(
                (run_dir / name).exists()
                and (run_dir / name).read_text(
                    encoding="utf-8", errors="replace") == content
                for name, content in (case.get("expected_files")
                                      or {}).items())
            ok = (normalize(p.stdout) == case["expected_stdout"]
                  and p.returncode == case.get("expected_exit", 0)
                  and files_ok)
            if ok:
                passed += 1
                print(f"{case['id']:28} PASS")
            else:
                failed += 1
                print(f"{case['id']:28} FAIL exit={p.returncode} "
                      f"stdout={normalize(p.stdout)!r} "
                      f"expected={case['expected_stdout']!r} "
                      f"stderr={p.stderr.strip()[:200]!r}")
    print(f"\nWASM {passed} PASS, {failed} FAIL, {skipped} SKIPPED "
          f"of {len(cases)} corpus cases")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
