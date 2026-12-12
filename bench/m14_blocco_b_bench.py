#!/usr/bin/env python3
"""M14 Blocco B benchmarks vs Python equivalents (local, no downloads).

    python3 bench/m14_blocco_b_bench.py

1. Graphics: 600 frames of a 640x480 software scene (clear, 120 rects,
   40 circles, 20 lines, text, frame hash each present). NOD3 graphics
   pack vs a pure-Python bytearray framebuffer doing the same drawing
   (pygame is not installed here and installing it is exactly the sad
   dependency this project refuses; declared, not hidden).
2. Tasks: 1000 cooperative tasks x 10 yields. NOD3 std/task.n3 vs
   Python asyncio (await asyncio.sleep(0)). Timer fast-forward is
   reported separately because the semantics differ: NOD3 virtual
   time completes 1000 sleeps of up to 500 ms without wall time,
   asyncio sleeps in real time.
3. Web: 300 sequential GET /api/status, new connection each
   (Connection: close on both sides). NOD3 examples/general/web_app.n3
   vs Python http.server ThreadingHTTPServer with an equivalent JSON
   handler (Flask is not installed; declared). Startup = process
   launch to first successful response.
Reports median wall time, source lines and executable size.
"""
from __future__ import annotations

import http.client
import pathlib
import socket
import statistics
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3 as runner  # noqa: E402

NOD3_GFX = """
import "std/graphics.n3";
capabilities graphics;
fn main() -> int {
    let opened: map = gfx_open(640, 480, "bench", "headless");
    let handle: int = opened["value"]["handle"];
    var hash: str = "";
    var frame: int = 0;
    while (frame < 600) {
        var commands: list = list(list("clear", 16, 24, 16));
        var i: int = 0;
        while (i < 120) {
            push(commands, list("rect", (i * 37 + frame) % 600,
                                (i * 53) % 440, 32, 24,
                                i % 256, 200, 80));
            i = i + 1;
        }
        i = 0;
        while (i < 40) {
            push(commands, list("circle", (i * 61 + frame) % 640,
                                (i * 47) % 480, 18, 1, 230, 60, 60));
            i = i + 1;
        }
        i = 0;
        while (i < 20) {
            push(commands, list("line", 0, i * 24, 639,
                                479 - i * 24, 2, 255, 255, 0));
            i = i + 1;
        }
        push(commands, list("text", 12, 10, 2, 255, 255, 255,
                            "SCORE 42"));
        gfx_draw(handle, commands);
        let presented: map = gfx_present(handle);
        hash = presented["value"]["hash"];
        frame = frame + 1;
    }
    print(hash);
    gfx_close(handle);
    return 0;
}
"""

PY_GFX = """
W, H = 640, 480
fb = bytearray(W * H * 3)
def rect(x, y, w, h, r, g, b):
    row = bytes((r, g, b)) * w
    for yy in range(max(0, y), min(H, y + h)):
        start = (yy * W + x) * 3
        fb[start:start + w * 3] = row
def circle(cx, cy, rad, r, g, b):
    for yy in range(cy - rad, cy + rad + 1):
        if 0 <= yy < H:
            for xx in range(cx - rad, cx + rad + 1):
                if 0 <= xx < W and (xx-cx)**2 + (yy-cy)**2 <= rad*rad:
                    p = (yy * W + xx) * 3
                    fb[p:p+3] = bytes((r, g, b))
def line(x0, y0, x1, y1, r, g, b):
    steps = max(abs(x1-x0), abs(y1-y0), 1)
    for s in range(steps + 1):
        x = x0 + (x1-x0) * s // steps
        y = y0 + (y1-y0) * s // steps
        rect(x-1, y-1, 2, 2, r, g, b)
digest = 0
for frame in range(600):
    fb[:] = bytes((16, 24, 16)) * (W * H)
    for i in range(120):
        rect((i*37+frame) % 600, (i*53) % 440, 32, 24, i % 256, 200, 80)
    for i in range(40):
        circle((i*61+frame) % 640, (i*47) % 480, 18, 230, 60, 60)
    for i in range(20):
        line(0, i*24, 639, 479-i*24, 255, 255, 0)
    digest = hash(bytes(fb[::997]))
print(digest)
"""

NOD3_TASK = """
import "std/task.n3";
fn main() -> int {
    var tasks: list = list();
    var i: int = 0;
    while (i < 1000) {
        var spec: map = map();
        set(spec, "name", "t" + str(i));
        set(spec, "fn", fn(ctx: map) -> map {
            if (ctx["step"] <= 10) { return task_yield(); }
            return task_done(1);
        });
        push(tasks, spec);
        i = i + 1;
    }
    let started0: num = monotonic();
    let r: map = run_tasks(tasks, map());
    print(r["value"]["completed"], r["value"]["steps"],
          floor((monotonic() - started0) * 1000));
    var timers: list = list();
    i = 0;
    while (i < 1000) {
        var spec2: map = map();
        set(spec2, "name", "s" + str(i));
        let n: int = i;
        set(spec2, "fn", fn(ctx: map) -> map {
            if (ctx["step"] == 1) {
                return task_sleep((n * 37) % 500);
            }
            return task_done(1);
        });
        push(timers, spec2);
        i = i + 1;
    }
    let started: num = monotonic();
    let r2: map = run_tasks(timers, map());
    print(r2["value"]["completed"], r2["value"]["now_ms"],
          floor((monotonic() - started) * 1000));
    return 0;
}
"""

PY_TASK = """
import asyncio
async def worker():
    for _ in range(10):
        await asyncio.sleep(0)
    return 1
async def main():
    results = await asyncio.gather(*(worker() for _ in range(1000)))
    print(len(results), len(results) * 11)
asyncio.run(main())
"""


def build(tmp: pathlib.Path, name: str, source: str) -> pathlib.Path:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    generated = tmp / f"{name}.c"
    subprocess.run([str(runner.NOD3C), "--general", str(src),
                    str(generated)], check=True, env=runner.ENV,
                   capture_output=True, text=True)
    program = tmp / name
    cc = runner.find_cc()
    assert cc and runner.cc_compile(cc, generated, program) == 0
    return program


def build_file(tmp: pathlib.Path, name: str,
               source: pathlib.Path) -> pathlib.Path:
    generated = tmp / f"{name}.c"
    subprocess.run([str(runner.NOD3C), "--general", str(source),
                    str(generated)], check=True, env=runner.ENV,
                   capture_output=True, text=True)
    program = tmp / name
    cc = runner.find_cc()
    assert cc and runner.cc_compile(cc, generated, program) == 0
    return program


def timed(command: list[str], cwd: pathlib.Path,
          runs: int = 3) -> tuple[float, str]:
    times = []
    out = ""
    for _ in range(runs):
        started = time.perf_counter()
        proc = subprocess.run(command, capture_output=True, text=True,
                              cwd=cwd, timeout=300)
        times.append(time.perf_counter() - started)
        out = proc.stdout.strip()
        assert proc.returncode == 0, proc.stderr
    return statistics.median(times), out


def free_port() -> int:
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def hammer(port: int, count: int) -> float:
    started = time.perf_counter()
    for _ in range(count):
        conn = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
        conn.request("GET", "/api/status")
        resp = conn.getresponse()
        body = resp.read()
        conn.close()
        assert resp.status == 200 and b'"ok":true' in body, body
    return time.perf_counter() - started


def wait_ready(port: int) -> None:
    deadline = time.time() + 15
    while time.time() < deadline:
        try:
            with socket.create_connection(("127.0.0.1", port),
                                          timeout=1):
                return
        except OSError:
            time.sleep(0.02)
    raise RuntimeError("server did not start")


def main() -> int:
    runner.ensure_compiler()
    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = pathlib.Path(tmp_name)
        print("== graphics: 600 frames 640x480 software scene ==")
        gfx = build(tmp, "gfx_bench", NOD3_GFX)
        seconds, out = timed([str(gfx)], tmp)
        print(f"NOD3   {seconds:.3f}s  {600/seconds:.0f} fps  "
              f"hash {out}  exe {gfx.stat().st_size} B  "
              f"source {len(NOD3_GFX.splitlines())} lines")
        py = tmp / "gfx_bench.py"
        py.write_text(PY_GFX, encoding="utf-8")
        seconds, out = timed([sys.executable, str(py)], tmp, runs=1)
        print(f"Python {seconds:.3f}s  {600/seconds:.0f} fps  "
              f"(pure bytearray, no pygame installed)  "
              f"source {len(PY_GFX.splitlines())} lines")

        print("== tasks: 1000 tasks x 10 yields ==")
        task = build(tmp, "task_bench", NOD3_TASK)
        seconds, out = timed([str(task)], tmp)
        print(f"NOD3   {seconds:.3f}s  {out!r}  "
              f"exe {task.stat().st_size} B  "
              f"source {len(NOD3_TASK.splitlines())} lines")
        print("       (lines: yields completed/steps/wall_ms, then")
        print("        1000 virtual timers completed/now_ms/wall_ms)")
        py = tmp / "task_bench.py"
        py.write_text(PY_TASK, encoding="utf-8")
        seconds, out = timed([sys.executable, str(py)], tmp)
        print(f"Python {seconds:.3f}s  {out!r}  (asyncio)  "
              f"source {len(PY_TASK.splitlines())} lines")

        print("== web: 300 sequential GET /api/status ==")
        web = build_file(tmp, "web_app",
                         ROOT / "examples/general/web_app.n3")
        port = free_port()
        started = time.perf_counter()
        proc = subprocess.Popen(
            [str(web), str(port), "301"], cwd=ROOT,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        wait_ready(port)
        startup = time.perf_counter() - started
        # one warm-up request (the readiness probe does not count)
        hammer(port, 1)
        seconds = hammer(port, 300)
        out, _ = proc.communicate(timeout=60)
        print(f"NOD3   {seconds:.3f}s  {300/seconds:.0f} req/s  "
              f"startup {startup*1000:.0f} ms  "
              f"exe {web.stat().st_size} B  app source "
              f"{len((ROOT/'examples/general/web_app.n3').read_text().splitlines())} lines")
        assert "requests 301" in out, out

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self):  # noqa: N802
                body = b'{"ok":true,"heartbeats":0,"visits":0}'
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.send_header("Connection", "close")
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, *args):  # noqa: D102
                pass

        port = free_port()
        server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
        thread = threading.Thread(target=server.serve_forever,
                                  daemon=True)
        started = time.perf_counter()
        thread.start()
        wait_ready(port)
        startup = time.perf_counter() - started
        hammer(port, 1)
        seconds = hammer(port, 300)
        server.shutdown()
        print(f"Python {seconds:.3f}s  {300/seconds:.0f} req/s  "
              f"startup {startup*1000:.0f} ms  "
              f"(http.server ThreadingHTTPServer, in-process; "
              f"Flask not installed)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
