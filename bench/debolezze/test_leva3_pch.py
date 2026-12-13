#!/usr/bin/env python3
"""Leva 3 PCH/opt1 safety tests for tools/nod3.py.

Covers: PCH built+reused (gcc/clang), key changes with pack
defines and opt level, corrupt PCH falls back to plain compile,
NOD3_NO_PCH, unwritable cache falls back to a temp build dir,
concurrent runner builds sharing one cache, --opt1 output and
--debug/--opt1 rejection. Exit 0 only if all pass.
"""
from __future__ import annotations

import importlib.util
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FAILURES: list[str] = []


def check(name: str, ok: bool, detail: str = "") -> None:
    print(f"[{'PASS' if ok else 'FAIL'}] {name}"
          + (f" -- {detail}" if detail else ""))
    if not ok:
        FAILURES.append(name)


def load_runner():
    spec = importlib.util.spec_from_file_location(
        "nod3_runner", ROOT / "tools/nod3.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def main() -> int:
    runner = load_runner()
    hello = ROOT / "bench/audit2_perf/nod3/hello.n3"
    tmp = Path(tempfile.mkdtemp(prefix="leva3-test-"))
    try:
        # Generated C fixtures: plain and with a pack define.
        gen = tmp / "hello.c"
        gen.write_text('#include "nod3_general_runtime.h"\n')
        gen_pack = tmp / "pack.c"
        gen_pack.write_text('#define NOD3_PACK_SQLITE 1\n'
                            '#include "nod3_general_runtime.h"\n')
        for cc in ("gcc", "clang"):
            if not shutil.which(cc):
                print(f"[SKIP] {cc} not available")
                continue
            cache = tmp / f"cache-{cc}"
            cache.mkdir()
            args = runner._runtime_pch([cc], gen, "-O2", cache)
            check(f"{cc}: PCH built", args is not None, str(args))
            again = runner._runtime_pch([cc], gen, "-O2", cache)
            check(f"{cc}: PCH reused (same args)", again == args)
            pack = runner._runtime_pch([cc], gen_pack, "-O2", cache)
            check(f"{cc}: pack defines change the key",
                  pack is not None and pack != args)
            opt1 = runner._runtime_pch([cc], gen, "-O1", cache)
            check(f"{cc}: opt level changes the key",
                  opt1 is not None and opt1 != args)
            # Corrupt the -O2 PCH: build must fall back, not fail.
            runner.CACHE = cache
            os.environ["CC"] = cc
            rc, program, _ = runner.build_program(hello, use_cache=False)
            check(f"{cc}: build with PCH", rc == 0 and program is not None)
            out = subprocess.run([str(program)], capture_output=True,
                                 text=True)
            check(f"{cc}: PCH-built program output",
                  out.stdout.strip() == "hello")
            for pch in cache.rglob("*.gch"):
                pch.write_bytes(b"corrupt")
            for pch in cache.glob("*.pch"):
                pch.write_bytes(b"corrupt")
            rc, program, _ = runner.build_program(hello, use_cache=False)
            check(f"{cc}: corrupt PCH falls back to plain compile",
                  rc == 0 and program is not None)
            if program is not None:
                out = subprocess.run([str(program)], capture_output=True,
                                     text=True)
                check(f"{cc}: fallback program output",
                      out.stdout.strip() == "hello")
        os.environ.pop("CC", None)

        # Pack program end-to-end (PCH keyed by its defines).
        pack_src = tmp / "packprog.n3"
        pack_src.write_text('import "std/sqlite.n3";\n'
                            'fn main() -> int { print(sqlite_available());'
                            ' return 0; }\n')
        for cc in ("gcc", "clang"):
            if not shutil.which(cc):
                continue
            runner.CACHE = tmp / f"cache-pack-{cc}"
            os.environ["CC"] = cc
            rc, program, _ = runner.build_program(pack_src,
                                                  use_cache=False)
            ok = rc == 0 and program is not None
            if ok:
                out = subprocess.run([str(program)], capture_output=True,
                                     text=True)
                ok = out.returncode == 0 and out.stdout.strip() in (
                    "true", "false")
            check(f"{cc}: sqlite pack program builds+runs via PCH", ok)
        os.environ.pop("CC", None)

        # NOD3_NO_PCH disables.
        os.environ["NOD3_NO_PCH"] = "1"
        check("NOD3_NO_PCH=1 disables PCH",
              runner._runtime_pch(["gcc"], gen, "-O2", tmp) is None)
        del os.environ["NOD3_NO_PCH"]

        # Unwritable cache: PCH lookup and whole build fall back.
        bad = Path("/proc/nod3-leva3-nope/cache")
        check("unwritable cache: PCH returns None",
              runner._runtime_pch(["gcc"], gen, "-O2", bad) is None)
        runner.CACHE = bad
        rc, program, _ = runner.build_program(hello, use_cache=False)
        check("unwritable cache: build falls back to temp dir",
              rc == 0 and program is not None and program.exists())

        # Concurrent runner builds sharing the real cache.
        progs = [hello, ROOT / "bench/debolezze/workloads/fib.n3",
                 ROOT / "bench/debolezze/workloads/loop.n3",
                 ROOT / "bench/audit2_perf/nod3/hello_std.n3"]
        env = {**os.environ, "CC": "gcc"}
        procs = [subprocess.Popen(
            [sys.executable, str(ROOT / "tools/nod3.py"), "build",
             "--no-cache", str(p), "-o", str(tmp / f"conc-{i}")],
            env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True) for i, p in enumerate(progs)]
        rcs = [p.wait(timeout=300) for p in procs]
        check("4 concurrent builds share cache/PCH",
              all(rc == 0 for rc in rcs), str(rcs))

        # --opt1 runs; --debug+--opt1 rejected (build and run).
        proc = subprocess.run(
            [sys.executable, str(ROOT / "tools/nod3.py"), "run",
             "--opt1", "--no-cache",
             str(ROOT / "bench/debolezze/workloads/fib.n3")],
            capture_output=True, text=True, timeout=300)
        check("--opt1 run output", proc.returncode == 0
              and proc.stdout.strip() == "832040", proc.stdout.strip())
        for cmd in (["build", "--debug", "--opt1", str(hello)],
                    ["run", "--debug", "--opt1", str(hello)]):
            proc = subprocess.run(
                [sys.executable, str(ROOT / "tools/nod3.py"), *cmd],
                capture_output=True, text=True, timeout=60)
            check(f"{cmd[0]} --debug --opt1 rejected rc2",
                  proc.returncode == 2)
    finally:
        if FAILURES:
            print(f"scratch kept: {tmp}")
        else:
            shutil.rmtree(tmp, ignore_errors=True)
    print(f"leva3 pch test: {len(FAILURES)} failure(s)")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    raise SystemExit(main())
