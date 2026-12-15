#!/usr/bin/env python3
"""Leva 3 PCH/opt1 safety tests for tools/nod3.py.

Covers: PCH built+reused (gcc/clang, MSVC via mock cl), key changes with pack
defines and opt level, corrupt PCH falls back to plain compile,
NOD3_NO_PCH, unwritable cache falls back to a temp build dir,
concurrent runner builds sharing one cache, --opt1 output and
--debug/--opt1 rejection. Exit 0 only if all pass.
"""
from __future__ import annotations

import importlib.util
import json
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

        # Clang PCH + thread pack: creation must carry -pthread
        # or Clang refuses the PCH in the -pthread consumer and
        # every thread program silently compiles plain.
        if shutil.which("clang") and os.name != "nt":
            tcache = tmp / "cache-thread-clang"
            tcache.mkdir()
            tsrc = tmp / "threadmain.c"
            tsrc.write_text("#define NOD3_PACK_THREAD 1" + chr(10)
                            + '#include "nod3_general_runtime.h"'
                            + chr(10)
                            + "int main(void){return 0;}" + chr(10))
            targs = runner._runtime_pch(["clang"], tsrc, "-O2",
                                        tcache)
            ok = targs is not None
            if ok:
                texe = tmp / "threadmain"
                # Consumer shape: -pthread via the link marker.
                tsrc.write_text("/* NOD3-LINK: pthread */" + chr(10)
                                + tsrc.read_text())
                ok = runner.cc_compile(["clang"], tsrc, texe,
                                       pch_args=targs) == 0
            check("clang: thread-pack PCH builds and is consumed",
                  ok)

        # NOD3_NO_PCH disables.
        os.environ["NOD3_NO_PCH"] = "1"
        check("NOD3_NO_PCH=1 disables PCH",
              runner._runtime_pch(["gcc"], gen, "-O2", tmp) is None)
        del os.environ["NOD3_NO_PCH"]



        # MSVC PCH via a mock cl (POSIX only; on Windows the real
        # cl path is exercised by building any program): banner
        # arch probe, /Yc stub creation publishing the .pch+.obj
        # pair, /Yu+/Fp+/D+runtime.obj consumption, key
        # sensitivity to pack defines/opt/arch, CL and strict-head
        # refusal, /Fo object pinning.
        if os.name != "nt":
            fakebin = tmp / "fakebin"
            fakebin.mkdir()
            fake_cl = fakebin / "cl"
            fake_cl.write_text(
                "#!/usr/bin/env python3" + chr(10)
                + "import json, os, sys" + chr(10)
                + "argv = sys.argv[1:]" + chr(10)
                + "if not argv:" + chr(10)
                + "    arch = os.environ.get('FAKE_CL_ARCH', 'x64')" + chr(10)
                + "    print('Microsoft (R) C/C++ Optimizing Compiler "
                  "Version 19.44 for ' + arch)" + chr(10)
                + "    raise SystemExit(0)" + chr(10)
                + "rec = {'argv': argv}" + chr(10)
                + "for a in argv:" + chr(10)
                + "    if a.startswith('/Fp') and "
                  "'/Ycnod3_general_runtime.h' in argv:" + chr(10)
                + "        open(a[3:], 'wb').write(b'fake-pch')" + chr(10)
                + "    if a.startswith('/Fo'):" + chr(10)
                + "        open(a[3:], 'wb').write(b'fake-obj')" + chr(10)
                + "    if a.endswith('nod3_pch_stub.c'):" + chr(10)
                + "        rec['stub'] = open(a).read()" + chr(10)
                + "log = os.environ.get('FAKE_CL_LOG')" + chr(10)
                + "open(log, 'a').write(json.dumps(rec) + chr(10))"
                + chr(10))
            fake_cl.chmod(0o755)
            log = tmp / "fake-cl.log"
            old_path = os.environ.get("PATH", "")
            os.environ["PATH"] = str(fakebin) + os.pathsep + old_path
            os.environ["FAKE_CL_LOG"] = str(log)
            os.environ["VSCMD_ARG_TGT_ARCH"] = "x64"
            try:
                mcache = tmp / "cache-msvc"
                mcache.mkdir()
                margs = runner._runtime_pch(["cl"], gen, "-O2", mcache)
                check("msvc: PCH pair built via mock cl",
                      margs is not None
                      and margs[0] == "/Yunod3_general_runtime.h"
                      and margs[1].startswith("/Fp")
                      and Path(margs[1][3:]).exists()
                      and margs[-1].endswith("runtime.obj")
                      and Path(margs[-1]).exists(), str(margs))
                again = runner._runtime_pch(["cl"], gen, "-O2", mcache)
                check("msvc: PCH reused (same args)", again == margs)
                recs = [json.loads(line)
                        for line in log.read_text().splitlines()]
                check("msvc: one /Yc creation, stub includes runtime",
                      len(recs) == 1
                      and "/Ycnod3_general_runtime.h" in recs[0]["argv"]
                      and "/O2" in recs[0]["argv"]
                      and "/c" in recs[0]["argv"]
                      and '#include "nod3_general_runtime.h"'
                      in recs[0].get("stub", ""), str(recs))
                pack = runner._runtime_pch(["cl"], gen_pack, "-O2",
                                           mcache)
                check("msvc: pack defines change the key",
                      pack is not None and pack != margs
                      and "/DNOD3_PACK_SQLITE=1" in pack)
                recs = [json.loads(line)
                        for line in log.read_text().splitlines()]
                check("msvc: stub and /D carry pack define",
                      "#define NOD3_PACK_SQLITE 1"
                      in recs[-1].get("stub", "")
                      and "/DNOD3_PACK_SQLITE=1" in recs[-1]["argv"],
                      str(recs[-1]))
                opt1 = runner._runtime_pch(["cl"], gen, "-O1", mcache)
                check("msvc: opt level changes the key",
                      opt1 is not None and opt1 != margs)
                # Banner arch x86 (env agrees): different key.
                os.environ["FAKE_CL_ARCH"] = "x86"
                os.environ["VSCMD_ARG_TGT_ARCH"] = "x86"
                runner._MSVC_ARCH.clear()
                x86 = runner._runtime_pch(["cl"], gen, "-O2", mcache)
                check("msvc: banner arch changes the key",
                      x86 is not None and x86 != margs)
                # Banner/env mismatch: plain, never a crossed PCH.
                os.environ["VSCMD_ARG_TGT_ARCH"] = "x64"
                check("msvc: arch mismatch gets no PCH",
                      runner._runtime_pch(["cl"], gen, "-O2",
                                          mcache) is None)
                os.environ.pop("FAKE_CL_ARCH", None)
                runner._MSVC_ARCH.clear()
                check("msvc: /Od gets no PCH",
                      runner._runtime_pch(["cl"], gen, "-O0",
                                          mcache) is None)
                os.environ["CL"] = "/DINJECTED=1"
                check("msvc: CL set gets no PCH",
                      runner._runtime_pch(["cl"], gen, "-O2",
                                          mcache) is None)
                del os.environ["CL"]
                bad_head = tmp / "badhead.c"
                bad_head.write_text(
                    "#define SOMETHING 1" + chr(10)
                    + '#include "nod3_general_runtime.h"' + chr(10))
                check("msvc: non-pack define before include, no PCH",
                      runner._runtime_pch(["cl"], bad_head, "-O2",
                                          mcache) is None)
                # Consumption argv: /Yu+/Fp+obj before source,
                # /Fo pinned, /link incremental off.
                log.write_text("")
                out_exe = tmp / "mock-out.exe"
                rc = runner.cc_compile(["cl"], gen, out_exe,
                                       pch_args=pack)
                rec = json.loads(log.read_text().splitlines()[0])
                argv = rec["argv"]
                check("msvc: cc_compile /Yu+obj before source, /Fo pinned",
                      rc == 0
                      and argv.index("/Yunod3_general_runtime.h")
                      < argv.index(str(gen))
                      and argv.index(pack[-1]) < argv.index(str(gen))
                      and "/DNOD3_PACK_SQLITE=1" in argv
                      and f"/Fo{tmp / 'mock-out.obj'}" in argv
                      and f"/Fe:{out_exe}" in argv
                      and "/INCREMENTAL:NO" in argv, str(argv))
            finally:
                os.environ["PATH"] = old_path
                for name in ("FAKE_CL_LOG", "FAKE_CL_ARCH",
                             "VSCMD_ARG_TGT_ARCH", "CL"):
                    os.environ.pop(name, None)
                runner._MSVC_ARCH.clear()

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
