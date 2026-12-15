#!/usr/bin/env python3
"""Differential parity harness: General C11 (reference) vs PE64 IR79 (native).

General side always runs. Native side runs only on Windows with a unified
compiler configured via $NOD3_UNIFIED or build_general/unified/nod3c_unified.exe;
otherwise every case is native=SKIPPED (never a fake PASS).

Parity = stdout (CRLF-normalized), exit code, declared output files.
Error message text is NOT part of parity (see docs/TARGETS.md).

Usage:
    python3 tests/parity/run_parity.py [--json PATH] [--manifest PATH]
Exit code: 0 iff General matches the manifest everywhere and, when the
native side ran, every non-declared-divergence case matches too.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import pathlib
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
PARITY_DIR = pathlib.Path(__file__).resolve().parent
NOD3C = ROOT / "build_general" / ("nod3c.exe" if os.name == "nt" else "nod3c")
TIMEOUT = int(os.environ.get("NOD3_PARITY_TIMEOUT", "60"))
# CI #22: pin std lookup to the repo root for compiler subprocesses
# (program runs keep their own env via execute()).
COMPILE_ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
# Official native profile (docs/TARGETS.md): IR79 combined auto-GC + ASLR + unwind.
NATIVE_FLAG = "--ir79-native-auto-gc-aslr-unwind"


def cc_command(source: pathlib.Path, output: pathlib.Path) -> list[str]:
    """Portable C11 compile command: $CC, else cc/gcc/clang, else MSVC cl."""
    cc = os.environ.get("CC") or next(
        (c for c in ("cc", "gcc", "clang", "cl") if shutil.which(c)), None)
    if not cc:
        raise RuntimeError("no C11 compiler found (set CC)")
    if pathlib.Path(cc).name.lower() in ("cl", "cl.exe"):
        return [cc, "/nologo", "/O2", "/std:c11", "/W4",
                "/I" + str(ROOT / "include"), str(source), "/Fe:" + str(output)]
    cmd = [cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
           "-I" + str(ROOT / "include"), str(source), "-o", str(output)]
    if os.name != "nt":
        cmd.append("-pthread")  # thread pack (NOD3-LINK marker)
        cmd.append("-lm")
        cmd.append("-ldl") if sys.platform.startswith("linux") else None  # M14 packs
    else:
        # M10: General runtime sockets need Winsock on MinGW/Clang
        # (MSVC gets it from the #pragma comment in the runtime).
        cmd.append("-lws2_32")
    return cmd


def run(cmd, cwd, stdin=None, env=None):
    return subprocess.run([str(c) for c in cmd], cwd=cwd, input=stdin,
                          text=True, encoding="utf-8", errors="replace",
                          capture_output=True, timeout=TIMEOUT,
                          env=COMPILE_ENV if env is None else env)


def normalize(text: str) -> str:
    return text.replace("\r\n", "\n").replace("\r", "\n")


def ensure_nod3c() -> None:
    if NOD3C.exists():
        # Rebuild when compiler/runtime sources are newer than the
        # binary, so a stale local nod3c cannot fake parity results.
        built = NOD3C.stat().st_mtime
        sources = [ROOT / "src" / "nod3c.c",
                   *sorted((ROOT / "src").glob("*.h")),
                   *sorted((ROOT / "include").glob("*.h"))]
        if all(s.stat().st_mtime <= built for s in sources):
            return
    NOD3C.parent.mkdir(parents=True, exist_ok=True)
    p = run(cc_command(ROOT / "src" / "nod3c.c", NOD3C), cwd=ROOT)
    if p.returncode != 0:
        raise RuntimeError(f"building nod3c failed:\n{p.stdout}\n{p.stderr}")


def find_unified() -> pathlib.Path | None:
    """Native side is Windows-only: PE64 executables must actually run."""
    if os.name != "nt":
        return None
    env = os.environ.get("NOD3_UNIFIED")
    if env and pathlib.Path(env).exists():
        return pathlib.Path(env)
    for default in (ROOT / "build_general" / "unified" / "nod3c_unified.exe",
                    ROOT / "build_general" / "nod3c_unified.exe"):
        if default.exists():
            return default
    return None


def prepare_workdir(case: dict, work: pathlib.Path) -> None:
    for name, content in (case.get("fixtures") or {}).items():
        target = work / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(content, encoding="utf-8")


def collect_files(case: dict, work: pathlib.Path) -> dict:
    out = {}
    for name in (case.get("expected_files") or {}):
        target = work / name
        out[name] = (target.read_text(encoding="utf-8", errors="replace")
                     if target.exists() else None)
    return out


def fixture_client(case: dict, work: pathlib.Path, result: dict) -> None:
    """M13 server cases: the program listens on an ephemeral port and
    writes it to fixture_client.port_file in its working directory;
    this thread connects, sends fixture_client.send, and reads until
    the program closes. Deterministic (no fixed port, no race with
    the bind), and identical for the General and native runs."""
    spec = case["fixture_client"]
    port_file = work / spec.get("port_file", "port.txt")
    deadline = time.time() + TIMEOUT
    port = None
    while time.time() < deadline:
        try:
            port = int(port_file.read_text(encoding="utf-8").strip())
            break
        except (OSError, ValueError):
            time.sleep(0.05)
    if port is None:
        result["client_received"] = None
        result["client_error"] = "port file never appeared"
        return
    try:
        with socket.create_connection(("127.0.0.1", port),
                                      timeout=TIMEOUT) as sock:
            sock.sendall(spec.get("send", "").encode("utf-8"))
            data = b""
            while True:
                chunk = sock.recv(4096)
                if not chunk:
                    break
                data += chunk
        result["client_received"] = normalize(
            data.decode("utf-8", errors="replace"))
    except OSError as exc:
        result["client_received"] = None
        result["client_error"] = str(exc)


def execute(case: dict, exe: pathlib.Path, work: pathlib.Path) -> dict:
    prepare_workdir(case, work)
    env = dict(os.environ)
    env.update(case.get("env") or {})
    client_result: dict = {}
    client_thread = None
    if case.get("fixture_client"):
        client_thread = threading.Thread(
            target=fixture_client, args=(case, work, client_result),
            daemon=True)
        client_thread.start()
    p = run([exe, *(case.get("args") or [])], cwd=work,
            stdin=case.get("stdin"), env=env)
    if client_thread is not None:
        client_thread.join(timeout=TIMEOUT)
    result = {"stdout": normalize(p.stdout), "exit": p.returncode,
              "stderr": normalize(p.stderr),
              "files": collect_files(case, work)}
    result.update(client_result)
    return result


def matches(case: dict, result: dict, side: str = "general") -> bool:
    expected = case["expected_stdout"]
    if side == "general" and os.name == "nt":
        # Platform-declared General behavior (e.g. UTF-8 filename via fopen
        # on Windows ANSI codepage). Native keeps the canonical expected.
        expected = case.get("general_expected_stdout_windows", expected)
    if result["stdout"] != expected:
        return False
    if result["exit"] != case.get("expected_exit", 0):
        return False
    for name, content in (case.get("expected_files") or {}).items():
        if result["files"].get(name) != content:
            return False
    if "expected_client_received" in case:
        if result.get("client_received") != case["expected_client_received"]:
            return False
    return True


def run_general(case: dict, source: pathlib.Path, work: pathlib.Path) -> dict:
    c_file = work / "program.c"
    exe = work / ("program.exe" if os.name == "nt" else "program")
    p = run([NOD3C, "--general", source, c_file], cwd=work)
    if p.returncode != 0:
        return {"status": "FAIL", "stage": "nod3c --general",
                "stdout": "", "exit": None, "stderr": normalize(p.stderr),
                "files": {}}
    p = run(cc_command(c_file, exe), cwd=work)
    if p.returncode != 0:
        return {"status": "FAIL", "stage": "cc",
                "stdout": "", "exit": None, "stderr": normalize(p.stderr),
                "files": {}}
    result = execute(case, exe, work / "run")
    result["status"] = "PASS" if matches(case, result) else "FAIL"
    result["stage"] = "run"
    return result


def run_native(case: dict, source: pathlib.Path, work: pathlib.Path,
               unified: pathlib.Path | None) -> dict:
    if unified is None:
        return {"status": "SKIPPED", "stage": "no unified compiler / not Windows",
                "stdout": None, "exit": None, "stderr": "", "files": {}}
    exe = work / "program.exe"
    p = run([unified, NATIVE_FLAG, source, exe], cwd=work)
    if p.returncode != 0 or not exe.exists():
        result = {"status": "FAIL", "stage": f"unified {NATIVE_FLAG}",
                  "stdout": "", "exit": None,
                  "stderr": normalize(p.stdout + p.stderr) or f"(unified silent, exit={p.returncode}, exe_exists={exe.exists()})", "files": {}}
    else:
        result = execute(case, exe, work / "run")
        result["stage"] = "run"
        result["status"] = "PASS" if matches(case, result) else "FAIL"
    if result["status"] == "FAIL" and case.get("parity") == "declared_divergence":
        result["status"] = "DECLARED_DIVERGENCE"
    return result


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--manifest", default=str(PARITY_DIR / "manifest.json"))
    ap.add_argument("--json", default=None, help="also write JSON report here")
    args = ap.parse_args()

    manifest = json.loads(pathlib.Path(args.manifest).read_text(encoding="utf-8"))
    cases = manifest["cases"]
    ensure_nod3c()
    unified = find_unified()

    results = []
    with tempfile.TemporaryDirectory(prefix="nod3_parity_") as tmp:
        base = pathlib.Path(tmp)
        for case in cases:
            source = (ROOT / case["file"]).resolve()
            if not source.exists():
                raise RuntimeError(f"case {case['id']}: missing {case['file']}")
            gwork = base / case["id"] / "general"
            nwork = base / case["id"] / "native"
            (gwork / "run").mkdir(parents=True)
            (nwork / "run").mkdir(parents=True)
            server = None
            if case.get("fixture_server"):
                # M10: local TCP/HTTP fixture on an ephemeral port;
                # the program reads the port from the environment.
                sys.path.insert(0, str(PARITY_DIR))
                from fixture_server import FixtureServer
                server = FixtureServer().start()
                case = dict(case)
                case["env"] = {**(case.get("env") or {}),
                               "NOD3_TEST_PORT": str(server.port),
                               "NOD3_CLOSED_PORT": str(server.closed_port)}
            try:
                general = run_general(case, source, gwork)
                native = run_native(case, source, nwork, unified)
            finally:
                if server is not None:
                    server.stop()
            results.append({
                "id": case["id"], "file": case["file"],
                "parity": case.get("parity", "identical"),
                "divergence_reason": case.get("divergence_reason"),
                "expected_stdout": case["expected_stdout"],
                "expected_exit": case.get("expected_exit", 0),
                "general": general, "native": native,
                "source_sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
            })

    print(f"{'case':28} {'parity':22} {'general':8} native")
    for r in results:
        print(f"{r['id']:28} {r['parity']:22} {r['general']['status']:8} "
              f"{r['native']['status']}")
    g_pass = sum(r["general"]["status"] == "PASS" for r in results)
    n_pass = sum(r["native"]["status"] == "PASS" for r in results)
    n_skip = sum(r["native"]["status"] == "SKIPPED" for r in results)
    n_decl = sum(r["native"]["status"] == "DECLARED_DIVERGENCE" for r in results)
    n_fail = sum(r["native"]["status"] == "FAIL" for r in results)
    print(f"\nGeneral {g_pass}/{len(results)} PASS | native (IR79) "
          f"{n_pass} PASS, {n_decl} declared divergence, {n_fail} FAIL, "
          f"{n_skip} SKIPPED")
    if unified is None:
        print("Native side SKIPPED: needs Windows + unified compiler "
              "($NOD3_UNIFIED or build_general/unified/nod3c_unified.exe). "
              "SKIPPED is not PASS.")
    for r in results:
        for side in ("general", "native"):
            res = r[side]
            if res["status"] in ("FAIL", "DECLARED_DIVERGENCE"):
                print(f"\n[{r['id']}] {side} {res['status']} at {res['stage']}")
                print(f"  expected stdout={r['expected_stdout']!r} "
                      f"exit={r['expected_exit']}")
                print(f"  actual   stdout={res['stdout']!r} exit={res['exit']} "
                      f"files={res['files']!r}")
                if res["stderr"]:
                    print(f"  stderr: {res['stderr'][:2000]!r}")

    report = {"profile_native": "IR79", "native_flag": NATIVE_FLAG,
              "unified": str(unified) if unified else None,
              "cases": len(results), "general_pass": g_pass,
              "native_pass": n_pass, "native_declared_divergence": n_decl,
              "native_fail": n_fail, "native_skipped": n_skip,
              "results": results}
    if args.json:
        pathlib.Path(args.json).write_text(
            json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")
    ok = g_pass == len(results) and n_fail == 0
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
