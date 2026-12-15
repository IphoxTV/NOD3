#!/usr/bin/env python3
"""Compile-time cache behaviour (tools/nod3.py + split transformer).

Covers the 2026-12-14 compile-time pass:
  * frontend emit cache: unchanged source/import closure skips
    nod3c, edits and --no-cache rerun it, capabilities programs
    are cacheable, intent/native/graph bypass;
  * cache keys hash only reachable headers (unrelated or
    disabled-pack header edits do not invalidate; enabled-pack
    and split-decls edits do);
  * compiler fingerprint: cc and gcc naming one binary share a
    cache, g++ (different driver mode) does not;
  * nod3c itself builds at -O1 only on Unix with CC unset;
  * split impl TU cache + failure memoisation: deterministic
    program/link/runtime rejections are marked, signal deaths
    (OOM kills) are not, success clears the program marker;
  * transformer _mask/_clean_comments edge cases byte-exact;
  * 2026-12-14 audit fixes: fingerprint carries platform/arch +
    compiler-search env (CPATH/LIBRARY_PATH/SDKROOT/LIB), a quote
    inside a comment cannot swallow a bypass construct, emit and
    split-impl entries are sha256-sidecar verified (truncation is
    a miss, not a poisoned hit), an empty/non-executable cached
    program is a miss, and --no-cache (use_cache=False) retries
    memoized PCH/split/impl failures instead of obeying markers
    forever.

Usage: python3 tests/compile_time_cache_integration.py
Exit 0 = all checks passed. Expected count: 61/61 on Unix,
60/60 on Windows (the cc/gcc symlink fingerprint pair is one
skipped check there, not a failure).
"""
from __future__ import annotations

import os
import pathlib
import subprocess
import sys
import tempfile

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


class Env:
    VARS = ("CC", "NOD3_NO_EMIT_CACHE", "NOD3_NOD3C_O2",
            "NOD3_RUNTIME_SPLIT", "NOD3_NO_RUNTIME_SPLIT",
            "CPATH", "C_INCLUDE_PATH", "LIBRARY_PATH", "SDKROOT",
            "LIB", "LIBPATH")

    def __init__(self, **values):
        self.values = values
        self.saved = {}

    def __enter__(self):
        for var in self.VARS:
            self.saved[var] = os.environ.get(var)
            os.environ.pop(var, None)
        os.environ.update(self.values)
        return self

    def __exit__(self, *exc):
        for var, value in self.saved.items():
            if value is None:
                os.environ.pop(var, None)
            else:
                os.environ[var] = value
        return False


def mask_cases() -> None:
    module = runner._split_module()
    check("transformer loads", module is not None)
    if module is None:
        return
    mask, clean = module._mask, module._clean_comments
    cases = [
        (mask('"a"'), "   "),
        (mask("/*x*/a"), "     a"),
        (mask("a /*x"), "a    "),          # unterminated comment
        (mask('"ab\\'), "    "),           # backslash at EOF
        (mask('"a\\"b" c'), "       c"),   # escaped quote
        (mask('"a\nb"'), '  \nb '),        # unterminated string
        (clean('"a" /*x*/'), '"a"      '),
        (clean("//t\nx"), "   \nx"),
        (clean('/* " */ "s"'), '        "s"'),
    ]
    for got, want in cases:
        check(f"mask/clean {want!r}", got == want, f"got {got!r}")


def nod3c_policy() -> None:
    with Env():
        want = os.name != "nt"
        check("nod3c -O1 unix CC unset",
              runner._nod3c_opt1(["cc"]) == want)
        check("nod3c -O1 clang CC unset",
              runner._nod3c_opt1(["clang"]) == want)
        check("nod3c never -O1 for cl",
              runner._nod3c_opt1(["cl"]) is False)
    with Env(CC="gcc"):
        check("nod3c explicit CC keeps -O2",
              runner._nod3c_opt1(["gcc"]) is False)
    with Env(NOD3_NOD3C_O2="1"):
        check("NOD3_NOD3C_O2 forces -O2",
              runner._nod3c_opt1(["cc"]) is False)


def fingerprint(tmp: pathlib.Path) -> None:
    if os.name == "nt":
        check("fingerprint symlink (skipped on Windows)", True)
        return
    target = tmp / "gcc-13"
    target.write_text("#!/bin/sh\n")
    links = {}
    for name in ("cc", "gcc", "g++"):
        link = tmp / name
        link.symlink_to(target)
        links[name] = runner._compiler_fingerprint([str(link)])
    check("cc == gcc fingerprint (same binary)",
          links["cc"] == links["gcc"], str(links))
    check("g++ fingerprint differs (driver mode)",
          links["g++"] != links["gcc"], str(links))


def reachable_keys(tmp: pathlib.Path) -> None:
    fake = tmp / "fake-root"
    inc = fake / "include"
    inc.mkdir(parents=True)
    names = ["nod3_general_runtime.h",
             "nod3_general_runtime_decls.h",
             "nod3_freestanding_runtime.h", "nod3_runtime.h",
             "nod3_font_ptext.h"] + [
                 f"nod3_pack_{p}.h" for p in
                 ("native", "tls", "sqlite", "graphics", "array",
                  "thread")]
    for name in names:
        (inc / name).write_text(f"/* {name} v1 */\n")
    (inc / "nod3_pack_graphics.h").write_text(
        '#include "nod3_font_ptext.h"\n/* gfx v1 */\n')
    saved = runner.ROOT
    runner.ROOT = fake
    try:
        gen = b'#include "nod3_general_runtime.h"\nint main(void){}\n'
        cc = ["cc"]
        plain = runner._program_cache_key(gen, cc, "opt", [], False)
        split = runner._program_cache_key(gen, cc, "opt|split-v2",
                                          [], True)
        gfx = runner._program_cache_key(
            gen, cc, "opt", [b"NOD3_PACK_GRAPHICS"], False)

        def key_after(name, **kw):
            path = inc / name
            before = path.read_text()
            path.write_text(before + "/* edit */\n")
            try:
                return runner._program_cache_key(gen, cc, **kw)
            finally:
                path.write_text(before)

        check("unrelated header edit keeps plain key",
              key_after("nod3_freestanding_runtime.h", mode="opt",
                        defines=[], use_split=False) == plain)
        check("disabled pack edit keeps plain key",
              key_after("nod3_pack_sqlite.h", mode="opt",
                        defines=[], use_split=False) == plain)
        check("decls edit keeps plain key",
              key_after("nod3_general_runtime_decls.h", mode="opt",
                        defines=[], use_split=False) == plain)
        check("decls edit changes split key",
              key_after("nod3_general_runtime_decls.h",
                        mode="opt|split-v2", defines=[],
                        use_split=True) != split)
        check("runtime header edit changes key",
              key_after("nod3_general_runtime.h", mode="opt",
                        defines=[], use_split=False) != plain)
        check("enabled pack edit changes key",
              key_after("nod3_pack_graphics.h", mode="opt",
                        defines=[b"NOD3_PACK_GRAPHICS"],
                        use_split=False) != gfx)
        check("nested font header edit changes gfx key",
              key_after("nod3_font_ptext.h", mode="opt",
                        defines=[b"NOD3_PACK_GRAPHICS"],
                        use_split=False) != gfx)
        check("native pack rides with sqlite",
              "nod3_pack_native.h" in runner._reachable_headers(
                  [b"NOD3_PACK_SQLITE"]))
        check("unknown defines -> hash-all fallback",
              runner._reachable_headers(None) is None)
    finally:
        runner.ROOT = saved


def emit_cache(tmp: pathlib.Path) -> None:
    if runner.ensure_compiler() != 0:
        check("nod3c available", False)
        return
    helper = tmp / "helper.n3"
    helper.write_text("fn answer() -> int { return 42; }\n")
    src = tmp / "main.n3"
    src.write_text('import "helper.n3";\n'
                   'fn main() { print("answer", answer()); }\n')
    saved_cache = runner.CACHE
    runner.CACHE = tmp / "cache"
    frontend_calls = []
    real_run = subprocess.run

    def counting(argv, *args, **kwargs):
        if "--general" in [str(a) for a in argv]:
            frontend_calls.append(list(argv))
        return real_run(argv, *args, **kwargs)

    runner.subprocess.run = counting
    try:
        with Env():
            rc, program, cached = runner.build_program(src)
            check("emit first build runs frontend",
                  rc == 0 and len(frontend_calls) == 1,
                  f"rc={rc} calls={len(frontend_calls)}")
            # A failed build must report FAIL lines, never crash
            # the gate with FileNotFoundError on a missing exe
            # (seen on Windows when the build itself failed).
            out = (real_run([str(program)], capture_output=True,
                            text=True, timeout=60).stdout.strip()
                   if program is not None and program.is_file()
                   else "<no program>")
            check("emit first build output", out == "answer 42", out)

            frontend_calls.clear()
            rc, program2, cached = runner.build_program(src)
            check("unchanged build skips frontend + C compiler",
                  rc == 0 and cached and not frontend_calls,
                  f"rc={rc} cached={cached} calls={frontend_calls}")

            # Exe evicted, emit entry stands: recompile without
            # rerunning the frontend.
            if program2 is not None:
                program2.unlink(missing_ok=True)
            frontend_calls.clear()
            rc, program3, cached = runner.build_program(src)
            check("exe rebuild reuses cached emit",
                  rc == 0 and not cached and not frontend_calls,
                  f"rc={rc} cached={cached} calls={frontend_calls}")

            helper.write_text("fn answer() -> int { return 43; }\n")
            frontend_calls.clear()
            rc, program4, _ = runner.build_program(src)
            out = (real_run([str(program4)], capture_output=True,
                            text=True, timeout=60).stdout.strip()
                   if program4 is not None and program4.is_file()
                   else "<no program>")
            check("import edit reruns frontend, new output",
                  rc == 0 and len(frontend_calls) == 1
                  and out == "answer 43",
                  f"rc={rc} calls={len(frontend_calls)} out={out!r}")

            frontend_calls.clear()
            rc, _, _ = runner.build_program(src, use_cache=False)
            check("--no-cache reruns frontend",
                  rc == 0 and len(frontend_calls) == 1,
                  f"rc={rc} calls={len(frontend_calls)}")

            # Capabilities programs are emit-cacheable (lexical
            # roots); intent/native/graph bypass by construction.
            cap = tmp / "cap.n3"
            cap.write_text('capabilities file_read ".";\n'
                           'fn main() { print("cap"); }\n')
            check("capabilities emit key present",
                  runner._emit_cache_key(cap) is not None)
            for label, text in (
                    ("native", "native fn f() -> int;\n"),
                    ("graph", 'graph "g" { }\n'),
                    ("intent", "intent x;\n")):
                bad = tmp / f"{label}.n3"
                bad.write_text(text + "fn main() { }\n")
                check(f"{label} emit bypass",
                      runner._emit_cache_key(bad) is None)
        with Env(NOD3_NO_EMIT_CACHE="1"):
            check("NOD3_NO_EMIT_CACHE disables",
                  runner._emit_cache_key(src) is None)
    finally:
        runner.subprocess.run = real_run
        runner.CACHE = saved_cache


def split_markers(tmp: pathlib.Path) -> None:
    """Rigged _try_split_compile: marker semantics without
    depending on the tree's declarations header being fresh."""
    generated = tmp / "prog-abc.c"
    generated.write_text(
        '#include "nod3_general_runtime.h"\nint main(void){}\n')
    impl = tmp / "fake-impl.c"
    impl.write_text("/* fake runtime impl */\n")
    saved_resolve = runner._resolve_split_impl
    saved_compile = runner.cc_compile
    runner._resolve_split_impl = lambda cache, path, **kw: impl
    rig = {"prog": 0, "runtime": 0, "link": 0}

    def fake_compile(cc, source, output, **kw):
        if kw.get("link_objects") is not None:
            kind = "link"
        elif str(source).endswith(".split.c"):
            kind = "prog"
        else:
            kind = "runtime"
        if rig[kind] == 0:
            # A real compiler leaves its output behind; without
            # it the split publish step (os.replace of the
            # runtime object) exercised only the missing-file
            # fallback, which is exactly the Windows crash class
            # this gate must not depend on.
            pathlib.Path(output).write_bytes(b"rigged object\n")
        return rig[kind], "", (f"rigged {kind}" if rig[kind] else "")

    runner.cc_compile = fake_compile
    try:
        def attempt(name, key="0123456789abcdef"):
            cache = tmp / f"cache-{name}"
            cache.mkdir(exist_ok=True)
            ok = runner._try_split_compile(
                ["cc"], generated, cache / "exe", "-O2", cache,
                False, False, program_key=key, use_cache=True)
            return ok, cache

        rig.update(prog=0, runtime=-9, link=0)
        ok, cache = attempt("signal")
        check("runtime signal death: plain fallback, no marker",
              not ok and not list(cache.glob("runtime-*.failed")),
              str(list(cache.iterdir())))
        rig.update(runtime=1)
        ok, cache = attempt("runtime-reject")
        check("runtime rejection memoized",
              not ok and bool(list(cache.glob("runtime-*.failed"))))
        rig.update(prog=1, runtime=0)
        ok, cache = attempt("prog-reject")
        marker = cache / "split-failed-0123456789abcdef.failed"
        check("prog rejection memoized per program key",
              not ok and marker.exists())
        rig.update(prog=0)
        ok = runner._try_split_compile(
            ["cc"], generated, cache / "exe", "-O2", cache,
            False, False, program_key="0123456789abcdef",
            use_cache=False)
        check("split success clears program marker",
              ok and not marker.exists())
        rig.update(link=1)
        ok, cache = attempt("link-reject")
        check("link rejection memoized",
              not ok and (cache
                          / "split-failed-0123456789abcdef.failed"
                          ).exists())
        rig.update(link=-9)
        ok, cache = attempt("link-signal")
        check("link signal death not memoized",
              not ok and not (cache
                              / "split-failed-0123456789abcdef.failed"
                              ).exists())
    finally:
        runner._resolve_split_impl = saved_resolve
        runner.cc_compile = saved_compile


def impl_cache(tmp: pathlib.Path) -> None:
    module = runner._split_module()
    if module is None:
        check("impl cache (transformer missing)", False)
        return
    decl, _impl, _stats = module.generate(ROOT / "include")
    decls_path = (ROOT / "include"
                  / "nod3_general_runtime_decls.h")
    fresh = decls_path.is_file() and decl == decls_path.read_text(
        encoding="utf-8")
    cache = tmp / "impl-cache"
    cache.mkdir()
    impl_path = cache / "split-impl-test.c"
    calls = []
    real_generate = module.generate

    def counting(include_dir=None):
        calls.append(1)
        return real_generate(include_dir)

    module.generate = counting
    try:
        first = runner._resolve_split_impl(cache, impl_path)
        second = runner._resolve_split_impl(cache, impl_path)
        if fresh:
            check("impl generated once, then cached",
                  first == impl_path and second == impl_path
                  and len(calls) == 1,
                  f"first={first} second={second} calls={len(calls)}")
        else:
            # Stale declarations in the tree (another front is
            # editing the runtime header): generation must fail
            # once, mark, and not retry until headers change.
            check("stale decls: impl fails once + marker",
                  first is None and second is None
                  and len(calls) == 1
                  and impl_path.with_suffix(".failed").exists(),
                  f"first={first} second={second} calls={len(calls)}")
    finally:
        module.generate = real_generate


def audit_fixes(tmp: pathlib.Path) -> None:
    # Fingerprint: compiler-search env changes identity.
    with Env():
        base = runner._compiler_fingerprint(["cc"])
    for var in ("CPATH", "LIBRARY_PATH", "SDKROOT", "LIB"):
        with Env(**{var: "/somewhere/else"}):
            check(f"fingerprint carries {var}",
                  runner._compiler_fingerprint(["cc"]) != base)
    check("fingerprint carries platform/arch",
          runner.sys.platform in base and "/" in base)

    # Quote inside a comment must not swallow a bypass construct.
    src = tmp / "bypass.n3"
    src.write_text('# don\'t " quote\nintent x;\nfn main() { }\n')
    if runner.ensure_compiler() == 0:
        check("quote-in-comment keeps intent bypass",
              runner._emit_cache_key(src) is None
              and runner._check_cache_key(src) is None)
        ok_src = tmp / "plain.n3"
        ok_src.write_text('# a "quoted" comment\n'
                          'fn main() { print("intent"); }\n')
        check("quoted intent in string/comment still cacheable",
              runner._emit_cache_key(ok_src) is not None)

    # Emit integrity: truncated entry with banner+include is a miss.
    cache = tmp / "emit-integrity"
    cache.mkdir()
    data = (b"/* GENERATED BY NOD3 --general. */\n"
            b'#include "nod3_general_runtime.h"\nint main(void){}\n')
    runner._emit_cache_write(cache, "k1", data, "")
    check("emit sidecar roundtrip",
          runner._emit_cache_read(cache, "k1") == (data, ""))
    (cache / "emit-k1.c").write_bytes(data[:60])
    check("truncated emit is a miss, not compiled",
          runner._emit_cache_read(cache, "k1") is None)
    (cache / "emit-k2.c").write_bytes(data)  # pre-sidecar entry
    check("emit without sidecar misses once",
          runner._emit_cache_read(cache, "k2") is None)

    # Cached program integrity.
    prog = cache / "prog"
    prog.write_bytes(b"")
    check("empty cached program is a miss",
          not runner._cached_program_ok(prog))
    prog.write_bytes(b"not an executable at all........")
    prog.chmod(0o755)
    check("non-executable-format cached program is a miss",
          not runner._cached_program_ok(prog) or os.name == "nt")
    prog.write_bytes(b"\x7fELF" + b"\0" * 60)
    prog.chmod(0o755)
    check("ELF cached program accepted (unix)",
          runner._cached_program_ok(prog) or os.name == "nt")

    # --no-cache retries memoized failures: PCH marker ignored
    # when use_cache=False (rigged: marker exists, no PCH yet;
    # a plain-cc PCH build may succeed or fail, but must not be
    # short-circuited by the marker alone -- assert via the
    # split-plan/impl markers instead, which are deterministic).
    plan_cache = tmp / "plan-cache"
    plan_cache.mkdir()
    generated = tmp / "gen.c"
    generated.write_text('#include "nod3_general_runtime.h"\n'
                         'int main(void){}\n')
    plan = runner._runtime_split_plan(["cc"], generated, "-O2",
                                      plan_cache)
    if plan is not None:
        obj, impl_path, _defs = plan
        obj.with_suffix(".failed").write_text("x\n")
        check("runtime .failed marker honoured with cache",
              runner._runtime_split_plan(
                  ["cc"], generated, "-O2", plan_cache) is None)
        check("runtime .failed marker retried with --no-cache",
              runner._runtime_split_plan(
                  ["cc"], generated, "-O2", plan_cache,
                  use_cache=False) is not None)
        obj.write_bytes(b"")  # truncated runtime object
        obj.with_suffix(".failed").unlink(missing_ok=True)
        plan2 = runner._runtime_split_plan(["cc"], generated,
                                           "-O2", plan_cache)
        check("empty runtime object is a miss (rebuild)",
              plan2 is not None and plan2[1] is not None)
    # Impl truncation: banner prefix without sidecar match.
    impl_path = plan_cache / "split-impl-trunc.c"
    impl_path.write_text(
        "/* GENERATED by tools/nod3_runtime_split.py -- x\n"
        "int truncated")
    impl_path.with_suffix(".failed").write_text("x\n")
    check("impl .failed marker honoured with cache",
          runner._resolve_split_impl(plan_cache, impl_path) is None)


def main() -> int:
    with tempfile.TemporaryDirectory(
            prefix="nod3-compile-cache-") as td:
        tmp = pathlib.Path(td)
        mask_cases()
        nod3c_policy()
        fingerprint(tmp)
        reachable_keys(tmp)
        emit_cache(tmp)
        split_markers(tmp)
        impl_cache(tmp)
        audit_fixes(tmp)
    print(f"compile_time_cache: {CHECKS - len(FAILURES)}/{CHECKS} "
          "passed")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    raise SystemExit(main())
