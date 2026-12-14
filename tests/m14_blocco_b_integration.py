#!/usr/bin/env python3
"""M14 Blocco B integration tests (General C11, local only).

Covers the three Blocco B surfaces end to end:
  1. graphics pack: headless framebuffer, deterministic frame hash,
     own PNG/PPM output, atomic command validation, capability
     enforcement, declared window fallback, real X11 window under
     Xvfb when present, the snake example;
  2. cooperative tasks: 1000 timers, channels, cancellation by
     deadline and by request, defined deadlock and step budget;
  3. web backend: the examples/general/web_app.n3 app over real
     sockets (routing, template escaping, form/JSON, signed session
     cookie + tamper, static files + traversal, 404/405/400/413,
     a slow client not blocking another, background heartbeat task).

No network beyond 127.0.0.1, no downloads. A genuinely absent Xvfb is
reported as SKIP with evidence, never as PASS.

Usage: python3 tests/m14_blocco_b_integration.py
Exit 0 = all checks passed (skips allowed, printed).
"""
from __future__ import annotations

import http.client
import os
import pathlib
import shutil
import socket
import subprocess
import sys
import tempfile
import time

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


def build_file(tmp: pathlib.Path, name: str,
               source: pathlib.Path) -> pathlib.Path:
    generated = tmp / f"{name}.c"
    proc = subprocess.run(
        [str(runner.NOD3C), "--general", str(source), str(generated)],
        capture_output=True, text=True, env=runner.ENV)
    if proc.returncode != 0:
        raise RuntimeError(f"{name}: nod3c failed:\n{proc.stderr}")
    program = tmp / (name + runner.EXE)
    cc = runner.find_cc()
    assert cc and runner.cc_compile(cc, generated, program) == 0, name
    return program


def run_program(tmp: pathlib.Path, name: str, source: str,
                cwd: pathlib.Path | None = None,
                env: dict | None = None) -> tuple[int, str, str]:
    program = build(tmp, name, source)
    proc = subprocess.run([str(program)], capture_output=True, text=True,
                          cwd=cwd or tmp, timeout=60, env=env)
    return proc.returncode, proc.stdout, proc.stderr


def compile_error(tmp: pathlib.Path, name: str, source: str) -> str:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    proc = subprocess.run([str(runner.NOD3C), "--check", str(src)],
                          capture_output=True, text=True, env=runner.ENV)
    return proc.stderr if proc.returncode != 0 else ""


GFX_PROGRAM = """
import "std/graphics.n3";
capabilities graphics, file_write ".";
fn main() -> int {
    let opened: map = gfx_open(320, 240, "Test", "auto");
    assert(opened["ok"]);
    let handle: int = opened["value"]["handle"];
    print("backend", opened["value"]["backend"]);
    let drawn: map = gfx_draw(handle, list(
        list("clear", 10, 20, 30),
        list("rect", 20, 20, 100, 50, 255, 0, 0),
        list("circle", 200, 120, 40, 1, 0, 255, 0),
        list("line", 0, 239, 319, 0, 3, 255, 255, 0),
        list("text", 10, 200, 2, 255, 255, 255, "SCORE 42")));
    assert(drawn["ok"] and drawn["value"] == 5);
    let first: map = gfx_present(handle);
    print("hash", first["value"]["hash"]);
    let bad: map = gfx_draw(handle, list(
        list("clear", 0, 0, 0), list("rect", 0, 0, 10)));
    print("bad", bad["ok"], bad["error"]);
    let second: map = gfx_present(handle);
    print("atomic", second["value"]["hash"] == first["value"]["hash"]);
    print("png", try_gfx_save(handle, "frame.png", "png")["ok"]);
    print("ppm", try_gfx_save(handle, "frame.ppm", "ppm")["ok"]);
    print("escape", try_gfx_save(handle, "../escape.png", "png")["error"]);
    print("close", gfx_close(handle)["ok"],
          gfx_close(handle)["error"]);
    let windowed: map = gfx_open(64, 64, "W", "window");
    print("window", windowed["ok"], windowed["error"]);
    if (windowed["ok"]) { gfx_close(windowed["value"]["handle"]); }
    return 0;
}
"""


def test_graphics(tmp: pathlib.Path) -> None:
    print("graphics pack:")
    env = {k: v for k, v in os.environ.items() if k != "DISPLAY"}
    rc, out, err = run_program(tmp, "gfx", GFX_PROGRAM, env=env)
    check("headless auto fallback declared",
          rc == 0 and "backend headless" in out, f"rc={rc} {out} {err}")
    check("invalid batch is atomic",
          "bad false invalid_command" in out and "atomic true" in out,
          out)
    check("save outside write root denied",
          "escape capability_denied" in out, out)
    check("double close defined error",
          "close true invalid_handle" in out, out)
    check("window without DISPLAY is window_unavailable",
          "window false window_unavailable" in out, out)
    png = (tmp / "frame.png").read_bytes()
    ppm = (tmp / "frame.ppm").read_bytes()
    check("own PNG signature + IHDR",
          png[:8] == b"\x89PNG\r\n\x1a\n" and png[12:16] == b"IHDR",
          f"{png[:16]!r}")
    check("PPM P6 header and size",
          ppm.startswith(b"P6\n320 240\n255\n")
          and len(ppm) == len(b"P6\n320 240\n255\n") + 320 * 240 * 3,
          f"{len(ppm)}")
    rc2, out2, _ = run_program(tmp, "gfx2", GFX_PROGRAM, env=env)
    hash1 = [ln for ln in out.splitlines() if ln.startswith("hash ")]
    hash2 = [ln for ln in out2.splitlines() if ln.startswith("hash ")]
    check("frame hash deterministic", rc2 == 0 and hash1 == hash2
          and len(hash1) == 1, f"{hash1} vs {hash2}")

    err = compile_error(tmp, "gfx_no_cap", """
import "std/graphics.n3";
fn main() -> int { print(gfx_open(64, 64, "x", "headless")); return 0; }
""")
    check("graphics without declaration is a compile error",
          "graphics" in err, err)
    err = compile_error(tmp, "gfx_no_write", """
import "std/graphics.n3";
capabilities graphics;
fn main() -> int {
    let o: map = gfx_open(64, 64, "x", "headless");
    print(try_gfx_save(o["value"]["handle"], "f.png", "png"));
    return 0;
}
""")
    check("gfx_save without file_write is a compile error",
          "file_write" in err, err)

    rc, out, err = run_program(tmp, "gfx_event", """
import "std/graphics_event.n3";
capabilities graphics, network;
fn main() -> int {
    let opened: map = gfx_open(160, 120, "E", "headless");
    let handle: int = opened["value"]["handle"];
    let result: map = gfx_event_run(handle,
        fn(frame: int, events: list) -> any {
            return list(list("clear", frame * 10, 0, 0),
                        list("rect", frame * 5, 10, 20, 20,
                             255, 255, 255));
        }, 240, 5);
    print(result["ok"], result["value"]["frames"],
          result["value"]["last_hash"]);
    gfx_close(handle);
    return 0;
}
""", env=env)
    check("event-loop frame run", rc == 0 and out.startswith("true 5 "),
          f"rc={rc} {out} {err}")

    snake = build_file(tmp, "snake", ROOT / "examples/general/snake.n3")
    hashes = []
    for _ in range(2):
        proc = subprocess.run([str(snake), "headless", "40"],
                              capture_output=True, text=True, cwd=tmp,
                              timeout=60, env=env)
        hashes.append(proc.stdout)
    check("snake headless deterministic + png",
          hashes[0] == hashes[1] and "backend headless" in hashes[0]
          and "frames 40" in hashes[0]
          and (tmp / "snake.png").exists(), hashes[0])

    if shutil.which("xvfb-run"):
        proc = subprocess.run(
            ["xvfb-run", "-a", str(snake), "window", "10"],
            capture_output=True, text=True, cwd=tmp, timeout=60)
        check("real X11 window under Xvfb",
              proc.returncode == 0 and "backend x11" in proc.stdout,
              f"rc={proc.returncode} {proc.stdout} {proc.stderr}")
    else:
        skip("real X11 window", "xvfb-run not present")


def test_tasks(tmp: pathlib.Path) -> None:
    print("cooperative tasks:")
    rc, out, err = run_program(tmp, "tasks", """
import "std/task.n3";
fn main() -> int {
    var tasks: list = list();
    var i: int = 0;
    while (i < 1000) {
        var spec: map = map();
        set(spec, "name", "t" + str(i));
        let n: int = i;
        set(spec, "fn", fn(ctx: map) -> map {
            if (ctx["step"] == 1) {
                return task_sleep((n * 37) % 500);
            }
            return task_done(n);
        });
        push(tasks, spec);
        i = i + 1;
    }
    let r: map = run_tasks(tasks, map());
    print("timers", r["ok"], r["value"]["completed"],
          r["value"]["now_ms"], r["value"]["steps"]);
    return 0;
}
""")
    check("1000 timers virtual time",
          "timers true 1000 499 2000" in out, f"rc={rc} {out} {err}")

    rc, out, err = run_program(tmp, "tasks2", """
import "std/task.n3";
fn main() -> int {
    var producer: map = map();
    set(producer, "name", "producer");
    set(producer, "fn", fn(ctx: map) -> map {
        var k: int = 0;
        while (k < 5) {
            channel_send(ctx, "nums", k * k);
            k = k + 1;
        }
        return task_done(5);
    });
    var consumer: map = map();
    set(consumer, "name", "consumer");
    set(consumer, "fn", fn(ctx: map) -> map {
        if (ctx["step"] == 1) {
            set(ctx["state"], "sum", 0);
            set(ctx["state"], "got", 0);
            return task_wait("nums", 1000);
        }
        if (ctx["wake"] == "message") {
            set(ctx["state"], "sum", ctx["state"]["sum"] + ctx["value"]);
            set(ctx["state"], "got", ctx["state"]["got"] + 1);
            if (ctx["state"]["got"] >= 5) {
                return task_done(ctx["state"]["sum"]);
            }
        }
        return task_wait("nums", 1000);
    });
    let r: map = run_tasks(list(producer, consumer), map());
    print("channel", r["ok"], r["value"]["results"]["consumer"]);
    var slow: map = map();
    set(slow, "name", "slow");
    set(slow, "deadline_ms", 50);
    set(slow, "fn", fn(ctx: map) -> map { return task_sleep(1000); });
    set(slow, "on_cancel", fn(ctx: map) -> nil {
        print("cancelled-hook", ctx["name"], ctx["cancelled"]);
        return nil;
    });
    var killer: map = map();
    set(killer, "name", "killer");
    set(killer, "fn", fn(ctx: map) -> map {
        if (ctx["step"] == 1) { return task_sleep(10); }
        task_cancel(ctx, "victim");
        return task_done(1);
    });
    var victim: map = map();
    set(victim, "name", "victim");
    set(victim, "fn", fn(ctx: map) -> map { return task_sleep(1000); });
    let r2: map = run_tasks(list(slow, killer, victim), map());
    print("cancel", r2["ok"], r2["value"]["completed"],
          r2["value"]["cancelled"], r2["value"]["now_ms"]);
    var stuck: map = map();
    set(stuck, "name", "stuck");
    set(stuck, "fn", fn(ctx: map) -> map {
        return task_wait("never", 0);
    });
    let r3: map = run_tasks(list(stuck), map());
    print("deadlock", r3["ok"], r3["error"]);
    var spinner: map = map();
    set(spinner, "name", "spinner");
    set(spinner, "fn", fn(ctx: map) -> map { return task_yield(); });
    var options: map = map();
    set(options, "max_steps", 100);
    let r4: map = run_tasks(list(spinner), options);
    print("budget", r4["ok"], r4["error"]);
    var bad: map = map();
    set(bad, "name", "bad");
    set(bad, "fn", fn(ctx: map) -> map {
        var m: map = map();
        set(m, "kind", "explode");
        return m;
    });
    let r5: map = run_tasks(list(bad), map());
    print("invalid", r5["ok"], r5["error"]);
    var timed: map = map();
    set(timed, "name", "timed");
    set(timed, "fn", fn(ctx: map) -> map {
        if (ctx["step"] == 1) { return task_wait("never", 30); }
        return task_done(ctx["wake"]);
    });
    let r6: map = run_tasks(list(timed), map());
    print("wait-timeout", r6["ok"], r6["value"]["results"]["timed"],
          r6["value"]["now_ms"]);
    return 0;
}
""")
    check("channel producer/consumer",
          rc == 0 and "channel true 30" in out, f"{out} {err}")
    check("deadline + requested cancellation with hook",
          "cancelled-hook slow true" in out
          and "cancel true 1 2 50" in out, out)
    check("deadlock is a defined error naming the waiter",
          "deadlock false deadlock:stuck" in out, out)
    check("step budget watchdog",
          "budget false step_budget_exceeded" in out, out)
    check("invalid instruction defined error",
          "invalid false invalid_instruction" in out, out)
    check("wait timeout wakes with timeout",
          "wait-timeout true timeout 30" in out, out)


def free_port() -> int:
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def request(port: int, method: str, path: str,
            body: bytes | None = None,
            headers: dict | None = None) -> tuple[int, dict, bytes]:
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
    conn.request(method, path, body=body, headers=headers or {})
    resp = conn.getresponse()
    data = resp.read()
    out_headers = {k.lower(): v for k, v in resp.getheaders()}
    conn.close()
    return resp.status, out_headers, data


def test_web(tmp: pathlib.Path) -> None:
    print("web backend:")
    program = build_file(tmp, "web_app",
                         ROOT / "examples/general/web_app.n3")
    port = free_port()
    # Exactly the requests made below; the server exits by itself.
    total = 14
    proc = subprocess.Popen(
        [str(program), str(port), str(total)],
        cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True)
    try:
        deadline = time.time() + 10
        while True:
            try:
                with socket.create_connection(("127.0.0.1", port),
                                              timeout=1):
                    break
            except OSError:
                if time.time() > deadline:
                    raise RuntimeError("web server did not start")
                time.sleep(0.05)
        # The probe connection above sends nothing and is dropped on
        # close without counting as a served request.
        status, _, body = request(port, "GET", "/")
        check("GET / template", status == 200
              and b"Hello guest" in body, f"{status} {body!r}")
        status, _, body = request(port, "GET", "/users/%3Cscript%3E")
        check("route param + template escaping",
              status == 200 and b"&lt;script&gt;" in body
              and b"<script>" not in body, f"{status} {body!r}")
        status, headers, _ = request(
            port, "POST", "/login", body=b"user=Mario+Test",
            headers={"Content-Type":
                     "application/x-www-form-urlencoded"})
        cookie = headers.get("set-cookie", "")
        check("form login sets signed session cookie",
              status == 302 and cookie.startswith("nod3_session=")
              and "HttpOnly" in cookie, f"{status} {cookie!r}")
        session = cookie.split(";")[0]
        status, _, body = request(port, "GET", "/",
                                  headers={"Cookie": session})
        check("session cookie read back",
              status == 200 and b"Hello Mario Test" in body,
              f"{status} {body!r}")
        tampered = session[:-2] + "xx"
        status, _, body = request(port, "GET", "/",
                                  headers={"Cookie": tampered})
        check("tampered session falls back to guest",
              status == 200 and b"Hello guest" in body,
              f"{status} {body!r}")
        status, headers, body = request(
            port, "POST", "/api/echo?q=hi+there",
            body=b'{"a":[1,2],"b":"x"}',
            headers={"Content-Type": "application/json"})
        check("JSON body + query",
              status == 200
              and body == b'{"echo":{"a":[1,2],"b":"x"},'
                          b'"query":{"q":"hi there"}}',
              f"{status} {body!r}")
        status, _, body = request(
            port, "POST", "/api/echo", body=b"{not json",
            headers={"Content-Type": "application/json"})
        check("malformed JSON is 400",
              status == 400 and b"invalid_json" in body,
              f"{status} {body!r}")
        status, headers, body = request(port, "GET",
                                        "/static/style.css")
        check("static file with content type",
              status == 200 and b"font-family" in body
              and "text/css" in headers.get("content-type", ""),
              f"{status} {headers}")
        status, _, _ = request(port, "GET",
                               "/static/%2e%2e/web_app.n3")
        check("static traversal is 404", status == 404, f"{status}")
        status, headers, _ = request(port, "DELETE", "/")
        check("wrong method is 405 with Allow",
              status == 405 and "GET" in headers.get("allow", ""),
              f"{status} {headers}")
        status, _, _ = request(port, "GET", "/nope")
        check("unknown route is 404", status == 404, f"{status}")
        # Slow client: partial request held open while another
        # request completes, then the slow one finishes.
        slow = socket.create_connection(("127.0.0.1", port), timeout=10)
        slow.sendall(b"GET /api/status HTTP/1.1\r\nHost: x\r\n")
        status, _, body = request(port, "GET", "/api/status")
        check("slow client does not block others",
              status == 200 and b'"ok":true' in body,
              f"{status} {body!r}")
        slow.sendall(b"\r\n")
        slow_data = b""
        while b"\r\n\r\n" not in slow_data or \
                len(slow_data.split(b"\r\n\r\n", 1)[1]) < 2:
            chunk = slow.recv(4096)
            if not chunk:
                break
            slow_data += chunk
            if b'"ok":true' in slow_data:
                break
        slow.close()
        check("slow client completes afterwards",
              b"200 OK" in slow_data and b'"ok":true' in slow_data,
              f"{slow_data!r}")
        status, _, _ = request(
            port, "POST", "/api/echo", body=b"x" * 70000,
            headers={"Content-Type": "application/json"})
        check("oversized body is 413", status == 413, f"{status}")
        out, _ = proc.communicate(timeout=30)
        check("server exits after max_requests with heartbeat task",
              proc.returncode == 0 and "served true" in out
              and "requests 14" in out, out)
    finally:
        if proc.poll() is None:
            proc.kill()


def main() -> int:
    runner.ensure_compiler()
    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = pathlib.Path(tmp_name)
        test_graphics(tmp)
        test_tasks(tmp)
        test_web(tmp)
    print(f"checks {CHECKS}, failures {len(FAILURES)}, "
          f"skips {len(SKIPS)}")
    if FAILURES:
        print("FAILURES:", ", ".join(FAILURES))
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
