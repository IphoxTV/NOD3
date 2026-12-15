#!/usr/bin/env python3
"""Compile-time policy (tools/nod3.py, bench/perf-runtime follow-up 8).

Large programs (generated C >= 256 KiB: Ledger/Studio/Island)
prefer Clang for the program compile on Unix when CC is unset
and clang is present -- measured warm-recompile CPU roughly
halved there, headless app runs faster, identical hashes --
while small programs keep the default compiler (Clang fib
+71% / closure +14% CPU there). CC always wins,
NOD3_NO_CLANG_AUTO=1 disables, --debug and Windows never
switch, and an auto-Clang compile failure retries with the
default compiler. Also gated: $NOD3_CACHE_HOME is honoured in
a checkout (shared/isolated cache; default unchanged),
_cc_family classifies a cc symlink chain by its resolved
basename without executing anything, and importing the runner
does not import difflib (lazy, unknown-command hint only).

Usage: python3 tests/compile_time_policy_integration.py
Exit 0 = all checks passed. Expected count: 15/15 on Unix with
Clang present, 13/13 on Windows (no cc symlink family pair, no
auto-Clang build/fallback pair there -- 13/13 is a full pass,
not 13/15).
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
LARGE = runner.CLANG_AUTO_MIN_BYTES
HELLO = 'fn main() { print("hello", 6 * 7); }\n'


def check(name: str, condition: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    if condition:
        print(f"  ok   {name}")
    else:
        FAILURES.append(name)
        print(f"  FAIL {name} {detail}")


class Env:
    """Exact env for the policy vars, restored on exit."""

    VARS = ("CC", "NOD3_NO_CLANG_AUTO")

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


def policy_matrix() -> None:
    have_clang = runner.shutil.which("clang") is not None
    with Env():
        check("large + CC unset -> clang (when present)",
              runner._auto_clang(["cc"], False, LARGE)
              == (["clang"] if have_clang and os.name != "nt" else None))
        check("small stays default",
              runner._auto_clang(["cc"], False, LARGE - 1) is None)
        check("debug never switches",
              runner._auto_clang(["cc"], True, LARGE) is None)
        check("already clang stays",
              runner._auto_clang(["clang"], False, LARGE) is None)
    with Env(CC="gcc"):
        check("explicit CC wins",
              runner._auto_clang(["gcc"], False, LARGE) is None)
    with Env(NOD3_NO_CLANG_AUTO="1"):
        check("NOD3_NO_CLANG_AUTO disables",
              runner._auto_clang(["cc"], False, LARGE) is None)
    # No clang on PATH -> no preference (rig which, restore).
    real_which = runner.shutil.which
    runner.shutil.which = lambda name: None
    try:
        with Env():
            check("clang absent -> default",
                  runner._auto_clang(["cc"], False, LARGE) is None)
    finally:
        runner.shutil.which = real_which


def family_symlink(tmp: pathlib.Path) -> None:
    if os.name == "nt":
        check("cc symlink family (skipped on Windows)", True)
        return
    for target, family in (("gcc-99", "gcc"), ("clang-99", "clang")):
        real = tmp / target
        real.write_text("#!/bin/sh\n")
        link = tmp / f"cc-{family}"
        link.symlink_to(real)

        def _no_exec(*_args, **_kwargs):
            raise AssertionError("family probe executed a compiler")

        real_run = subprocess.run
        subprocess.run = _no_exec  # runner.subprocess is this module
        try:
            got = runner._cc_family([str(link)])
        except AssertionError:
            got = "compiler executed"
        finally:
            subprocess.run = real_run
        check(f"cc -> {target} classified {family} without exec",
              got == family, f"got {got!r}")


def build_with_recording(tmp: pathlib.Path, name: str,
                         fail_clang: bool = False):
    """In-process build_program (isolated cache, threshold
    lowered so HELLO counts as large) recording the compiler
    of every cc_compile call. Optionally every Clang plain
    compile fails, proving the default-compiler retry."""
    src = tmp / f"{name}.n3"
    src.write_text(HELLO, encoding="utf-8")
    calls: list[list[str]] = []
    real_compile = runner.cc_compile
    def recording(cc, *args, **kwargs):
        calls.append(list(cc))
        # Fail every plain Clang compile (the PCH retry is also
        # Clang; only the default-compiler retry may succeed).
        if fail_clang and cc == ["clang"] \
                and not kwargs.get("compile_only") \
                and kwargs.get("link_objects") is None:
            return 1, "", "rigged clang failure"
        return real_compile(cc, *args, **kwargs)

    saved_cache = runner.CACHE
    saved_min = runner.CLANG_AUTO_MIN_BYTES
    runner.CACHE = tmp / f"cache-{name}"
    runner.CLANG_AUTO_MIN_BYTES = 1
    runner.cc_compile = recording
    try:
        with Env():
            rc, program, _cached = runner.build_program(
                src, use_cache=False)
    finally:
        runner.cc_compile = real_compile
        runner.CACHE = saved_cache
        runner.CLANG_AUTO_MIN_BYTES = saved_min
    out = ""
    if rc == 0 and program is not None:
        run = subprocess.run([str(program)], capture_output=True,
                             text=True, cwd=tmp, timeout=60)
        out = run.stdout.strip()
    return rc, out, calls


def build_integration(tmp: pathlib.Path) -> None:
    if runner.ensure_compiler() != 0:
        check("nod3c available", False)
        return
    have_clang = runner.shutil.which("clang") is not None \
        and os.name != "nt"
    rc, out, calls = build_with_recording(tmp, "auto")
    if have_clang:
        check("large build compiles with clang",
              rc == 0 and ["clang"] in calls, f"rc={rc} calls={calls}")
    else:
        check("no clang: large build uses default compiler",
              rc == 0 and ["clang"] not in calls,
              f"rc={rc} calls={calls}")
    check("auto build output", out == "hello 42", repr(out))
    if have_clang:
        rc, out, calls = build_with_recording(
            tmp, "fallback", fail_clang=True)
        default = runner.find_cc()
        check("clang failure retries default compiler",
              rc == 0 and out == "hello 42"
              and default in calls,
              f"rc={rc} out={out!r} calls={calls} default={default}")


def cache_home(tmp: pathlib.Path) -> None:
    src = tmp / "cachehome.n3"
    src.write_text(HELLO, encoding="utf-8")
    cache = tmp / "shared-cache"
    env = {**os.environ, "NOD3_CACHE_HOME": str(cache)}
    env.pop("CC", None)
    argv = [sys.executable, str(ROOT / "tools" / "nod3.py"),
            "build", str(src), "-o", str(tmp / "cachehome-exe")]
    first = subprocess.run(argv, cwd=ROOT, env=env,
                           capture_output=True, text=True, timeout=300)
    entries = list(cache.glob("cachehome-*")) if cache.is_dir() else []
    check("NOD3_CACHE_HOME honoured in checkout",
          first.returncode == 0 and bool(entries),
          f"rc={first.returncode} entries={entries} "
          f"err={first.stderr.strip()[-200:]}")
    second = subprocess.run(argv, cwd=ROOT, env=env,
                            capture_output=True, text=True, timeout=300)
    check("shared cache second build is a hit",
          second.returncode == 0 and "(cached)" in second.stderr,
          second.stderr.strip()[-200:])


def lazy_difflib() -> None:
    proc = subprocess.run(
        [sys.executable, "-c",
         "import sys; sys.path.insert(0, 'tools'); import nod3; "
         "print('difflib' in sys.modules)"],
        cwd=ROOT, capture_output=True, text=True, timeout=60)
    check("import nod3 does not import difflib",
          proc.stdout.strip() == "False", proc.stdout + proc.stderr)


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="nod3-compile-policy-") as td:
        tmp = pathlib.Path(td)
        policy_matrix()
        family_symlink(tmp)
        build_integration(tmp)
        cache_home(tmp)
        lazy_difflib()
    print(f"compile_time_policy: {CHECKS - len(FAILURES)}/{CHECKS} passed")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    raise SystemExit(main())
