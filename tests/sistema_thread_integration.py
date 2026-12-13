#!/usr/bin/env python3
"""Thread pack integration tests (docs/thread.md).

Real OS threads on General C11: spawn/join with deep-copy isolation
(captures, argument, result), bounded channels with timeouts and
close-drain, worker errors as join results, cooperative
cancellation, join timeout, nested spawn, thread_map ordering,
capability/agent/native-combination refusals, PE64 thread emit, GC pause
while workers live, thread-unsafe builtin guards, spawn/join stress,
and TSan/ASan builds of a parallel program when the C compiler
supports them (SKIP with evidence otherwise).

Usage: python3 tests/sistema_thread_integration.py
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


def run_program(tmp, name, source, timeout=60):
    program = build(tmp, name, source)
    proc = subprocess.run([str(program)], capture_output=True,
                          text=True, cwd=tmp, timeout=timeout)
    return proc.returncode, proc.stdout, proc.stderr


def compile_error(tmp, name, source, flag="--check") -> str:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    proc = subprocess.run([str(runner.NOD3C), flag, str(src)],
                          capture_output=True, text=True,
                          env=runner.ENV)
    return proc.stderr if proc.returncode != 0 else ""


def expect(tmp, name, source, wanted):
    rc, out, err = run_program(tmp, name, source)
    check(name, rc == 0 and out == wanted,
          f"rc={rc} out={out!r} err={err[:300]!r}")


def main() -> int:
    if runner.ensure_compiler() != 0:
        return 2
    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = pathlib.Path(tmp_name)

        expect(tmp, "copy_isolation", """
capabilities thread;
fn main() -> int {
    var counter: int = 10;
    var xs: list = [1, 2];
    let f: fn = fn(arg: list) -> list {
        counter = counter + 100;
        push(arg, 99);
        return [counter, arg];
    };
    let s: map = try_thread_spawn(f, xs);
    counter = 20;
    push(xs, 3);
    let r: map = try_thread_join(s["value"], -1);
    print(r["ok"], r["value"][0], len(r["value"][1]), r["value"][1][2]);
    print(counter, len(xs), xs[2]);
    let again: map = try_thread_join(s["value"], -1);
    print(again["ok"], again["error"]);
    return 0;
}
""", "true 110 3 99\n20 3 3\nfalse unknown_thread\n")

        expect(tmp, "channel", """
capabilities thread;
fn main() -> int {
    let ch: map = try_thread_channel(2);
    let producer: fn = fn(c: int) -> int {
        var i: int = 0;
        while (i < 5) {
            let r: map = try_thread_send(c, [i, "v"], -1);
            if (!r["ok"]) { return -1; }
            i = i + 1;
        }
        try_thread_close(c);
        return 5;
    };
    let s: map = try_thread_spawn(producer, ch["value"]);
    var sum: int = 0;
    var got: int = 0;
    while (true) {
        let r: map = try_thread_recv(ch["value"], -1);
        if (!r["ok"]) { print("closed", r["error"]); break; }
        sum = sum + r["value"][0];
        got = got + 1;
    }
    let j: map = try_thread_join(s["value"], -1);
    print(got, sum, j["value"]);
    let late: map = try_thread_send(ch["value"], 1, 0);
    print(late["ok"], late["error"]);
    let empty: map = try_thread_channel(1);
    let t: map = try_thread_recv(empty["value"], 50);
    print(t["ok"], t["error"]);
    try_thread_send(empty["value"], 7, 0);
    let full: map = try_thread_send(empty["value"], 8, 50);
    print(full["ok"], full["error"]);
    let one: map = try_thread_recv(empty["value"], 0);
    print(one["ok"], one["value"]);
    return 0;
}
""", "closed channel_closed\n5 10 5\nfalse channel_closed\n"
     "false timeout\nfalse timeout\ntrue 7\n")

        expect(tmp, "errors_cancel", """
capabilities thread;
fn main() -> int {
    let boom: fn = fn(x: int) -> int { return 10 / x; };
    let s: map = try_thread_spawn(boom, 0);
    let r: map = try_thread_join(s["value"], -1);
    print(r["ok"], r["error"]);
    let spin: fn = fn(x: int) -> int {
        var i: int = 0;
        while (i < 2000000000 + x) { i = i + 1; }
        return i;
    };
    let s2: map = try_thread_spawn(spin, 0);
    let t: map = try_thread_join(s2["value"], 50);
    print(t["ok"], t["error"]);
    let c: map = try_thread_cancel(s2["value"]);
    let r2: map = try_thread_join(s2["value"], -1);
    print(c["ok"], r2["ok"], r2["error"]);
    let u: map = try_thread_join(9999, 0);
    let bad: map = try_thread_join("x", 0);
    let badt: map = try_thread_join(1, -5);
    print(u["error"], bad["error"], badt["error"]);
    return 0;
}
""", "false worker_error: division by zero\nfalse timeout\n"
     "true false cancelled\nunknown_thread invalid_thread "
     "invalid_timeout\n")

        expect(tmp, "unsupported_values", """
capabilities thread;
type Point { x: int; }
fn main() -> int {
    let f: fn = fn(x: any) -> int { return 1; };
    let a: map = try_thread_spawn(f, f);
    print(a["ok"], a["error"]);
    let b: map = try_thread_spawn(f, Point(3));
    print(b["ok"], b["error"]);
    var cyc: list = [1];
    push(cyc, cyc);
    let c: map = try_thread_spawn(f, cyc);
    print(c["ok"], c["error"]);
    let two: fn = fn(x: int, y: int) -> int { return x + y; };
    let d: map = try_thread_spawn(two, 1);
    print(d["ok"], d["error"]);
    let e: map = try_thread_spawn(42, 1);
    print(e["ok"], e["error"]);
    let retfn: fn = fn(x: int) -> fn { return fn(y: int) -> int { return y; }; };
    let s: map = try_thread_spawn(retfn, 1);
    let r: map = try_thread_join(s["value"], -1);
    print(r["ok"], r["error"]);
    return 0;
}
""", "false thread_value_unsupported:fn\n"
     "false thread_value_unsupported:record\n"
     "false thread_value_too_deep\nfalse invalid_thread_fn\n"
     "false invalid_thread_fn\nfalse thread_value_unsupported:fn\n")

        expect(tmp, "thread_map_nested", """
import "std/thread.n3";
capabilities thread;
fn fib(n: int) -> int {
    if (n <= 1) { return n; }
    return fib(n - 1) + fib(n - 2);
}
fn main() -> int {
    let r: map = thread_map(fn(n: int) -> int { return fib(n); },
                            [10, 15, 20, 15], 3);
    print(r["ok"], r["value"][0], r["value"][1], r["value"][2],
          r["value"][3]);
    let bad: map = thread_map(fn(n: int) -> int { return 10 / n; },
                              [2, 0, 5], 2);
    print(bad["ok"], bad["error"]);
    let outer: fn = fn(x: int) -> int {
        let inner: fn = fn(y: int) -> int { return y * 3; };
        let s: map = try_thread_spawn(inner, x);
        let j: map = try_thread_join(s["value"], -1);
        return j["value"] + 1;
    };
    let s: map = try_thread_spawn(outer, 14);
    let j: map = try_thread_join(s["value"], -1);
    print(j["ok"], j["value"]);
    return 0;
}
""", "true 55 610 6765 610\n"
     "false worker_error: division by zero\ntrue 43\n")

        expect(tmp, "gc_pause_and_guards", """
capabilities thread, network, process;
fn main() -> int {
    let sleeper: fn = fn(x: int) -> int { sleep_ms(400); return x; };
    let s: map = try_thread_spawn(sleeper, 7);
    print("gc during", gc());
    let run: map = try_run(["true"], 1000);
    print("run during", run["ok"], run["error"]);
    let j: map = try_thread_join(s["value"], -1);
    print("joined", j["value"]);
    var garbage: list = [];
    var i: int = 0;
    while (i < 20000) { push(garbage, [i, "xxxxxxxxxxxxxxxx"]); i = i + 1; }
    garbage = [];
    print("gc after positive", gc() > 0);
    let tcp: fn = fn(x: int) -> str {
        let r: map = try_tcp_connect("127.0.0.1", 1, 10);
        return r["error"];
    };
    let s2: map = try_thread_spawn(tcp, 0);
    let j2: map = try_thread_join(s2["value"], -1);
    print("tcp in worker", j2["value"]);
    return 0;
}
""", "gc during 0\nrun during false thread_unsafe_builtin\n"
     "joined 7\ngc after positive true\n"
     "tcp in worker thread_unsafe_builtin\n")

        expect(tmp, "stress", """
capabilities thread;
fn work(n: int) -> int {
    var acc: int = 0;
    var i: int = 0;
    while (i < n) {
        acc = acc + (i % 7);
        i = i + 1;
    }
    return acc;
}
fn main() -> int {
    var total: int = 0;
    var round: int = 0;
    while (round < 25) {
        var ids: list = [];
        var k: int = 0;
        while (k < 8) {
            let f: fn = fn(n: int) -> int { return work(n); };
            let s: map = try_thread_spawn(f, 200000);
            push(ids, s["value"]);
            k = k + 1;
        }
        k = 0;
        while (k < 8) {
            let r: map = try_thread_join(ids[k], -1);
            total = total + r["value"];
            k = k + 1;
        }
        round = round + 1;
    }
    print(total);
    return 0;
}
""", "119998800\n")

        # Compile-time refusals.
        err = compile_error(tmp, "legacy_refused", """
fn main() -> int {
    let f: fn = fn(x: int) -> int { return x; };
    let s: map = try_thread_spawn(f, 1);
    print(s["ok"]);
    return 0;
}
""")
        check("legacy full access does not cover thread",
              "thread required by try_thread_*" in err, err[:200])
        err = compile_error(tmp, "declared_missing", """
capabilities;
fn main() -> int {
    let c: map = try_thread_channel(1);
    print(c["ok"]);
    return 0;
}
""")
        check("declared capabilities without thread refused",
              "thread required by try_thread_channel" in err, err[:200])
        err = compile_error(tmp, "agent_refused", """
intent agent;
capabilities thread;
fn main() -> int { print(1); return 0; }
""")
        check("agent refuses thread capability",
              "refuses native" in err and "thread" in err, err[:200])
        # https/sqlite/graphics/array coexist by main-thread
        # confinement (tests/thread_pack_coexistence_integration.py);
        # user native declarations stay refused with threads.
        src = tmp / "combo_refused.n3"
        src.write_text("""
capabilities thread, native;
native fn c_hypot(x: num, y: num) -> num from "m" symbol "hypot";
fn main() -> int {
    let c: map = try_thread_channel(1);
    print(c["ok"], c_hypot(3, 4));
    return 0;
}
""", encoding="utf-8")
        proc = subprocess.run(
            [str(runner.NOD3C), "--general", str(src),
             str(tmp / "combo_refused.c")],
            capture_output=True, text=True, env=runner.ENV)
        err = proc.stderr if proc.returncode != 0 else ""
        check("thread+native fn combination refused by name",
              "cannot be combined with native fn" in err, err[:200])
        if os.name == "nt":
            skip("PE64 emits try_thread_* (thread blob)",
                 "unified PE64 compiler build is POSIX-stub here; "
                 "Windows CI exercises it")
        else:
            src = tmp / "pe64_thread.n3"
            src.write_text("""
capabilities thread;
fn main() -> int {
    let f: fn = fn(x: int) -> int { return x * 2; };
    let s: map = try_thread_spawn(f, 21);
    let r: map = try_thread_join(s["value"], -1);
    print(r["ok"], r["value"]);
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
                skip("PE64 emits try_thread_* (thread blob)",
                     "unified compiler build failed: " +
                     build_proc.stderr.strip()[-160:])
            else:
                exe = tmp / "pe64_thread.exe"
                proc = subprocess.run(
                    [str(unified),
                     "--ir79-native-auto-gc-aslr-unwind",
                     str(src), str(exe)],
                    capture_output=True, text=True, env=runner.ENV)
                blob = exe.read_bytes() if exe.exists() else b""
                check("PE64 emits try_thread_* (thread blob)",
                      proc.returncode == 0
                      and b"CreateThread" in blob
                      and b"SleepConditionVariableSRW" in blob,
                      proc.stderr[:300])

        # Sanitizer builds of a parallel program (real races/leaks).
        source = """
capabilities thread;
fn main() -> int {
    let ch: map = try_thread_channel(4);
    var ids: list = [];
    var k: int = 0;
    while (k < 4) {
        let f: fn = fn(c: int) -> int {
            var acc: map = {"n": 0, "xs": []};
            var i: int = 0;
            while (i < 20000) {
                push(acc["xs"], [i, "worker-string-value"]);
                if (len(acc["xs"]) > 50) { acc["xs"] = []; }
                acc["n"] = acc["n"] + i % 5;
                i = i + 1;
            }
            try_thread_send(c, acc["n"], -1);
            return acc["n"];
        };
        let s: map = try_thread_spawn(f, ch["value"]);
        push(ids, s["value"]);
        k = k + 1;
    }
    var total: int = 0;
    k = 0;
    while (k < 4) {
        let r: map = try_thread_recv(ch["value"], -1);
        total = total + r["value"];
        let j: map = try_thread_join(ids[k], -1);
        total = total + j["value"];
        k = k + 1;
    }
    print(total);
    return 0;
}
"""
        src = tmp / "san.n3"
        src.write_text(source, encoding="utf-8")
        generated = tmp / "san.c"
        proc = subprocess.run(
            [str(runner.NOD3C), "--general", str(src), str(generated)],
            capture_output=True, text=True, env=runner.ENV)
        assert proc.returncode == 0, proc.stderr
        cc = runner.find_cc()
        for name, flags in (("tsan", ["-fsanitize=thread"]),
                            ("asan", ["-fsanitize=address,undefined"])):
            if os.name == "nt" or not cc:
                skip(name, "POSIX sanitizer build only")
                continue
            program = tmp / f"san_{name}"
            build_proc = subprocess.run(
                cc + ["-O1", "-g", "-std=c11", *flags,
                      f"-I{ROOT / 'include'}", str(generated),
                      "-o", str(program), "-lm", "-pthread"],
                capture_output=True, text=True)
            if build_proc.returncode != 0:
                skip(name, "compiler cannot build it: " +
                     build_proc.stderr.strip().splitlines()[-1][:160]
                     if build_proc.stderr.strip() else "build failed")
                continue
            argv = [str(program)]
            if name == "tsan" and shutil.which("setarch"):
                # TSan vs high-entropy ASLR in containers: FATAL
                # "unexpected memory mapping" before main; disabling
                # randomization for this process is the known cure.
                argv = ["setarch", "-R", str(program)]
            run = subprocess.run(argv, capture_output=True,
                                 text=True, timeout=120)
            check(f"{name} parallel program clean",
                  run.returncode == 0 and run.stdout == "320000\n"
                  and "WARNING" not in run.stderr
                  and "runtime error" not in run.stderr,
                  f"rc={run.returncode} out={run.stdout!r} "
                  f"err={run.stderr[:400]!r}")

        # Allocator budget reads vs live workers (TSan regression):
        # try_read_text / try_read_bytes pre-check the managed
        # budget by reading the charged total, which workers update
        # under the allocator lock in n3g_malloc. An unlocked read
        # there raced every allocating worker (TSan: read in the
        # budget check vs write in n3g_malloc); the reads now take a
        # locked snapshot. Main loops both reads while 4 workers
        # allocate; TSan must stay silent and every read succeeds.
        (tmp / "probe.txt").write_text("hello probe\n",
                                       encoding="utf-8")
        budget_source = """
capabilities thread, file_read;
fn main() -> int {
    var ids: list = [];
    var k: int = 0;
    while (k < 4) {
        let f: fn = fn(x: int) -> int {
            var i: int = 0;
            var acc: int = 0;
            while (i < 8000) {
                var xs: list = [i, "worker-string-value-0123456789"];
                acc = acc + len(xs);
                i = i + 1;
            }
            return acc;
        };
        let s: map = try_thread_spawn(f, k);
        push(ids, s["value"]);
        k = k + 1;
    }
    var i: int = 0;
    var ok: int = 0;
    while (i < 800) {
        let r: map = try_read_text("probe.txt");
        if (r["ok"]) { ok = ok + 1; }
        let b: map = try_read_bytes("probe.txt");
        if (b["ok"]) { ok = ok + 1; }
        if (memory_used() > 0) { ok = ok + 1; }
        i = i + 1;
    }
    var total: int = 0;
    k = 0;
    while (k < 4) {
        let j: map = try_thread_join(ids[k], -1);
        total = total + j["value"];
        k = k + 1;
    }
    print(ok, total);
    return 0;
}
"""
        src = tmp / "budget_race.n3"
        src.write_text(budget_source, encoding="utf-8")
        generated = tmp / "budget_race.c"
        proc = subprocess.run(
            [str(runner.NOD3C), "--general", str(src), str(generated)],
            capture_output=True, text=True, env=runner.ENV)
        assert proc.returncode == 0, proc.stderr
        if os.name == "nt" or not cc:
            skip("tsan budget reads vs workers",
                 "POSIX sanitizer build only")
        else:
            program = tmp / "budget_race_tsan"
            build_proc = subprocess.run(
                cc + ["-O1", "-g", "-std=c11", "-fsanitize=thread",
                      f"-I{ROOT / 'include'}", str(generated),
                      "-o", str(program), "-lm", "-pthread"],
                capture_output=True, text=True)
            if build_proc.returncode != 0:
                skip("tsan budget reads vs workers",
                     "compiler cannot build it: " +
                     build_proc.stderr.strip().splitlines()[-1][:160]
                     if build_proc.stderr.strip() else "build failed")
            else:
                argv = [str(program)]
                if shutil.which("setarch"):
                    argv = ["setarch", "-R", str(program)]
                run = subprocess.run(argv, capture_output=True,
                                     text=True, cwd=tmp, timeout=120)
                check("tsan budget reads vs workers clean",
                      run.returncode == 0
                      and run.stdout == "2400 64000\n"
                      and "WARNING" not in run.stderr,
                      f"rc={run.returncode} out={run.stdout!r} "
                      f"err={run.stderr[:400]!r}")

    print(f"\n{CHECKS} checks, {len(FAILURES)} failures, "
          f"{len(SKIPS)} skips")
    if FAILURES:
        print("FAIL:", ", ".join(FAILURES))
        return 1
    print("[PASS] sistema thread integration")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
