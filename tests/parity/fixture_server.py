#!/usr/bin/env python3
"""Local fixture server for M10 network parity/integration tests.

One listening socket on 127.0.0.1 with an ephemeral port serves both:
- HTTP/1.1 routes: /hello, /echo-post, /chunked, /redirect,
  /redirect-loop, /status404, /malformed, /big, /slow, /close-empty,
  /truncated, /binary (anything else: 404).
- Raw TCP line commands: "PING" -> "PONG", "SLEEP" -> delayed "LATE",
  anything else -> "echo:<line>".

Used by run_parity.py for cases with "fixture_server": true (the port
and a guaranteed-closed port are passed to the program through the
NOD3_TEST_PORT / NOD3_CLOSED_PORT environment variables) and by
tests/network_integration.py. Stdlib only, daemon threads, bounded
reads and timeouts so a broken client cannot hang the harness.
"""
from __future__ import annotations

import socket
import threading
import time


class FixtureServer:
    def __init__(self) -> None:
        self._listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self._listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._listener.bind(("127.0.0.1", 0))
        self._listener.listen(16)
        self._listener.settimeout(0.5)
        self.port = self._listener.getsockname()[1]
        # A port that was bound and released: connecting is refused.
        probe = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        probe.bind(("127.0.0.1", 0))
        self.closed_port = probe.getsockname()[1]
        probe.close()
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._serve, daemon=True)

    def start(self) -> "FixtureServer":
        self._thread.start()
        return self

    def stop(self) -> None:
        self._stop.set()
        try:
            self._listener.close()
        except OSError:
            pass
        self._thread.join(timeout=2)

    def _serve(self) -> None:
        while not self._stop.is_set():
            try:
                conn, _ = self._listener.accept()
            except socket.timeout:
                continue
            except OSError:
                return
            threading.Thread(target=self._handle, args=(conn,),
                             daemon=True).start()

    def _handle(self, conn: socket.socket) -> None:
        try:
            conn.settimeout(10)
            buf = b""
            while b"\n" not in buf and len(buf) < 65536:
                chunk = conn.recv(4096)
                if not chunk:
                    return
                buf += chunk
            first_line = buf.split(b"\n", 1)[0].strip()
            if first_line.startswith((b"GET ", b"POST ")):
                self._handle_http(conn, buf)
            else:
                self._handle_tcp(conn, first_line)
        except (OSError, socket.timeout):
            pass
        finally:
            try:
                conn.close()
            except OSError:
                pass

    def _handle_tcp(self, conn: socket.socket, line: bytes) -> None:
        if line == b"PING":
            conn.sendall(b"PONG\n")
        elif line == b"SLEEP":
            time.sleep(2)
            conn.sendall(b"LATE\n")
        else:
            conn.sendall(b"echo:" + line + b"\n")

    def _handle_http(self, conn: socket.socket, buf: bytes) -> None:
        while b"\r\n\r\n" not in buf and len(buf) < 65536:
            chunk = conn.recv(4096)
            if not chunk:
                return
            buf += chunk
        head, _, body = buf.partition(b"\r\n\r\n")
        lines = head.split(b"\r\n")
        parts = lines[0].split(b" ")
        path = parts[1].decode("latin1") if len(parts) > 1 else "/"
        content_length = 0
        for line in lines[1:]:
            if line.lower().startswith(b"content-length:"):
                try:
                    content_length = int(line.split(b":", 1)[1].strip())
                except ValueError:
                    content_length = 0
        while len(body) < content_length:
            chunk = conn.recv(4096)
            if not chunk:
                break
            body += chunk

        def respond(status: bytes, payload: bytes,
                    extra: bytes = b"") -> None:
            conn.sendall(b"HTTP/1.1 " + status + b"\r\n"
                         b"Content-Type: text/plain\r\n"
                         b"X-Test: yes\r\n" + extra +
                         b"Content-Length: " +
                         str(len(payload)).encode() + b"\r\n"
                         b"Connection: close\r\n\r\n" + payload)

        if path == "/hello":
            respond(b"200 OK", b"hello nod3")
        elif path == "/echo-post":
            respond(b"200 OK", body)
        elif path == "/chunked":
            conn.sendall(
                b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n"
                b"Connection: close\r\n\r\n"
                b"7\r\nchunked\r\n5\r\n-body\r\n0\r\nX-Trailer: t\r\n\r\n")
        elif path == "/redirect":
            respond(b"302 Found", b"", b"Location: /hello\r\n")
        elif path == "/redirect-loop":
            respond(b"302 Found", b"", b"Location: /redirect-loop\r\n")
        elif path == "/status404":
            respond(b"404 Not Found", b"missing")
        elif path == "/malformed":
            conn.sendall(b"GARBAGE\r\n\r\n")
        elif path == "/big":
            respond(b"200 OK", b"x" * 300000)
        elif path == "/slow":
            time.sleep(2)
            respond(b"200 OK", b"slow hello")
        elif path == "/close-empty":
            return
        elif path == "/truncated":
            conn.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 100\r\n"
                         b"Connection: close\r\n\r\nshort")
        elif path == "/binary":
            respond(b"200 OK", b"a\x00b")
        else:
            respond(b"404 Not Found", b"missing")
