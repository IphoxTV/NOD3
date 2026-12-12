#!/usr/bin/env python3
"""SUPERARE2 blocco 3: web/WebSocket protocol correctness.

Real sockets against a std/web.n3 app: HTTP keep-alive and
pipelining, streaming, malformed/oversized requests, slow and
trickling clients (absolute completion deadline), and RFC 6455
framing: fragmentation with interleaved ping, ping/pong, close
handshake and invalid close codes, masked-frame enforcement, RSV
bits, non-minimal length encodings, continuation misuse, payload
caps (single frame and fragmented total), large payloads,
unrepresentable bytes, batched frames, concurrent clients.
Every hostile case must end in a defined response/close, never a
hang, and the server must keep serving afterwards.

Usage: python3 tests/superare2_web_integration.py
Exit 0 = all checks passed.
"""
from __future__ import annotations

import base64
import hashlib
import http.client
import os
import pathlib
import socket
import struct
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3 as runner  # noqa: E402

FAILURES: list[str] = []
CHECKS = 0


def check(name: str, condition: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    if condition:
        print(f"  ok   {name}")
    else:
        FAILURES.append(name)
        print(f"  FAIL {name} {detail}")


APP = r'''
import "std/web.n3";
capabilities network, file_read "examples", file_write "examples", env;
fn main() -> int {
    let argv: list = args();
    let port_r: map = try_parse_int(argv[0]);
    let max_r: map = try_parse_int(argv[1]);
    let timeout_r: map = try_parse_int(argv[2]);
    let webapp: map = web_app();
    web_route(webapp, "GET", "/api/status", fn(req: map) -> map {
        var body: map = map();
        set(body, "ok", true);
        set(body, "service", "nod3");
        return web_json(200, body);
    });
    web_route(webapp, "GET", "/users/:id", fn(req: map) -> map {
        return web_text(200, "user:" + req["params"]["id"]);
    });
    web_route(webapp, "POST", "/echo", fn(req: map) -> map {
        return web_text(200, req["body"]);
    });
    web_route(webapp, "GET", "/stream", fn(req: map) -> map {
        return web_stream(200, list("chunk1-", "chunk2-", "end"),
                          "text/plain");
    });
    web_ws_route(webapp, "/echo", fn(msg: str, req: map) -> any {
        if (msg == "bye") { return false; }
        if (msg == "nilmsg") { return nil; }
        return "echo:" + msg;
    });
    web_ws_route(webapp, "/room/:id", fn(msg: str, req: map) -> any {
        return req["params"]["id"] + ":" + msg;
    });
    let served: map = web_serve(webapp, "127.0.0.1",
                                port_r["value"], max_r["value"],
                                timeout_r["value"]);
    print("served", served["value"]["served"],
          served["value"]["errors"]);
    return 0;
}
'''


def build(tmp: pathlib.Path) -> pathlib.Path:
    src = tmp / "webproto.n3"
    src.write_text(APP, encoding="utf-8")
    generated = tmp / "webproto.c"
    proc = subprocess.run(
        [str(runner.NOD3C), "--general", str(src), str(generated)],
        capture_output=True, text=True, env=runner.ENV)
    if proc.returncode != 0:
        raise RuntimeError(f"nod3c failed:\n{proc.stderr}")
    program = tmp / ("webproto" + runner.EXE)
    cc = runner.find_cc()
    assert cc and runner.cc_compile(cc, generated, program) == 0
    return program


def free_port() -> int:
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


class Server:
    def __init__(self, program: pathlib.Path, max_requests: int = 0,
                 timeout_ms: int = 30000):
        self.port = free_port()
        self.proc = subprocess.Popen(
            [str(program), str(self.port), str(max_requests),
             str(timeout_ms)],
            cwd=ROOT, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, text=True)
        deadline = time.time() + 15
        while time.time() < deadline:
            if self.proc.poll() is not None:
                raise RuntimeError(
                    f"server exited: {self.proc.stdout.read()}")
            try:
                conn = http.client.HTTPConnection(
                    "127.0.0.1", self.port, timeout=2)
                conn.request("GET", "/api/status")
                resp = conn.getresponse()
                resp.read()
                conn.close()
                if resp.status == 200:
                    return
            except OSError:
                time.sleep(0.05)
        raise RuntimeError("server did not start")

    def stop(self) -> str:
        if self.proc.poll() is None:
            self.proc.terminate()
        try:
            out, _ = self.proc.communicate(timeout=10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            out, _ = self.proc.communicate(timeout=10)
        return out


def raw_http(port: int, data: bytes, timeout: float = 5.0) -> bytes:
    with socket.create_connection(("127.0.0.1", port),
                                  timeout=timeout) as sock:
        sock.sendall(data)
        out = b""
        try:
            while b"\r\n\r\n" not in out:
                chunk = sock.recv(65536)
                if not chunk:
                    break
                out += chunk
        except socket.timeout:
            pass
        return out


def frame(payload: bytes, opcode: int = 1, fin: bool = True,
          masked: bool = True, rsv: int = 0,
          force_len: int | None = None) -> bytes:
    b0 = (0x80 if fin else 0) | (rsv << 4) | opcode
    mask_bit = 0x80 if masked else 0
    n = len(payload)
    enc = force_len if force_len is not None else (
        0 if n < 126 else 126 if n < 65536 else 127)
    if enc == 0:
        head = bytes([b0, mask_bit | n])
    elif enc == 126:
        head = bytes([b0, mask_bit | 126]) + struct.pack(">H", n)
    else:
        head = bytes([b0, mask_bit | 127]) + struct.pack(">Q", n)
    if not masked:
        return head + payload
    mask = b"\x01\x02\x03\x04"
    return head + mask + bytes(
        b ^ mask[i % 4] for i, b in enumerate(payload))


class WS:
    def __init__(self, port: int, path: str = "/echo",
                 version: str = "13", extra: bytes = b""):
        self.sock = socket.create_connection(("127.0.0.1", port),
                                             timeout=10)
        key = base64.b64encode(os.urandom(16)).decode()
        self.sock.sendall(
            f"GET {path} HTTP/1.1\r\nHost: 127.0.0.1\r\n"
            f"Upgrade: websocket\r\nConnection: Upgrade\r\n"
            f"Sec-WebSocket-Key: {key}\r\n"
            f"Sec-WebSocket-Version: {version}\r\n\r\n".encode()
            + extra)
        self.buf = b""
        while b"\r\n\r\n" not in self.buf:
            chunk = self.sock.recv(65536)
            if not chunk:
                break
            self.buf += chunk
        self.head, _, self.buf = self.buf.partition(b"\r\n\r\n")
        self.key = key

    def send(self, data: bytes) -> None:
        self.sock.sendall(data)

    def recv_frame(self) -> tuple[int, bytes]:
        while len(self.buf) < 2:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise ConnectionError("closed without frame")
            self.buf += chunk
        opcode = self.buf[0] & 15
        length = self.buf[1] & 127
        at = 2
        if length == 126:
            while len(self.buf) < 4:
                self.buf += self.sock.recv(65536)
            length = struct.unpack(">H", self.buf[2:4])[0]
            at = 4
        elif length == 127:
            while len(self.buf) < 10:
                self.buf += self.sock.recv(65536)
            length = struct.unpack(">Q", self.buf[2:10])[0]
            at = 10
        while len(self.buf) < at + length:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise ConnectionError("closed mid-frame")
            self.buf += chunk
        payload = self.buf[at:at + length]
        self.buf = self.buf[at + length:]
        return opcode, payload

    def close_code(self) -> int:
        opcode, payload = self.recv_frame()
        assert opcode == 8, (opcode, payload)
        return struct.unpack(">H", payload[:2])[0]

    def close(self) -> None:
        try:
            self.sock.close()
        except OSError:
            pass


def test_http(srv: Server) -> None:
    print("http:")
    conn = http.client.HTTPConnection("127.0.0.1", srv.port,
                                      timeout=10)
    bodies = []
    for _ in range(3):
        conn.request("GET", "/api/status")
        resp = conn.getresponse()
        bodies.append((resp.status, resp.read()))
    conn.close()
    check("keep-alive 3 requests one connection",
          all(st == 200 and b'"ok":true' in body
              for st, body in bodies), str(bodies))

    with socket.create_connection(("127.0.0.1", srv.port),
                                  timeout=10) as sock:
        sock.sendall(b"GET /users/42 HTTP/1.1\r\nHost: x\r\n\r\n"
                     b"GET /users/7 HTTP/1.1\r\nHost: x\r\n"
                     b"Connection: close\r\n\r\n")
        data = b""
        while True:
            chunk = sock.recv(65536)
            if not chunk:
                break
            data += chunk
    check("pipelined 2 requests in order",
          data.count(b"HTTP/1.1 200") == 2
          and data.index(b"user:42") < data.index(b"user:7"),
          repr(data[:200]))

    conn = http.client.HTTPConnection("127.0.0.1", srv.port,
                                      timeout=10)
    conn.request("HEAD", "/api/status")
    resp = conn.getresponse()
    body = resp.read()
    conn.close()
    check("HEAD suppresses body, keeps length",
          resp.status == 200 and body == b""
          and int(resp.getheader("Content-Length")) > 0,
          f"{resp.status} {body!r}")

    conn = http.client.HTTPConnection("127.0.0.1", srv.port,
                                      timeout=10)
    conn.request("GET", "/stream")
    resp = conn.getresponse()
    body = resp.read()
    chunked = resp.getheader("Transfer-Encoding") == "chunked"
    conn.close()
    check("streaming chunked body",
          resp.status == 200 and chunked
          and body == b"chunk1-chunk2-end", f"{resp.status} {body!r}")

    out = raw_http(srv.port, b"GARBAGE\r\n\r\n")
    check("malformed request line is 400", b" 400 " in out,
          repr(out[:80]))
    out = raw_http(srv.port,
                   b"GET / HTTP/1.1\r\nX-Pad: " + b"a" * 40000
                   + b"\r\n\r\n")
    check("oversized head is 413", b" 413 " in out, repr(out[:80]))
    out = raw_http(srv.port,
                   b"POST /echo HTTP/1.1\r\nHost: x\r\n"
                   b"Content-Length: 70000\r\n\r\n")
    check("oversized body is 413 before body arrives",
          b" 413 " in out, repr(out[:80]))
    out = raw_http(srv.port,
                   b"POST /echo HTTP/1.1\r\nHost: x\r\n"
                   b"Transfer-Encoding: chunked\r\n\r\n0\r\n\r\n")
    check("chunked request is defined 400", b" 400 " in out,
          repr(out[:80]))

    # Slow partial client does not block another; then completes.
    slow = socket.create_connection(("127.0.0.1", srv.port),
                                    timeout=10)
    slow.sendall(b"GET /api/status HTTP/1.1\r\nHost: x\r\n")
    conn = http.client.HTTPConnection("127.0.0.1", srv.port,
                                      timeout=10)
    conn.request("GET", "/api/status")
    resp = conn.getresponse()
    ok = resp.status == 200 and b'"ok":true' in resp.read()
    conn.close()
    slow.sendall(b"\r\n")
    data = slow.recv(65536)
    slow.close()
    check("slow client does not block others, completes after",
          ok and b"200 OK" in data, repr(data[:80]))


def test_ws(srv: Server) -> None:
    print("websocket:")
    ws = WS(srv.port)
    expect = base64.b64encode(hashlib.sha1(
        (ws.key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11")
        .encode()).digest()).decode()
    check("handshake 101 + accept key",
          b"101" in ws.head.split(b"\r\n")[0]
          and expect.encode() in ws.head, repr(ws.head[:120]))
    ws.send(frame(b"hello"))
    check("echo small", ws.recv_frame() == (1, b"echo:hello"))
    ws.send(frame(b"x" * 1024))
    check("echo 1k (126 length)",
          ws.recv_frame() == (1, b"echo:" + b"x" * 1024))
    ws.send(frame(b"y" * 100000))
    op, payload = ws.recv_frame()
    check("echo 100k (127 length)",
          op == 1 and payload == b"echo:" + b"y" * 100000,
          f"op={op} len={len(payload)}")
    # Fragmentation with interleaved ping: pong first, then echo.
    ws.send(frame(b"frag-", fin=False))
    ws.send(frame(b"hi", opcode=9))
    ws.send(frame(b"ment", opcode=0, fin=True))
    first = ws.recv_frame()
    second = ws.recv_frame()
    check("fragmented message + interleaved ping",
          first == (10, b"hi")
          and second == (1, b"echo:frag-ment"),
          f"{first} {second}")
    ws.send(frame(b"zz", opcode=10))  # pong: ignored
    ws.send(frame(b"after-pong"))
    check("client pong ignored",
          ws.recv_frame() == (1, b"echo:after-pong"))
    ws.send(frame(b"bin!", opcode=2))
    check("binary message delivered as text",
          ws.recv_frame() == (1, b"echo:bin!"))
    ws.send(frame(b"nilmsg"))
    ws.send(frame(b"next"))
    check("nil reply means no frame",
          ws.recv_frame() == (1, b"echo:next"))
    # Batch: 50 frames in one send, replies in order.
    ws.send(b"".join(frame(f"m{i}".encode()) for i in range(50)))
    got = [ws.recv_frame()[1] for _ in range(50)]
    check("batch 50 frames one send, ordered replies",
          got == [f"echo:m{i}".encode() for i in range(50)],
          str(got[:3]))
    ws.send(frame(struct.pack(">H", 1000) + b"done", opcode=8))
    op, payload = ws.recv_frame()
    check("close handshake echoes code+reason",
          op == 8 and payload == struct.pack(">H", 1000) + b"done",
          f"{op} {payload!r}")
    ws.close()

    ws = WS(srv.port, "/room/9")
    ws.send(frame(b"ciao"))
    check("ws route param", ws.recv_frame() == (1, b"9:ciao"))
    ws.send(frame(b"bye"))  # handler returns false on /echo only
    ws.close()

    ws = WS(srv.port)
    ws.send(frame(b"bye"))
    check("handler false closes 1000", ws.close_code() == 1000)
    ws.close()

    # Concurrent clients.
    clients = [WS(srv.port) for _ in range(10)]
    for i, c in enumerate(clients):
        c.send(frame(f"c{i}".encode()))
    got = [c.recv_frame()[1] for c in clients]
    for c in clients:
        c.close()
    check("10 concurrent ws clients",
          got == [f"echo:c{i}".encode() for i in range(10)],
          str(got[:3]))


def hostile(srv: Server, name: str, data: bytes, code: int) -> None:
    ws = WS(srv.port)
    try:
        ws.send(data)
        got = ws.close_code()
        check(name, got == code, f"close={got} want={code}")
    except (ConnectionError, socket.timeout, OSError) as exc:
        check(name, False, repr(exc))
    finally:
        ws.close()


def test_ws_hostile(srv: Server) -> None:
    print("websocket hostile:")
    hostile(srv, "unmasked frame close 1002",
            frame(b"hi", masked=False), 1002)
    hostile(srv, "RSV bit close 1002", frame(b"hi", rsv=1), 1002)
    hostile(srv, "non-minimal 126 length close 1002",
            frame(b"hi", force_len=126), 1002)
    hostile(srv, "non-minimal 127 length close 1002",
            frame(b"hi", force_len=127), 1002)
    hostile(srv, "continuation without start close 1002",
            frame(b"hi", opcode=0), 1002)
    hostile(srv, "fragmented ping close 1002",
            frame(b"hi", opcode=9, fin=False), 1002)
    hostile(srv, "oversized ping close 1002",
            frame(b"x" * 126, opcode=9), 1002)
    hostile(srv, "unknown opcode close 1002",
            frame(b"hi", opcode=3), 1002)
    hostile(srv, "close payload len 1 close 1002",
            frame(b"\x03", opcode=8), 1002)
    hostile(srv, "close code 1006 close 1002",
            frame(struct.pack(">H", 1006), opcode=8), 1002)
    hostile(srv, "close code 999 close 1002",
            frame(struct.pack(">H", 999), opcode=8), 1002)
    hostile(srv, "unrepresentable byte close 1003",
            frame(b"a\x01b"), 1003)
    # Header alone claims > cap: close 1009 without the payload.
    hostile(srv, "frame over cap close 1009 from header",
            bytes([0x81, 0xFF]) + struct.pack(">Q", 262145)
            + b"\x01\x02\x03\x04", 1009)
    hostile(srv, "frame length 2^64-1 close 1009, no hang",
            bytes([0x81, 0xFF]) + struct.pack(">Q", 2**64 - 1)
            + b"\x01\x02\x03\x04", 1009)
    # New data frame while a fragment is open.
    ws = WS(srv.port)
    ws.send(frame(b"part", fin=False))
    ws.send(frame(b"new"))
    check("data frame during fragment close 1002",
          ws.close_code() == 1002)
    ws.close()
    # Fragmented total over cap.
    ws = WS(srv.port)
    ws.send(frame(b"a" * 200000, fin=False))
    ws.send(frame(b"b" * 100000, opcode=0, fin=True))
    check("fragmented total over cap close 1009",
          ws.close_code() == 1009)
    ws.close()
    # Exact cap message is accepted.
    ws = WS(srv.port)
    ws.send(frame(b"z" * 262144))
    op, payload = ws.recv_frame()
    check("message at exact cap 262144 accepted",
          op == 1 and len(payload) == 262144 + 5,
          f"op={op} len={len(payload)}")
    ws.close()
    # Bad upgrade version / pipelined frame: defined 400.
    ws = WS(srv.port, version="12")
    check("bad ws version is 400", b" 400 " in ws.head,
          repr(ws.head[:80]))
    ws.close()
    ws = WS(srv.port, extra=frame(b"early"))
    check("frame pipelined into handshake is 400",
          b" 400 " in ws.head, repr(ws.head[:80]))
    ws.close()
    # Server still healthy after all hostile cases.
    ws = WS(srv.port)
    ws.send(frame(b"alive"))
    check("server alive after hostile cases",
          ws.recv_frame() == (1, b"echo:alive"))
    ws.close()


def test_deadlines(program: pathlib.Path) -> None:
    print("deadlines (timeout 600 ms):")
    srv = Server(program, timeout_ms=600)
    try:
        # Trickling a partial HTTP head must not extend the
        # absolute completion deadline: 408/close by ~600 ms
        # even though bytes keep arriving.
        sock = socket.create_connection(("127.0.0.1", srv.port),
                                        timeout=5)
        sock.sendall(b"GET /api/status HTTP/1.1\r\nHost: x")
        start = time.time()
        data = b""
        closed_at = None
        sock.settimeout(0.15)
        while time.time() - start < 3:
            try:
                sock.sendall(b" ")
            except OSError:
                closed_at = time.time() - start
                break
            try:
                chunk = sock.recv(65536)
                if not chunk:
                    closed_at = time.time() - start
                    break
                data += chunk
                if b"408" in data:
                    closed_at = time.time() - start
                    break
            except socket.timeout:
                pass
            time.sleep(0.15)
        sock.close()
        check("trickling partial head hits absolute deadline",
              closed_at is not None and closed_at < 2.0,
              f"closed_at={closed_at} data={data[:60]!r}")

        # Idle keep-alive connection is closed after timeout.
        conn = http.client.HTTPConnection("127.0.0.1", srv.port,
                                          timeout=5)
        conn.request("GET", "/api/status")
        resp = conn.getresponse()
        resp.read()
        time.sleep(1.0)
        try:
            conn.request("GET", "/api/status")
            resp = conn.getresponse()
            resp.read()
            idle_closed = False
        except (http.client.HTTPException, OSError):
            idle_closed = True
        conn.close()
        check("idle keep-alive closed after timeout", idle_closed)

        # Partial WS frame trickle: absolute deadline closes it,
        # another client is served meanwhile.
        ws = WS(srv.port)
        ws.send(frame(b"hello")[:3])  # partial frame
        other = WS(srv.port)
        other.send(frame(b"meanwhile"))
        ok = other.recv_frame() == (1, b"echo:meanwhile")
        other.close()
        start = time.time()
        closed = False
        ws.sock.settimeout(3)
        try:
            while time.time() - start < 3:
                chunk = ws.sock.recv(65536)
                if not chunk:
                    closed = True
                    break
        except (socket.timeout, OSError):
            closed = time.time() - start < 3
        elapsed = time.time() - start
        ws.close()
        check("slow ws client does not block others", ok)
        check("partial ws frame hits absolute deadline",
              closed and elapsed < 2.5, f"elapsed={elapsed:.2f}")
    finally:
        srv.stop()


def test_finite(program: pathlib.Path) -> None:
    print("finite max_requests:")
    srv = Server(program, max_requests=4)
    # Server() already consumed 1 request for readiness.
    conn = http.client.HTTPConnection("127.0.0.1", srv.port,
                                      timeout=10)
    conn.request("GET", "/api/status")
    resp = conn.getresponse()
    resp.read()
    conn.close()
    ws = WS(srv.port)
    ws.send(frame(b"x"))
    got = ws.recv_frame()
    ws.close()
    conn = http.client.HTTPConnection("127.0.0.1", srv.port,
                                      timeout=10)
    conn.request("GET", "/api/status")
    resp = conn.getresponse()
    resp.read()
    conn.close()
    out = srv.stop()
    check("server exits after max_requests (http+ws upgrade)",
          got == (1, b"echo:x") and srv.proc.returncode == 0
          and "served 4" in out,
          f"rc={srv.proc.returncode} out={out!r}")


def main() -> int:
    runner.ensure_compiler()
    with tempfile.TemporaryDirectory() as tmp_name:
        program = build(pathlib.Path(tmp_name))
        srv = Server(program)
        try:
            test_http(srv)
            test_ws(srv)
            test_ws_hostile(srv)
        finally:
            srv.stop()
        test_deadlines(program)
        test_finite(program)
    print(f"checks {CHECKS}, failures {len(FAILURES)}")
    if FAILURES:
        print("FAILURES:", ", ".join(FAILURES))
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
