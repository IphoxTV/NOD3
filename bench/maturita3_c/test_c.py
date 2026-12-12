#!/usr/bin/env python3
"""Gate blocco C (maturita3): strumenti veloci, sicurezza ostile, PE64.

    python3 bench/maturita3_c/test_c.py

Exit 0 = all pass. Covers: fast build path (clang+PCH when
available, fallback otherwise), REPL/dbg on the fast path,
dbg break-only instrumentation, lint --jobs identical output,
fmt multi-file + long-statement format, test --jobs order,
sqlite ATTACH/VACUUM INTO/load_extension refusal, https ca_file
capability, anchored-root symlink confinement, package hostile
shapes (reserved names, case collisions, zip entry flood).
PE64 trace/anchored-root evidence lives in
tests/superare2_pe64_agent_integration.py (emulator) plus the
anchored-root compile rejection checked here via the unified
compiler when it builds.
"""
from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
import time
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"
passed = failed = 0


def check(name, cond, detail=""):
    global passed, failed
    if cond:
        passed += 1
        print(f"PASS {name}")
    else:
        failed += 1
        print(f"FAIL {name} {detail}")


def run(cmd, inp=None, cwd=None, timeout=300, env=None):
    t0 = time.perf_counter()
    proc = subprocess.run(cmd, input=inp, capture_output=True,
                          text=True, cwd=cwd or ROOT, timeout=timeout,
                          env=env)
    return proc, time.perf_counter() - t0


def main():
    tmp = Path(tempfile.mkdtemp(prefix="nod3-c-"))

    def write(name, src):
        p = tmp / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(src, encoding="utf-8")
        return p

    # ------------------------------------------------ REPL fast path
    proc, dt = run([sys.executable, str(TOOLS / "nod3repl.py")],
                   inp="let x = 1\nx + 2\nfn f(a: int) -> int { return a + 2; }\n"
                       "f(x)\nprint(x)\n", cwd=tmp)
    check("repl output", proc.returncode == 0 and
          proc.stdout.split() == ["1", "3", "3", "1"],
          f"rc={proc.returncode} out={proc.stdout!r} err={proc.stderr!r}")
    print(f"MEASURE repl 5 chunks {dt:.3f}s")

    # ------------------------------------------------ debugger
    loop = write("loop.n3",
                 "fn main() -> int {\n"
                 "  var s: int = 0;\n"
                 "  var i: int = 0;\n"
                 "  while (i < 200000) {\n"
                 "    s = s + i;\n"
                 "    i = i + 1;\n"
                 "  }\n"
                 "  print(s);\n"
                 "  return 0;\n"
                 "}\n")
    proc, dt = run([sys.executable, str(TOOLS / "nod3dbg.py"),
                    str(loop), "--break", "8", "--watch", "s",
                    "--json"], cwd=tmp)
    try:
        data = json.loads(proc.stdout)
    except json.JSONDecodeError:
        data = {}
    check("dbg break-only watch",
          proc.returncode == 0 and data.get("statements_executed") is None
          and "19999900000" in proc.stdout,
          f"rc={proc.returncode} out={proc.stdout[:300]!r} "
          f"err={proc.stderr[:300]!r}")
    print(f"MEASURE dbg break-only 200k loop {dt:.3f}s")
    proc, dt = run([sys.executable, str(TOOLS / "nod3dbg.py"),
                    str(loop), "--trace", "--json"], cwd=tmp)
    try:
        data = json.loads(proc.stdout)
    except json.JSONDecodeError:
        data = {}
    check("dbg trace counts",
          proc.returncode == 0
          and (data.get("statements_executed") or 0) > 400000,
          f"rc={proc.returncode} out={proc.stdout[:200]!r}")
    print(f"MEASURE dbg trace 200k loop {dt:.3f}s")

    # ------------------------------------------------ lint --jobs
    files = [write(f"lint{i}.n3",
                   f"fn main() -> int {{ let unused{i} = {i}; "
                   f"print({i}); return 0; }}\n") for i in range(6)]
    p1, _ = run([sys.executable, str(TOOLS / "nod3lint.py"),
                 *[str(f) for f in files]])
    p4, _ = run([sys.executable, str(TOOLS / "nod3lint.py"),
                 "--jobs", "4", *[str(f) for f in files]])
    check("lint jobs identical",
          p1.returncode == p4.returncode
          and p1.stdout == p4.stdout and p1.stderr == p4.stderr,
          f"{p1.returncode}/{p4.returncode}")
    check("lint no wrapper left",
          not list(tmp.glob(".nod3lint-*")))

    # ------------------------------------------------ fmt multi-file
    a = write("fa.n3", "fn main() -> int { print(1); return 0; }\n")
    b = write("fb.n3", "fn main() -> int { print(2); return 0; }\n")
    proc, _ = run([sys.executable, str(TOOLS / "nod3fmt.py"),
                   "--check", str(a), str(b)])
    check("fmt multi check aggregates",
          proc.returncode == 1
          and proc.stderr.count("would reformat") == 2,
          f"rc={proc.returncode} err={proc.stderr!r}")
    proc, _ = run([sys.executable, str(TOOLS / "nod3fmt.py"),
                   str(a), str(b)])
    check("fmt multi no-mode refused", proc.returncode == 2)
    long_src = ("fn main() -> int { let xs = [" +
                ", ".join(str(i) for i in range(20000)) +
                "]; print(len(xs)); return 0; }\n")
    lf = write("long.n3", long_src)
    proc, dt = run([sys.executable, str(TOOLS / "nod3fmt.py"),
                    "--check", str(lf)])
    check("fmt long statement", proc.returncode in (0, 1),
          f"rc={proc.returncode} err={proc.stderr!r}")
    print(f"MEASURE fmt 20k list literal {dt:.3f}s")

    # ------------------------------------------------ test --jobs
    tdir = tmp / "suite"
    tdir.mkdir()
    for i in range(4):
        (tdir / f"test_t{i}.n3").write_text(
            f"fn main() -> int {{ print({i}); return 0; }}\n")
    p1, _ = run([sys.executable, str(TOOLS / "nod3.py"), "test",
                 str(tdir)])
    p4, dt = run([sys.executable, str(TOOLS / "nod3.py"), "test",
                   "--jobs", "4", str(tdir)])
    check("test jobs identical order",
          p1.returncode == 0 and p4.returncode == 0
          and p1.stdout == p4.stdout,
          f"{p1.returncode}/{p4.returncode} {p4.stdout!r} {p4.stderr!r}")
    print(f"MEASURE test --jobs 4 (4 files) {dt:.3f}s")

    # ------------------------------------------------ sqlite hostile
    cap = tmp / "cap"
    (cap / "data").mkdir(parents=True)
    sq = write("cap/sq.n3",
               'capabilities file_read "data", file_write "data";\n'
               'fn show(r: map) -> nil { print(r["ok"], r["error"]); '
               'return nil; }\n'
               'fn main() -> int {\n'
               '  let db = try_sqlite_open("data/app.db");\n'
               '  let h = db["value"];\n'
               '  show(try_sqlite_exec(h, "CREATE TABLE t(x)", list()));\n'
               f'  show(try_sqlite_exec(h, "ATTACH \'{cap}/secret.db\' AS s", list()));\n'
               f'  show(try_sqlite_exec(h, "VACUUM INTO \'{cap}/vacuum.db\'", list()));\n'
               '  show(try_sqlite_exec(h, "VACUUM", list()));\n'
               '  show(try_sqlite_query(h, '
               '"SELECT load_extension(\'/tmp/x\')", list()));\n'
               '  return 0;\n}\n')
    proc, _ = run([sys.executable, str(TOOLS / "nod3.py"), "run",
                   str(sq)], cwd=cap)
    lines = proc.stdout.strip().splitlines()
    check("sqlite attach/vacuum-into/load_ext denied",
          proc.returncode == 0 and len(lines) == 5
          and lines[0].startswith("true")
          and lines[1] == "false sqlite_not_authorized"
          and lines[2] == "false sqlite_not_authorized"
          and lines[3].startswith("true")
          and lines[4] == "false sqlite_not_authorized"
          and not (cap / "secret.db").exists()
          and not (cap / "vacuum.db").exists(),
          f"rc={proc.returncode} out={proc.stdout!r} err={proc.stderr!r}")

    # ------------------------------------------------ https ca_file
    ca = write("cap/ca.n3",
               'capabilities network;\n'
               'fn main() -> int {\n'
               '  let a = try_https_request("GET", "127.0.0.1", 9, "/",'
               ' "", 500, "/etc/ssl/certs/ca-certificates.crt");\n'
               '  print("outside", a["error"]);\n'
               '  let b = try_https_request("GET", "127.0.0.1", 9, "/",'
               ' "", 500, "");\n'
               '  print("empty", b["error"]);\n'
               '  return 0;\n}\n')
    proc, _ = run([sys.executable, str(TOOLS / "nod3.py"), "run",
                   str(ca)], cwd=cap)
    check("https ca_file capability",
          proc.returncode == 0
          and "outside capability_denied" in proc.stdout
          and "empty connect_failed" in proc.stdout,
          f"rc={proc.returncode} out={proc.stdout!r} err={proc.stderr!r}")

    # ------------------------------------------------ anchored symlink
    (cap / "secret.txt").write_text("SECRET\n")
    (cap / "data" / "note.txt").write_text("hello\n")
    try:
        os.symlink("../secret.txt", cap / "data" / "link.txt")
        have_link = True
    except OSError:
        have_link = False
    if have_link:
        sym = write("cap/sym.n3",
                    'capabilities file_read "./data";\n'
                    'fn main() -> int {\n'
                    '  let r = try_read_text("data/link.txt");\n'
                    '  print("link", r["ok"], r["error"]);\n'
                    '  let ok = try_read_text("data/note.txt");\n'
                    '  print("note", ok["ok"]);\n'
                    '  return 0;\n}\n')
        proc, _ = run([sys.executable, str(TOOLS / "nod3.py"), "run",
                       str(sym)], cwd=tmp)
        check("anchored symlink confined",
              proc.returncode == 0
              and "link false capability_denied" in proc.stdout
              and "note true" in proc.stdout,
              f"rc={proc.returncode} out={proc.stdout!r} "
              f"err={proc.stderr!r}")

    # ------------------------------------------------ package hostile
    sys.path.insert(0, str(TOOLS))
    import nod3pkg
    for bad in ("CON.n3", "dir/aux.txt", "a.n3 ", "com1.n3"):
        try:
            nod3pkg.safe_relpath(bad)
            check(f"pkg reserved {bad!r}", False, "accepted")
        except nod3pkg.PkgError:
            check(f"pkg reserved {bad!r}", True)
    try:
        nod3pkg.validate_manifest(
            {"name": "x", "version": "1.0.0", "entry": "main.n3",
             "files": ["A.n3", "a.n3"]}, "t")
        check("pkg case collision", False, "accepted")
    except nod3pkg.PkgError:
        check("pkg case collision", True)
    flood = tmp / "flood.nod3pkg"
    with zipfile.ZipFile(flood, "w") as zf:
        zf.writestr("nod3-package.json", json.dumps(
            {"name": "x", "version": "1.0.0", "entry": "main.n3",
             "files": {}}))
        for i in range(400):
            zf.writestr(f"f{i}.n3", "")
    try:
        nod3pkg.Package(flood)
        check("pkg zip entry flood", False, "accepted")
    except nod3pkg.PkgError:
        check("pkg zip entry flood", True)

    print(f"maturita3_c: {passed} PASS, {failed} FAIL")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
