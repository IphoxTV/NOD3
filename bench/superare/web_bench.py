#!/usr/bin/env python3
"""SUPERARE blocco 5: web/async vs Node and Python http.server.

Same load/method for every arm: persistent keep-alive connections,
fixed concurrency, fixed request count, latency percentiles from
the client. Arms: NOD3 std/web.n3 (1 worker, and 4 isolated
workers via tools/nod3_serve.py SO_REUSEPORT for the CPU case),
Node http (single, and cluster x4 for CPU; WebSocket echo is a
hand-written RFC6455 server in the bench because Node has no
built-in WS server and no ws module is installed - declared),
Python ThreadingHTTPServer (HTTP/1.1 keep-alive; no stdlib
WebSocket server exists, declared, so Python has no WS arm).

    python bench/superare/web_bench.py [--quick]
"""
import argparse
import base64
import hashlib
import http.client
import json
import os
import socket
import statistics
import struct
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}

NOD3_APP = '''
import "std/web.n3";
capabilities network, file_read "examples", file_write "examples", env;
fn cpu_work(n: int) -> int {
    var total: int = 0;
    var i: int = 1;
    while (i <= n) { total = total + i % 97; i = i + 1; }
    return total;
}
fn main() -> int {
    let argv: list = args();
    let port_r: map = try_parse_int(argv[0]);
    let webapp: map = web_app();
    web_route(webapp, "GET", "/api/status", fn(req: map) -> map {
        var body: map = map();
        set(body, "ok", true);
        set(body, "service", "nod3");
        return web_json(200, body);
    });
    web_route(webapp, "GET", "/cpu", fn(req: map) -> map {
        return web_text(200, str(cpu_work(1000000)));
    });
    web_route(webapp, "GET", "/stream", fn(req: map) -> map {
        return web_stream(200, list("chunk1-", "chunk2-", "end"),
                          "text/plain");
    });
    web_ws_route(webapp, "/echo", fn(msg: str, req: map) -> any {
        if (msg == "bye") { return false; }
        return "echo:" + msg;
    });
    let served: map = web_serve(webapp, "127.0.0.1",
                                port_r["value"], 0, 30000);
    print(served);
    return 0;
}
'''

NODE_APP = r'''
const http = require("http");
const crypto = require("crypto");
const port = parseInt(process.argv[process.argv.length - 1]);
function cpuWork(n) { let t = 0; for (let i = 1; i <= n; i++) t += i % 97; return t; }
const server = http.createServer((req, res) => {
  if (req.url === "/api/status") {
    const body = JSON.stringify({ok: true, service: "node"});
    res.writeHead(200, {"Content-Type": "application/json",
                        "Content-Length": Buffer.byteLength(body)});
    res.end(body);
  } else if (req.url === "/cpu") {
    const body = String(cpuWork(1000000));
    res.writeHead(200, {"Content-Type": "text/plain",
                        "Content-Length": Buffer.byteLength(body)});
    res.end(body);
  } else if (req.url === "/stream") {
    res.writeHead(200, {"Content-Type": "text/plain",
                        "Transfer-Encoding": "chunked"});
    res.write("chunk1-"); res.write("chunk2-"); res.end("end");
  } else { res.writeHead(404); res.end("not found"); }
});
server.on("upgrade", (req, socket) => {
  const key = req.headers["sec-websocket-key"];
  const accept = crypto.createHash("sha1")
    .update(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11")
    .digest("base64");
  socket.write("HTTP/1.1 101 Switching Protocols\r\n" +
    "Upgrade: websocket\r\nConnection: Upgrade\r\n" +
    "Sec-WebSocket-Accept: " + accept + "\r\n\r\n");
  let buf = Buffer.alloc(0);
  socket.on("data", (chunk) => {
    buf = Buffer.concat([buf, chunk]);
    while (buf.length >= 2) {
      const opcode = buf[0] & 15;
      let len = buf[1] & 127, at = 2;
      if (len === 126) { if (buf.length < 4) return;
        len = buf.readUInt16BE(2); at = 4; }
      else if (len === 127) { if (buf.length < 10) return;
        len = Number(buf.readBigUInt64BE(2)); at = 10; }
      if (buf.length < at + 4 + len) return;
      const mask = buf.slice(at, at + 4);
      const payload = Buffer.alloc(len);
      for (let i = 0; i < len; i++)
        payload[i] = buf[at + 4 + i] ^ mask[i % 4];
      buf = buf.slice(at + 4 + len);
      if (opcode === 8) { socket.end(); return; }
      if (opcode === 9) {
        socket.write(Buffer.concat([Buffer.from([0x8a, len]), payload]));
        continue;
      }
      if (opcode !== 1) continue;
      const msg = payload.toString();
      if (msg === "bye") {
        socket.write(Buffer.from([0x88, 2, 3, 0xe8]));
        socket.end(); return;
      }
      const reply = Buffer.from("echo:" + msg);
      let head;
      if (reply.length < 126) head = Buffer.from([0x81, reply.length]);
      else { head = Buffer.alloc(4); head[0] = 0x81; head[1] = 126;
             head.writeUInt16BE(reply.length, 2); }
      socket.write(Buffer.concat([head, reply]));
    }
  });
});
server.listen(port, "127.0.0.1");
'''

NODE_CLUSTER = r'''
const cluster = require("cluster");
if (cluster.isPrimary) {
  for (let i = 0; i < 4; i++) cluster.fork();
} else {
  require(process.argv[2]);
}
'''

PYTHON_APP = r'''
import json, sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
def cpu_work(n):
    t = 0
    for i in range(1, n + 1):
        t += i % 97
    return t
class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a):
        pass
    def do_GET(self):
        if self.path == "/api/status":
            body = json.dumps({"ok": True, "service": "python"}).encode()
            ctype = "application/json"
        elif self.path == "/cpu":
            body = str(cpu_work(1000000)).encode()
            ctype = "text/plain"
        elif self.path == "/stream":
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            for chunk in (b"chunk1-", b"chunk2-", b"end"):
                self.wfile.write(b"%x\r\n%s\r\n" % (len(chunk), chunk))
            self.wfile.write(b"0\r\n\r\n")
            return
        else:
            body, ctype = b"not found", "text/plain"
            self.send_response(404)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)
ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1])), Handler).serve_forever()
'''


def free_port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def wait_ready(port, proc, timeout=30):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if proc.poll() is not None:
            raise RuntimeError(f"server exited rc={proc.returncode}")
        try:
            conn = http.client.HTTPConnection("127.0.0.1", port,
                                              timeout=2)
            conn.request("GET", "/api/status")
            resp = conn.getresponse()
            resp.read()
            conn.close()
            if resp.status == 200:
                return
        except OSError:
            time.sleep(0.05)
    raise RuntimeError("server not ready")


def load(port, path, total, concurrency):
    per = total // concurrency
    latencies = []
    errors = []
    lock = threading.Lock()

    def worker():
        conn = http.client.HTTPConnection("127.0.0.1", port, timeout=30)
        local = []
        try:
            for _ in range(per):
                start = time.perf_counter()
                conn.request("GET", path)
                resp = conn.getresponse()
                body = resp.read()
                local.append(time.perf_counter() - start)
                if resp.status != 200 or not body:
                    with lock:
                        errors.append(resp.status)
        except Exception as exc:  # noqa: BLE001
            with lock:
                errors.append(repr(exc))
        finally:
            conn.close()
            with lock:
                latencies.extend(local)

    threads = [threading.Thread(target=worker)
               for _ in range(concurrency)]
    start = time.perf_counter()
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    elapsed = time.perf_counter() - start
    latencies.sort()
    done = len(latencies)
    return {
        "req_s": round(done / elapsed),
        "p50_ms": round(statistics.median(latencies) * 1000, 2),
        "p95_ms": round(latencies[int(done * 0.95) - 1] * 1000, 2),
        "p99_ms": round(latencies[int(done * 0.99) - 1] * 1000, 2),
        "done": done, "errors": errors[:3],
    }


def summarize(runs):
    """Median of repeats for throughput/latency; keeps every run."""
    out = dict(runs[0])
    for key in ("req_s", "msg_s", "p50_ms", "p95_ms", "p99_ms"):
        if key in runs[0]:
            out[key] = statistics.median(r[key] for r in runs)
    out["runs"] = runs
    return out


def ws_echo(port, messages, concurrency=1, payload_len=0, flight=1):
    def one_client(count, results, idx):
        key = base64.b64encode(os.urandom(16)).decode()
        sock = socket.create_connection(("127.0.0.1", port), timeout=10)
        sock.sendall(
            f"GET /echo HTTP/1.1\r\nHost: 127.0.0.1\r\n"
            f"Upgrade: websocket\r\nConnection: Upgrade\r\n"
            f"Sec-WebSocket-Key: {key}\r\n"
            f"Sec-WebSocket-Version: 13\r\n\r\n".encode())
        buf = b""
        while b"\r\n\r\n" not in buf:
            chunk = sock.recv(4096)
            if not chunk:
                raise RuntimeError("ws handshake closed")
            buf += chunk
        head, buf = buf.split(b"\r\n\r\n", 1)
        assert b"101" in head.split(b"\r\n")[0], head
        expect_accept = base64.b64encode(hashlib.sha1(
            (key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11")
            .encode()).digest()).decode()
        assert expect_accept.encode() in head, head
        def frame_of(payload):
            mask = os.urandom(4)
            if len(payload) < 126:
                head = bytes([0x81, 0x80 | len(payload)])
            elif len(payload) < 65536:
                head = bytes([0x81, 0x80 | 126]) + struct.pack(
                    ">H", len(payload))
            else:
                head = bytes([0x81, 0x80 | 127]) + struct.pack(
                    ">Q", len(payload))
            return head + mask + bytes(
                b ^ mask[j % 4] for j, b in enumerate(payload))

        def read_reply():
            nonlocal buf
            while len(buf) < 2:
                buf += sock.recv(65536)
            length = buf[1] & 127
            at = 2
            if length == 126:
                while len(buf) < 4:
                    buf += sock.recv(65536)
                length = struct.unpack(">H", buf[2:4])[0]
                at = 4
            elif length == 127:
                while len(buf) < 10:
                    buf += sock.recv(65536)
                length = struct.unpack(">Q", buf[2:10])[0]
                at = 10
            while len(buf) < at + length:
                buf += sock.recv(65536)
            reply = buf[at:at + length]
            buf = buf[at + length:]
            return reply

        lat = []
        i = 0
        while i < count:
            batch = min(flight, count - i)
            payloads = []
            frames = b""
            for k in range(batch):
                base = f"msg-{i + k}".encode()
                payload = base + b"x" * max(
                    0, payload_len - len(base))
                payloads.append(payload)
                frames += frame_of(payload)
            start = time.perf_counter()
            sock.sendall(frames)
            for payload in payloads:
                reply = read_reply()
                lat.append(time.perf_counter() - start)
                assert reply == b"echo:" + payload, reply[:64]
            i += batch
        # ping -> pong, then close handshake
        mask = os.urandom(4)
        sock.sendall(bytes([0x89, 0x80 | 2]) + mask + bytes(
            b ^ mask[j % 4] for j, b in enumerate(b"hi")))
        while len(buf) < 4:
            buf += sock.recv(4096)
        assert buf[0] == 0x8A and buf[2:4] == b"hi", buf[:8]
        sock.close()
        results[idx] = lat

    per = messages // concurrency
    results = [None] * concurrency
    threads = [threading.Thread(target=one_client,
                                 args=(per, results, i))
               for i in range(concurrency)]
    start = time.perf_counter()
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    elapsed = time.perf_counter() - start
    lat = sorted(x for part in results for x in part)
    return {"msg_s": round(len(lat) / elapsed),
            "p50_ms": round(statistics.median(lat) * 1000, 3),
            "p99_ms": round(lat[int(len(lat) * 0.99) - 1] * 1000, 3),
            "done": len(lat)}


def stream_check(port):
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
    conn.request("GET", "/stream")
    resp = conn.getresponse()
    body = resp.read()
    chunked = resp.getheader("Transfer-Encoding") == "chunked"
    conn.close()
    return {"status": resp.status, "chunked": chunked,
            "body": body.decode()}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--quick", action="store_true")
    ap.add_argument("--repeats", type=int, default=3)
    ns = ap.parse_args()
    status_total = 1000 if ns.quick else 6000
    cpu_total = 80 if ns.quick else 200
    ws_total = 200 if ns.quick else 2000
    results = {}
    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = Path(tmp_name)
        app = tmp / "webbench.n3"
        app.write_text(NOD3_APP)
        build_start = time.perf_counter()
        subprocess.run([sys.executable, str(ROOT / "tools/nod3.py"),
                        "build", str(app)], check=True, env=ENV,
                       capture_output=True, text=True)
        results["nod3_build_s"] = round(
            time.perf_counter() - build_start, 2)
        exe = ROOT / "build_general" / "webbench"
        node_app = tmp / "node_app.js"
        node_app.write_text(NODE_APP)
        node_cluster = tmp / "node_cluster.js"
        node_cluster.write_text(NODE_CLUSTER)
        py_app = tmp / "py_app.py"
        py_app.write_text(PYTHON_APP)

        def serve(cmd, env_extra=None):
            port = free_port()
            proc = subprocess.Popen(
                [c.replace("{PORT}", str(port)) for c in cmd],
                env={**ENV, **(env_extra or {})},
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                start_new_session=True)
            try:
                wait_ready(port, proc)
            except Exception:
                proc.kill()
                raise
            return port, proc

        def stop(proc):
            try:
                os.killpg(proc.pid, 15)
                proc.wait(timeout=5)
            except Exception:
                try:
                    os.killpg(proc.pid, 9)
                except Exception:
                    pass

        arms = {
            "nod3": [str(exe), "{PORT}"],
            "node": ["node", str(node_app), "{PORT}"],
            "python": [sys.executable, str(py_app), "{PORT}"],
        }
        # Interleaved round-robin repeats (arm order rotates each
        # repeat): on a shared VM, load drift between sequential
        # arm blocks would otherwise decide the comparison. Each
        # server start gets the same small warmup. Python status
        # uses 2000 requests x 1 repeat (it is Nagle-bound at
        # ~485 req/s; the declared reference arm, not the race).
        collected = {}
        names = list(arms)
        for repeat in range(ns.repeats):
            order = names[repeat % len(names):] + \
                names[:repeat % len(names)]
            for name in order:
                if name == "python" and repeat > 0:
                    continue
                port, proc = serve(arms[name])
                try:
                    load(port, "/api/status", 200, 20)
                    if name != "python":
                        ws_echo(port, 50)
                    total = 2000 if name == "python" else status_total
                    collected.setdefault(f"{name}_status", []).append(
                        load(port, "/api/status", total, 20))
                    if repeat == 0:
                        results[f"{name}_stream"] = stream_check(port)
                    if name != "python":
                        collected.setdefault(f"{name}_ws", []).append(
                            ws_echo(port, ws_total))
                        collected.setdefault(
                            f"{name}_ws_conc10", []).append(
                            ws_echo(port, ws_total, concurrency=10))
                        collected.setdefault(
                            f"{name}_ws_batch50", []).append(
                            ws_echo(port, ws_total * 2, flight=50))
                        collected.setdefault(
                            f"{name}_ws_1k_conc10", []).append(
                            ws_echo(port, ws_total // 2,
                                    concurrency=10,
                                    payload_len=1024))
                finally:
                    stop(proc)
        for key, runs in collected.items():
            results[key] = summarize(runs)
        results["_meta"] = {
            "status_total": status_total, "ws_total": ws_total,
            "repeats": ns.repeats, "interleaved": True,
            "loadavg": os.getloadavg(),
        }
        # CPU handler: 1 vs 4 isolated workers.
        port, proc = serve([str(exe), "{PORT}"])
        try:
            results["nod3_cpu_1w"] = load(port, "/cpu", cpu_total, 8)
        finally:
            stop(proc)
        port = free_port()
        proc = subprocess.Popen(
            [sys.executable, str(ROOT / "tools/nod3_serve.py"),
             "--workers", "4", "--exe", str(exe), "--", str(port)],
            env=ENV, stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL, start_new_session=True)
        try:
            wait_ready(port, proc)
            results["nod3_cpu_4w"] = load(port, "/cpu", cpu_total, 8)
            results["nod3_status_4w"] = load(
                port, "/api/status", status_total, 20)
        finally:
            stop(proc)
        port, proc = serve(["node", str(node_app), "{PORT}"])
        try:
            results["node_cpu_1w"] = load(port, "/cpu", cpu_total, 8)
        finally:
            stop(proc)
        # Node cluster: workers require() the app with argv port.
        port = free_port()
        proc = subprocess.Popen(
            ["node", str(node_cluster), str(node_app), str(port)],
            env=ENV, stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL, start_new_session=True)
        try:
            wait_ready(port, proc)
            results["node_cpu_4w"] = load(port, "/cpu", cpu_total, 8)
        finally:
            stop(proc)
    print(json.dumps(results, indent=1))
    (ROOT / "bench/superare/web_bench_results.json").write_text(
        json.dumps(results, indent=1) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
