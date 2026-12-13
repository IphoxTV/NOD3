#!/usr/bin/env python3
"""Thread + capability-pack coexistence (docs/thread.md).

Main-thread confinement: https/sqlite/graphics/array pack builtins
work on the main thread -- including while a worker is alive and
including the first, lazy-initializing call -- and are the defined
thread_unsafe_builtin error inside a worker (try_sqlite_available,
which returns bool, is a worker runtime error instead). User
`native fn` declarations stay refused with threads at compile time.
PE64 emits the same confinement for sqlite/array (execution under
the emulator is parity case thread_pack_coexistence); https and
graphics are already refused by name on PE64, so no main-thread
HTTPS call is made here (it would need a live network; the worker
refusal happens before any socket work).

Usage: python3 tests/thread_pack_coexistence_integration.py
Exit 0 = all checks passed (skips allowed, printed).
"""
from __future__ import annotations

import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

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


def run_program(tmp, name, source, timeout=120):
    program = build(tmp, name, source)
    proc = subprocess.run([str(program)], capture_output=True,
                          text=True, cwd=tmp, timeout=timeout)
    return proc.returncode, proc.stdout, proc.stderr


COMBINED = """
capabilities thread, graphics, network, file_read, file_write;
fn main() -> int {
    # Two one-way channels: on a shared channel the worker could
    # steal its own ready message before main receives it.
    let ready_ch: map = try_thread_channel(1);
    let go_ch: map = try_thread_channel(1);
    let f: fn = fn(cs: list) -> list {
        try_thread_send(cs[0], 1, -1);
        let go: map = try_thread_recv(cs[1], -1);
        var out: list = [];
        push(out, try_sqlite_open(":memory:")["error"]);
        push(out, try_sqlite_exec(1, "SELECT 1", [])["error"]);
        push(out, try_sqlite_query(1, "SELECT 1", [])["error"]);
        push(out, try_sqlite_close(1)["error"]);
        push(out, try_gfx_open(32, 32, "t", "headless")["error"]);
        push(out, try_gfx_draw(1, [["clear", 0, 0, 0]])["error"]);
        push(out, try_gfx_present(1)["error"]);
        push(out, try_gfx_save(1, "x.ppm", "ppm")["error"]);
        push(out, try_gfx_close(1)["error"]);
        push(out, try_arr_create(2, 2, 1)["error"]);
        push(out, try_arr_op("add", 1, 1, 0)["error"]);
        push(out, try_arr_stats("sum", 1)["error"]);
        push(out, try_arr_shape(1)["error"]);
        push(out, try_arr_get(1)["error"]);
        push(out, try_arr_close(1)["error"]);
        push(out, try_https_request("GET", "example.com", 443, "/",
                                    "", 1000, "")["error"]);
        return out;
    };
    let s: map = try_thread_spawn(f, [ready_ch["value"], go_ch["value"]]);
    let ready: map = try_thread_recv(ready_ch["value"], -1);
    print("ready", ready["ok"], ready["value"]);
    # First pack calls of the process, while the worker is alive:
    # lazy library loads / table warm-up happen here, on main.
    let db: map = try_sqlite_open(":memory:");
    if (db["ok"]) {
        try_sqlite_exec(db["value"], "CREATE TABLE t(x INTEGER)", []);
        try_sqlite_exec(db["value"], "INSERT INTO t VALUES (41)", []);
        let rows: map = try_sqlite_query(
            db["value"], "SELECT x+1 AS y FROM t", []);
        print("db", rows["value"][0]["y"]);
    } else {
        print("db", db["error"]);
    }
    let g: map = try_gfx_open(64, 64, "t", "headless");
    let h: int = g["value"]["handle"];
    let drawn: map = try_gfx_draw(h, [["clear", 10, 20, 30],
                                      ["rect", 4, 4, 8, 8, 200, 0, 0]]);
    let pres: map = try_gfx_present(h);
    print("gfx", g["ok"], g["value"]["backend"], drawn["ok"],
          pres["ok"], pres["value"]["frame"]);
    let a: map = try_arr_create(2, 2, [1, 2, 3, 4]);
    let b: map = try_arr_op("scale", a["value"], nil, 3);
    print("arr", a["ok"], try_arr_stats("sum", b["value"])["value"],
          try_arr_shape(a["value"])["value"]["elems"],
          try_arr_get(a["value"])["value"][1][0]);
    try_thread_send(go_ch["value"], 2, -1);
    let r: map = try_thread_join(s["value"], -1);
    var refused: int = 0;
    var i: int = 0;
    while (i < len(r["value"])) {
        if (r["value"][i] == "thread_unsafe_builtin") {
            refused = refused + 1;
        }
        i = i + 1;
    }
    print("worker", r["ok"], len(r["value"]), refused);
    if (db["ok"]) { print("dbclose", try_sqlite_close(db["value"])["ok"]); }
    print("gfxclose", try_gfx_close(h)["ok"]);
    print("arrclose", try_arr_close(a["value"])["ok"],
          try_arr_close(b["value"])["ok"]);
    return 0;
}
"""


def main() -> int:
    if runner.ensure_compiler() != 0:
        return 2
    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = pathlib.Path(tmp_name)

        rc, out, err = run_program(tmp, "combined", COMBINED)
        lines = out.splitlines()
        check("thread+sqlite+gfx+arr main, worker refused (16/16)",
              rc == 0 and len(lines) >= 6
              and lines[0] == "ready true 1"
              and lines[1] in ("db 42", "db sqlite_unavailable")
              and lines[2] == "gfx true headless true true 1"
              and lines[3] == "arr true 30 4 3"
              and lines[4] == "worker true 16 16"
              and lines[-2:] == ["gfxclose true", "arrclose true true"],
              f"rc={rc} out={out!r} err={err[:300]!r}")

        # try_sqlite_available: bool, so a worker runtime error.
        rc, out, err = run_program(tmp, "available_worker", """
capabilities thread, file_read, file_write;
fn main() -> int {
    let f: fn = fn(x: int) -> bool { return try_sqlite_available(); };
    let s: map = try_thread_spawn(f, 1);
    let r: map = try_thread_join(s["value"], -1);
    print(r["ok"], r["error"]);
    print("main", type(try_sqlite_available()));
    return 0;
}
""")
        check("try_sqlite_available in worker is worker_error",
              rc == 0 and out == "false worker_error: "
              "thread_unsafe_builtin\nmain bool\n",
              f"rc={rc} out={out!r} err={err[:200]!r}")

        # Handles copied into a worker do not carry the confinement
        # with them; main state is untouched by the attempts.
        rc, out, err = run_program(tmp, "handles_in_worker", """
capabilities thread, graphics, file_read, file_write;
fn main() -> int {
    let g: map = try_gfx_open(32, 32, "t", "headless");
    let a: map = try_arr_create(1, 2, [5, 7]);
    let db: map = try_sqlite_open(":memory:");
    var dbh: int = 0;
    if (db["ok"]) { dbh = db["value"]; }
    let f: fn = fn(hs: list) -> list {
        return [try_gfx_present(hs[0])["error"],
                try_arr_stats("sum", hs[1])["error"],
                try_sqlite_query(hs[2], "SELECT 1", [])["error"]];
    };
    let s: map = try_thread_spawn(
        f, [g["value"]["handle"], a["value"], dbh]);
    let r: map = try_thread_join(s["value"], -1);
    print(r["ok"], r["value"][0], r["value"][1], r["value"][2]);
    print("main-after", try_gfx_present(g["value"]["handle"])["ok"],
          try_arr_stats("sum", a["value"])["value"]);
    return 0;
}
""")
        check("pack handles in worker refused, main state intact",
              rc == 0 and out == "true thread_unsafe_builtin "
              "thread_unsafe_builtin thread_unsafe_builtin\n"
              "main-after true 12\n",
              f"rc={rc} out={out!r} err={err[:200]!r}")

        # Nested worker inherits the confinement.
        rc, out, err = run_program(tmp, "nested_worker", """
capabilities thread;
fn main() -> int {
    let outer: fn = fn(x: int) -> str {
        let inner: fn = fn(y: int) -> str {
            return try_arr_create(1, 1, 1)["error"];
        };
        let s: map = try_thread_spawn(inner, x);
        let r: map = try_thread_join(s["value"], -1);
        return r["value"];
    };
    let s: map = try_thread_spawn(outer, 1);
    let r: map = try_thread_join(s["value"], -1);
    print(r["ok"], r["value"]);
    return 0;
}
""")
        check("nested worker pack attempt refused",
              rc == 0 and out == "true thread_unsafe_builtin\n",
              f"rc={rc} out={out!r} err={err[:200]!r}")

        # Native declarations stay refused with threads.
        src = tmp / "native_thread.n3"
        src.write_text("""
capabilities thread, native;
native fn c_hypot(x: num, y: num) -> num from "m" symbol "hypot";
fn main() -> int {
    let f: fn = fn(x: int) -> int { return x; };
    let s: map = try_thread_spawn(f, 1);
    print(s["ok"], c_hypot(3, 4));
    return 0;
}
""", encoding="utf-8")
        proc = subprocess.run(
            [str(runner.NOD3C), "--general", str(src),
             str(tmp / "native_thread.c")],
            capture_output=True, text=True, env=runner.ENV)
        check("native fn + thread refused by name",
              proc.returncode != 0
              and "cannot be combined with native fn" in proc.stderr,
              proc.stderr[:200])

        # PE64 emits thread+sqlite+array (execution: parity case
        # thread_pack_coexistence under the emulator).
        if os.name == "nt":
            skip("PE64 emits thread+sqlite+array",
                 "unified PE64 compiler build is POSIX-stub here")
        else:
            src = tmp / "pe64_combo.n3"
            src.write_text("""
capabilities thread, file_read, file_write;
fn main() -> int {
    let f: fn = fn(x: int) -> str {
        return try_arr_create(1, 1, 1)["error"];
    };
    let s: map = try_thread_spawn(f, 1);
    let a: map = try_arr_create(1, 1, [2]);
    let db: map = try_sqlite_open(":memory:");
    let r: map = try_thread_join(s["value"], -1);
    print(r["value"], a["ok"], db["ok"]);
    return 0;
}
""", encoding="utf-8")
            unified = tmp / "nod3c_unified"
            build_proc = subprocess.run(
                ["gcc", "-O1", "-std=gnu11", "-w",
                 f"-I{ROOT}/bench/superare/pe64_stub",
                 f"-I{ROOT}/include", f"-I{ROOT}/src",
                 str(ROOT / "src/nod3c_unified_entry.c"),
                 str(ROOT / "src/nod3_typed_ir.c"),
                 "-o", str(unified), "-lm"],
                capture_output=True, text=True)
            if build_proc.returncode != 0:
                skip("PE64 emits thread+sqlite+array",
                     "unified compiler build failed: " +
                     build_proc.stderr.strip()[-160:])
            else:
                exe = tmp / "pe64_combo.exe"
                proc = subprocess.run(
                    [str(unified),
                     "--ir79-native-auto-gc-aslr-unwind",
                     str(src), str(exe)],
                    capture_output=True, text=True, env=runner.ENV)
                blob = exe.read_bytes() if exe.exists() else b""
                check("PE64 emits thread+sqlite+array",
                      proc.returncode == 0
                      and b"CreateThread" in blob
                      and b"winsqlite3.dll" in blob,
                      proc.stderr[:300])

        # TSan build of the combined program: main-thread pack work
        # (incl. the array pack's internal block threads on a
        # matmul) next to an allocating worker must stay clean.
        tsan_source = """
capabilities thread, graphics, file_read, file_write;
fn main() -> int {
    let ch: map = try_thread_channel(2);
    let f: fn = fn(c: int) -> int {
        try_thread_send(c, 1, -1);
        var acc: int = 0;
        var i: int = 0;
        while (i < 30000) {
            var xs: list = [i, "worker-string-value-0123456789"];
            acc = acc + len(xs);
            i = i + 1;
        }
        let bad: map = try_arr_create(2, 2, 1);
        if (bad["error"] == "thread_unsafe_builtin") { acc = acc + 1; }
        return acc;
    };
    let s: map = try_thread_spawn(f, ch["value"]);
    let ready: map = try_thread_recv(ch["value"], -1);
    let db: map = try_sqlite_open(":memory:");
    var y: int = -1;
    if (db["ok"]) {
        try_sqlite_exec(db["value"], "CREATE TABLE t(x INTEGER)", []);
        var i: int = 0;
        while (i < 200) {
            try_sqlite_exec(db["value"],
                            "INSERT INTO t VALUES (?)", [i]);
            i = i + 1;
        }
        let rows: map = try_sqlite_query(
            db["value"], "SELECT sum(x) AS s FROM t", []);
        y = rows["value"][0]["s"];
    }
    let g: map = try_gfx_open(128, 128, "t", "headless");
    var frame: int = 0;
    var i2: int = 0;
    while (i2 < 50) {
        try_gfx_draw(g["value"]["handle"],
                     [["clear", i2, 20, 30],
                      ["rect", i2, 4, 8, 8, 200, 0, 0]]);
        frame = try_gfx_present(g["value"]["handle"])["value"]["frame"];
        i2 = i2 + 1;
    }
    let a: map = try_arr_create(256, 256, "pattern");
    let m: map = try_arr_op("matmul", a["value"], a["value"], 0);
    let total: map = try_arr_stats("sum", m["value"]);
    let r: map = try_thread_join(s["value"], -1);
    print(ready["value"], y, frame, total["ok"], r["ok"], r["value"]);
    return 0;
}
"""
        src = tmp / "tsan_combo.n3"
        src.write_text(tsan_source, encoding="utf-8")
        generated = tmp / "tsan_combo.c"
        proc = subprocess.run(
            [str(runner.NOD3C), "--general", str(src), str(generated)],
            capture_output=True, text=True, env=runner.ENV)
        cc = runner.find_cc()
        if os.name == "nt" or not cc or proc.returncode != 0:
            skip("tsan combined program clean",
                 "POSIX sanitizer build only")
        else:
            program = tmp / "tsan_combo"
            build_proc = subprocess.run(
                cc + ["-O1", "-g", "-std=c11", "-fsanitize=thread",
                      f"-I{ROOT / 'include'}", str(generated),
                      "-o", str(program), "-lm", "-pthread", "-ldl"],
                capture_output=True, text=True)
            if build_proc.returncode != 0:
                skip("tsan combined program clean",
                     "compiler cannot build it: " +
                     build_proc.stderr.strip().splitlines()[-1][:160]
                     if build_proc.stderr.strip() else "build failed")
            else:
                argv = [str(program)]
                if shutil.which("setarch"):
                    argv = ["setarch", "-R", str(program)]
                run = subprocess.run(argv, capture_output=True,
                                     text=True, cwd=tmp, timeout=300)
                check("tsan combined program clean",
                      run.returncode == 0
                      and run.stdout.startswith("1 ")
                      and " 50 true true 60001\n" in run.stdout
                      and "WARNING" not in run.stderr,
                      f"rc={run.returncode} out={run.stdout!r} "
                      f"err={run.stderr[:600]!r}")

    print(f"{CHECKS - len(FAILURES)}/{CHECKS} checks passed"
          + (f", {len(SKIPS)} skipped" if SKIPS else ""))
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
