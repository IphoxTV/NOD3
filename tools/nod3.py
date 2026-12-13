#!/usr/bin/env python3
"""NOD3 universal runner.

One command on Linux, macOS and Windows:

    python tools/nod3.py check program.n3     # validate only (fast, no C compiler)
    python tools/nod3.py build program.n3 [-o out] [--debug]
    python tools/nod3.py run   program.n3 [args...]   # '--' before args works too
    python tools/nod3.py test  [file-or-dir ...] [-k substr] [--timeout sec] [-v]
    python tools/nod3.py fmt   program.n3 [--check|--diff|--write]   # '-' = stdin
    python tools/nod3.py wasm  program.n3 [-o out.wasm]
    python tools/nod3.py pkg   ...            # packages: see PACKAGES.md
    python tools/nod3.py --version            # compiler version
    python tools/nod3.py --help [command]

Extra arguments are rejected, never silently ignored (a second file
passed to check/build/fmt is a usage error, rc 2, not a false green).
check caches successful validations (see HELP['check']);
build/run/test cache the compiled program under build_general/.cache/
keyed by the generated C + runtime header + flags: an unchanged
program skips the C compiler entirely (--no-cache to force).
Program builds default to -O2 with a cached precompiled runtime
header (GCC/Clang PCH in the same cache, keyed by headers + pack
defines + compiler + flags; any PCH failure falls back to a plain
compile, NOD3_NO_PCH=1 disables it). --opt1 trades runtime speed
on tight numeric loops for a faster compile (bench/debolezze
leva 3); --debug is -g -O0.
The NOD3 compiler itself is built once into build_general/ and reused
until its sources change. A C11 compiler is required for build/run:
cc/gcc/clang on Unix, cl (MSVC) or gcc/clang on Windows.

Installed layout (cmake --install / make install, see INSTALL.md):
when this file sits in <prefix>/tools/ with a prebuilt
<prefix>/bin/nod3c and no <prefix>/src/, the prebuilt compiler is
used as-is (never rebuilt), build/wasm default output goes to the
current directory, and the program cache lives in
<prefix>/build_general/.cache/ when the prefix is writable, else in
the per-user cache ($NOD3_CACHE_HOME, else $XDG_CACHE_HOME/nod3 or
~/.cache/nod3; %LOCALAPPDATA%\\nod3\\cache on Windows).
"""
from __future__ import annotations

import difflib
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build_general"
EXE = ".exe" if os.name == "nt" else ""
# Installed layout detection: a prebuilt bin/nod3c and no compiler
# sources. A checkout that merely contains bin/nod3c (src/ present)
# stays in checkout mode and rebuilds into build_general/ as before;
# do not install into the checkout root itself.
_PREBUILT = ROOT / "bin" / f"nod3c{EXE}"
INSTALLED = _PREBUILT.is_file() and not (ROOT / "src" / "nod3c.c").is_file()
NOD3C = _PREBUILT if INSTALLED else BUILD / f"nod3c{EXE}"


def _user_cache_dir() -> Path:
    override = os.environ.get("NOD3_CACHE_HOME")
    if override:
        return Path(override)
    if os.name == "nt":
        base = os.environ.get("LOCALAPPDATA") or str(Path.home())
        return Path(base) / "nod3" / "cache"
    base = os.environ.get("XDG_CACHE_HOME") or str(Path.home() / ".cache")
    return Path(base) / "nod3"


# Cache: checkout keeps build_general/.cache; an installed prefix
# keeps it there too while writable (self-contained, removed with
# the prefix), and falls back to the per-user cache when the prefix
# is read-only (e.g. a system prefix) or NOD3_CACHE_HOME is set.
if INSTALLED and (os.environ.get("NOD3_CACHE_HOME")
                  or not os.access(ROOT, os.W_OK)):
    CACHE = _user_cache_dir()
else:
    CACHE = BUILD / ".cache"
# CI #22: std imports resolve deterministically from any cwd.
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
# What nod3c.c actually includes (blocco C: the old list missed
# nod3_runtime.h/nod3_live_studio.h, so editing them served a
# stale compiler, and listed the general runtime header, which
# nod3c does not include, so editing it rebuilt the compiler).
COMPILER_SOURCES = [ROOT / "src" / "nod3c.c",
                    ROOT / "src" / "nod3_general_frontend.h",
                    ROOT / "src" / "nod3_capabilities.h",
                    ROOT / "src" / "nod3_closure_desugar.h",
                    ROOT / "include" / "nod3_runtime.h",
                    ROOT / "include" / "nod3_live_studio.h"]
COMMANDS = ("check", "build", "run", "test", "fmt", "wasm", "pkg")
HELP = {
    "check": "usage: nod3.py check [--no-cache] <program.n3>\n"
             "Validate one program (fast, no C compiler). A successful\n"
             "check is cached keyed by compiler+source+transitive imports\n"
             "(--no-cache forces; failures are never cached). Extra files\n"
             "are rejected: run check once per file, or use 'test'.",
    "build": "usage: nod3.py build <program.n3> [-o <output>] [--debug|--opt1] [--no-cache]\n"
             "Compile to build_general/<stem> in a checkout, ./<stem> when\n"
             "installed (or -o path; parent dirs are created). Default is\n"
             "-O2 plus a cached precompiled runtime header; --opt1 compiles\n"
             "faster but tight numeric loops can run ~2x slower; --debug\n"
             "uses -g -O0 (for gdb/lldb). Unchanged programs are served\n"
             "from the program cache (see module docstring).",
    "run": "usage: nod3.py run [--debug|--opt1] [--no-cache] <program.n3> [--] [args...]\n"
           "Build (cached when unchanged) and run; everything after the\n"
           "program path is passed to the program. Put tool flags before\n"
           "the program path.",
    "test": "usage: nod3.py test [file-or-dir ...] [-k <substr>] [--timeout <sec>] [-v] [--jobs N]\n"
            "Run each test program in its own process: a crash or timeout in\n"
            "--jobs N>1 builds/runs N files concurrently (results stay in\n"
            "file order); only for tests that do not share cwd files.\n"
            "one file does not abort the others. Directories are scanned\n"
            "recursively for *_test.n3 / test_*.n3 / *_tests.n3; with no path,\n"
            "./tests is scanned if it exists. Exit 0 = all pass, 1 = some\n"
            "failed/crashed/timed out, 2 = usage or no tests found.\n"
            "Output of failing files is shown (all files with -v).",
    "fmt": "usage: nod3.py fmt <program.n3|-> [more.n3 ...] [--check|--diff|--write|--docs]\n"
           "Canonical formatter (tools/nod3fmt.py). One file prints to stdout;\n"
           "several files need an explicit mode and are all processed.\n"
           "--check exits 1 if a file would change (CI), --diff also prints\n"
           "the diff, --write rewrites in place, '-' reads stdin.",
    "wasm": "usage: nod3.py wasm <program.n3> [-o <output.wasm>]\n"
            "General C11 -> WebAssembly/WASI (needs emcc or clang+wasi-libc).",
    "pkg": "usage: nod3.py pkg ...   (see PACKAGES.md; 'nod3.py pkg --help')",
}


def usage_error(msg: str, command: str | None = None) -> int:
    print(f"nod3: {msg}", file=sys.stderr)
    if command in HELP:
        print(HELP[command], file=sys.stderr)
    else:
        print("try 'nod3.py --help'", file=sys.stderr)
    return 2


def find_cc() -> list[str] | None:
    env = os.environ.get("CC")
    candidates = [env] if env else []
    candidates += ["cc", "gcc", "clang"] if os.name != "nt" else ["cl", "gcc", "clang", "cc"]
    for name in candidates:
        if name and shutil.which(name):
            return [name]
    return None


def needs_pthread(source: Path) -> bool:
    """Thread pack: generated C carries a link marker when the
    program uses try_thread_*; POSIX needs -pthread, Windows
    (CreateThread/SRWLOCK) and MSVC need nothing."""
    try:
        with source.open("rb") as fh:
            return b"NOD3-LINK: pthread" in fh.read(4096)
    except OSError:
        return False


def needs_dl(source: Path) -> bool:
    """M14 capability packs: generated C carries a link marker when
    the program uses native declarations / HTTPS / SQLite packs.
    -ldl is only needed on Linux with glibc < 2.34 (dlopen moved
    into libc); adding it where the marker exists is harmless on
    newer glibc and keeps one code path."""
    try:
        with source.open("rb") as fh:
            return b"NOD3-LINK: dl" in fh.read(4096)
    except OSError:
        return False


def cc_compile(cc: list[str], source: Path, output: Path, debug: bool = False,
               fast: bool = False, pch_args: list[str] | None = None,
               opt1: bool = False, capture: bool = False):
    if Path(cc[0]).name.lower() in ("cl", "cl.exe"):
        # MSVC: no PCH (unproven on Windows, leva 3); /O1 is the
        # literal --opt1 mapping (minimise size there).
        opt = ["/Od", "/Zi"] if debug else ["/O1"] if opt1 else ["/O2"]
        cmd = cc + ["/nologo", *opt, "/std:c11", f"/I{ROOT / 'include'}",
                    str(source), f"/Fe:{output}"]
    else:
        # fast = REPL/debugger inner loop: -O0 and no -g (nothing
        # here is debugged with gdb; that is what --debug is for).
        opt = (["-O0", "-g"] if debug else ["-O0"] if fast
               else ["-O1"] if opt1 else ["-O2"])
        cmd = cc + [*opt, "-std=c11", "-Wall", "-Wextra"]
        if pch_args:
            cmd += pch_args
        cmd += [f"-I{ROOT / 'include'}", str(source), "-o", str(output)]
        if os.name != "nt":
            cmd.append("-lm")
            if sys.platform.startswith("linux") and needs_dl(source):
                cmd.append("-ldl")
            if needs_pthread(source):
                cmd.append("-pthread")
        else:
            cmd.append("-lws2_32")  # M10 sockets (MSVC: runtime pragma)
            if needs_pthread(source):
                cmd.append("-pthread")  # MinGW thread pack
    if capture:
        proc = subprocess.run(cmd, capture_output=True, text=True)
        return proc.returncode, proc.stdout, proc.stderr
    return subprocess.run(cmd).returncode


_PCH_LOCK = threading.Lock()
_ENSURE_LOCK = threading.Lock()
_CC_FAMILY: dict[str, str | None] = {}


def _cc_family(cc: list[str]) -> str | None:
    """'gcc' / 'clang' / None, from --version (cc may be either)."""
    name = Path(cc[0]).name.lower()
    if name.startswith("clang"):
        return "clang"
    if name.startswith(("gcc", "g++")):
        return "gcc"
    if cc[0] not in _CC_FAMILY:
        family = None
        try:
            # Blocco D: `cc --version` on Ubuntu prints neither
            # "gcc" nor "gnu" ("cc (Ubuntu ...) 13.3.0"), so the
            # PCH silently never engaged for the default cc.
            # `-v` ends with "gcc version ..."/"clang version ..."
            # on stderr for both families.
            proc = subprocess.run(cc + ["-v"], capture_output=True,
                                  text=True, timeout=10)
            out = (proc.stdout + proc.stderr).lower()
            if "clang version" in out or "clang" in out:
                family = "clang"
            elif "gcc version" in out or "gcc" in out \
                    or "gnu" in out:
                family = "gcc"
        except (OSError, subprocess.SubprocessError):
            pass
        _CC_FAMILY[cc[0]] = family
    return _CC_FAMILY[cc[0]]


def _runtime_pch(cc: list[str], generated: Path, opt: str,
                 cache: Path) -> list[str] | None:
    """Extra cc args using a cached precompiled General runtime
    header, or None for a plain compile (leva 3).

    The runtime header (~200 KB, all static) is re-optimised in
    every generated TU: measured interleaved, GCC -O2 hello
    579 ms plain vs 388 ms with PCH, loop 664 vs 454 ms, rows
    (225 KB generated) 2915 vs 2737 ms; Clang -O2 hello 441 vs
    347 ms. The executable is unchanged (same size/output); only
    header parsing is skipped. -O1 was rejected as the default:
    it compiles ~30% faster but a tight numeric loop runs ~2x
    slower under GCC (262 vs 135 ms), so it stays opt-in
    (--opt1). GCC PCH at -O0 was measured slower than plain
    (blocco C) and is not used; the fast REPL path keeps Clang.

    Keyed by every include/*.h byte, the NOD3_PACK_* defines the
    generated C carries, the optimisation level, the compiler
    binary (resolved path + mtime + size) and the platform, so a
    stale PCH cannot be served after any of those change. Built
    to a per-process temp name and os.replace()d into place, so
    concurrent builds never see a partial PCH. Any failure
    (unwritable cache, PCH build error) returns None and the
    caller compiles plainly; a .failed marker keyed the same way
    stops retry storms. NOD3_NO_PCH=1 disables. Windows/MSVC and
    non-GCC/Clang compilers get no PCH."""
    if os.name == "nt" or os.environ.get("NOD3_NO_PCH"):
        return None
    family = _cc_family(cc)
    if family is None or (family == "gcc" and opt == "-O0"):
        return None
    try:
        head = generated.read_bytes()[:4096]
    except OSError:
        return None
    defines = sorted(set(re.findall(rb"#define (NOD3_PACK_[A-Z]+) 1", head)))
    h = hashlib.sha256()
    try:
        for header in sorted((ROOT / "include").glob("*.h")):
            h.update(header.name.encode())
            h.update(header.read_bytes())
    except OSError:
        return None
    for d in defines:
        h.update(d)
    resolved = shutil.which(cc[0]) or cc[0]
    try:
        st = Path(resolved).stat()
        identity = f"{resolved}|{st.st_mtime}|{st.st_size}"
    except OSError:
        identity = resolved
    h.update(f"{family}|{opt}|-std=c11 -Wall -Wextra|{identity}|"
             f"{sys.platform}".encode())
    key = h.hexdigest()[:16]
    if family == "clang":
        pch = cache / f"pch-{key}.pch"
        args = ["-include-pch", str(pch)]
    else:
        # GCC finds <header>.gch in -I dirs before the header
        # itself; the directory holds only that one file.
        pch_dir = cache / f"pch-{key}"
        pch = pch_dir / "nod3_general_runtime.h.gch"
        args = [f"-I{pch_dir}"]
    if pch.exists():
        return args
    if (cache / f"pch-{key}.failed").exists():
        return None
    with _PCH_LOCK:
        if pch.exists():
            return args
        uniq = f"{os.getpid()}.{threading.get_ident()}"
        tmp_dir = cache / f".pch-{key}.{uniq}.tmp"
        tmp = (tmp_dir / "runtime.pch" if family == "clang"
               else tmp_dir / "nod3_general_runtime.h.gch")
        cmd = cc + [opt, "-std=c11", "-Wall", "-Wextra",
                    *[f"-D{d.decode()}=1" for d in defines],
                    f"-I{ROOT / 'include'}", "-x", "c-header",
                    str(ROOT / "include" / "nod3_general_runtime.h"),
                    "-o", str(tmp)]
        try:
            tmp_dir.mkdir(parents=True, exist_ok=True)
            rc = subprocess.run(cmd, capture_output=True).returncode
            if rc == 0 and tmp.exists():
                pch.parent.mkdir(parents=True, exist_ok=True)
                os.replace(tmp, pch)
                return args
        except OSError:
            pass
        finally:
            shutil.rmtree(tmp_dir, ignore_errors=True)
        try:
            (cache / f"pch-{key}.failed").write_text("pch build failed\n")
        except OSError:
            pass
        return None


def ensure_compiler() -> int:
    with _ENSURE_LOCK:
        return _ensure_compiler_locked()


def _ensure_compiler_locked() -> int:
    if INSTALLED:
        # Prebuilt bin/nod3c, no sources to rebuild from: presence is
        # the whole check. A missing binary means a broken install,
        # not a reason to look for src/ that is not shipped.
        if NOD3C.is_file():
            return 0
        print(f"nod3: installed compiler missing: {NOD3C} "
              "(reinstall NOD3, see INSTALL.md)", file=sys.stderr)
        return 2
    BUILD.mkdir(exist_ok=True)
    stale = (not NOD3C.exists() or
             any(s.stat().st_mtime > NOD3C.stat().st_mtime
                 for s in COMPILER_SOURCES if s.exists()))
    if not stale:
        return 0
    cc = find_cc()
    if not cc:
        print("nod3: no C11 compiler found (need cc/gcc/clang, or cl on Windows)",
              file=sys.stderr)
        return 2
    print(f"nod3: building compiler with {cc[0]} ...", file=sys.stderr)
    return cc_compile(cc, ROOT / "src" / "nod3c.c", NOD3C)


def build_program(source: Path, debug: bool = False,
                  use_cache: bool = True,
                  fast: bool = False,
                  opt1: bool = False) -> tuple[int, Path | None, bool]:
    """Compile source; return (rc, exe_path, from_cache).

    The cache key hashes the generated C (which inlines the source and
    its imports, so any edit changes the key), the runtime header, the
    C compiler identity and the flags. nod3c itself always reruns: it
    is milliseconds and is what makes the key trustworthy.

    fast=True is the REPL/debugger inner loop (blocco C): -O0, no
    -g, and clang with a cached runtime PCH when CC is unset and
    clang is available (both are supported C11 compilers; the
    regression suite runs under each). Normal builds are -O2
    (opt1=True: -O1) with the same PCH cache for GCC/Clang
    (leva 3, see _runtime_pch); --debug gets no PCH. An explicit
    CC is always respected. Any compile failure with a PCH
    retries once without it, and any fast-path failure then
    retries with the plain default compiler, so the PCH/fast
    paths can only ever cost time, never correctness."""
    if ensure_compiler() != 0:
        return 2, None, False
    cache = CACHE
    try:
        cache.mkdir(parents=True, exist_ok=True)
    except OSError:
        # Read-only prefix/cache (installed layout normally falls
        # back to the per-user cache before this): build in a
        # temp dir instead of failing; nothing is cached.
        cache = Path(tempfile.mkdtemp(prefix="nod3-cache-"))
    # Unique per call: --jobs threads share this process (and pid).
    tmp_dir = cache / (f".tmp{os.getpid()}.{threading.get_ident()}"
                       f".{threading.get_native_id()}")
    tmp_dir.mkdir(exist_ok=True)
    tmp_c = tmp_dir / f"{source.stem}.c"
    # Capture compiler chatter: 'run' stdout must be the program's
    # stdout only, and 'test' reports must stay readable. On failure
    # everything the compiler said is replayed to stderr.
    proc = subprocess.run([str(NOD3C), "--general", str(source),
                           str(tmp_c)], env=ENV,
                          capture_output=True, text=True)
    if proc.returncode != 0:
        sys.stderr.write(proc.stdout or "")
        sys.stderr.write(proc.stderr or "")
        shutil.rmtree(tmp_dir, ignore_errors=True)
        return proc.returncode, None, False
    if proc.stderr:
        sys.stderr.write(proc.stderr)
    cc = find_cc()
    if fast and not os.environ.get("CC") and os.name != "nt" \
            and shutil.which("clang"):
        cc = ["clang"]
    if not cc:
        shutil.rmtree(tmp_dir, ignore_errors=True)
        print("nod3: no C11 compiler found", file=sys.stderr)
        return 2, None, False
    h = hashlib.sha256()
    h.update(tmp_c.read_bytes())
    # Every runtime/pack header, not just the general runtime:
    # a pack-header-only change (blocco C sqlite authorizer)
    # otherwise served a stale cached executable.
    for header in sorted((ROOT / "include").glob("*.h")):
        h.update(header.name.encode())
        h.update(header.read_bytes())
    mode = ("debug" if debug else "fast" if fast
            else "opt1" if opt1 else "opt")
    h.update(f"{cc[0]}|{mode}|{os.name}".encode())
    key = h.hexdigest()[:16]
    generated = cache / f"{source.stem}-{key}.c"
    program = cache / f"{source.stem}-{key}{EXE}"
    os.replace(tmp_c, generated)
    shutil.rmtree(tmp_dir, ignore_errors=True)
    if use_cache and program.exists():
        return 0, program, True
    tmp_exe = cache / (f".{source.stem}-{key}.{os.getpid()}"
                       f".{threading.get_ident()}{EXE}")
    opt = "-O0" if fast else "-O1" if opt1 else "-O2"
    pch_args = None if debug else _runtime_pch(cc, generated, opt, cache)
    if pch_args:
        # Captured so a corrupt-PCH error is not shown when the
        # plain retry below succeeds; warnings replay on success.
        rc, out, err = cc_compile(cc, generated, tmp_exe, debug=debug,
                                  fast=fast, pch_args=pch_args,
                                  opt1=opt1, capture=True)
        if rc == 0:
            sys.stdout.write(out or "")
            sys.stderr.write(err or "")
    else:
        rc = cc_compile(cc, generated, tmp_exe, debug=debug, fast=fast,
                        opt1=opt1)
    if rc != 0 and pch_args:
        # A stale/corrupt PCH must never be the reason a build
        # fails: retry the identical compile without it.
        tmp_exe.unlink(missing_ok=True)
        rc = cc_compile(cc, generated, tmp_exe, debug=debug, fast=fast,
                        opt1=opt1)
    if rc != 0 and fast:
        # Fast path must never be the reason a build fails: retry
        # with the default compiler.
        fallback = find_cc()
        if fallback and fallback != cc:
            tmp_exe.unlink(missing_ok=True)
            rc = cc_compile(fallback, generated, tmp_exe, fast=True)
    if rc != 0:
        tmp_exe.unlink(missing_ok=True)
        return rc, None, False
    os.replace(tmp_exe, program)
    return 0, program, False


def wasm_build(source: Path, output: Path | None = None) -> int:
    """General C11 -> WebAssembly/WASI. Needs emcc or clang+wasi-libc
    sysroot (tools/wasm_target.py); without one this is a defined
    error with probe evidence, never a fake .wasm."""
    sys.path.insert(0, str(ROOT / "tools"))
    import wasm_target
    toolchain = wasm_target.detect_toolchain()
    if toolchain is None:
        print("nod3: no WebAssembly toolchain found", file=sys.stderr)
        for line in wasm_target.evidence():
            print(f"nod3:   {line}", file=sys.stderr)
        print("nod3: install wasi-sdk or Emscripten, see BUILDING.md",
              file=sys.stderr)
        return 2
    if ensure_compiler() != 0:
        return 2
    # Generated C is scratch: keep it in the cache dir when installed
    # (prefix may be read-only), in build_general/ in a checkout.
    scratch = CACHE if INSTALLED else BUILD
    scratch.mkdir(parents=True, exist_ok=True)
    generated = scratch / (source.stem + ".c")
    rc = subprocess.run([str(NOD3C), "--general", str(source),
                         str(generated)], env=ENV).returncode
    if rc != 0:
        return rc
    program = output or ((Path.cwd() if INSTALLED else BUILD)
                         / (source.stem + ".wasm"))
    program.parent.mkdir(parents=True, exist_ok=True)
    cmd = wasm_target.build_wasm(toolchain, generated, program)
    print(f"nod3: building wasm with {toolchain['describe']} ...",
          file=sys.stderr)
    rc = subprocess.run(cmd).returncode
    if rc == 0:
        print(f"nod3: built {program}", file=sys.stderr)
    return rc


def parse_build_flags(args: list[str], command: str,
                      allow_output: bool) -> tuple[Path | None, Path | None,
                                                    bool, bool, bool,
                                                    int | None]:
    """(source, output, debug, use_cache, opt1, error_rc)."""
    source = output = None
    debug = False
    use_cache = True
    opt1 = False
    i = 0
    while i < len(args):
        a = args[i]
        if a in ("-o", "--output") and allow_output:
            if output is not None or i + 1 >= len(args):
                return None, None, debug, use_cache, opt1, usage_error(
                    f"{a} needs exactly one output path", command)
            output = Path(args[i + 1])
            i += 2
        elif a == "--debug" and command == "build":
            debug = True
            i += 1
        elif a == "--opt1" and command == "build":
            opt1 = True
            i += 1
        elif a == "--no-cache" and command == "build":
            use_cache = False
            i += 1
        elif a.startswith("-") and a != "-":
            return None, None, debug, use_cache, opt1, usage_error(
                f"unknown option {a!r}", command)
        elif source is None:
            source = Path(a)
            i += 1
        else:
            return None, None, debug, use_cache, opt1, usage_error(
                f"unexpected extra argument {a!r} (one program at a time)",
                command)
    if source is None:
        return None, None, debug, use_cache, opt1, usage_error(
            "missing program path", command)
    if debug and opt1:
        return None, None, debug, use_cache, opt1, usage_error(
            "--debug and --opt1 are mutually exclusive", command)
    return source, output, debug, use_cache, opt1, None


def check_source(source: Path, command: str) -> int | None:
    if not source.exists():
        return usage_error(f"source not found: {source}", command)
    if not source.is_file():
        return usage_error(f"source is not a file: {source}", command)
    return None


def cmd_build(args: list[str]) -> int:
    source, output, debug, use_cache, opt1, err = parse_build_flags(args, "build", True)
    if err is not None:
        return err
    if (err := check_source(source, "build")) is not None:
        return err
    rc, program, cached = build_program(source, debug, use_cache,
                                        opt1=opt1)
    if rc != 0:
        return rc
    # Default output: build_general/ in a checkout (as before), the
    # current directory when installed (the prefix may be read-only
    # and is not the user's workspace).
    dest = output or ((Path.cwd() if INSTALLED else BUILD)
                      / (source.stem + EXE))
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.resolve() != program.resolve():
        shutil.copy2(program, dest)
    if output is None and not INSTALLED:
        # Compatibility: generated C next to the default exe, as before.
        gen = program.with_suffix(".c")
        if gen.exists():
            shutil.copy2(gen, BUILD / (source.stem + ".c"))
    print(f"nod3: built {dest}" + (" (cached)" if cached else ""),
          file=sys.stderr)
    return 0


def cmd_run(args: list[str]) -> int:
    debug = False
    use_cache = True
    opt1 = False
    while args and args[0] in ("--debug", "--no-cache", "--opt1"):
        if args[0] == "--debug":
            debug = True
        elif args[0] == "--opt1":
            opt1 = True
        else:
            use_cache = False
        args = args[1:]
    if debug and opt1:
        return usage_error("--debug and --opt1 are mutually exclusive",
                           "run")
    if not args:
        return usage_error("missing program path", "run")
    source, rest = Path(args[0]), args[1:]
    if rest and rest[0] == "--":
        rest = rest[1:]
    if (err := check_source(source, "run")) is not None:
        return err
    rc, program, _ = build_program(source, debug, use_cache,
                                   opt1=opt1)
    if rc != 0:
        return rc
    return subprocess.run([str(program), *rest]).returncode


_IMPORT_RE = re.compile(
    r'\bimport\s+(?:"([^"]+)"|([A-Za-z_][A-Za-z0-9_]*))'
    r'\s*(?:as\s+[A-Za-z_][A-Za-z0-9_]*)?\s*;')
# Constructs whose check outcome can depend on state outside the
# source+import bytes (capability roots/cwd, agent budgets, native
# libraries, graph modules): never serve those from cache.
_CHECK_BYPASS_RE = re.compile(
    r'\b(capabilities|intent)\b|\bnative\s+fn\b|\bgraph\s+"')


def _check_cache_key(source: Path) -> str | None:
    """Key for a successful --check, or None to bypass the cache.

    Hashes the compiler binary, the source path as passed (it is
    echoed in the OK line) and the resolved path+bytes of the
    source and every transitively imported module. Resolution
    mirrors the frontend for the forms it accepts: `import name;`
    is <importer>/std/name.n3 then $NOD3_HOME/std/name.n3 (the
    wrapper pins NOD3_HOME=ROOT, ahead of any cwd fallback);
    `import "rel.n3";` is importer-relative, with the std/
    component falling back to ROOT. Anything else (pkg:, missing
    file, bypass construct above) returns None: the real check
    runs and its result is not cached. Import-looking text in
    comments/strings can only cause a bypass or an extra hashed
    file, never a stale hit."""
    try:
        h = hashlib.sha256()
        h.update(NOD3C.read_bytes())
        h.update(str(source).encode())
        seen: set[Path] = set()
        stack = [source.resolve()]
        while stack:
            path = stack.pop()
            if path in seen:
                continue
            seen.add(path)
            if len(seen) > 256:
                return None
            data = path.read_bytes()
            h.update(str(path).encode())
            h.update(data)
            text = data.decode("utf-8", errors="replace")
            code = re.sub(r'"(?:\\.|[^"\\])*"', '""', text)
            code = re.sub(r"(?m)(#|//).*$", "", code)
            if _CHECK_BYPASS_RE.search(code):
                return None
            for quoted, short in _IMPORT_RE.findall(text):
                if short:
                    cands = [path.parent / "std" / f"{short}.n3",
                             ROOT / "std" / f"{short}.n3"]
                elif quoted.startswith("pkg:"):
                    return None
                else:
                    cands = [path.parent / quoted]
                    if quoted.startswith("std/"):
                        cands.append(ROOT / quoted)
                    elif "/std/" in quoted:
                        cands.append(ROOT / "std" /
                                     quoted.split("/std/", 1)[1])
                target = next((c for c in cands if c.is_file()), None)
                if target is None:
                    return None
                stack.append(target.resolve())
        return h.hexdigest()[:32]
    except OSError:
        return None


def cmd_check(args: list[str]) -> int:
    use_cache = True
    if "--no-cache" in args:
        use_cache = False
        args = [a for a in args if a != "--no-cache"]
    for a in args:
        if a.startswith("-") and a != "-":
            return usage_error(f"unknown option {a!r}", "check")
    if len(args) != 1:
        extra = f" {args[1]!r}" if len(args) > 1 else ""
        return usage_error(
            f"check takes exactly one program (unexpected{extra}); "
            "extra files are not silently ignored", "check")
    source = Path(args[0])
    if (err := check_source(source, "check")) is not None:
        return err
    if ensure_compiler() != 0:
        return 2
    # Import-heavy checks dominate the repair loop (idiom ~285 ms,
    # web ~1.2 s median on the shared VM vs ~12 ms bare); a repeat
    # check of unchanged bytes is served from cache. Only success
    # is cached, so repair errors are always fresh.
    key = _check_cache_key(source) if use_cache else None
    entry = CACHE / f"check-{key}.ok" if key else None
    if entry is not None and entry.is_file() and not entry.is_symlink():
        try:
            cached = entry.read_text()
            # A planted cache entry must at least look like the OK
            # line for this exact source path; anything else is a
            # miss, never a false green.
            if cached.startswith(f"[NOD3 General] OK {source} ("):
                sys.stdout.write(cached)
                return 0
        except OSError:
            pass
    proc = subprocess.run([str(NOD3C), "--check", str(source)],
                          env=ENV, capture_output=True, text=True)
    sys.stdout.write(proc.stdout or "")
    sys.stderr.write(proc.stderr or "")
    if entry is not None and proc.returncode == 0:
        try:
            CACHE.mkdir(parents=True, exist_ok=True)
            tmp = CACHE / f".check-{key}.{os.getpid()}.tmp"
            tmp.write_text(proc.stdout or "")
            os.replace(tmp, entry)
        except OSError:
            pass
    return proc.returncode


def discover_tests(paths: list[Path]) -> tuple[list[Path], int | None]:
    files: list[Path] = []
    for p in paths:
        if p.is_file():
            files.append(p)
        elif p.is_dir():
            found = sorted({f for pat in ("*_test.n3", "test_*.n3", "*_tests.n3")
                            for f in p.rglob(pat)})
            if not found:
                return [], usage_error(
                    f"no *_test.n3/test_*.n3 files under {p}", "test")
            files.extend(found)
        else:
            return [], usage_error(f"test path not found: {p}", "test")
    # Dedupe, keep order.
    seen: set[Path] = set()
    uniq = [f for f in files if not (f.resolve() in seen or seen.add(f.resolve()))]
    return uniq, None


def cmd_test(args: list[str]) -> int:
    paths: list[Path] = []
    pattern = None
    timeout = 60.0
    verbose = False
    jobs = 1
    i = 0
    while i < len(args):
        a = args[i]
        if a in ("-k", "--filter"):
            if i + 1 >= len(args):
                return usage_error(f"{a} needs a substring", "test")
            pattern = args[i + 1]
            i += 2
        elif a == "--timeout":
            if i + 1 >= len(args):
                return usage_error("--timeout needs seconds", "test")
            try:
                timeout = float(args[i + 1])
            except ValueError:
                return usage_error(f"invalid --timeout {args[i + 1]!r}", "test")
            if timeout <= 0:
                return usage_error("--timeout must be > 0", "test")
            i += 2
        elif a in ("-v", "--verbose"):
            verbose = True
            i += 1
        elif a in ("--jobs", "-j"):
            if i + 1 >= len(args):
                return usage_error("--jobs needs a count", "test")
            try:
                jobs = int(args[i + 1])
            except ValueError:
                return usage_error(f"invalid --jobs {args[i + 1]!r}", "test")
            if jobs < 1 or jobs > 64:
                return usage_error("--jobs must be in 1..64", "test")
            i += 2
        elif a.startswith("-") and a != "-":
            return usage_error(f"unknown option {a!r}", "test")
        else:
            paths.append(Path(a))
            i += 1
    if not paths:
        if Path("tests").is_dir():
            paths = [Path("tests")]
        else:
            return usage_error(
                "no test files given and no ./tests directory to scan", "test")
    files, err = discover_tests(paths)
    if err is not None:
        return err
    if pattern is not None:
        files = [f for f in files if pattern in str(f)]
        if not files:
            return usage_error(f"no test files match -k {pattern!r}", "test")

    def run_one(f: Path) -> tuple[str, str, str]:
        """(status, headline, output) for one test file."""
        rc, program, _ = build_program(f)
        if rc != 0 or program is None:
            return "build", f"BUILD-FAIL {f} (compiler rc {rc})", ""
        try:
            proc = subprocess.run([str(program)], capture_output=True,
                                  text=True, timeout=timeout)
            out = (proc.stdout or "") + (proc.stderr or "")
            if proc.returncode == 0:
                status = "pass"
            elif proc.returncode == 1:
                status = "fail"
            else:
                status = "crash"
            label = {"pass": "PASS", "fail": "FAIL", "crash": "CRASH"}[status]
            detail = "" if status == "pass" else f" (exit {proc.returncode})"
        except subprocess.TimeoutExpired as e:
            status, label = "timeout", "TIMEOUT"
            detail = f" (>{timeout:g}s, killed)"
            out = ((e.stdout or b"").decode(errors="replace")
                   if isinstance(e.stdout, bytes) else (e.stdout or ""))
        return status, f"{label} {f}{detail}", out

    # --jobs>1: build/run concurrently, report in file order.
    # Isolation is still process-only (shared cwd), so this is
    # opt-in for suites whose tests do not share files.
    if jobs > 1 and len(files) > 1:
        from concurrent.futures import ThreadPoolExecutor
        if ensure_compiler() != 0:
            return 2
        with ThreadPoolExecutor(max_workers=jobs) as pool:
            results = list(pool.map(run_one, files))
    else:
        results = [run_one(f) for f in files]
    counts = {"pass": 0, "fail": 0, "crash": 0, "timeout": 0, "build": 0}
    for status, headline, out in results:
        counts[status] += 1
        print(headline)
        if out.strip() and (verbose or status != "pass"):
            for line in out.rstrip("\n").splitlines():
                print(f"    {line}")
    bad = len(files) - counts["pass"]
    print(f"test: {counts['pass']} passed, {counts['fail']} failed, "
          f"{counts['crash']} crashed, {counts['timeout']} timed out, "
          f"{counts['build']} build-failed ({len(files)} files)")
    return 1 if bad else 0


def cmd_fmt(args: list[str]) -> int:
    sys.path.insert(0, str(ROOT / "tools"))
    import nod3fmt
    return nod3fmt.main(args)


def main(argv: list[str]) -> int:
    args = argv[1:]
    if not args:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    head = args[0]
    if head in ("--help", "-h", "help"):
        if len(args) == 1:
            print(__doc__.strip())
            return 0
        if len(args) == 2 and args[1] in HELP:
            print(HELP[args[1]])
            return 0
        return usage_error(f"unknown help topic {args[1]!r} "
                           f"(commands: {', '.join(COMMANDS)})")
    if head in ("--version", "-V", "version"):
        if len(args) != 1:
            return usage_error(f"unexpected extra argument {args[1]!r}")
        if ensure_compiler() != 0:
            return 2
        return subprocess.run([str(NOD3C), "--version"], env=ENV).returncode
    if head == "pkg":
        sys.path.insert(0, str(ROOT / "tools"))
        import nod3pkg
        return nod3pkg.main(["nod3pkg", *args[1:]])
    if head not in COMMANDS:
        close = difflib.get_close_matches(head, COMMANDS, n=1)
        hint = f" (did you mean {close[0]!r}?)" if close else ""
        return usage_error(f"unknown command {head!r}{hint}")
    if len(args) >= 2 and args[1] in ("--help", "-h"):
        if len(args) != 2:
            return usage_error(f"unexpected extra argument {args[2]!r}", head)
        print(HELP[head])
        return 0
    rest = args[1:]
    if head == "check":
        return cmd_check(rest)
    if head == "build":
        return cmd_build(rest)
    if head == "run":
        return cmd_run(rest)
    if head == "test":
        return cmd_test(rest)
    if head == "fmt":
        return cmd_fmt(rest)
    # wasm
    source, output, _, _, _, err = parse_build_flags(rest, "wasm", True)
    if err is not None:
        return err
    if (err := check_source(source, "wasm")) is not None:
        return err
    return wasm_build(source, output)


if __name__ == "__main__":
    try:
        raise SystemExit(main(sys.argv))
    except KeyboardInterrupt:
        print("nod3: interrupted", file=sys.stderr)
        raise SystemExit(130)
    except BrokenPipeError:
        raise SystemExit(1)
    except OSError as e:
        print(f"nod3: {e.strerror or e}: {e.filename or ''}".rstrip(": "),
              file=sys.stderr)
        raise SystemExit(2)
