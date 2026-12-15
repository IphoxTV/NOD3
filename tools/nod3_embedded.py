#!/usr/bin/env python3
"""Embedded arena profile checker/builder (SUPERARE blocco 8).

Declared subset (docs/embedded.md): core language + print/args/
time/sleep/gc(no-op)/memory_used/try_parse_int. Everything that
touches the outside world or a pack is rejected by name in the
source AND in every transitively imported std module: file I/O,
env, process, stdin, network, native, graphics, sqlite, https,
poll, array pack. The program must declare `capabilities;` (none)
or no capabilities at all is rejected too: the profile is explicit.

Build: nod3c --general, then cc with
  -DN3G_EMBEDDED_ARENA_BYTES=N -DN3G_MAX_ALLOC=N
so managed memory is one static arena, bump-allocated, with no
tracing collector and therefore no GC pauses. Total lifetime
allocation must fit the arena; exhaustion is the defined runtime
error "memory budget exceeded", never a crash.

Usage:
  python tools/nod3_embedded.py check prog.n3 [--freestanding]
  python tools/nod3_embedded.py build prog.n3 [--arena BYTES]
      [--cc CMD] [--out PATH] [--static]
  python tools/nod3_embedded.py build-freestanding prog.n3
      [--arena BYTES] [--cc CMD] [--out PATH] [--extra-cflags FLAGS]

Freestanding profile (SUPERARE2 blocco 5, docs/embedded.md): same
declared subset minus transcendental math (sin/cos/.../exp/log;
sqrt/abs/floor/ceil and integer-exponent pow stay), compiled
-ffreestanding -nostdlib against include/nod3_freestanding_runtime.h
(no hosted headers, no malloc, no GC: static arena + board hooks).
The generated C is scanned: any n3g_* symbol the freestanding header
does not implement is a defined build error naming the symbol,
never a silent stub.
"""
from __future__ import annotations

import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

FORBIDDEN = {
    "file_exists", "read_text", "write_text", "append_text",
    "read_stdin", "env", "getpid", "try_read_text", "try_write_text",
    "try_write_text_atomic", "try_claim_file_lock", "try_list_dir",
    "try_mkdir", "try_remove_dir", "try_remove_file", "try_rename",
    "try_stat", "try_set_env", "try_cwd", "try_run",
    "try_tcp_connect", "try_tcp_send", "try_tcp_recv",
    "try_tcp_close", "try_tcp_listen", "try_tcp_accept",
    "try_tcp_send_bytes", "try_tcp_recv_bytes", "try_read_bytes",
    "try_write_bytes", "try_poll", "try_https_request",
    "try_sqlite_available", "try_sqlite_open", "try_sqlite_exec",
    "try_sqlite_query", "try_sqlite_close", "try_gfx_open",
    "try_gfx_draw", "try_gfx_present", "try_gfx_save",
    "try_gfx_close", "try_gfx_clipboard", "try_arr_create",
    "try_arr_op",
    "try_arr_stats", "try_arr_shape", "try_arr_get", "try_arr_close",
}
ALLOWED_TRY = {"try_parse_int"}
# Extra refusals for the freestanding profile only: no libm.
FREESTANDING_FORBIDDEN = {
    "sin", "cos", "tan", "asin", "acos", "atan", "atan2",
    "sinh", "cosh", "tanh", "log", "log10", "exp",
}


def strip_noise(src: str) -> str:
    src = re.sub(r'"(?:\\.|[^"\\])*"', '""', src)
    src = re.sub(r"//[^\n]*", "", src)
    src = re.sub(r"#[^\n]*", "", src)
    return src


def resolve_import(name: str, importer: Path) -> Path | None:
    for base in (importer.parent, ROOT, Path.cwd()):
        cand = base / name
        if cand.exists():
            return cand
    return None


def check(path: Path, freestanding: bool = False) -> list[str]:
    errors: list[str] = []
    seen: set[Path] = set()
    stack = [path]
    root_src = ""
    while stack:
        cur = stack.pop()
        if cur in seen:
            continue
        seen.add(cur)
        src = cur.read_text(encoding="utf-8", errors="replace")
        if cur == path:
            root_src = src
        clean = strip_noise(src)
        forbidden = FORBIDDEN | (FREESTANDING_FORBIDDEN
                                 if freestanding else set())
        for name in sorted(forbidden):
            if re.search(rf"\b{name}\s*\(", clean):
                errors.append(f"{cur}: forbidden in embedded "
                              f"{'freestanding ' if freestanding else ''}"
                              f"profile: {name}")
        if re.search(r"\bnative\s+fn\b", clean):
            errors.append(f"{cur}: forbidden in embedded profile: "
                          "native fn")
        if re.search(r"\bintent\s+agent\b", clean):
            errors.append(f"{cur}: forbidden in embedded profile: "
                          "intent agent")
        for imp in re.findall(r'import\s+"([^"]+)"', src):
            if imp.startswith("pkg:"):
                errors.append(f"{cur}: package imports are outside "
                              f"the embedded profile: {imp}")
                continue
            target = resolve_import(imp, cur)
            if target is None:
                errors.append(f"{cur}: import not found: {imp}")
            else:
                stack.append(target)
    if not re.search(r"^\s*capabilities\s*;", root_src, re.M):
        errors.append(f"{path}: embedded profile requires an "
                      "explicit `capabilities;` (none) declaration")
    return errors


def implemented_symbols() -> set[str]:
    header = (ROOT / "include" / "nod3_freestanding_runtime.h")
    src = header.read_text(encoding="utf-8")
    return set(re.findall(r"\b(n3g_[a-zA-Z0-9_]+)\s*\(", src)) | {
        "n3g_call_depth", "n3g_frames", "n3g_program_args",
        "n3g_tick_slow"}


def build_freestanding(prog: Path, args: list[str]) -> int:
    arena = 65536
    cc = os.environ.get("CC", "cc")
    out = ROOT / "build_general" / (prog.stem + "_freestanding")
    extra: list[str] = []
    i = 0
    while i < len(args):
        if args[i] == "--arena":
            arena = int(args[i + 1]); i += 2
        elif args[i] == "--cc":
            cc = args[i + 1]; i += 2
        elif args[i] == "--out":
            out = Path(args[i + 1]); i += 2
        elif args[i] == "--extra-cflags":
            extra = args[i + 1].split(); i += 2
        else:
            print(f"embedded: unknown arg {args[i]}", file=sys.stderr)
            return 2
    build = ROOT / "build_general"
    build.mkdir(exist_ok=True)
    nod3c = build / "nod3c"
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    if not nod3c.exists():
        rc = subprocess.run(
            ["cc", "-O2", "-std=c11", f"-I{ROOT / 'include'}",
             str(ROOT / "src" / "nod3c.c"), "-o", str(nod3c),
             "-lm"]).returncode
        if rc:
            return rc
    generated = build / (prog.stem + "_freestanding.c")
    rc = subprocess.run([str(nod3c), "--general", str(prog),
                         str(generated)], env=env).returncode
    if rc:
        return rc
    src = generated.read_text(encoding="utf-8")
    used = set(re.findall(r"\b(n3g_[a-zA-Z0-9_]+)\b", src))
    # generated names: functions, cap roots, frame descriptors
    # (n3g_desc_<fn>), locals/temps/slots
    generated_names = {u for u in used if re.match(
        r"n3g_(fn|nfn|cap_roots|desc|v|p|tmp|it|dt|bt|slots|depth)_", u)
        or re.match(r"n3g_record_\d+_(names|types)$", u)
        or u in ("n3g_tmp", "n3g_it", "n3g_dt", "n3g_bt",
                 "n3g_slots", "n3g_depth")}
    unknown = sorted(used - generated_names - implemented_symbols())
    if unknown:
        for name in unknown:
            print(f"embedded: generated symbol outside freestanding "
                  f"profile: {name}", file=sys.stderr)
        return 1
    src = src.replace('#include "nod3_general_runtime.h"',
                      '#include "nod3_freestanding_runtime.h"', 1)
    generated.write_text(src, encoding="utf-8")
    cmd = cc.split() + [
        "-O2", "-std=c11", "-ffreestanding", "-nostdlib",
        "-Wall", "-Wextra", "-Werror",
        f"-I{ROOT / 'include'}",
        f"-DN3F_ARENA_BYTES={arena}",
        str(generated), "-o", str(out)] + extra
    print("embedded: " + " ".join(cmd))
    rc = subprocess.run(cmd).returncode
    if rc == 0:
        print(f"embedded: built {out} ({out.stat().st_size} bytes, "
              f"arena {arena}, freestanding)")
    return rc


def main() -> int:
    if len(sys.argv) < 3 or sys.argv[1] not in (
            "check", "build", "build-freestanding"):
        print(__doc__)
        return 2
    prog = Path(sys.argv[2])
    freestanding = (sys.argv[1] == "build-freestanding"
                    or "--freestanding" in sys.argv[3:])
    errors = check(prog, freestanding=freestanding)
    if errors:
        for e in errors:
            print(f"embedded: {e}", file=sys.stderr)
        return 1
    print(f"embedded: {prog} inside declared subset")
    if sys.argv[1] == "check":
        return 0
    if sys.argv[1] == "build-freestanding":
        return build_freestanding(prog, sys.argv[3:])
    arena = 262144
    cc = os.environ.get("CC", "cc")
    out = ROOT / "build_general" / (prog.stem + "_embedded")
    static = False
    args = sys.argv[3:]
    i = 0
    while i < len(args):
        if args[i] == "--arena":
            arena = int(args[i + 1]); i += 2
        elif args[i] == "--cc":
            cc = args[i + 1]; i += 2
        elif args[i] == "--out":
            out = Path(args[i + 1]); i += 2
        elif args[i] == "--static":
            static = True; i += 1
        else:
            print(f"embedded: unknown arg {args[i]}", file=sys.stderr)
            return 2
    build = ROOT / "build_general"
    build.mkdir(exist_ok=True)
    nod3c = build / "nod3c"
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    if not nod3c.exists():
        rc = subprocess.run(
            ["cc", "-O2", "-std=c11", f"-I{ROOT / 'include'}",
             str(ROOT / "src" / "nod3c.c"), "-o", str(nod3c),
             "-lm"]).returncode
        if rc:
            return rc
    generated = build / (prog.stem + "_embedded.c")
    rc = subprocess.run([str(nod3c), "--general", str(prog),
                         str(generated)], env=env).returncode
    if rc:
        return rc
    cmd = cc.split() + [
        "-O2", "-std=c11", "-Wall", "-Wextra",
        f"-I{ROOT / 'include'}",
        f"-DN3G_EMBEDDED_ARENA_BYTES={arena}",
        f"-DN3G_MAX_ALLOC={arena}",
        str(generated), "-o", str(out), "-lm"]
    if static:
        cmd.insert(1, "-static")
    print("embedded: " + " ".join(cmd))
    rc = subprocess.run(cmd).returncode
    if rc == 0:
        print(f"embedded: built {out} ({out.stat().st_size} bytes, "
              f"arena {arena})")
    return rc


if __name__ == "__main__":
    sys.exit(main())
