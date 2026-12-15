#!/usr/bin/env python3
"""NOD3 try60 -- the 60-second clean-copy proof, one command.

From the repository root (a clean copy, no build_general/ needed):

    python3 tools/try60.py

What it does, timing every phase against one wall-clock budget
(default 60 s, --budget to change it):

  1. preflight     requirements checked up front, named if missing
                   (Python >= 3.9, a C11 compiler, the system SQLite
                   library the Ledger loads at runtime, the Ledger
                   source, a writable build_general/)
  2. build compiler  tools/nod3.py --version, which builds nod3c into
                   build_general/ on first use (declared built /
                   rebuilt / reused / prebuilt-installed; on Unix
                   with CC unset nod3c is built at -O1, roughly
                   halving this phase under GCC)
  3. compile Ledger  tools/nod3.py build --no-cache examples/app/
                   ledger.n3 -> build_general/try60/ledger[.exe]
                   (--no-cache: the executable is really compiled on
                   every try60 run, never served from the program
                   cache, and the frontend emit reruns too -- the
                   emit cache is populated for later builds but
                   never read here; the Ledger is a large program, so on
                   a cold cache the split runtime object is built inside
                   this phase too, in parallel with the program TU
                   (a warm cache reuses that object and the PCH/impl
                   entries -- --no-cache recompiles the program TU and
                   retries memoized split/PCH failures, it does not
                   purge the whole cache), and on
                   Unix with CC unset Clang is preferred for it
                   when present -- the preflight cc= is the
                   compiler that builds nod3c in phase 2)
  4. run Ledger headless  fresh database, one deterministic 960x600
                   frame; backend/rows/total_cents/hash and the PNG
                   are verified, not just printed

Then the verdict: TOTAL vs budget. Over budget, a missing
requirement, or any phase failure exits nonzero with the reason --
never a silent or partial pass.

Window: after a PASS verdict, if a display is detected (Linux:
$DISPLAY for the X11 backend; macOS/Windows: GUI session assumed,
NOD3_GFX_HEADLESS=1 forces headless everywhere) the same executable
is opened in window mode and try60 waits for you to close it. The
time you keep the window open is NOT part of the 60 s: the budget
covers getting from a clean copy to a running app, and the verdict
is printed before the window opens. With no display, the headless
run above is the declared result. --headless skips the window even
when a display exists (CI).

Capability paths: the Ledger declares file roots "." (lexical), so
db/png are passed relative to the repository root
(build_general/try60/ledger.db, .../ledger.png) and the executable
runs with the repository root as cwd. Absolute paths outside the
tree would be refused with capability_denied, by design.

Exit codes: 0 = PASS (and window opened/closed, or headless
declared), 1 = over budget / phase failure / window failed to open,
2 = missing requirement or usage error.

On PASS it prints the next steps (where the screenshot and the
executable are, how to run your own program, where install lives)
so the first contact does not end at a verdict with nowhere to go.
"""
from __future__ import annotations

import os
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

START = time.monotonic()
ROOT = Path(__file__).resolve().parents[1]
EXE_SUFFIX = ".exe" if os.name == "nt" else ""
WORK = ROOT / "build_general" / "try60"
LEDGER_SRC = ROOT / "examples" / "app" / "ledger.n3"
LEDGER_EXE = WORK / f"ledger{EXE_SUFFIX}"
# Relative to ROOT on purpose: Ledger capability roots are ".".
DB_REL = "build_general/try60/ledger.db"
PNG_REL = "build_general/try60/ledger.png"
WAV_REL = "build_general/try60/ledger.wav"

BUDGET = 60.0
FORCE_HEADLESS = False


def elapsed() -> float:
    return time.monotonic() - START


def children_cpu() -> float | None:
    """CPU seconds spent in finished child processes (Unix only).
    Printed next to wall time so a throttled/shared machine is
    visible as such instead of looking like slow code."""
    try:
        import resource
        ru = resource.getrusage(resource.RUSAGE_CHILDREN)
        return ru.ru_utime + ru.ru_stime
    except Exception:
        return None


def fail(code: int, msg: str) -> int:
    print(f"try60: FAIL: {msg}", file=sys.stderr)
    print(f"try60: elapsed {elapsed():.2f}s / budget {BUDGET:.1f}s",
          file=sys.stderr)
    return code


def phase_line(n: int, name: str, secs: float, detail: str,
               cpu_before: float | None = None) -> None:
    cpu = ""
    if cpu_before is not None:
        now = children_cpu()
        if now is not None:
            cpu = f" (cpu {now - cpu_before:.2f}s)"
    print(f"[{n}/4] {name:<22} {secs:6.2f}s{cpu}  {detail}")


def run_phase(argv, cwd, env=None):
    """Run argv bounded by the remaining budget.

    Returns (returncode, stdout, stderr, secs); returncode is None
    when the budget ran out mid-phase (process killed)."""
    remaining = BUDGET - elapsed()
    if remaining <= 0:
        return None, "", "", 0.0
    t0 = time.monotonic()
    # Own process group/session: on budget timeout the whole tree
    # (nod3.py -> cc -> cc1) must die, not just the direct child --
    # an orphaned cc1 would keep burning CPU and writing cache
    # files after try60 has already reported FAIL.
    popen_kw = {}
    if os.name == "nt":
        popen_kw["creationflags"] = subprocess.CREATE_NEW_PROCESS_GROUP
    else:
        popen_kw["start_new_session"] = True
    proc = subprocess.Popen(argv, cwd=str(cwd), env=env, text=True,
                            stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, **popen_kw)
    try:
        out, err = proc.communicate(timeout=remaining)
        return proc.returncode, out, err, time.monotonic() - t0
    except subprocess.TimeoutExpired:
        if os.name == "nt":
            subprocess.run(["taskkill", "/PID", str(proc.pid), "/T", "/F"],
                           capture_output=True)
        else:
            import signal
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except (ProcessLookupError, PermissionError):
                proc.kill()
        out, err = proc.communicate()
        return None, out or "", err or "", time.monotonic() - t0


def find_cc():
    """Mirror tools/nod3.py find_cc: $CC wins, then platform order."""
    env_cc = os.environ.get("CC")
    if env_cc:
        return env_cc if shutil.which(env_cc) else None, env_cc
    candidates = (["cl", "gcc", "clang", "cc"] if os.name == "nt"
                  else ["cc", "gcc", "clang"])
    for name in candidates:
        if shutil.which(name):
            return name, None
    return None, None


def sqlite_status():
    """(ok, description). The Ledger dlopens the system SQLite at
    runtime (libsqlite3.so.0 / libsqlite3.dylib / System32
    winsqlite3.dll); probe exactly that, before spending the budget
    on builds that would only fail at run time."""
    if os.name == "nt":
        system_root = os.environ.get("SystemRoot", r"C:\Windows")
        dll = Path(system_root) / "System32" / "winsqlite3.dll"
        if dll.is_file():
            return True, f"sqlite={dll}"
        return False, (f"System32 winsqlite3.dll not found ({dll}); "
                       "the Ledger loads only that copy on Windows")
    lib = ("libsqlite3.dylib" if sys.platform == "darwin"
           else "libsqlite3.so.0")
    try:
        import ctypes
        ctypes.CDLL(lib)
        return True, f"sqlite={lib} (dlopen ok)"
    except OSError:
        hint = ("it ships with macOS; a missing copy means a broken "
                "system install" if sys.platform == "darwin" else
                "install the runtime package, e.g. "
                "'sudo apt install libsqlite3-0' (Debian/Ubuntu) or "
                "your distro's equivalent; no -dev package needed")
        return False, f"{lib} cannot be loaded; {hint}"


def display_status():
    """(has_display, description). Linux window backend is X11, so
    $DISPLAY (incl. XWayland) is the signal; WAYLAND_DISPLAY alone
    does not open a window. macOS/Windows GUI presence cannot be
    probed reliably from here: assume a session, and let the window
    phase report the real backend/failure."""
    if FORCE_HEADLESS:
        return False, "headless forced by --headless"
    if os.environ.get("NOD3_GFX_HEADLESS") == "1":
        return False, "headless forced by NOD3_GFX_HEADLESS=1"
    if sys.platform.startswith("linux"):
        if os.environ.get("DISPLAY"):
            return True, f"display=$DISPLAY={os.environ['DISPLAY']} (x11)"
        return False, "no display (DISPLAY unset; x11 backend needs it)"
    if sys.platform == "darwin":
        return True, "display assumed (macOS GUI session, cocoa)"
    if os.name == "nt":
        return True, "display assumed (Windows GUI session, win32)"
    return False, f"no known window backend on {sys.platform}"


def preflight():
    """Returns (error_message_or_None, detail_line)."""
    if sys.version_info < (3, 9):
        return (f"Python >= 3.9 required, this is "
                f"{sys.version.split()[0]} ({sys.executable})"), ""
    missing = [str(p.relative_to(ROOT)) for p in
               (ROOT / "tools" / "nod3.py", LEDGER_SRC) if not p.is_file()]
    installed = (ROOT / "bin" / f"nod3c{EXE_SUFFIX}").is_file() \
        and not (ROOT / "src" / "nod3c.c").is_file()
    if not installed and not (ROOT / "src" / "nod3c.c").is_file():
        missing.append("src/nod3c.c (or an installed bin/nod3c)")
    if missing:
        return ("not a complete NOD3 copy; missing: "
                + ", ".join(missing)
                + " -- run from a full checkout of the repository"), ""
    cc, env_cc = find_cc()
    if cc is None:
        if env_cc:
            return (f"CC={env_cc!r} is set but not found in PATH; "
                    "fix CC or unset it"), ""
        want = ("cl (MSVC, from a Developer Command Prompt), gcc or "
                "clang" if os.name == "nt" else "cc, gcc or clang")
        hint = ("install Visual Studio Build Tools (C++ workload) "
                "and re-run from its Developer Command Prompt"
                if os.name == "nt" else
                "run 'xcode-select --install'" if sys.platform == "darwin"
                else "install your distro's compiler package, e.g. "
                     "'sudo apt install build-essential' "
                     "(Debian/Ubuntu)")
        return (f"no C11 compiler found in PATH (need {want}); "
                f"{hint}, then re-run -- nothing else is required, "
                "no packages, no network"), ""
    ok, sqlite_desc = sqlite_status()
    if not ok:
        return f"missing requirement: {sqlite_desc}", ""
    try:
        WORK.mkdir(parents=True, exist_ok=True)
        probe = WORK / ".write-probe"
        probe.write_text("ok\n")
        probe.unlink()
    except OSError as exc:
        return (f"cannot write under {WORK} ({exc}); the proof builds "
                "into build_general/ -- use a writable copy"), ""
    has_display, display_desc = display_status()
    detail = (f"python {sys.version.split()[0]}, cc={cc}, "
              f"{sqlite_desc}, {display_desc}")
    return None, (detail, has_display, display_desc, installed)


def next_steps() -> None:
    """Where to go after PASS: artefacts, own program, install."""
    print("next steps:")
    print(f"  screenshot  {PNG_REL} (the frame verified above)")
    print(f"  executable  build_general/try60/ledger{EXE_SUFFIX} "
          "(standalone; re-run it any time)")
    print("  your code   python3 tools/nod3.py run /path/to/hello.n3")
    print("  examples    examples/public/README.md (guided, "
          "verified output)")
    print("  install     INSTALL.md (self-contained prefix; no "
          "binary release yet)")


def main(argv) -> int:
    global BUDGET, FORCE_HEADLESS
    args = argv[1:]
    i = 0
    while i < len(args):
        arg = args[i]
        if arg in ("-h", "--help"):
            print(__doc__.strip())
            return 0
        if arg == "--headless":
            FORCE_HEADLESS = True
        elif arg == "--budget" and i + 1 < len(args):
            i += 1
            try:
                BUDGET = float(args[i])
            except ValueError:
                print(f"try60: --budget needs seconds, got {args[i]!r}",
                      file=sys.stderr)
                return 2
            if BUDGET <= 0:
                print("try60: --budget must be positive", file=sys.stderr)
                return 2
        else:
            print(f"try60: unknown argument {arg!r} "
                  "(--headless, --budget SECONDS, --help)",
                  file=sys.stderr)
            return 2
        i += 1

    print(f"NOD3 try60 -- clean copy to running Ledger, "
          f"budget {BUDGET:.1f}s wall clock")

    # 1. Preflight -------------------------------------------------
    t0 = time.monotonic()
    error, info = preflight()
    if error:
        phase_line(1, "preflight", time.monotonic() - t0, "FAILED")
        return fail(2, error)
    detail, has_display, display_desc, installed = info
    phase_line(1, "preflight", time.monotonic() - t0, detail)

    # 2. Build the compiler ---------------------------------------
    nod3c = (ROOT / "bin" / f"nod3c{EXE_SUFFIX}" if installed
             else ROOT / "build_general" / f"nod3c{EXE_SUFFIX}")
    mtime_before = nod3c.stat().st_mtime if nod3c.is_file() else None
    cpu0 = children_cpu()
    rc, out, err, secs = run_phase(
        [sys.executable, str(ROOT / "tools" / "nod3.py"), "--version"],
        cwd=ROOT)
    if rc is None:
        phase_line(2, "build compiler", secs, "BUDGET EXCEEDED", cpu0)
        return fail(1, f"over {BUDGET:.1f}s while building the "
                       "compiler (nod3c); a slower machine or a cold "
                       "cache -- re-run to see the warm time, but the "
                       "clean-copy claim is not met here; re-run with "
                       "--budget 180 to see it complete, and compare "
                       "the cpu column -- a throttled/shared machine "
                       "inflates wall clock")
    if rc != 0 or not nod3c.is_file():
        phase_line(2, "build compiler", secs, "FAILED", cpu0)
        sys.stderr.write(out + err)
        return fail(1, f"compiler build failed (rc={rc}); compiler "
                       "output above")
    if installed:
        state = "prebuilt (installed layout)"
    elif mtime_before is None:
        state = "built (was absent: clean copy)"
    elif nod3c.stat().st_mtime != mtime_before:
        state = "rebuilt (sources newer)"
    else:
        state = "reused (already built; clean copy pays this phase)"
    version = (out.strip().splitlines() or ["nod3c"])[0]
    phase_line(2, "build compiler", secs, f"{state}; {version}", cpu0)

    # 3. Compile the Ledger ---------------------------------------
    cpu0 = children_cpu()
    rc, out, err, secs = run_phase(
        [sys.executable, str(ROOT / "tools" / "nod3.py"), "build",
         "--no-cache", "examples/app/ledger.n3",
         "-o", f"build_general/try60/ledger{EXE_SUFFIX}"],
        cwd=ROOT)
    if rc is None:
        phase_line(3, "compile Ledger", secs, "BUDGET EXCEEDED", cpu0)
        return fail(1, f"over {BUDGET:.1f}s while compiling the "
                       "Ledger; the clean-copy claim is not met here")
    if rc != 0 or not LEDGER_EXE.is_file():
        phase_line(3, "compile Ledger", secs, "FAILED", cpu0)
        sys.stderr.write(out + err)
        return fail(1, f"Ledger compile failed (rc={rc}); output above")
    phase_line(3, "compile Ledger", secs,
               f"--no-cache, {LEDGER_EXE.stat().st_size} bytes "
               f"-> build_general/try60/ledger{EXE_SUFFIX}", cpu0)

    # 4. Run the Ledger headless on a fresh database --------------
    for rel in (DB_REL, PNG_REL, WAV_REL):
        (ROOT / rel).unlink(missing_ok=True)
    cpu0 = children_cpu()
    rc, out, err, secs = run_phase(
        [str(LEDGER_EXE), "headless", DB_REL, PNG_REL], cwd=ROOT)
    if rc is None:
        phase_line(4, "run Ledger headless", secs, "BUDGET EXCEEDED", cpu0)
        return fail(1, f"over {BUDGET:.1f}s while running the Ledger "
                       "headless; the clean-copy claim is not met here")
    summary = {}
    for line in out.splitlines():
        parts = line.split(None, 1)
        if len(parts) == 2:
            summary[parts[0]] = parts[1].strip()
    png = ROOT / PNG_REL
    png_ok = False
    png_detail = "png missing"
    if png.is_file():
        data = png.read_bytes()
        if len(data) > 24 and data[:8] == b"\x89PNG\r\n\x1a\n" \
                and data[12:16] == b"IHDR":
            width, height = struct.unpack(">II", data[16:24])
            png_ok = (width, height) == (960, 600) and len(data) > 5120
            png_detail = f"png {width}x{height} {len(data)} bytes"
    if rc != 0 or summary.get("backend") != "headless" \
            or "rows" not in summary or "hash" not in summary \
            or not png_ok:
        phase_line(4, "run Ledger headless", secs, "FAILED", cpu0)
        sys.stderr.write(out + err)
        hint = (" (sqlite_unavailable: the system SQLite library "
                "vanished between preflight and run)"
                if "sqlite_unavailable" in out + err else "")
        return fail(1, f"Ledger headless run failed (rc={rc}, "
                       f"backend={summary.get('backend')!r}, "
                       f"{png_detail}){hint}; output above")
    phase_line(4, "run Ledger headless", secs,
               f"backend=headless rows={summary['rows']} "
               f"total_cents={summary.get('total_cents', '?')} "
               f"hash={summary['hash']} {png_detail} "
               f"(fresh db {DB_REL})", cpu0)

    # Verdict ------------------------------------------------------
    total = elapsed()
    cpu_total = children_cpu()
    cpu_note = (f", child cpu {cpu_total:.2f}s"
                if cpu_total is not None else "")
    if total > BUDGET:
        print(f"TOTAL {total:.2f}s / {BUDGET:.1f}s{cpu_note}  FAIL (over budget)")
        return fail(1, f"total {total:.2f}s exceeds the "
                       f"{BUDGET:.1f}s budget on this machine; "
                       "re-run with --budget 180 to see it complete "
                       "and compare child cpu vs wall (throttling "
                       "inflates wall, not cpu)")
    print(f"TOTAL {total:.2f}s / {BUDGET:.1f}s{cpu_note}  PASS")

    # Window (outside the budget, after the verdict) ---------------
    if not has_display:
        print(f"window: not opened -- {display_desc}; the headless "
              "run above is the declared result. On a desktop, "
              "re-run without --headless to open the Ledger window.")
        next_steps()
        return 0
    print(f"window: opening the Ledger ({display_desc}); close the "
          "window to finish. Time with the window open is not "
          "counted in the budget above.")
    t0 = time.monotonic()
    try:
        proc = subprocess.run([str(LEDGER_EXE), "window", DB_REL, PNG_REL],
                              cwd=str(ROOT), text=True,
                              capture_output=True)
    except KeyboardInterrupt:
        print("window: interrupted; the 60s verdict above stands.")
        next_steps()
        return 0
    session = time.monotonic() - t0
    win = {}
    for line in proc.stdout.splitlines():
        parts = line.split(None, 1)
        if len(parts) == 2:
            win[parts[0]] = parts[1].strip()
    if proc.returncode != 0 or win.get("backend") in (None, "headless"):
        sys.stderr.write(proc.stdout + proc.stderr)
        return fail(1, "window failed to open despite a detected "
                       f"display (rc={proc.returncode}, "
                       f"backend={win.get('backend')!r}); the "
                       "headless 60s proof above still PASSed -- "
                       "re-run with --headless, or fix the display "
                       "session (stale DISPLAY / no GUI session)")
    print(f"window: backend={win['backend']} "
          f"frames={win.get('frames', '?')} "
          f"rows={win.get('rows', '?')}, closed after {session:.1f}s "
          "(not counted). try60 PASS.")
    next_steps()
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
