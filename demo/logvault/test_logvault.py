#!/usr/bin/env python3
"""Scenario tests for logvault: NOD3 exe vs Python equivalent.

Every scenario runs the same commands in two fresh trees (one per
implementation) and asserts identical stdout, exit codes and file
trees. Serve is exercised over real HTTP on 127.0.0.1 with a finite
request budget. The agent variant runs under tools/nod3_agent.py
(audit + budgets) and a symlink-escape probe must be denied.

    python3 demo/logvault/test_logvault.py
"""
from __future__ import annotations

import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
FAILURES = []


def check(name: str, cond: bool, detail: str = "") -> None:
    print(f"{'ok  ' if cond else 'FAIL'} {name}"
          + (f" -- {detail}" if detail and not cond else ""))
    if not cond:
        FAILURES.append(name)


def build_nod3(tmp: Path) -> Path:
    exe = tmp / "logvault_n3"
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools/nod3.py"), "build",
         str(HERE / "logvault.n3"), "-o", str(exe)],
        capture_output=True, text=True, env=ENV, timeout=300)
    assert proc.returncode == 0, proc.stdout + proc.stderr
    return exe


def free_port() -> int:
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def tree_bytes(base: Path) -> dict:
    return {str(p.relative_to(base)): p.read_bytes()
            for p in sorted(base.rglob("*")) if p.is_file()}


def run_both(label, cmds, setup=None):
    """cmds: list of argv lists (or ('serve',) marker handled apart).
    Returns (nod3_dir, py_dir) kept alive by caller via tmp root."""
    results = []
    dirs = []
    for impl in ("nod3", "python"):
        work = Path(tempfile.mkdtemp(prefix=f"lv_{impl}_"))
        dirs.append(work)
        shutil.copytree(HERE / "sample/logs", work / "logs")
        if setup:
            setup(work)
        cmd_prefix = [str(NOD3_EXE)] if impl == "nod3" else \
            [sys.executable, str(HERE / "logvault.py")]
        transcript = []
        for argv in cmds:
            proc = subprocess.run(cmd_prefix + argv, cwd=work, env=ENV,
                                  capture_output=True, text=True,
                                  timeout=60)
            transcript.append((argv, proc.returncode, proc.stdout,
                               proc.stderr))
        results.append((transcript, tree_bytes(work)))
    same_out = results[0][0] == results[1][0]
    check(f"{label}: stdout/exit identical", same_out,
          f"\nnod3={results[0][0]}\npy={results[1][0]}")
    check(f"{label}: file trees identical",
          results[0][1] == results[1][1],
          f"\nnod3={sorted(results[0][1])}\npy={sorted(results[1][1])}")
    return dirs, results[0][0]


def serve_scenario():
    bodies = []
    stdouts = []
    for impl in ("nod3", "python"):
        work = Path(tempfile.mkdtemp(prefix=f"lv_serve_{impl}_"))
        shutil.copytree(HERE / "sample/logs", work / "logs")
        cmd_prefix = [str(NOD3_EXE)] if impl == "nod3" else \
            [sys.executable, str(HERE / "logvault.py")]
        subprocess.run(cmd_prefix + ["scan"], cwd=work, env=ENV,
                       capture_output=True, timeout=60)
        port = free_port()
        proc = subprocess.Popen(
            cmd_prefix + ["serve", "--port", str(port), "--max", "4"],
            cwd=work, env=ENV, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, text=True)
        got = []
        deadline = time.time() + 30
        for path in ("/health", "/", "/api/report", "/nope"):
            while True:
                try:
                    with urllib.request.urlopen(
                            f"http://127.0.0.1:{port}{path}",
                            timeout=5) as resp:
                        got.append((path, resp.status,
                                    resp.read().decode()))
                    break
                except urllib.error.HTTPError as e:
                    got.append((path, e.code, e.read().decode()))
                    break
                except OSError:
                    if time.time() > deadline:
                        raise
                    time.sleep(0.1)
        out, _ = proc.communicate(timeout=30)
        bodies.append(got)
        stdouts.append(out.replace(str(port), "PORT"))
    # 404 body is implementation-defined; status must match.
    norm = [[(p, s, b if s == 200 else "") for p, s, b in g]
            for g in bodies]
    check("serve: HTTP status/body identical (404 body exempt)",
          norm[0] == norm[1], f"\n{norm[0]}\n{norm[1]}")
    check("serve: stdout identical", stdouts[0] == stdouts[1],
          f"{stdouts}")


def agent_scenario(tmp: Path):
    work = tmp / "agent_work"
    (work / "data").mkdir(parents=True)
    (work / "out").mkdir()
    shutil.copytree(HERE / "sample/logs", work / "data",
                    dirs_exist_ok=True)
    snap = tmp / "agent_snap.json"
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools/nod3_agent.py"), "run",
         "--workdir", str(work), "--snapshot", str(snap),
         str(HERE / "logvault_agent.n3")],
        capture_output=True, text=True, env=ENV, timeout=300)
    check("agent: runs under intent budgets", proc.returncode == 0,
          proc.stdout + proc.stderr)
    report = json.loads((work / "out/report.json").read_text())
    check("agent: report correct", report["lines"] == 10
          and report["levels"]["ERROR"] == 4, str(report))
    audit = json.loads(snap.read_text()).get("audit", [])
    check("agent: audit log recorded effects", len(audit) > 0,
          str(audit))
    # Symlink inside data/ pointing outside must be denied.
    secret = tmp / "secret.log"
    secret.write_text("2026-12-12T00:00:00 ERROR x leaked\n")
    link = work / "data/evil.log"
    try:
        link.symlink_to(secret)
    except OSError:
        print("skip agent symlink probe (cannot symlink)")
        return
    proc2 = subprocess.run(
        [sys.executable, str(ROOT / "tools/nod3_agent.py"), "run",
         "--workdir", str(work), "--snapshot", str(tmp / "snap2.json"),
         str(HERE / "logvault_agent.n3")],
        capture_output=True, text=True, env=ENV, timeout=300)
    leaked = "leaked" in proc2.stdout or \
        "leaked" in (work / "out/report.json").read_text()
    check("agent: symlink escape denied, secret not in report",
          not leaked, proc2.stdout + proc2.stderr)


def main() -> int:
    global NOD3_EXE
    with tempfile.TemporaryDirectory(prefix="logvault_test_") as t:
        tmp = Path(t)
        NOD3_EXE = build_nod3(tmp)
        run_both("help", [[], ["scan", "-h"], ["bogus"],
                          ["scan", "--top", "0"], ["scan", "--nope"]])
        run_both("scan+backup+verify+report",
                 [["scan"], ["backup"], ["backup"], ["verify"],
                  ["report"], ["scan", "--top", "1"]])
        run_both("dry-run writes nothing",
                 [["backup", "--dry-run"], ["verify"]])
        run_both("traversal denied",
                 [["scan", "--dir", "../logs"],
                  ["backup", "--dest", "../evil"],
                  ["report", "--in", "/etc/passwd"]])
        run_both("missing inputs",
                 [["scan", "--dir", "nope"], ["verify"],
                  ["report"]])

        def tamper(work: Path):
            pass
        dirs, _ = run_both("backup then tamper",
                           [["backup"]], setup=tamper)
        # Tamper both trees identically, then verify must agree.
        transcripts = []
        for impl, work in zip(("nod3", "python"), dirs):
            bak = work / "backup/app.log.bak"
            bak.write_text(bak.read_text() + "tampered\n")
            cmd = [str(NOD3_EXE)] if impl == "nod3" else \
                [sys.executable, str(HERE / "logvault.py")]
            proc = subprocess.run(cmd + ["verify"], cwd=work, env=ENV,
                                  capture_output=True, text=True,
                                  timeout=60)
            transcripts.append((proc.returncode, proc.stdout))
        check("verify: tampering detected identically",
              transcripts[0] == transcripts[1]
              and transcripts[0][0] == 1
              and "bad app.log" in transcripts[0][1],
              str(transcripts))
        serve_scenario()
        agent_scenario(tmp)
    print(f"\n{'ALL PASS' if not FAILURES else 'FAILURES: ' + str(FAILURES)}")
    return 1 if FAILURES else 0


NOD3_EXE: Path
if __name__ == "__main__":
    raise SystemExit(main())
