#!/usr/bin/env python3
"""M14 capability-pack integration tests (General C11, local only).

Covers the three Blocco A surfaces end to end:
  1. typed native declarations (capability `native`, libm/libc,
     compile-time signature checks, defined load errors);
  2. HTTPS over the system OpenSSL against a local TLS server with a
     self-signed certificate (rejection without CA, success with the
     declared CA, hostname mismatch, redirect downgrade refusal);
  3. real SQLite over the system library (parameter binding /
     injection, transactions, BLOBs, defined errors);
  4. the single event loop (timers + TCP readiness + callbacks).

No network beyond 127.0.0.1, no downloads. When a system library is
genuinely absent the pack must report its defined unavailable error;
that outcome is reported as SKIP with evidence, never as PASS.

Usage: python3 tests/m14_packs_integration.py
Exit 0 = all checks passed (skips allowed, printed).
"""
from __future__ import annotations

import os
import pathlib
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import threading

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3 as runner  # noqa: E402

FAILURES: list[str] = []
SKIPS: list[str] = []
CHECKS = 0


def check(name: str, condition: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    if condition:
        print(f"  ok   {name}")
    else:
        FAILURES.append(name)
        print(f"  FAIL {name} {detail}")


def skip(name: str, why: str) -> None:
    SKIPS.append(name)
    print(f"  SKIP {name}: {why}")


def build(tmp: pathlib.Path, name: str, source: str) -> pathlib.Path:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    generated = tmp / f"{name}.c"
    proc = subprocess.run(
        [str(runner.NOD3C), "--general", str(src), str(generated)],
        capture_output=True, text=True, env=runner.ENV)
    if proc.returncode != 0:
        raise RuntimeError(f"{name}: nod3c failed:\n{proc.stderr}")
    program = tmp / (name + runner.EXE)
    cc = runner.find_cc()
    assert cc and runner.cc_compile(cc, generated, program) == 0, name
    return program


def run_program(tmp: pathlib.Path, name: str, source: str,
                cwd: pathlib.Path | None = None) -> tuple[int, str, str]:
    program = build(tmp, name, source)
    proc = subprocess.run([str(program)], capture_output=True, text=True,
                          cwd=cwd or tmp, timeout=30)
    return proc.returncode, proc.stdout, proc.stderr


def compile_error(tmp: pathlib.Path, name: str, source: str) -> str:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    proc = subprocess.run([str(runner.NOD3C), "--check", str(src)],
                          capture_output=True, text=True, env=runner.ENV)
    return proc.stderr if proc.returncode != 0 else ""


def test_native(tmp: pathlib.Path) -> None:
    print("native declarations:")
    rc, out, err = run_program(tmp, "ffi_ok", """
capabilities native;
native fn c_hypot(x: num, y: num) -> num from "m" symbol "hypot";
native fn c_strlen(s: str) -> int from "c" symbol "strlen";
native fn c_strcmp(a: str, b: str) -> int from "c" symbol "strcmp";
fn main() -> int {
    print(c_hypot(3, 4), c_strlen("nod3"), c_strcmp("a", "a"));
    let f: fn = c_hypot;
    print(f(6, 8));
    return 0;
}
""")
    check("ffi libm/libc + fn value", rc == 0 and out == "5 4 0\n10\n",
          f"rc={rc} out={out!r} err={err!r}")

    rc, out, err = run_program(tmp, "ffi_missing_lib", """
capabilities native;
native fn nope(x: num) -> num from "nod3_no_such_lib_xyz" symbol "nope";
fn main() -> int { print(nope(1)); return 0; }
""")
    check("ffi missing library defined error",
          rc == 2 and "native_library_unavailable" in err,
          f"rc={rc} err={err!r}")

    rc, out, err = run_program(tmp, "ffi_missing_symbol", """
capabilities native;
native fn nope(x: num) -> num from "m" symbol "nod3_no_such_symbol_xyz";
fn main() -> int { print(nope(1)); return 0; }
""")
    check("ffi missing symbol defined error",
          rc == 2 and "native_symbol_unavailable" in err,
          f"rc={rc} err={err!r}")

    err = compile_error(tmp, "ffi_no_capability", """
native fn c_hypot(x: num, y: num) -> num from "m" symbol "hypot";
fn main() -> int { print(c_hypot(3, 4)); return 0; }
""")
    check("ffi without capabilities native rejected at compile time",
          "requires capabilities native" in err, err)

    err = compile_error(tmp, "ffi_path_lib", """
capabilities native;
native fn evil(x: num) -> num from "/tmp/evil" symbol "evil";
fn main() -> int { return 0; }
""")
    check("ffi library path rejected (base name only)",
          "base name" in err, err)

    err = compile_error(tmp, "ffi_wrong_type", """
capabilities native;
native fn c_hypot(x: num, y: num) -> num from "m" symbol "hypot";
fn main() -> int { print(c_hypot("3", 4)); return 0; }
""")
    check("ffi known wrong argument type rejected at compile time",
          "type mismatch" in err, err)

    err = compile_error(tmp, "ffi_untyped_param", """
capabilities native;
native fn c_hypot(x, y: num) -> num from "m" symbol "hypot";
fn main() -> int { return 0; }
""")
    check("ffi untyped parameter rejected",
          "declared type" in err, err)


def test_sqlite(tmp: pathlib.Path) -> None:
    print("sqlite:")
    # Regression (real Windows x86, 2026-12-14): winsqlite3.dll is
    # STDCALL; cdecl API pointers corrupted the stack at
    # sqlite3_open_v2 (0xC0000005 offset 0). Every declared pointer
    # + authorizer must carry N3G_SQLITE_CALL, initialize must be
    # resolved/called, and entry points must guard the table.
    pack = (ROOT / "include" / "nod3_pack_sqlite.h").read_text()
    import re as _re
    table = pack[pack.index("typedef struct {"):pack.index("} N3GSqlite;")]
    fields = _re.findall(r"\(\*([a-z0-9_]+)\)", table)
    check("sqlite winsqlite3 stdcall on every API pointer",
          fields == [] and pack.count("N3G_SQLITE_CALL *") >= 30
          and "#define N3G_SQLITE_CALL __stdcall" in pack
          and "static int N3G_SQLITE_CALL n3g_sqlite_authorizer" in pack,
          f"cdecl fields left: {fields}")
    check("sqlite initialize resolved+checked, table guarded",
          '"sqlite3_initialize"' in pack
          and "n3g_sqlite_api.initialize()!=N3G_SQLITE_OK" in pack
          and pack.count("n3g_sqlite_ready()") >= 5)
    gfx = (ROOT / "include" / "nod3_pack_graphics.h").read_text()
    check("gfx LoadCursorW wide resource (no LPSTR/LPCWSTR warning)",
          "LoadCursorW(NULL,MAKEINTRESOURCEW(32512))" in gfx
          and "LoadCursorW(NULL,IDC_ARROW)" not in gfx)
    rc, out, err = run_program(tmp, "sqlite_ok", """
import "std/sqlite.n3";
capabilities file_read, file_write;
fn main() -> int {
    print(sqlite_available());
    if (not sqlite_available()) { return 0; }
    let opened: map = sqlite_open("app.db");
    let db: int = opened["value"];
    sqlite_exec(db, "CREATE TABLE t(id INTEGER PRIMARY KEY, name TEXT, data BLOB, score REAL)", list());
    sqlite_begin(db);
    sqlite_exec(db, "INSERT INTO t(name, data, score) VALUES (?, ?, ?)",
                list("o'reilly; DROP TABLE t;--", list(0, 1, 255), 2.5));
    sqlite_exec(db, "INSERT INTO t(name) VALUES (?)", list("second"));
    sqlite_rollback(db);
    let after_rb: map = sqlite_query(db, "SELECT count(*) AS n FROM t", list());
    print("after_rollback", after_rb["value"][0]["n"]);
    sqlite_begin(db);
    let ins: map = sqlite_exec(
        db, "INSERT INTO t(name, data, score) VALUES (?, ?, ?)",
        list("o'reilly; DROP TABLE t;--", list(0, 1, 255), 2.5));
    sqlite_commit(db);
    print("insert", ins["ok"], ins["value"]["changes"],
          ins["value"]["last_insert_rowid"]);
    let q: map = sqlite_query(
        db, "SELECT name, data, score FROM t WHERE name = ?",
        list("o'reilly; DROP TABLE t;--"));
    print("query", q["ok"], len(q["value"]), q["value"][0]["name"],
          q["value"][0]["score"], len(q["value"][0]["data"]),
          q["value"][0]["data"][2]);
    let bad: map = sqlite_query(db, "SELECT * FROM missing", list());
    print("bad_table", bad["ok"], slice(bad["error"], 0, 13));
    let multi: map = sqlite_exec(db, "INSERT INTO t(name) VALUES (?); DELETE FROM t",
                                 list("x"));
    print("multi", multi["ok"], multi["error"]);
    let params: map = sqlite_query(db, "SELECT ? AS v", list());
    print("params", params["ok"], params["error"]);
    # Regression (Windows Ledger 0xC0000005): the cached-statement
    # SQL key was an unrooted GC copy; a collection between two
    # identical parameterized execs freed it and the next strcmp
    # read freed heap. gc() between inserts makes it deterministic
    # (ASan heap-use-after-free before the fix).
    sqlite_exec(db, "CREATE TABLE g(x INTEGER)", list());
    var gi: int = 0;
    var gok: bool = true;
    while (gi < 50) {
        let gr: map = sqlite_exec(db, "INSERT INTO g(x) VALUES (?)", list(gi));
        if (not gr["ok"]) { gok = false; }
        gc();
        gi = gi + 1;
    }
    let gq: map = sqlite_query(db, "SELECT count(*) AS n FROM g", list());
    print("gc_cache", gok, gq["value"][0]["n"]);
    print("close", sqlite_close(db)["ok"], sqlite_close(db)["error"]);
    print("version", sqlite_version() != nil);
    return 0;
}
""")
    if out.startswith("false"):
        skip("sqlite end-to-end", "system libsqlite3 absent on this machine")
        return
    expected = (
        "true\n"
        "after_rollback 0\n"
        "insert true 1 1\n"
        "query true 1 o'reilly; DROP TABLE t;-- 2.5 3 255\n"
        "bad_table false sqlite_error:\n"
        "multi false sqlite_multiple_statements\n"
        "params false invalid_params\n"
        "gc_cache true 50\n"
        "close true invalid_handle\n"
        "version true\n"
    )
    check("sqlite CRUD/injection/transaction/blob/errors",
          rc == 0 and out == expected, f"rc={rc} out={out!r} err={err!r}")
    check("sqlite file is a real SQLite database",
          (tmp / "app.db").exists() and
          (tmp / "app.db").read_bytes()[:16] == b"SQLite format 3\x00")

    err = compile_error(tmp, "sqlite_no_capability", """
import "std/sqlite.n3";
capabilities file_read;
fn main() -> int { let r: map = sqlite_open("x.db"); return 0; }
""")
    check("sqlite_open without file_write rejected at compile time",
          "capability not declared: file_write" in err, err)


def test_event(tmp: pathlib.Path) -> None:
    print("event loop:")
    rc, out, err = run_program(tmp, "event_ok", """
import "std/event.n3";
capabilities network;
fn main() -> int {
    var events_log: list = list();
    let listener: map = try_tcp_listen("127.0.0.1", 0);
    let lh: int = listener["value"]["handle"];
    var timers: list = list();
    var slow: map = map(); set(slow, "delay_ms", 40);
    set(slow, "fn", fn(e: map) -> nil {
        push(events_log, "timer40"); return nil; });
    var fast: map = map(); set(fast, "delay_ms", 10);
    set(fast, "fn", fn(e: map) -> nil {
        push(events_log, "timer10"); return nil; });
    push(timers, slow); push(timers, fast);
    var watches: list = list();
    var w: map = map(); set(w, "handle", lh);
    set(w, "fn", fn(e: map) -> nil {
        let c: map = try_tcp_accept(e["handle"], 1000);
        if (c["ok"]) {
            let data: map = try_tcp_recv(c["value"], 100, 1000);
            push(events_log, data["value"]);
            try_tcp_close(c["value"]);
        }
        return nil;
    });
    push(watches, w);
    let conn: map = try_tcp_connect("127.0.0.1",
                                    listener["value"]["port"], 1000);
    try_tcp_send(conn["value"], "ping", 1000);
    let r: map = event_loop(timers, watches, 250);
    print(r["ok"], r["value"]["fired"], r["value"]["ready"] >= 1);
    print(join(events_log, ","));
    let bad: map = event_loop(list(42), list(), 100);
    print("bad", bad["ok"], bad["error"]);
    try_tcp_close(conn["value"]);
    try_tcp_close(lh);
    return 0;
}
""")
    check("event timers + io readiness + callbacks",
          rc == 0 and out == "true 2 true\nping,timer10,timer40\n"
                             "bad false invalid_event\n",
          f"rc={rc} out={out!r} err={err!r}")


class TlsServer(threading.Thread):
    def __init__(self, cert: pathlib.Path, key: pathlib.Path):
        super().__init__(daemon=True)
        self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.ctx.load_cert_chain(str(cert), str(key))
        self.sock = socket.socket()
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(8)
        self.port = self.sock.getsockname()[1]

    def run(self) -> None:
        while True:
            try:
                conn, _ = self.sock.accept()
            except OSError:
                return
            threading.Thread(target=self._handle, args=(conn,),
                             daemon=True).start()

    def _handle(self, conn: socket.socket) -> None:
        try:
            tls = self.ctx.wrap_socket(conn, server_side=True)
            data = b""
            while b"\r\n\r\n" not in data:
                chunk = tls.recv(4096)
                if not chunk:
                    break
                data += chunk
            head, _, rest = data.partition(b"\r\n\r\n")
            length = 0
            for line in head.split(b"\r\n"):
                if line.lower().startswith(b"content-length:"):
                    length = int(line.split(b":")[1])
            while len(rest) < length:
                rest += tls.recv(4096)
            first = head.split(b"\r\n")[0]
            if b"/redirect" in first:
                resp = (b"HTTP/1.1 302 Found\r\nLocation: /final\r\n"
                        b"Content-Length: 0\r\nConnection: close\r\n\r\n")
            elif b"/downgrade" in first:
                resp = (b"HTTP/1.1 302 Found\r\n"
                        b"Location: http://localhost/final\r\n"
                        b"Content-Length: 0\r\nConnection: close\r\n\r\n")
            else:
                body = b"hello-tls:" + rest[:length] if length \
                    else b"hello-tls"
                resp = (b"HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n"
                        b"Content-Length: " + str(len(body)).encode() +
                        b"\r\nConnection: close\r\n\r\n" + body)
            tls.sendall(resp)
            tls.close()
        except (ssl.SSLError, OSError):
            pass  # expected: client rejects our self-signed cert


def test_https(tmp: pathlib.Path) -> None:
    print("https:")
    openssl = shutil.which("openssl")
    if not openssl:
        skip("https end-to-end", "openssl CLI absent, cannot mint test cert")
        return
    cert, key = tmp / "cert.pem", tmp / "key.pem"
    proc = subprocess.run(
        [openssl, "req", "-x509", "-newkey", "rsa:2048",
         "-keyout", str(key), "-out", str(cert), "-days", "2", "-nodes",
         "-subj", "/CN=localhost",
         "-addext", "subjectAltName=DNS:localhost"],
        capture_output=True, text=True)
    if proc.returncode != 0:
        skip("https end-to-end", f"cert generation failed: {proc.stderr[:200]}")
        return
    server = TlsServer(cert, key)
    server.start()
    port = server.port
    rc, out, err = run_program(tmp, "https_ok", f"""
import "std/https.n3";
capabilities network, file_read;
fn main() -> int {{
    let base: str = "https://localhost:{port}";
    let no_ca: map = https_get(base + "/", 5000);
    print("no_ca", no_ca["ok"], no_ca["error"]);
    if (no_ca["error"] == "https_unavailable") {{ return 0; }}
    let ok: map = https_get_ca(base + "/", 5000, "{cert}");
    print("ca", ok["ok"], ok["value"]["status"], ok["value"]["body"]);
    let post: map = https_post_ca(base + "/echo", "abc", 5000, "{cert}");
    print("post", post["ok"], post["value"]["body"]);
    let redir: map = https_get_ca(base + "/redirect", 5000, "{cert}");
    print("redir", redir["ok"], redir["value"]["status"],
          redir["value"]["body"]);
    let down: map = https_get_ca(base + "/downgrade", 5000, "{cert}");
    print("down", down["ok"], down["error"]);
    let wrong_host: map = https_get_ca("https://127.0.0.1:{port}/",
                                       5000, "{cert}");
    print("wrong_host", wrong_host["ok"], wrong_host["error"]);
    let bad_ca: map = https_get_ca(base + "/", 5000, "{tmp}/nope.pem");
    print("bad_ca", bad_ca["ok"], bad_ca["error"]);
    return 0;
}}
""")
    if "https_unavailable" in out:
        skip("https end-to-end", "system libssl absent on this machine")
        return
    expected = (
        "no_ca false tls_verify_failed\n"
        "ca true 200 hello-tls\n"
        "post true hello-tls:abc\n"
        "redir true 200 hello-tls\n"
        "down false redirect_downgrade\n"
        "wrong_host false tls_verify_failed\n"
        "bad_ca false tls_ca_invalid\n"
    )
    check("https verify/CA/hostname/redirect/downgrade",
          rc == 0 and out == expected, f"rc={rc} out={out!r} err={err!r}")

    err = compile_error(tmp, "https_no_capability", """
import "std/https.n3";
capabilities;
fn main() -> int {
    let r: map = https_get("https://localhost/", 1000);
    return 0;
}
""")
    check("https without network capability rejected at compile time",
          "capability not declared: network" in err, err)


def main() -> int:
    if runner.ensure_compiler() != 0:
        return 2
    with tempfile.TemporaryDirectory(prefix="nod3_m14_") as tmp_name:
        tmp = pathlib.Path(tmp_name)
        test_native(tmp)
        test_sqlite(tmp)
        test_event(tmp)
        test_https(tmp)
    print(f"\nm14 packs: {CHECKS} checks, {len(FAILURES)} failures, "
          f"{len(SKIPS)} skips")
    if FAILURES:
        print("FAIL:", ", ".join(FAILURES))
        return 1
    print("[PASS] m14 packs integration")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
