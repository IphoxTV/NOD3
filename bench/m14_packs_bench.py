#!/usr/bin/env python3
"""M14 pack benchmarks vs Python equivalents (local, no downloads).

    python3 bench/m14_packs_bench.py

SQLite: 10000 parameterized inserts in one transaction + aggregate
query, NOD3 std/sqlite.n3 vs Python sqlite3, same SQL, same rows.
HTTPS: 30 GETs against a local TLS server (self-signed cert, CA
verification on both sides), NOD3 std/https.n3 vs Python urllib.
Reports median wall time of the whole process (startup included,
declared) and the source lines of each equivalent program.
"""
from __future__ import annotations

import pathlib
import shutil
import socket
import ssl
import statistics
import subprocess
import sys
import tempfile
import threading
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3 as runner  # noqa: E402
sys.path.insert(0, str(ROOT / "tests"))
from m14_packs_integration import TlsServer  # noqa: E402

NOD3_SQLITE = """
import "std/sqlite.n3";
capabilities file_read, file_write;
fn main() -> int {
    let opened: map = sqlite_open("bench.db");
    let db: int = opened["value"];
    sqlite_exec(db, "CREATE TABLE t(id INTEGER PRIMARY KEY, name TEXT, v REAL)", list());
    sqlite_begin(db);
    var i: int = 0;
    while (i < 10000) {
        sqlite_exec(db, "INSERT INTO t(name, v) VALUES (?, ?)",
                    list("row", i * 1.5));
        i = i + 1;
    }
    sqlite_commit(db);
    let q: map = sqlite_query(db, "SELECT count(*) AS n, sum(v) AS s FROM t", list());
    print(q["value"][0]["n"], q["value"][0]["s"]);
    sqlite_close(db);
    return 0;
}
"""

PY_SQLITE = """
import sqlite3
db = sqlite3.connect("bench.db")
db.execute("CREATE TABLE t(id INTEGER PRIMARY KEY, name TEXT, v REAL)")
db.executemany("INSERT INTO t(name, v) VALUES (?, ?)",
               [("row", i * 1.5) for i in range(10000)])
db.commit()
n, s = db.execute("SELECT count(*), sum(v) FROM t").fetchone()
print(n, s)
db.close()
"""


def nod3_https(port: int, cert: pathlib.Path) -> str:
    return f"""
import "std/https.n3";
capabilities network;
fn main() -> int {{
    var i: int = 0;
    var total: int = 0;
    while (i < 30) {{
        let r: map = https_get_ca("https://localhost:{port}/", 5000,
                                  "{cert}");
        assert(r["ok"], "https failed");
        total = total + len(r["value"]["body"]);
        i = i + 1;
    }}
    print(total);
    return 0;
}}
"""


def py_https(port: int, cert: pathlib.Path) -> str:
    return f"""
import ssl, urllib.request
ctx = ssl.create_default_context(cafile="{cert}")
total = 0
for _ in range(30):
    with urllib.request.urlopen("https://localhost:{port}/",
                                context=ctx, timeout=5) as resp:
        total += len(resp.read())
print(total)
"""


def build_nod3(tmp: pathlib.Path, name: str, source: str) -> pathlib.Path:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    generated = tmp / f"{name}.c"
    subprocess.run([str(runner.NOD3C), "--general", str(src),
                    str(generated)], check=True, capture_output=True,
                   env=runner.ENV)
    program = tmp / (name + runner.EXE)
    cc = runner.find_cc()
    assert cc and runner.cc_compile(cc, generated, program) == 0
    return program


def bench(name: str, cmd: list[str], cwd: pathlib.Path,
          runs: int = 3) -> None:
    times, out = [], ""
    for run in range(runs):
        db = cwd / "bench.db"
        if db.exists():
            db.unlink()
        start = time.perf_counter()
        proc = subprocess.run(cmd, capture_output=True, text=True,
                              cwd=cwd, timeout=60)
        times.append(time.perf_counter() - start)
        out = proc.stdout.strip()
        assert proc.returncode == 0, (name, proc.stderr)
    print(f"{name:28} median {statistics.median(times):7.3f}s  out={out}")


def lines(source: str) -> int:
    return sum(1 for ln in source.strip().splitlines() if ln.strip())


def main() -> int:
    if runner.ensure_compiler() != 0:
        return 2
    with tempfile.TemporaryDirectory(prefix="nod3_m14_bench_") as tmp_name:
        tmp = pathlib.Path(tmp_name)
        nod3_sqlite = build_nod3(tmp, "bench_sqlite", NOD3_SQLITE)
        (tmp / "bench_sqlite.py").write_text(PY_SQLITE, encoding="utf-8")
        print(f"sqlite lines: nod3={lines(NOD3_SQLITE)} "
              f"python={lines(PY_SQLITE)}")
        bench("nod3 sqlite 10k insert", [str(nod3_sqlite)], tmp)
        bench("python sqlite3 10k insert",
              [sys.executable, str(tmp / "bench_sqlite.py")], tmp)

        openssl = shutil.which("openssl")
        if not openssl:
            print("https bench SKIP: openssl CLI absent")
            return 0
        cert, key = tmp / "cert.pem", tmp / "key.pem"
        subprocess.run(
            [openssl, "req", "-x509", "-newkey", "rsa:2048",
             "-keyout", str(key), "-out", str(cert), "-days", "2",
             "-nodes", "-subj", "/CN=localhost",
             "-addext", "subjectAltName=DNS:localhost"],
            check=True, capture_output=True)
        server = TlsServer(cert, key)
        server.start()
        nod3_src = nod3_https(server.port, cert)
        py_src = py_https(server.port, cert)
        nod3_prog = build_nod3(tmp, "bench_https", nod3_src)
        (tmp / "bench_https.py").write_text(py_src, encoding="utf-8")
        print(f"https lines: nod3={lines(nod3_src)} "
              f"python={lines(py_src)}")
        bench("nod3 https 30 GET", [str(nod3_prog)], tmp)
        bench("python urllib 30 GET",
              [sys.executable, str(tmp / "bench_https.py")], tmp)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
