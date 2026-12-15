#!/usr/bin/env python3
"""NOD3 universal runner.

One command on Linux, macOS and Windows:

    python tools/nod3.py check program.n3     # validate only (fast, no C compiler)
    python tools/nod3.py build program.n3 [-o out] [--debug]
    python tools/nod3.py run   program.n3 [args...]   # '--' before args works too
    python tools/nod3.py test  [file-or-dir ...] [-k substr] [--timeout sec] [-v]
    python tools/nod3.py fmt   program.n3 [--check|--diff|--write]   # '-' = stdin
    python tools/nod3.py wasm  program.n3 [-o out.wasm]
    python tools/nod3.py pkg   ...            # packages: see docs/PACKAGES.md
    python tools/nod3.py --version            # compiler version
    python tools/nod3.py --help [command]

Extra arguments are rejected, never silently ignored (a second file
passed to check/build/fmt is a usage error, rc 2, not a false green).
check caches successful validations (see HELP['check']);
build/run/test cache the compiled program under build_general/.cache/
(or $NOD3_CACHE_HOME when set, in a checkout too: the key carries
the generated C + reachable headers + compiler + flags +
platform/arch + compiler-search environment (CPATH/LIBRARY_PATH/
SDKROOT/MSVC LIB/...), so one
cache can be shared across checkouts or isolated per CI job):
an unchanged program skips the C compiler entirely, and the
frontend emit itself is cached keyed by the nod3c binary +
source/import closure, so a cache hit does not rerun nod3c
either (--no-cache forces both and retries memoized
split/PCH/impl failures; NOD3_NO_EMIT_CACHE=1 disables
the emit cache). Cache keys hash only the headers a compile
can read (enabled packs, not unrelated/disabled-pack headers),
and cc/gcc naming the same binary share entries.
Program builds default to -O2. With GCC/Clang the default is
plain single-TU: the whole static runtime is optimised into the
program, which is the fastest code there (measured 2026-12-14,
CPU median: split costs fib +6%, closure +10%, matmul +95% --
extern runtime state defeats hoisting in tight loops). The split
runtime TU (program TU includes only the declarations header
include/nod3_general_runtime_decls.h and links one cached runtime
object per pack combination + compiler + flags, built in parallel
with the program TU on a cold cache) buys compile time instead,
so with GCC/Clang it is opt-in: it engages automatically only
for large programs (generated C >= 256 KiB, e.g. Ledger / Studio
/ Island at 480 KiB-1.2 MiB, where compile time dominates and the
code is app-shaped, not a tight numeric loop), or at any size
with NOD3_RUNTIME_SPLIT=1. MSVC differs by workload shape, not
size: on the Windows PC split matmul ran 1.207 s vs plain
3.128 s (the opposite of GCC) while split fib/closure cost
+16%/+24%, so MSVC also auto-splits small programs whose
generated C carries the fused nested-load multiply helper
(n3g_mul_boxed_get_i, the matmul shape) and stays plain
otherwise. NOD3_RUNTIME_SPLIT=0 or NOD3_NO_RUNTIME_SPLIT=1
forces plain on every compiler;
NOD3_RUNTIME_SPLIT_MIN_BYTES=N moves the auto size threshold.
Large programs on Unix also prefer Clang for the program compile
when CC is unset and clang is present (same >= 256 KiB gate;
measured 2026-12-14, GCC 13.3 vs Clang 23, warm-recompile CPU:
Ledger 15.9 -> 7.2 s, Studio 43.3 -> 17.6 s, Island 14.6 ->
6.9 s, headless app runs 20-34% faster with identical hashes;
small programs stay on the default compiler because Clang ran
fib +71% and closure +14% there). CC=<compiler> always wins,
NOD3_NO_CLANG_AUTO=1 disables the preference, --debug and
Windows never switch, and any auto-Clang compile failure
retries once with the default compiler, so it can only cost
time, never correctness.
Any split
failure, a stale declarations header, or --debug falls back
to the plain single-TU compile with a cached precompiled runtime
header (GCC/Clang/MSVC PCH in the same cache, keyed by headers + pack
defines + compiler + flags; any PCH failure falls back to a plain
compile, NOD3_NO_PCH=1 disables it). --opt1 trades runtime speed
on tight numeric loops for a faster compile (bench/debolezze
leva 3); --debug is -g -O0.
The NOD3 compiler itself is built once into build_general/ and reused
until its sources change; on Unix with CC unset it is built at
-O1 (measured build CPU -48% GCC / -17% Clang, byte-identical
emit, small emit penalty; NOD3_NOD3C_O2=1 forces -O2, an
explicit CC and Windows keep -O2//O2). A C11 compiler is required for build/run:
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


# Cache: $NOD3_CACHE_HOME wins everywhere (shared across
# checkouts -- the key carries generated C + headers + compiler
# + flags, so a foreign entry can only hit when it is the same
# build -- or isolated per CI job for a true cold measure).
# Otherwise a checkout keeps build_general/.cache and an
# installed prefix keeps it there too while writable
# (self-contained, removed with the prefix), falling back to
# the per-user cache when the prefix is read-only.
if os.environ.get("NOD3_CACHE_HOME") or (
        INSTALLED and not os.access(ROOT, os.W_OK)):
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
             "-O2; GCC/Clang default plain single-TU (fastest runtime),\n"
             "large programs (generated C >= 256 KiB) or\n"
             "NOD3_RUNTIME_SPLIT=1 use a cached runtime object (split TU,\n"
             "faster compile, plain+PCH fallback); MSVC also auto-splits\n"
             "small matmul-shaped programs (split beat plain there);\n"
             "NOD3_NO_RUNTIME_SPLIT=1 forces plain at any size.\n"
             "Large programs on Unix prefer Clang when CC is unset\n"
             "(compile ~2x faster there; CC=... wins,\n"
             "NOD3_NO_CLANG_AUTO=1 disables, failure retries with\n"
             "the default compiler). --opt1 compiles\n"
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
    "pkg": "usage: nod3.py pkg ...   (see docs/PACKAGES.md; 'nod3.py pkg --help')",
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
               opt1: bool = False, capture: bool = False,
               obj_path: Path | None = None,
               compile_only: bool = False,
               extra_args: list[str] | None = None,
               link_objects: list[Path] | None = None,
               marker_source: Path | None = None,
               warnings: bool = False):
    # compile_only: source -> object at output (split runtime TU).
    # link_objects: extra objects linked with source (which may then
    # be an object itself); marker_source carries the NOD3-LINK
    # markers when source is not the generated C. extra_args are
    # compiler flags before the source (pack -D defines for the
    # runtime TU, -pthread).
    if Path(cc[0]).name.lower() in ("cl", "cl.exe"):
        # MSVC: /O1 is the literal --opt1 mapping (minimise size
        # there). PCH args (/Yu + /Fp, see _runtime_pch) precede
        # the source; /Fo pins the object next to the output
        # instead of the caller's cwd, where concurrent builds of
        # same-stem programs would collide on <stem>.obj.
        opt = (["/Od", "/Zi"] if debug else ["/Od"] if fast
               else ["/O1"] if opt1 else ["/O2"])
        obj = obj_path or output.with_suffix(".obj")
        cmd = cc + ["/nologo", *opt, "/std:c11"]
        if debug:
            # Pin the compiler PDB next to the object: the
            # default vcNNN.pdb in cwd collides (C1041) across
            # parallel debug builds and dirties the caller cwd.
            cmd += [f"/Fd{obj.with_suffix('.compiler.pdb')}", "/FS"]
        if pch_args:
            cmd += pch_args
        if extra_args:
            cmd += extra_args
        cmd += [f"/I{ROOT / 'include'}", str(source)]
        if compile_only:
            cmd += ["/c", f"/Fo{output}"]
        elif link_objects is not None:
            # Link step over objects: no optimisation flags (cl
            # would only warn they are ignored for .obj inputs).
            cmd = cc + ["/nologo", str(source),
                        *[str(o) for o in link_objects],
                        f"/Fe:{output}", "/link", "/INCREMENTAL:NO",
                        "/OPT:REF"]
        else:
            cmd += [f"/Fo{obj}", f"/Fe:{output}",
                    "/link", "/INCREMENTAL:NO"]
            if debug:
                cmd.append(f"/PDB:{output.with_suffix('.pdb')}")
    else:
        # fast = REPL/debugger inner loop: -O0 and no -g (nothing
        # here is debugged with gdb; that is what --debug is for).
        opt = (["-O0", "-g"] if debug else ["-O0"] if fast
               else ["-O1"] if opt1 else ["-O2"])
        markers = marker_source or source
        if link_objects is not None:
            gc = ("-Wl,-dead_strip" if sys.platform == "darwin"
                  else "-Wl,--gc-sections")
            cmd = cc + [str(source), *[str(o) for o in link_objects],
                        gc, "-o", str(output)]
        else:
            # -Wall -Wextra only for --debug and for building nod3c
            # itself (warnings=True): on generated C they are not
            # actionable by the NOD3 author and measured -17%
            # median compile CPU (2.56 -> 2.13 s, fib TU, GCC 13.3
            # -O2, interleaved reps 9, byte-identical exe) when
            # dropped. Errors still fail the build and are replayed.
            cmd = cc + [*opt, "-std=c11"]
            if debug or warnings:
                cmd += ["-Wall", "-Wextra"]
            if pch_args:
                cmd += pch_args
            if extra_args:
                cmd += extra_args
            cmd += [f"-I{ROOT / 'include'}", str(source)]
            if compile_only:
                cmd += ["-c", "-o", str(output)]
                if capture:
                    proc = subprocess.run(cmd, capture_output=True,
                                          text=True)
                    return proc.returncode, proc.stdout, proc.stderr
                return subprocess.run(cmd).returncode
            cmd += ["-o", str(output)]
        if os.name != "nt":
            cmd.append("-lm")
            if sys.platform.startswith("linux") and needs_dl(markers):
                cmd.append("-ldl")
            if needs_pthread(markers):
                cmd.append("-pthread")
        else:
            cmd.append("-lws2_32")  # M10 sockets (MSVC: runtime pragma)
            if needs_pthread(markers):
                cmd.append("-pthread")  # MinGW thread pack
    if capture:
        proc = subprocess.run(cmd, capture_output=True, text=True)
        return proc.returncode, proc.stdout, proc.stderr
    return subprocess.run(cmd).returncode


def _replay_cc_output(out: str, err: str, generated: Path,
                      ok: bool) -> None:
    """Compiler chatter must never pollute program stdout:
    MSVC cl prints the generated C file name (e.g.
    fib-<key>.c) on stdout even with /nologo, which broke
    `run --opt1` output equality on Windows. On success drop
    that bare file-name line and send the rest (warnings) to
    stderr; on failure replay everything to stderr."""
    lines = []
    for line in (out or "").splitlines():
        if ok and line.strip() in (generated.name,
                                   str(generated)):
            continue
        lines.append(line)
    text = "\n".join(lines)
    if text.strip():
        sys.stderr.write(text + "\n")
    if err and err.strip():
        sys.stderr.write(err if err.endswith("\n") else err + "\n")


_PCH_LOCK = threading.Lock()
_ENSURE_LOCK = threading.Lock()
_CC_FAMILY: dict[str, str | None] = {}


def _cc_family(cc: list[str]) -> str | None:
    """'gcc' / 'clang' / 'msvc' / None (cc may be any of them)."""
    name = Path(cc[0]).name.lower()
    if name in ("cl", "cl.exe"):
        return "msvc"
    if name.startswith("clang"):
        return "clang"
    if name.startswith(("gcc", "g++")):
        return "gcc"
    # cc is usually a symlink chain to the real compiler
    # (/usr/bin/cc -> /etc/alternatives/cc -> gcc-13, or clang
    # on macOS): the resolved basename classifies it without
    # spawning `cc -v` on every CLI invocation (~2 ms, and the
    # probe remains the fallback when the target name is
    # uninformative, e.g. a wrapper script named cc).
    resolved = shutil.which(cc[0]) or cc[0]
    real = Path(os.path.realpath(resolved)).name.lower()
    family = ("msvc" if real in ("cl", "cl.exe")
              else "clang" if real.startswith("clang")
              else "gcc" if real.startswith(("gcc", "g++"))
              else None)
    if family is not None:
        _CC_FAMILY[cc[0]] = family
        return family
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


_MSVC_ARCH: dict[str, str | None] = {}
_PACK_ALLOWLIST = {b"NOD3_PACK_NATIVE", b"NOD3_PACK_TLS",
                   b"NOD3_PACK_SQLITE", b"NOD3_PACK_GRAPHICS",
                   b"NOD3_PACK_ARRAY", b"NOD3_PACK_THREAD"}


def _msvc_arch(cc: list[str]) -> str | None:
    """Target arch from the cl banner ('for x64'/'for x86'/
    'for ARM64'), normalised, or None when unknown. The banner
    is authoritative: VSCMD_ARG_TGT_ARCH can be absent or stale
    when cl is invoked outside a Developer Prompt, and an
    x86/x64 PCH or cached exe must never cross over."""
    resolved = shutil.which(cc[0]) or cc[0]
    try:
        st = Path(resolved).stat()
        cache_key = f"{resolved}|{st.st_mtime}|{st.st_size}"
    except OSError:
        cache_key = resolved
    if cache_key not in _MSVC_ARCH:
        arch = None
        try:
            proc = subprocess.run(cc, capture_output=True, text=True,
                                  timeout=15)
            out = (proc.stdout + proc.stderr).lower()
            for token, norm in (("for x64", "x64"), ("for amd64", "x64"),
                                ("for x86", "x86"), ("for arm64", "arm64"),
                                ("for arm", "arm")):
                if token in out:
                    arch = norm
                    break
        except (OSError, subprocess.SubprocessError):
            pass
        _MSVC_ARCH[cache_key] = arch
    return _MSVC_ARCH[cache_key]


def _cc_mode_class(cc: list[str]) -> str:
    """Driver-mode class of a compiler command: cc/c11 mean
    whatever family they resolve to, while gcc vs g++ and
    clang vs clang++ vs clang-cl are different modes of (often)
    one binary and must not share cache entries. Version
    suffixes (gcc-13) are not a mode."""
    name = Path(cc[0]).name.lower()
    if name.endswith(".exe"):
        name = name[:-4]
    base = re.sub(r"-\d+(\.\d+)*$", "", name)
    if base in ("cc", "c99", "c11", "c17", "c23"):
        return _cc_family(cc) or base
    return base


def _compiler_fingerprint(cc: list[str]) -> str:
    """Identity that must change the program/PCH cache key:
    driver mode + the real compiler binary (resolved through
    symlinks, so cc and gcc naming the same binary share one
    cache instead of compiling everything twice), and for MSVC
    the banner arch and SDK/VC environment plus CL/_CL_
    (which inject options)."""
    resolved = shutil.which(cc[0]) or cc[0]
    real = os.path.realpath(resolved)
    try:
        st = Path(real).stat()
        identity = f"{real}|{st.st_mtime}|{st.st_size}"
    except OSError:
        identity = real
    # Platform/arch always: a cache shared across machines
    # (NOD3_CACHE_HOME on NFS/CI) must never serve an x86_64 exe,
    # runtime object or PCH to an arm64 host whose compiler
    # happens to share path+mtime+size. The compiler-search
    # environment likewise: CPATH/C_INCLUDE_PATH change which
    # headers are read, LIBRARY_PATH/LIB which libraries link,
    # SDKROOT/deployment-target the target SDK -- none of that
    # is in the generated C or the reachable-header hash, so a
    # changed search path must change the key, not serve stale.
    try:
        machine = os.uname().machine
    except (AttributeError, OSError):
        machine = os.environ.get("PROCESSOR_ARCHITECTURE", "")
    parts = [_cc_mode_class(cc), identity,
             f"{sys.platform}/{machine}"]
    for name in ("CPATH", "C_INCLUDE_PATH", "LIBRARY_PATH",
                 "GCC_EXEC_PREFIX", "COMPILER_PATH", "SDKROOT",
                 "MACOSX_DEPLOYMENT_TARGET", "LIB", "LIBPATH"):
        parts.append(f"{name}={os.environ.get(name, '')}")
    if _cc_family(cc) == "msvc":
        parts.append(f"arch={_msvc_arch(cc)}")
        for name in ("VSCMD_ARG_TGT_ARCH", "Platform", "INCLUDE",
                     "WindowsSdkDir", "WindowsSDKVersion",
                     "WindowsSdkLibVersion",
                     "VCToolsInstallDir", "VCToolsVersion",
                     "UniversalCRTSdkDir", "CL", "_CL_"):
            parts.append(f"{name}={os.environ.get(name, '')}")
    return "|".join(parts)


def _generated_pack_defines(head: bytes) -> list[bytes] | None:
    """Pack defines from a strictly-shaped generated head, or
    None. /Yu skips everything before the runtime include, so
    only comments, blank lines and allowlisted
    '#define NOD3_PACK_X 1' lines may precede it; anything else
    (a future frontend emitting real code/defines there) must
    compile plainly instead of being silently skipped."""
    defines: list[bytes] = []
    for raw in head.splitlines():
        line = raw.strip()
        if not line or line.startswith(b"/*") or line.startswith(b"//"):
            continue
        if line == b'#include "nod3_general_runtime.h"':
            return sorted(set(defines))
        m = re.fullmatch(rb"#define (NOD3_PACK_[A-Z_]+) 1", line)
        if m and m.group(1) in _PACK_ALLOWLIST \
                and m.group(1) not in defines:
            defines.append(m.group(1))
            continue
        return None
    return None


_PACK_HEADER = {
    b"NOD3_PACK_NATIVE": "nod3_pack_native.h",
    b"NOD3_PACK_TLS": "nod3_pack_tls.h",
    b"NOD3_PACK_SQLITE": "nod3_pack_sqlite.h",
    b"NOD3_PACK_GRAPHICS": "nod3_pack_graphics.h",
    b"NOD3_PACK_ARRAY": "nod3_pack_array.h",
    b"NOD3_PACK_THREAD": "nod3_pack_thread.h",
}
_INCLUDE_RE = re.compile(rb'#include\s+"([^"/]+\.h)"')


def _reachable_headers(defines: list[bytes] | None,
                       include_decls: bool = False) -> list[str] | None:
    """include/*.h names a compile with these pack defines can
    actually read, or None when the generated head was not the
    strict shape (caller hashes every header: the safe superset).

    Cache keys used to hash all of include/*.h (~920 KB), so
    editing the freestanding runtime, the legacy runtime, the
    live-studio header or a pack this program does not enable
    invalidated every cached program, runtime object and PCH
    and paid full recompiles for a change that cannot reach
    the compile. The reachable set is the general runtime, the
    enabled pack headers (the native pack also rides along
    with TLS/SQLite/graphics, mirroring the conditional
    includes in the runtime header), the declarations header
    for split builds (it must stay in the runtime-object key:
    a decls-only edit must not link a program TU against a
    runtime object built for different declarations), plus
    whatever those headers themselves include (the graphics
    pack's font header), scanned transitively. Known pack
    headers reached from the runtime/decls headers are the
    define-selected ones above, never added unconditionally;
    any other local include a future header adds is picked up
    by the scan, so the set stays a superset of what the
    compiler reads."""
    if defines is None:
        return None
    seeds = ["nod3_general_runtime.h"]
    for d in defines:
        name = _PACK_HEADER.get(d)
        if name is None:
            return None
        if name not in seeds:
            seeds.append(name)
    if any(d in (b"NOD3_PACK_NATIVE", b"NOD3_PACK_TLS",
                 b"NOD3_PACK_SQLITE", b"NOD3_PACK_GRAPHICS")
           for d in defines) \
            and "nod3_pack_native.h" not in seeds:
        seeds.append("nod3_pack_native.h")
    if include_decls:
        seeds.append("nod3_general_runtime_decls.h")
    pack_headers = set(_PACK_HEADER.values())
    seen: set[str] = set()
    stack = list(seeds)
    while stack:
        name = stack.pop()
        if name in seen:
            continue
        seen.add(name)
        try:
            data = (ROOT / "include" / name).read_bytes()
        except OSError:
            return None
        for raw in _INCLUDE_RE.findall(data):
            inc = raw.decode("utf-8", "replace")
            if inc in pack_headers and name in (
                    "nod3_general_runtime.h",
                    "nod3_general_runtime_decls.h"):
                continue  # define-selected, handled above
            if (ROOT / "include" / inc).is_file():
                stack.append(inc)
    return sorted(seen)


def _hash_headers(h, names: list[str] | None) -> None:
    """Feed header names+bytes into hash h. names=None hashes
    every include/*.h (the unknown-shape superset)."""
    if names is None:
        paths = sorted((ROOT / "include").glob("*.h"))
    else:
        paths = [ROOT / "include" / name for name in names]
    for path in paths:
        h.update(path.name.encode())
        h.update(path.read_bytes())


def _program_cache_key(generated_data: bytes, cc: list[str],
                       mode: str, defines: list[bytes] | None,
                       use_split: bool) -> str:
    """Program cache key: generated C + reachable headers +
    compiler + mode. Split builds also key the declarations
    header and the runtime headers the linked object was built
    from, so a header edit can never serve a stale executable
    or pair mismatched halves."""
    h = hashlib.sha256()
    h.update(generated_data)
    _hash_headers(h, _reachable_headers(defines,
                                         include_decls=use_split))
    h.update(f"{_compiler_fingerprint(cc)}|{mode}|key2|"
             f"{os.name}".encode())
    return h.hexdigest()[:16]


def _runtime_pch(cc: list[str], generated: Path, opt: str,
                 cache: Path, use_cache: bool = True) -> list[str] | None:
    """Extra cc args using a cached precompiled General runtime
    header, or None for a plain compile (leva 3 + MSVC).

    The runtime header (~250 KB, all static, plus the pack
    headers the program enables) is re-parsed in every generated
    TU: measured interleaved, GCC -O2 hello 579 ms plain vs
    388 ms with PCH, loop 664 vs 454 ms, rows (225 KB generated)
    2915 vs 2737 ms; Clang -O2 hello 441 vs 347 ms. On Windows
    the Ledger TU (737 KB generated, sqlite+graphics+thread
    packs, windows.h) compiled in 42.81 s under MSVC /O2 and
    37.3 s with a manually built PCH: parsing is worth ~5.5 s
    there and O2 codegen of the static runtime+user code
    dominates the rest, which no PCH can skip (every static
    function is still optimised in the consuming TU). The
    executable semantics are unchanged; only header parsing is
    skipped. -O1//O1 was rejected as the default: it compiles
    ~30% faster but a tight numeric loop runs ~2x slower under
    GCC (262 vs 135 ms), so it stays opt-in (--opt1). GCC PCH
    at -O0 was measured slower than plain (blocco C) and is not
    used; MSVC /Od likewise gets no PCH; the fast REPL path
    keeps Clang.

    MSVC mechanics: the PCH is created from a stub TU carrying
    the same NOD3_PACK_* defines as the generated C, then
    #include "nod3_general_runtime.h", compiled /Yc with
    /Fp<cache>/pch-<key>.pch; consuming compiles pass
    /Yu"nod3_general_runtime.h" + the same /Fp before the
    source (generated C always opens with the pack defines and
    that include, and /Yu skips up to it, so the baked defines
    must match: they are in the key, and repeated as /D on
    both sides). The creation object is published and linked
    with every consuming compile: #pragma comment(lib, ...)
    directives processed during PCH creation (ws2_32 in the
    runtime, user32/gdi32 in the graphics pack) are not
    propagated to /Yu consumers, they live in that object's
    .drectve. The pair (.pch + .obj) is published as one
    immutable directory renamed into place, so concurrent
    creators can never pair a PCH with another generation's
    object. CL/_CL_ set, an unknown banner arch, or an
    arch/env mismatch disables the MSVC PCH (plain compile).

    Keyed by every reachable header byte (see
    _reachable_headers), the NOD3_PACK_* defines
    the generated C carries, the optimisation level, the
    compiler command and binary (resolved path + mtime + size),
    the platform and, for MSVC, the target architecture and
    SDK/VC environment (VSCMD_ARG_TGT_ARCH, Platform, INCLUDE,
    WindowsSDKVersion, VCToolsVersion: an x86 Developer Prompt
    and an x64 one must never share a PCH, and a windows.h
    change must not serve a stale one), so a stale PCH cannot
    be served after any of those change. Built to a per-process
    temp name and os.replace()d into place, so concurrent
    builds never see a partial PCH. Any failure (unwritable
    cache, PCH build error) returns None and the caller
    compiles plainly; a .failed marker keyed the same way
    stops retry storms. NOD3_NO_PCH=1 disables. Unknown
    compilers get no PCH."""
    if os.environ.get("NOD3_NO_PCH"):
        return None
    family = _cc_family(cc)
    if family is None or (opt == "-O0" and family != "clang"):
        # GCC -O0 PCH measured slower than plain and MSVC /Od
        # likewise skips it; Clang -O0 PCH is the fast REPL path
        # (debug never reaches here: build_program passes no
        # PCH for --debug).
        return None
    if os.name == "nt" and family != "msvc":
        # MinGW gcc/clang on Windows: their PCH formats and the
        # -I<dir> .gch lookup are unproven there; MSVC is the
        # supported Windows compiler for PCH.
        return None
    if family == "msvc":
        if os.environ.get("CL") or os.environ.get("_CL_"):
            # Injected options can change /D, CRT, arch or PCH
            # flags invisibly; keying them is not enough.
            return None
        arch = _msvc_arch(cc)
        if arch is None:
            return None
        env_arch = (os.environ.get("VSCMD_ARG_TGT_ARCH")
                    or os.environ.get("Platform") or "").lower()
        env_arch = {"amd64": "x64", "win32": "x86"}.get(env_arch,
                                                        env_arch)
        if env_arch and env_arch != arch:
            return None
    try:
        head = generated.read_bytes()[:4096]
    except OSError:
        return None
    defines = _generated_pack_defines(head)
    if defines is None:
        return None
    h = hashlib.sha256()
    try:
        _hash_headers(h, _reachable_headers(defines))
    except OSError:
        return None
    for d in defines:
        h.update(d)
    flags_key = ("/std:c11" if family == "msvc"
                 else "-std=c11")
    h.update(f"pch-v4|{family}|{opt}|{flags_key}|"
             f"{_compiler_fingerprint(cc)}|{sys.platform}".encode())
    key = h.hexdigest()[:16]
    if family == "clang":
        pch = cache / f"pch-{key}.pch"
        args = ["-include-pch", str(pch)]
    elif family == "msvc":
        pair = cache / f"msvc-pch-{key}"
        pch = pair / "runtime.pch"
        args = ["/Yunod3_general_runtime.h", f"/Fp{pch}",
                *[f"/D{d.decode()}=1" for d in defines],
                str(pair / "runtime.obj")]
    else:
        # GCC finds <header>.gch in -I dirs before the header
        # itself; the directory holds only that one file.
        pch_dir = cache / f"pch-{key}"
        pch = pch_dir / "nod3_general_runtime.h.gch"
        args = [f"-I{pch_dir}"]
    def _ready() -> bool:
        # An empty/truncated PCH (interrupted publish on a
        # filesystem without atomic rename, disk-full copy) is
        # not ready: rebuild it instead of failing every
        # consuming compile and falling back plain forever.
        try:
            if family == "msvc":
                return (pch.stat().st_size > 0
                        and (pch.parent / "runtime.obj")
                        .stat().st_size > 0)
            return pch.stat().st_size > 0
        except OSError:
            return False

    if _ready():
        return args
    if use_cache and (cache / f"pch-{key}.failed").exists():
        # --no-cache retries: the marker records a past failure
        # (possibly transient: disk full, missing SDK header
        # since installed), not a law of nature.
        return None
    with _PCH_LOCK:
        if _ready():
            return args
        rc = None
        uniq = f"{os.getpid()}.{threading.get_ident()}"
        tmp_dir = cache / f".pch-{key}.{uniq}.tmp"
        try:
            tmp_dir.mkdir(parents=True, exist_ok=True)
            if family == "msvc":
                tmp = tmp_dir / "runtime.pch"
                stub = tmp_dir / "nod3_pch_stub.c"
                stub.write_text(
                    "".join("#define " + d.decode() + " 1" + chr(10)
                            for d in defines)
                    + '#include "nod3_general_runtime.h"' + chr(10))
                msvc_opt = "/O1" if opt == "-O1" else "/O2"
                cmd = cc + ["/nologo", msvc_opt, "/std:c11",
                            *[f"/D{d.decode()}=1" for d in defines],
                            f"/I{ROOT / 'include'}",
                            "/Ycnod3_general_runtime.h",
                            f"/Fp{tmp}",
                            f"/Fo{tmp_dir / 'runtime.obj'}",
                            "/c", str(stub)]
            else:
                tmp = (tmp_dir / "runtime.pch" if family == "clang"
                       else tmp_dir / "nod3_general_runtime.h.gch")
                cmd = cc + [opt, "-std=c11",
                            # Clang refuses a PCH built without
                            # -pthread in a -pthread compile
                            # (thread pack): match the consumer.
                            *(["-pthread"] if b"NOD3_PACK_THREAD" in defines
                              and os.name != "nt" else []),
                            *[f"-D{d.decode()}=1" for d in defines],
                            f"-I{ROOT / 'include'}", "-x", "c-header",
                            str(ROOT / "include"
                                / "nod3_general_runtime.h"),
                            "-o", str(tmp)]
            rc = subprocess.run(cmd, capture_output=True).returncode
            if rc == 0 and tmp.exists():
                if family == "msvc":
                    if not (tmp_dir / "runtime.obj").exists():
                        raise OSError("PCH creation made no object")
                    try:
                        os.replace(tmp_dir, pch.parent)
                    except OSError:
                        # Another process published the pair
                        # first: serve the winner, never pair a
                        # PCH with another generation's object.
                        if not _ready():
                            raise
                    (cache / f"pch-{key}.failed").unlink(
                        missing_ok=True)
                    return args
                pch.parent.mkdir(parents=True, exist_ok=True)
                try:
                    os.replace(tmp, pch)
                except OSError:
                    # Another process won the race (on Windows a
                    # PCH in use cannot be replaced): serve the
                    # winner instead of marking this key failed.
                    if not pch.exists():
                        raise
                (cache / f"pch-{key}.failed").unlink(missing_ok=True)
                return args
        except OSError:
            if _ready():
                return args
        finally:
            shutil.rmtree(tmp_dir, ignore_errors=True)
        if rc is not None and rc > 0:
            # Only a compiler that ran and rejected the PCH is
            # deterministic for this key. A signal death (OOM
            # kill while parallel builds contend) must not
            # poison the key: the next build retries.
            try:
                (cache / f"pch-{key}.failed").write_text(
                    "pch build failed" + chr(10))
            except OSError:
                pass
        return None


_SPLIT_LOCK = threading.Lock()
_SPLIT_MODULE = None


def _split_module():
    """tools/nod3_runtime_split.py, loaded once (installed layout
    ships tools/*.py next to this file). None when unavailable:
    the caller compiles plainly."""
    global _SPLIT_MODULE
    if _SPLIT_MODULE is None:
        try:
            import importlib.util
            spec = importlib.util.spec_from_file_location(
                "nod3_runtime_split",
                ROOT / "tools" / "nod3_runtime_split.py")
            module = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(module)
            _SPLIT_MODULE = module
        except Exception:
            _SPLIT_MODULE = False
    return _SPLIT_MODULE or None


# Auto-split threshold on generated-C size, per compiler family.
# Measured 2026-12-14 (bench/perf-runtime/README.md): the split TU
# buys compile time (warm small-program build 2.0 s -> 0.5 s GCC;
# PC try60 warm 31.30 s, Studio build 50.9 -> 42.5 s). With
# GCC/Clang it costs runtime where extern runtime state defeats
# hoisting (CPU median split/plain: matmul 1.95x, closure 1.10x,
# fib 1.06x, loop 0.99x), so runtime wins by default: plain
# single-TU unless the program is large enough that compile time
# dominates and the code is app-shaped (bench programs <6 KiB of
# C; Ledger/Studio/Island 480 KiB-1.2 MiB; 256 KiB sits in the
# empty middle). MSVC is shape-dependent, measured on the PC
# 2026-12-14: split matmul 1.207 s vs plain 3.128 s (2.6x faster,
# opposite of GCC), but split fib 3.260 vs 2.812 (+16%) and
# closure 3.754 vs 3.037 (+24%). So MSVC keeps the size gate and
# additionally auto-splits at any size when the generated C
# carries the fused nested-load multiply helper
# (n3g_mul_boxed_get_i -- the list-of-lists matmul shape; fib/
# closure/loop/csv/json generate none). Boundary declared: a
# program mixing that shape with heavy closure/fib work is
# unmeasured; NOD3_RUNTIME_SPLIT=0 forces plain.
SPLIT_AUTO_MIN_BYTES = 256 * 1024
SPLIT_MSVC_SHAPE_MARKER = b"n3g_mul_boxed_get_i"

# Large-program Clang preference, same size gate and same
# reasoning as auto-split (compile-dominated, app-shaped).
# Measured 2026-12-14 (GCC 13.3 vs Clang 23, this VM, CPU s):
# warm-recompile Ledger split 15.90 -> 7.18, Studio 43.27 ->
# 17.59, Island 14.57 -> 6.92; cold split 22.04 -> 11.15,
# 48.65 -> 23.12, 20.34 -> 10.21. Headless app runs were
# 20-34% faster under Clang with identical hashes. Small
# programs are the opposite trade (bench CPU median Clang/GCC:
# fib 1.71x, closure 1.14x, csv 1.04x, json 1.00x, matmul
# 0.97x), so they keep the default compiler, exactly as they
# keep plain single-TU. Boundary declared: a large program
# whose hot path is deep recursion / closure dispatch is
# unmeasured and could run slower under Clang; CC=gcc (or
# NOD3_NO_CLANG_AUTO=1) pins the default compiler, and any
# auto-Clang compile failure retries with it.
CLANG_AUTO_MIN_BYTES = 256 * 1024


def _auto_clang(cc: list[str], debug: bool,
                generated_bytes: int) -> list[str] | None:
    """["clang"] when this large-program build should prefer
    Clang over the default compiler cc, else None.

    Only when the user did not choose a compiler (CC unset),
    on Unix (Windows keeps cl/gcc/clang order: MSVC is the
    measured compiler there), not for --debug (debug-info
    quality is the default compiler's), not when
    NOD3_NO_CLANG_AUTO is set, the generated C reaches
    CLANG_AUTO_MIN_BYTES, the default is not already Clang
    (macOS cc), and clang is actually present."""
    if debug or os.name == "nt" or os.environ.get("CC") \
            or os.environ.get("NOD3_NO_CLANG_AUTO"):
        return None
    if generated_bytes < CLANG_AUTO_MIN_BYTES:
        return None
    if _cc_family(cc) == "clang":
        return None
    if not shutil.which("clang"):
        return None
    return ["clang"]


def _split_eligible(cc: list[str], debug: bool,
                    generated_bytes: int = 0,
                    generated_data: bytes = b"") -> bool:
    """Whether this build uses the split runtime TU.

    --debug stays plain single-TU (gdb sees the runtime in the
    program TU, no PCH either); unknown compilers (emcc/wasi)
    stay plain. NOD3_NO_RUNTIME_SPLIT (any value, the historical
    opt-out) or NOD3_RUNTIME_SPLIT=0/false/no/off forces plain;
    NOD3_RUNTIME_SPLIT=1/true/yes/on forces split at any size;
    otherwise split engages when the generated C reaches
    SPLIT_AUTO_MIN_BYTES (movable with
    NOD3_RUNTIME_SPLIT_MIN_BYTES=N, invalid values ignored), or
    -- MSVC only -- at any size when the generated C carries
    SPLIT_MSVC_SHAPE_MARKER (matmul shape, see above)."""
    if debug or os.environ.get("NOD3_NO_RUNTIME_SPLIT"):
        return False
    family = _cc_family(cc)
    if family is None:
        return False
    forced = os.environ.get("NOD3_RUNTIME_SPLIT", "").strip().lower()
    if forced in ("0", "false", "no", "off"):
        return False
    if forced in ("1", "true", "yes", "on"):
        return True
    if family == "msvc" and SPLIT_MSVC_SHAPE_MARKER in generated_data:
        return True
    threshold = SPLIT_AUTO_MIN_BYTES
    raw = os.environ.get("NOD3_RUNTIME_SPLIT_MIN_BYTES")
    if raw is not None:
        try:
            value = int(raw)
        except ValueError:
            value = -1
        if value >= 0:
            threshold = value
    return generated_bytes >= threshold


def _split_impl_key() -> str | None:
    """Key for the generated runtime implementation TU text.

    The impl text depends only on the canonical headers (all
    packs inlined conditionally), the declarations header it is
    checked against, and the transformer -- not on the pack
    defines, compiler or optimisation level of one build. It
    used to be regenerated (~0.3-0.8 s of Python) inside every
    cold runtime-object build, so switching compiler, -O level
    or pack combination paid it again for identical text; now
    it is cached once per header/transformer version and
    shared by every runtime object built from it."""
    try:
        h = hashlib.sha256()
        _hash_headers(h, _reachable_headers(
            sorted(_PACK_ALLOWLIST), include_decls=True))
        h.update((ROOT / "tools"
                  / "nod3_runtime_split.py").read_bytes())
    except OSError:
        return None
    h.update(b"split-impl-v1")
    return h.hexdigest()[:16]


def _resolve_split_impl(cache: Path, impl_path: Path,
                        use_cache: bool = True) -> Path | None:
    """The cached impl TU at impl_path, generating it if needed.

    Generation also proves the checked-in declarations header
    matches the canonical headers byte-for-byte; a mismatch (or
    any transformer refusal) writes a .failed marker keyed by
    the impl hash, so builds compile plainly until the headers
    or transformer change instead of paying the failed
    generation every time. Transient I/O errors write no
    marker. Published by atomic rename: concurrent creators
    produce identical text and never see a partial file."""
    def ready() -> bool:
        # Prefix alone is not integrity: a truncated impl TU
        # still starts with the GENERATED banner and would fail
        # (or worse, silently mislink) every runtime compile.
        # The .sha256 sidecar written at generation must match;
        # entries from before the sidecar regenerate once.
        try:
            data = impl_path.read_bytes()
            want = impl_path.with_suffix(".sha256").read_text(
                encoding="ascii").strip()
        except OSError:
            return False
        return (data.startswith(
                    b"/* GENERATED by tools/nod3_runtime_split.py")
                and hashlib.sha256(data).hexdigest() == want)

    if ready():
        return impl_path
    failed = impl_path.with_suffix(".failed")
    if use_cache and failed.exists():
        return None
    module = _split_module()
    if module is None:
        return None
    with _SPLIT_LOCK:
        if ready():
            return impl_path
        if use_cache and failed.exists():
            return None
        try:
            decl, impl, _stats = module.generate(ROOT / "include")
            checked_in = (ROOT / "include"
                          / "nod3_general_runtime_decls.h").read_text(
                              encoding="utf-8")
            if decl != checked_in:
                raise module.SplitError(
                    "include/nod3_general_runtime_decls.h is stale; "
                    "regenerate with tools/nod3_runtime_split.py "
                    "--write")
        except Exception as exc:
            try:
                failed.write_text(f"{exc}\n")
            except OSError:
                pass
            if os.environ.get("NOD3_SPLIT_DEBUG"):
                print(f"nod3: runtime split unavailable ({exc}); "
                      "plain compile", file=sys.stderr)
            return None
        uniq = f"{os.getpid()}.{threading.get_ident()}"
        tmp = cache / f".{impl_path.name}.{uniq}.tmp"
        try:
            data = impl.encode("utf-8")
            tmp.write_bytes(data)
            # Sidecar first, impl is the commit point (as emit).
            sha_tmp = cache / f".{impl_path.name}.{uniq}.sha.tmp"
            sha_tmp.write_text(hashlib.sha256(data).hexdigest()
                               + chr(10), encoding="ascii")
            os.replace(sha_tmp, impl_path.with_suffix(".sha256"))
            os.replace(tmp, impl_path)
        except OSError:
            tmp.unlink(missing_ok=True)
            return impl_path if ready() else None
        failed.unlink(missing_ok=True)
        return impl_path


def _runtime_split_plan(cc: list[str], generated: Path, opt: str,
                        cache: Path, use_cache: bool = True):
    """(runtime_obj, impl_path_or_None, defines) or None to
    compile plainly. impl_path is None when the runtime object
    is already cached; otherwise it is where the impl TU text
    lives or will be generated (see _resolve_split_impl, run
    overlapped with the program TU compile by the caller).

    One runtime object per pack defines + optimisation +
    compiler + reachable header bytes (declarations header
    included), so a header edit that can reach the compile
    never serves a stale object, and one that cannot (an
    unrelated or disabled-pack header) no longer forces a
    runtime recompile. A known-bad impl generation (stale
    declarations) is detected here from its marker, before
    any compile starts."""
    family = _cc_family(cc)
    try:
        head = generated.read_bytes()[:4096]
    except OSError:
        return None
    defines = _generated_pack_defines(head)
    if defines is None:
        return None
    h = hashlib.sha256()
    try:
        _hash_headers(h, _reachable_headers(defines,
                                             include_decls=True))
    except OSError:
        return None
    for d in defines:
        h.update(d)
    h.update(f"split-v3|{family}|{opt}|{_compiler_fingerprint(cc)}|"
             f"{sys.platform}".encode())
    key = h.hexdigest()[:16]
    obj = cache / f"runtime-{key}{'.obj' if family == 'msvc' else '.o'}"
    try:
        if obj.stat().st_size > 0:
            return obj, None, defines
    except OSError:
        pass
    if use_cache and obj.with_suffix(".failed").exists():
        return None
    impl_key = _split_impl_key()
    if impl_key is None:
        return None
    impl_path = cache / f"split-impl-{impl_key}.c"
    if use_cache and impl_path.with_suffix(".failed").exists() \
            and not impl_path.exists():
        return None
    return obj, impl_path, defines


def _try_split_compile(cc: list[str], generated: Path, tmp_exe: Path,
                       opt: str, cache: Path, fast: bool,
                       opt1: bool, program_key: str | None = None,
                       use_cache: bool = True) -> bool:
    """Build tmp_exe via the split TU; True on success. Any failure
    returns False and the caller compiles plainly (the plain error,
    if the program itself is at fault, is the canonical one). The
    program TU is the generated C with only the runtime include
    swapped for the declarations header -- generated functions,
    capability roots and main are untouched, and the plain generated
    C stays in the cache for provenance (dest.c). On a cold runtime
    object the impl generation and the runtime TU compile overlap
    the program TU compile instead of preceding it serially.

    Deterministic failures are memoized so later builds go
    straight to plain instead of paying a doomed split attempt
    plus the plain compile every time: a runtime-object compile
    rejection under its object key, a program-TU or link
    rejection under the program key (build_program skips the
    split attempt while that marker stands; --no-cache retries
    and clears it on success). A signal death (OOM kill under
    parallel-build contention) is never memoized: it says
    nothing about the next attempt."""
    plan = _runtime_split_plan(cc, generated, opt, cache,
                               use_cache=use_cache)
    if plan is None:
        return False
    runtime_obj, impl_path, defines = plan
    family = _cc_family(cc)
    uniq = f"{os.getpid()}.{threading.get_ident()}"
    obj_suffix = ".obj" if family == "msvc" else ".o"
    prog_tu = cache / f".{generated.stem}.{uniq}.split.c"
    prog_obj = cache / f".{generated.stem}.{uniq}.split{obj_suffix}"
    tmp_runtime_obj = cache / f".runtime.{uniq}.tmp{obj_suffix}"
    split_failed = (cache / f"split-failed-{program_key}.failed"
                    if program_key else None)
    try:
        text = generated.read_bytes()
        swapped = text.replace(
            b'#include "nod3_general_runtime.h"',
            b'#include "nod3_general_runtime_decls.h"', 1)
        if swapped == text:
            return False
        prog_tu.write_bytes(swapped)
    except OSError:
        return False

    # Function/data sections + linker GC (see cc_compile link step)
    # strip the runtime parts this program never references, which
    # plain mode got from `static` internal linkage: without it a
    # hello split binary carries the whole runtime (~164 KB vs
    # ~30 KB plain; with it, ~31 KB).
    section_args = (["/Gy"] if family == "msvc" else
                    ["-ffunction-sections", "-fdata-sections"])

    def compile_prog():
        # -pthread at compile time too (plain mode passes it to the
        # whole TU): _REENTRANT must match the runtime object.
        extra = list(section_args)
        if family != "msvc" and b"NOD3_PACK_THREAD" in defines:
            extra.append("-pthread")
        return cc_compile(cc, prog_tu, prog_obj, fast=fast,
                          opt1=opt1, capture=True, compile_only=True,
                          extra_args=extra)

    def compile_runtime(impl_src: Path):
        if family == "msvc":
            extra = [f"/D{d.decode()}=1" for d in defines] + section_args
        else:
            extra = [f"-D{d.decode()}=1" for d in defines] + section_args
            if b"NOD3_PACK_THREAD" in defines:
                extra.append("-pthread")
        return cc_compile(cc, impl_src, tmp_runtime_obj, fast=fast,
                          opt1=opt1, capture=True, compile_only=True,
                          extra_args=extra)

    def mark_split_failed(rc: int) -> None:
        if split_failed is not None and rc > 0:
            try:
                split_failed.write_text(
                    "split program/link compile failed\n")
            except OSError:
                pass

    try:
        if impl_path is not None:
            # Cold object: program TU compile in a worker while
            # this thread resolves/generates the impl TU and
            # compiles the runtime object.
            from concurrent.futures import ThreadPoolExecutor
            with ThreadPoolExecutor(max_workers=2) as pool:
                prog_future = pool.submit(compile_prog)
                impl_src = _resolve_split_impl(
                    cache, impl_path, use_cache=use_cache)
                if impl_src is None:
                    prog_future.result()  # join; result discarded
                    return False
                runtime_future = pool.submit(compile_runtime,
                                             impl_src)
                prog_rc, prog_out, prog_err = prog_future.result()
                rt_rc, rt_out, rt_err = runtime_future.result()
            if rt_rc != 0:
                if rt_rc > 0:
                    # Deterministic for this key: mark it so
                    # later builds go straight to plain instead
                    # of paying the failed compile every time.
                    try:
                        runtime_obj.with_suffix(
                            ".failed").write_text(
                                "runtime object compile failed\n")
                    except OSError:
                        pass
                if os.environ.get("NOD3_SPLIT_DEBUG"):
                    _replay_cc_output(rt_out, rt_err, impl_src,
                                      False)
                return False
            runtime_obj.with_suffix(".failed").unlink(
                missing_ok=True)
            try:
                os.replace(tmp_runtime_obj, runtime_obj)
            except OSError:
                # Another process published first, or the object is
                # in use (Windows): link the tmp object directly.
                if runtime_obj.exists():
                    tmp_runtime_obj.unlink(missing_ok=True)
                else:
                    runtime_obj = tmp_runtime_obj
        else:
            prog_rc, prog_out, prog_err = compile_prog()
        if prog_rc != 0:
            mark_split_failed(prog_rc)
            if os.environ.get("NOD3_SPLIT_DEBUG"):
                _replay_cc_output(prog_out, prog_err, prog_tu, False)
            return False
        _replay_cc_output(prog_out, prog_err, prog_tu, True)
        rc, out, err = cc_compile(cc, prog_obj, tmp_exe, capture=True,
                                  link_objects=[runtime_obj],
                                  marker_source=generated)
        if rc != 0:
            if impl_path is None and runtime_obj.name in (
                    (out or "") + (err or "")):
                # The cached runtime object itself is corrupt
                # (linker names it: truncated/foreign-arch):
                # evict it so the next build recompiles it, and
                # do not poison this program key -- the program
                # TU compiled fine.
                runtime_obj.unlink(missing_ok=True)
            else:
                mark_split_failed(rc)
            if os.environ.get("NOD3_SPLIT_DEBUG"):
                _replay_cc_output(out, err, prog_obj, False)
            tmp_exe.unlink(missing_ok=True)
            return False
        _replay_cc_output(out, err, prog_obj, True)
        if split_failed is not None:
            split_failed.unlink(missing_ok=True)
        return True
    except Exception:
        # A worker/compiler exception is a split failure like
        # any other: the plain compile is the canonical path.
        if os.environ.get("NOD3_SPLIT_DEBUG"):
            import traceback
            traceback.print_exc()
        tmp_exe.unlink(missing_ok=True)
        return False
    finally:
        prog_tu.unlink(missing_ok=True)
        prog_obj.unlink(missing_ok=True)
        if tmp_runtime_obj != runtime_obj:
            tmp_runtime_obj.unlink(missing_ok=True)


def _nod3c_opt1(cc: list[str]) -> bool:
    """Build our own compiler at -O1 instead of -O2.

    Measured 2026-12-14 interleaved, CPU median, this VM:
    nod3c build GCC 11.80 s at -O2 vs 6.08 s at -O1 (-48%),
    Clang 8.60 vs 7.10 s; the -O1 binary emits byte-identical
    C and pays ~+0.03 s CPU on a Ledger-sized emit (+0.04 s
    Studio), so the build saving is worth ~150 large emits.
    This is the dominant phase of a clean-copy try60 and of
    every frontend-edit rebuild. Only when the user did not
    choose a compiler (CC unset), on Unix with GCC/Clang:
    an explicit CC and Windows/MSVC keep the exact previous
    -O2//O2 build (MSVC /O1 is unmeasured here), and
    NOD3_NOD3C_O2=1 forces -O2. Any -O1 build failure retries
    at -O2, so it can only cost time, never correctness."""
    return (os.name != "nt" and not os.environ.get("CC")
            and not os.environ.get("NOD3_NOD3C_O2")
            and _cc_family(cc) in ("gcc", "clang"))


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
    # Stale = content, not mtime alone: a source restored with
    # an old timestamp (cp -p, git checkout, clock skew, tar)
    # used to serve the previous nod3c forever, and every
    # emit/check key then hashed that stale binary as if
    # current. The stamp hashes the compiler sources (~0.6 MB,
    # ~1 ms); a tree from before the stamp adopts the current
    # binary once if mtimes say fresh, then is hash-guarded.
    stamp = BUILD / ".nod3c.sources.sha256"
    h = hashlib.sha256()
    for src in COMPILER_SOURCES:
        h.update(src.name.encode())
        try:
            h.update(src.read_bytes())
        except OSError:
            h.update(b"<missing>")
    want = h.hexdigest()
    try:
        have = stamp.read_text(encoding="ascii").strip()
    except OSError:
        have = None
    stale = (not NOD3C.exists()
             or (have is not None and have != want)
             or (have is None and any(
                 s.stat().st_mtime > NOD3C.stat().st_mtime
                 for s in COMPILER_SOURCES if s.exists())))
    if not stale:
        if have is None:
            try:
                stamp.write_text(want + chr(10), encoding="ascii")
            except OSError:
                pass
        return 0
    cc = find_cc()
    if not cc:
        print("nod3: no C11 compiler found (need cc/gcc/clang, or cl on Windows)",
              file=sys.stderr)
        return 2
    opt1 = _nod3c_opt1(cc)
    print(f"nod3: building compiler with {cc[0]}"
          f"{' -O1' if opt1 else ''} ...", file=sys.stderr)
    # Build beside the target and rename into place: a failed
    # or interrupted rebuild must never leave a partial nod3c
    # with a fresh mtime that later runs mistake for current,
    # and concurrent processes keep executing the old binary
    # until the new one is whole.
    tmp = BUILD / (f".nod3c.{os.getpid()}.{threading.get_ident()}"
                   f".tmp{EXE}")
    rc, out, err = cc_compile(cc, ROOT / "src" / "nod3c.c", tmp,
                              capture=True, opt1=opt1, warnings=True)
    if rc != 0 and opt1:
        tmp.unlink(missing_ok=True)
        rc, out, err = cc_compile(cc, ROOT / "src" / "nod3c.c", tmp,
                                  capture=True, warnings=True)
    _replay_cc_output(out, err, ROOT / "src" / "nod3c.c", rc == 0)
    if rc != 0:
        tmp.unlink(missing_ok=True)
        return rc
    try:
        os.replace(tmp, NOD3C)
        stamp.write_text(want + chr(10), encoding="ascii")
    except OSError:
        # Another process published first (or the old binary is
        # executing on Windows): serve the winner if present.
        tmp.unlink(missing_ok=True)
        if not NOD3C.exists():
            raise
    return 0


def _emit_cache_key(source: Path) -> str | None:
    """Key for the cached frontend emit (generated C), or None
    to always run nod3c. Same closure hashing as the check
    cache (compiler binary + source path + resolved path/bytes
    of the source and every transitive import: the generated C
    embeds those resolved paths, so they are part of the key),
    plus NOD3_PACKAGES, the one other environment input the
    frontend reads (NOD3_HOME is pinned to ROOT by ENV).
    Unlike check, `capabilities` does not bypass: capability
    roots are lexical strings in the source and the emit is
    cwd-independent (verified byte-identical from different
    cwds, roots present or not). intent/native/graph still
    bypass, as for check. NOD3_NO_EMIT_CACHE=1 disables."""
    if os.environ.get("NOD3_NO_EMIT_CACHE"):
        return None
    base = _check_cache_key(source, bypass_re=_EMIT_BYPASS_RE)
    if base is None:
        return None
    h = hashlib.sha256()
    h.update(b"emit-v1")
    h.update(base.encode())
    h.update(os.environ.get("NOD3_PACKAGES", "").encode())
    return h.hexdigest()[:32]


def _emit_cache_read(cache: Path, key: str):
    """(generated C bytes, frontend stderr) or None on a miss.
    A planted/corrupt entry that does not look like generated
    C is a miss, never compiled; the .sha256 sidecar must also
    match, because a truncated emit still carries the banner
    and include -- prefix checks alone compiled it, failed,
    and never re-emitted (the entry poisoned every later
    build). Entries from before the sidecar miss once."""
    try:
        data = (cache / f"emit-{key}.c").read_bytes()
        want = (cache / f"emit-{key}.sha256").read_text(
            encoding="ascii").strip()
    except OSError:
        return None
    if hashlib.sha256(data).hexdigest() != want:
        return None
    if not data.startswith(b"/* GENERATED BY NOD3 --general.") \
            or b'#include "nod3_general_runtime.h"' not in data[:4096]:
        return None
    try:
        stderr_text = (cache / f"emit-{key}.err").read_text(
            encoding="utf-8", errors="replace")
    except OSError:
        stderr_text = ""
    return data, stderr_text


def _emit_cache_write(cache: Path, key: str, data: bytes,
                      stderr_text: str) -> None:
    """Publish an emit entry atomically (stderr sidecar first,
    the .c is the commit point). Best-effort: any failure just
    means the next build re-emits."""
    uniq = f"{os.getpid()}.{threading.get_ident()}"
    try:
        tmp_err = cache / f".emit-{key}.{uniq}.err.tmp"
        tmp_err.write_text(stderr_text or "", encoding="utf-8")
        os.replace(tmp_err, cache / f"emit-{key}.err")
        tmp_sha = cache / f".emit-{key}.{uniq}.sha.tmp"
        tmp_sha.write_text(hashlib.sha256(data).hexdigest()
                           + chr(10), encoding="ascii")
        os.replace(tmp_sha, cache / f"emit-{key}.sha256")
        tmp_c = cache / f".emit-{key}.{uniq}.c.tmp"
        tmp_c.write_bytes(data)
        os.replace(tmp_c, cache / f"emit-{key}.c")
    except OSError:
        pass


def _cached_program_ok(program: Path) -> bool:
    """A cache hit must at least be a non-empty native
    executable image (ELF / Mach-O / PE magic, executable bit
    on Unix). An empty or truncated entry -- interrupted copy
    into a shared cache, disk-full publish -- used to be
    served as a hit and fail only at run/copy time, forever.
    A planted valid executable under the keyed name is the
    same-user cache trust boundary, declared, not solved."""
    try:
        with program.open("rb") as fh:
            magic = fh.read(4)
        if program.stat().st_size <= 0 or len(magic) < 4:
            return False
    except OSError:
        return False
    if os.name == "nt":
        return magic[:2] == b"MZ"
    if not os.access(program, os.X_OK):
        return False
    return magic in (b"\x7fELF", b"\xfe\xed\xfa\xce",
                     b"\xce\xfa\xed\xfe", b"\xfe\xed\xfa\xcf",
                     b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe",
                     b"\xbe\xba\xfe\xca")


def build_program(source: Path, debug: bool = False,
                  use_cache: bool = True,
                  fast: bool = False,
                  opt1: bool = False) -> tuple[int, Path | None, bool]:
    """Compile source; return (rc, exe_path, from_cache).

    The cache key hashes the generated C (which inlines the source and
    its imports, so any edit changes the key), the reachable
    headers, the C compiler identity and the flags. The emit
    itself is cached keyed by compiler binary + source/import
    closure (see _emit_cache_key): rerunning nod3c on unchanged
    bytes was the bulk of a cache hit (Ledger/Studio emit
    0.14/0.37 s CPU) and of every flags/compiler-toggle rebuild.
    --no-cache bypasses the emit cache read (the frontend
    really reruns, as try60's proof requires) but still
    populates it.

    fast=True is the REPL/debugger inner loop (blocco C): -O0, no
    -g, and clang with a cached runtime PCH when CC is unset and
    clang is available (both are supported C11 compilers; the
    regression suite runs under each). Normal builds are -O2
    (opt1=True: -O1). Non-debug GCC/Clang builds are plain
    single-TU by default (fastest runtime there); the split
    runtime TU (see _split_eligible / _try_split_compile:
    declarations header in the program TU, one cached runtime
    object linked) engages for large programs or
    NOD3_RUNTIME_SPLIT=1, because it trades tight-loop runtime
    for compile time; MSVC also auto-splits matmul-shaped small
    programs (split 2.6x faster than plain there, fib/closure
    split costs +16%/+24% keep the rest plain). Any split
    failure falls back
    to the plain single-TU compile with the PCH cache for GCC/Clang
    (leva 3, see _runtime_pch); --debug gets neither. Large
    programs on Unix prefer Clang when CC is unset (see
    _auto_clang: compile ~2x faster there, small programs keep
    the default compiler whose fib/closure code is faster).
    An explicit CC is always respected. Any compile failure
    with a PCH retries once without it, and any fast-path or
    auto-Clang failure then retries with the plain default
    compiler, so the split/PCH/fast/auto-Clang paths can only
    ever cost time, never correctness."""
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
    emit_key = _emit_cache_key(source)
    generated_data = None
    if use_cache and emit_key is not None:
        hit = _emit_cache_read(cache, emit_key)
        if hit is not None:
            generated_data, frontend_stderr = hit
            if frontend_stderr:
                sys.stderr.write(frontend_stderr)
            tmp_c.write_bytes(generated_data)
    if generated_data is None:
        # Capture compiler chatter: 'run' stdout must be the
        # program's stdout only, and 'test' reports must stay
        # readable. On failure everything the compiler said is
        # replayed to stderr. Failures are never emit-cached.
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
        generated_data = tmp_c.read_bytes()
        if emit_key is not None:
            _emit_cache_write(cache, emit_key, generated_data,
                              proc.stderr or "")
    generated_bytes = len(generated_data)
    cc = find_cc()
    auto_clang = None
    if fast and not os.environ.get("CC") and os.name != "nt" \
            and shutil.which("clang"):
        cc = ["clang"]
    elif cc:
        auto_clang = _auto_clang(cc, debug, generated_bytes)
        if auto_clang:
            cc = auto_clang
    if not cc:
        shutil.rmtree(tmp_dir, ignore_errors=True)
        print("nod3: no C11 compiler found", file=sys.stderr)
        return 2, None, False
    mode = ("debug" if debug else "fast" if fast
            else "opt1" if opt1 else "opt")
    use_split = _split_eligible(cc, debug, generated_bytes,
                                generated_data)
    if use_split:
        # A split-built exe and a plain-built exe are semantically
        # identical, but the cache key records which path produced
        # it so toggling the split policy (env or threshold really
        # crossing) rebuilds instead of serving the other path's
        # exe (and a split failure cached as plain is not retried
        # split until the policy or the program changes).
        mode += "|split-v2"
    defines = _generated_pack_defines(generated_data[:4096])
    try:
        key = _program_cache_key(generated_data, cc, mode, defines,
                                 use_split)
    except OSError:
        shutil.rmtree(tmp_dir, ignore_errors=True)
        print("nod3: cannot read runtime headers", file=sys.stderr)
        return 2, None, False
    generated = cache / f"{source.stem}-{key}.c"
    program = cache / f"{source.stem}-{key}{EXE}"
    os.replace(tmp_c, generated)
    shutil.rmtree(tmp_dir, ignore_errors=True)
    if use_cache and _cached_program_ok(program):
        return 0, program, True
    tmp_exe = cache / (f".{source.stem}-{key}.{os.getpid()}"
                       f".{threading.get_ident()}{EXE}")
    opt = "-O0" if fast else "-O1" if opt1 else "-O2"
    # A memoized split failure for this exact program key goes
    # straight to plain; --no-cache retries the split (and
    # _try_split_compile clears the marker on success).
    attempt_split = use_split and not (
        use_cache
        and (cache / f"split-failed-{key}.failed").exists())
    if attempt_split and _try_split_compile(
            cc, generated, tmp_exe, opt, cache, fast, opt1,
            program_key=key, use_cache=use_cache):
        os.replace(tmp_exe, program)
        return 0, program, False
    pch_args = (None if debug else _runtime_pch(
        cc, generated, opt, cache, use_cache=use_cache))
    pch_err = ""
    # Always captured: MSVC prints the generated C name on
    # stdout, and `run` stdout must be the program's alone
    # (plain and --opt1 alike, PCH or not).
    rc, out, err = cc_compile(cc, generated, tmp_exe, debug=debug,
                              fast=fast, pch_args=pch_args,
                              opt1=opt1, capture=True)
    pch_err = (out or "") + (err or "")
    if rc == 0:
        _replay_cc_output(out, err, generated, True)
    if rc != 0 and pch_args:
        # A stale/corrupt PCH must never be the reason a build
        # fails: retry the identical compile without it. When
        # the plain retry succeeds the PCH was the cause, so
        # mark the key failed on every family (GCC/Clang used
        # to retry a corrupt PCH on every rebuild; only MSVC
        # error codes marked). --no-cache retries the marker.
        tmp_exe.unlink(missing_ok=True)
        rc, out, err = cc_compile(cc, generated, tmp_exe, debug=debug,
                                  fast=fast, opt1=opt1, capture=True)
        if rc == 0:
            _replay_cc_output(out, err, generated, True)
        if rc == 0:
            for arg in pch_args:
                m = re.search(r"(?:msvc-)?pch-([0-9a-f]{16})", arg)
                if m:
                    try:
                        (cache / f"pch-{m.group(1)}.failed").write_text(
                            "pch use failed" + chr(10))
                    except OSError:
                        pass
                    break
    if rc != 0 and fast:
        # Fast path must never be the reason a build fails: retry
        # with the default compiler.
        fallback = find_cc()
        if fallback and fallback != cc:
            tmp_exe.unlink(missing_ok=True)
            rc, out, err = cc_compile(fallback, generated, tmp_exe,
                                      fast=True, capture=True)
            if rc == 0:
                _replay_cc_output(out, err, generated, True)
    if rc != 0 and auto_clang:
        # Auto-Clang is a compile-time preference, never a new
        # failure mode: retry plainly with the default compiler
        # (split already fell back to plain Clang above). The
        # exe is cached under the auto-Clang key, like a split
        # failure cached as plain: semantically identical, and
        # toggling CC/NOD3_NO_CLANG_AUTO rebuilds. If the retry
        # also fails, the original Clang diagnostics stand.
        fallback = find_cc()
        if fallback and fallback != cc:
            tmp_exe.unlink(missing_ok=True)
            fb_pch = (None if debug else _runtime_pch(
                fallback, generated, opt, cache,
                use_cache=use_cache))
            fb_rc, fb_out, fb_err = cc_compile(
                fallback, generated, tmp_exe, debug=debug,
                pch_args=fb_pch, opt1=opt1, capture=True)
            if fb_rc != 0 and fb_pch:
                tmp_exe.unlink(missing_ok=True)
                fb_rc, fb_out, fb_err = cc_compile(
                    fallback, generated, tmp_exe, debug=debug,
                    opt1=opt1, capture=True)
            if fb_rc == 0:
                rc, out, err = fb_rc, fb_out, fb_err
                _replay_cc_output(out, err, generated, True)
    if rc != 0:
        _replay_cc_output(out, err, generated, False)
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
    if not INSTALLED:
        # Generated C next to the exe, named after it: default
        # build_general/<stem>.c as before, and -o ledger-opt1
        # gets ledger-opt1.c (the cache name ledger-<key>.c is
        # mode-indistinguishable, so provenance must come from
        # the destination, never from a newest-file glob).
        gen = program.with_suffix(".c")
        if gen.exists():
            shutil.copy2(gen, dest.with_suffix(".c"))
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
# Emit cache: capabilities roots are lexical in the source and
# the generated C is cwd-independent, so only the constructs
# that can pull state from outside the source/import closure
# bypass (see _emit_cache_key).
_EMIT_BYPASS_RE = re.compile(
    r'\bintent\b|\bnative\s+fn\b|\bgraph\s+"')


def _strip_strings_comments(text: str) -> str:
    """Source with string literals and comments blanked
    (newlines kept), for the bypass-construct scan. The old
    regex pair stripped strings first, so a quote inside a
    comment (`# don't "`) opened a fake string that swallowed
    following code -- an `intent`/`native fn`/`graph` after it
    vanished from the scan and a must-bypass program was
    check/emit-cached. One left-to-right pass cannot confuse
    the two: whichever starts first wins."""
    out = []
    i, n = 0, len(text)
    while i < n:
        # NOD3 comments are # and // only (no /* */): treating
        # /* as a comment could blank real code after a
        # division, so it is not one here.
        if text[i:i + 2] == "//" or text[i] == "#":
            end = text.find(chr(10), i)
            end = n if end < 0 else end
            out.append("".join(c if c == chr(10) else " "
                               for c in text[i:end]))
            i = end
        elif text[i] == '"':
            j = i + 1
            while j < n and text[j] not in ('"', chr(10)):
                j += 2 if text[j] == "\\" else 1
            j = min(j + 1, n)
            # Keep a "" placeholder: the graph bypass pattern is
            # graph\s+" and must still see the string's presence
            # (its contents stay blanked).
            out.append('""' + " " * max(0, j - i - 2))
            i = j
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def _check_cache_key(source: Path, bypass_re=None) -> str | None:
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
            code = _strip_strings_comments(text)
            if (bypass_re or _CHECK_BYPASS_RE).search(code):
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
        # Lazy: difflib costs ~10 ms of import time on every
        # invocation and is only used for this hint.
        import difflib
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
