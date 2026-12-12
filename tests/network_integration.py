#!/usr/bin/env python3
"""M10+M13 network/database integration gate (General backend, local only).

M13 adds binary byte I/O and TCP server (listen/accept) plus the
std/http one-request server, exercised with a Python client thread
against the NOD3 program's ephemeral port (read from its port file).

Starts the parity fixture server on 127.0.0.1 with an ephemeral port
and exercises real TCP/HTTP against it, including hostile responses
(malformed, oversized, slow, truncated, binary, redirect loop), plus
std/db.n3 persistence/escaping/corruption and the declared SQLite
stub. No external network is touched; DNS failure is reported but not
asserted exactly because resolver wildcarding varies by environment
(the deterministic error surface is covered by parity cases).

Usage: python3 tests/network_integration.py
Exit 0 iff every check passes. Bounded by subprocess timeouts.
"""
from __future__ import annotations

import os
import pathlib
import shutil
import socket
import subprocess
import sys
import threading
import time
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}  # CI #22: deterministic std lookup
sys.path.insert(0, str(ROOT / "tests" / "parity"))
from fixture_server import FixtureServer  # noqa: E402

NOD3C = ROOT / "build_general" / ("nod3c.exe" if os.name == "nt" else "nod3c")
CHECKS = 0


def cc_command(source: pathlib.Path, output: pathlib.Path) -> list[str]:
    cc = os.environ.get("CC") or next(
        (c for c in ("cc", "gcc", "clang", "cl") if shutil.which(c)), None)
    assert cc, "no C11 compiler found (set CC)"
    if pathlib.Path(cc).name.lower() in ("cl", "cl.exe"):
        return [cc, "/nologo", "/O2", "/std:c11", "/W4",
                "/I" + str(ROOT / "include"), str(source),
                "/Fe:" + str(output)]
    cmd = [cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
           "-I" + str(ROOT / "include"), str(source), "-o", str(output)]
    cmd.append("-lm" if os.name != "nt" else "-lws2_32")
    if os.name != "nt":
        cmd.append("-ldl") if sys.platform.startswith("linux") else None  # M14 packs
    return cmd


def run_program(name: str, source_text: str, work: pathlib.Path,
                env: dict) -> str:
    global CHECKS
    source = work / (name + ".n3")
    c_file = work / (name + ".c")
    exe = work / (name + (".exe" if os.name == "nt" else ""))
    source.write_text(source_text, encoding="utf-8")
    p = subprocess.run([str(NOD3C), "--general", str(source), str(c_file)],
                       cwd=ROOT, env=ENV, capture_output=True, text=True, timeout=60)
    assert p.returncode == 0, (name, "nod3c", p.stdout, p.stderr)
    p = subprocess.run(cc_command(c_file, exe), cwd=work,
                       capture_output=True, text=True, timeout=60)
    assert p.returncode == 0, (name, "cc", p.stdout, p.stderr)
    run_dir = work / (name + "_run")
    run_dir.mkdir(exist_ok=True)
    p = subprocess.run([str(exe)], cwd=run_dir, env=env,
                       capture_output=True, text=True, timeout=30)
    assert p.returncode == 0, (name, "run", p.returncode, p.stdout, p.stderr)
    CHECKS += 1
    return p.stdout.replace("\r\n", "\n")


def expect(name: str, actual: str, expected: str) -> None:
    global CHECKS
    assert actual == expected, (name, actual, expected)
    CHECKS += 1


def main() -> int:
    NOD3C.parent.mkdir(parents=True, exist_ok=True)
    p = subprocess.run(cc_command(ROOT / "src" / "nod3c.c", NOD3C),
                       cwd=ROOT, env=ENV, capture_output=True, text=True, timeout=120)
    assert p.returncode == 0, ("building nod3c", p.stdout, p.stderr)

    server = FixtureServer().start()
    env = dict(os.environ, NOD3_TEST_PORT=str(server.port),
               NOD3_CLOSED_PORT=str(server.closed_port))
    try:
        with tempfile.TemporaryDirectory(prefix="nod3_m10_") as tmp:
            work = pathlib.Path(tmp)

            out = run_program("tcp_hostile", """
capabilities network, env;
fn main() -> int {
    let port_num: int = try_parse_int(env("NOD3_TEST_PORT"))["value"];
    let closed: int = try_parse_int(env("NOD3_CLOSED_PORT"))["value"];
    print(try_tcp_connect("127.0.0.1", closed, 5000)["error"]);
    let conn: map = try_tcp_connect("127.0.0.1", port_num, 5000);
    let handle: int = conn["value"];
    print(try_tcp_send(handle, "", 1000)["value"]);
    print(try_tcp_recv(handle, 0, 1000)["error"]);
    print(try_tcp_recv(handle, 40000, 1000)["error"]);
    print(try_tcp_send(handle, "SLEEP\\n", 5000)["ok"]);
    print(try_tcp_recv(handle, 64, 300)["error"]);
    print(try_tcp_close(handle)["ok"]);
    print(try_tcp_recv(handle, 64, 1000)["error"]);
    let dns: map = try_tcp_connect("nod3-nonexistent.invalid", 80, 5000);
    if (dns["ok"]) {
        print("dns_wildcard_resolved");
        print(try_tcp_close(dns["value"])["ok"]);
    } else {
        print(dns["error"]);
    }
    return 0;
}
""", work, env)
            lines = out.splitlines()
            expect("tcp_hostile_prefix", "\n".join(lines[:8]),
                   "connect_failed\n0\ninvalid_size\ntoo_large\ntrue\n"
                   "timeout\ntrue\ninvalid_handle")
            # DNS: exact error is environment-dependent (wildcard
            # resolvers may even connect); anything defined is fine.
            assert lines[8] in ("dns_failed", "connect_failed", "timeout",
                                "dns_wildcard_resolved"), lines
            if lines[8] == "dns_wildcard_resolved":
                assert lines[9] == "true", lines
            print(f"dns probe: {lines[8]} (environment-dependent)")

            out = run_program("http_hostile", """
import "std/http.n3";
capabilities network, env;
fn main() -> int {
    let base: str = "http://127.0.0.1:" + env("NOD3_TEST_PORT");
    print(http_get(base + "/binary", 5000)["error"]);
    print(http_get(base + "/close-empty", 5000)["error"]);
    print(http_get(base + "/no-such-route", 5000)["value"]["status"]);
    print(http_get("http://127.0.0.1:99999/", 1000)["error"]);
    print(http_get("ftp://127.0.0.1/", 1000)["error"]);
    print(http_get("http://user@127.0.0.1/", 1000)["error"]);
    print(http_post(base + "/echo-post", "x", 0)["error"]);
    return 0;
}
""", work, env)
            expect("http_hostile", out,
                   "binary_unsupported\nmalformed_response\n404\n"
                   "invalid_url\ninvalid_url\ninvalid_url\n"
                   "invalid_timeout\n")

            out = run_program("db_hostile", """
import "std/db.n3";
capabilities file_read ".", file_write ".";
fn main() -> int {
    let db: map = db_open("hostile.txt")["value"];
    print(db_create_table(db, "t", list("v", "n"))["ok"]);
    print(db_create_table(db, "bad-name", list("v"))["error"]);
    print(db_create_table(db, "t2", list("v", "v"))["error"]);
    print(db_insert(db, "t", list("tab\\there\\nnewline\\\\back", 1.5))["value"]);
    print(db_insert(db, "t", list(nil, -2))["value"]);
    print(db_insert(db, "t", list(list(1), 3))["error"]);
    print(db_save(db)["ok"]);
    let again: map = db_open("hostile.txt")["value"];
    let rows: list = db_select(again, "t", map())["value"];
    print(len(rows), rows[0]["n"], rows[1]["v"], rows[1]["n"]);
    print(contains(rows[0]["v"], "\\t"), contains(rows[0]["v"], "\\n"));
    var bad: map = map();
    set(bad, "bogus_key", 1);
    print(db_select(again, "t", bad)["error"]);
    var bad_op: map = map();
    set(bad_op, "where_col", "v");
    set(bad_op, "where_op", "LIKE");
    set(bad_op, "where_value", "x");
    print(db_select(again, "t", bad_op)["error"]);
    print(try_write_text("corrupt.txt", "NOTADB\\n")["ok"]);
    print(db_open("corrupt.txt")["error"]);
    print(try_write_text("corrupt2.txt",
        "NOD3DB1\\nR\\tghost\\t1\\ts:x\\n")["ok"]);
    print(db_open("corrupt2.txt")["error"]);
    return 0;
}
""", work, env)
            expect("db_hostile", out,
                   "true\ninvalid_name\ninvalid_columns\n1\n2\n"
                   "unsupported_value\ntrue\n2 1.5 nil -2\ntrue true\n"
                   "invalid_query\ninvalid_query\ntrue\n"
                   "invalid_db_file\ntrue\ninvalid_db_file\n")

            # M14: real SQLite pack (system library) or the defined
            # sqlite_unavailable when the library is absent.
            out = run_program("sqlite_probe", """
import "std/sqlite.n3";
fn main() -> int {
    print(sqlite_available());
    if (sqlite_available()) {
        let db: int = sqlite_open(":memory:")["value"];
        sqlite_exec(db, "CREATE TABLE t(x)", list());
        sqlite_exec(db, "INSERT INTO t VALUES (?)", list(42));
        let rows: map = sqlite_query(db, "SELECT x FROM t", list());
        print(rows["value"][0]["x"]);
        sqlite_close(db);
    } else {
        print(sqlite_open("x.db")["error"]);
    }
    return 0;
}
""", work, env)
            expect("sqlite_probe", out,
                   "true\n42\n" if out.startswith("true")
                   else "false\nsqlite_unavailable\n")

            # M13: NOD3 server + Python client (ephemeral port file).
            def run_server_client(name, source_text, payload):
                global CHECKS
                source = work / (name + ".n3")
                c_file = work / (name + ".c")
                exe = work / (name + (".exe" if os.name == "nt" else ""))
                source.write_text(source_text, encoding="utf-8")
                p = subprocess.run([str(NOD3C), "--general", str(source),
                                    str(c_file)], cwd=ROOT, env=ENV,
                                   capture_output=True, text=True, timeout=60)
                assert p.returncode == 0, (name, "nod3c", p.stderr)
                p = subprocess.run(cc_command(c_file, exe), cwd=work,
                                   capture_output=True, text=True, timeout=60)
                assert p.returncode == 0, (name, "cc", p.stderr)
                run_dir = work / (name + "_run"); run_dir.mkdir(exist_ok=True)
                proc = subprocess.Popen([str(exe)], cwd=run_dir, env=env,
                                        stdout=subprocess.PIPE,
                                        stderr=subprocess.PIPE, text=True)
                received = {}
                def client():
                    port_file = run_dir / "port.txt"
                    deadline = time.time() + 20
                    while time.time() < deadline and not port_file.exists():
                        if proc.poll() is not None:
                            return
                        time.sleep(0.02)
                    port = int(port_file.read_text().strip())
                    with socket.create_connection(("127.0.0.1", port),
                                                  timeout=10) as s:
                        s.sendall(payload)
                        data = b""
                        while True:
                            chunk = s.recv(65536)
                            if not chunk:
                                break
                            data += chunk
                        received["data"] = data
                t = threading.Thread(target=client, daemon=True)
                t.start()
                out, err = proc.communicate(timeout=30)
                t.join(timeout=15)
                assert proc.returncode == 0, (name, proc.returncode, out, err)
                CHECKS += 1
                return out.replace("\r\n", "\n"), received.get("data", b"")

            out, data = run_server_client("tcp_server_m13", """
capabilities network, file_write ".";
fn main() -> int {
    let l: map = try_tcp_listen("127.0.0.1", 0);
    print(try_tcp_listen("127.0.0.1", l["value"]["port"])["error"]);
    print(try_write_text("port.txt", str(l["value"]["port"]))["ok"]);
    let c: map = try_tcp_accept(l["value"]["handle"], 10000);
    print(c["ok"]);
    print(try_tcp_recv(c["value"], 64, 5000)["value"]);
    print(try_tcp_send(c["value"], "pong\\n", 5000)["value"]);
    print(try_tcp_close(c["value"])["ok"],
          try_tcp_close(l["value"]["handle"])["ok"]);
    return 0;
}
""", b"ping\n")
            expect("tcp_server_m13_out", out,
                   "address_in_use\ntrue\ntrue\nping\n\n5\ntrue true\n")
            expect("tcp_server_m13_client", data.decode(), "pong\n")

            out, data = run_server_client("http_server_m13", """
import "std/http.n3";
capabilities network, file_write ".";
fn handler(req: map) -> any {
    if (req["path"] == "/echo") {
        return req["body"];
    }
    var r: map = map();
    set(r, "status", 404);
    set(r, "body", "nope");
    return r;
}
fn main() -> int {
    let l: map = try_tcp_listen("127.0.0.1", 0);
    print(try_write_text("port.txt", str(l["value"]["port"]))["ok"]);
    let r: map = http_serve_once(l["value"]["handle"], handler, 10000);
    print(r["ok"], r["value"]["method"], r["value"]["path"],
          r["value"]["status"]);
    print(try_tcp_close(l["value"]["handle"])["ok"]);
    return 0;
}
""", b"POST /echo HTTP/1.1\r\nHost: x\r\nContent-Length: 5\r\n\r\nhello")
            expect("http_server_m13_out", out,
                   "true\ntrue POST /echo 200\ntrue\n")
            expect("http_server_m13_client",
                   data.decode().replace("\r\n", "\n"),
                   "HTTP/1.1 200 OK\nContent-Type: text/plain\n"
                   "Content-Length: 5\nConnection: close\n\nhello")

            out = run_program("bytes_m13", """
capabilities file_read ".", file_write ".";
fn main() -> int {
    var all: list = list();
    var i: int = 0;
    while (i < 256) { push(all, i); i = i + 1; }
    print(try_write_bytes("all.bin", all)["value"]);
    let back: list = try_read_bytes("all.bin")["value"];
    var sum: int = 0;
    i = 0;
    while (i < len(back)) { sum = sum + back[i]; i = i + 1; }
    print(len(back), sum, back[0], back[255]);
    print(try_write_bytes("all.bin", list(0, 300))["error"]);
    print(len(try_read_bytes("all.bin")["value"]));
    print(try_read_text("all.bin")["error"]);
    return 0;
}
""", work, env)
            expect("bytes_m13", out,
                   "256\n256 32640 0 255\ninvalid_byte\n256\n"
                   "binary_unsupported\n")
    finally:
        server.stop()

    # M14: no vendored amalgamation in the repo (system library only).
    amalgamation = [str(p) for p in ROOT.rglob("sqlite3.c")]
    print(f"sqlite evidence: vendored sqlite3.c in repo={amalgamation}")
    assert not amalgamation
    print(f"[PASS] M10+M13 network/db integration: {CHECKS} checks "
          f"(fixture server 127.0.0.1:{server.port})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
