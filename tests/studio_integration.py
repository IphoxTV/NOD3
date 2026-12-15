#!/usr/bin/env python3
"""NOD3 Studio app integration: examples/app/studio.n3 end to end.

Headless contract (from the repository root):

    python3 tools/nod3.py run examples/app/studio.n3 headless <prefix>

scripts real interactions through dk_event (menu, tree/table
selection, drag-and-drop, application clipboard copy/cut/paste
plus a declared OS-clipboard attempt, Tab/shift-Tab, wheel,
modal dialog, split drag + keyboard resize, properties widgets,
theme and DPI), prints one PASS/FAIL line per check plus one
"shot" line per screenshot, and exits 0 only when every check
passed. The three PNGs are 1440x864 (dark, Vista menu open),
1440x864 (dark, modal dialog) and 1800x1080 (light, DPI 1.25).

Also covered: `check` passes, an invalid mode exits nonzero, and
— when Xvfb and xdotool are present — a real X11 window run in
which Ctrl+C in the project name and Ctrl+V in the editor sync
with the OS clipboard (the app prints os_clipboard ok). Absent
Xvfb/xdotool is a printed SKIP, never a PASS.

The screenshot prefix lives in a temporary directory under the
repo root and is passed relative to it: the app declares file
roots "." and the capability check is lexical.

Run: python3 tests/studio_integration.py
"""
from __future__ import annotations

import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
APP = ROOT / "examples" / "app" / "studio.n3"
NOD3 = ROOT / "tools" / "nod3.py"

CHECKS = 0
SKIPS = 0


def check(name, cond, detail=""):
    global CHECKS
    CHECKS += 1
    if not cond:
        raise AssertionError(f"{name}: {detail}")
    print(f"ok {name}")


def skip(name, why):
    global SKIPS
    SKIPS += 1
    print(f"skip {name}: {why}")


def headless_env():
    env = dict(os.environ)
    for var in ("DISPLAY", "WAYLAND_DISPLAY"):
        env.pop(var, None)
    env["NOD3_GFX_HEADLESS"] = "1"
    return env


def run_cmd(argv, cwd, timeout, env):
    try:
        return subprocess.run(
            [str(a) for a in argv], cwd=str(cwd), env=env,
            text=True, capture_output=True, timeout=timeout)
    except subprocess.TimeoutExpired as exc:
        raise AssertionError(
            f"timed out after {timeout}s: {argv}\n"
            f"stdout:\n{exc.stdout}\nstderr:\n{exc.stderr}")


def png_size(path):
    data = path.read_bytes()[:24]
    assert data[:8] == b"\x89PNG\r\n\x1a\n", f"{path} not a PNG"
    return struct.unpack(">II", data[16:24])


def tail(proc, limit=3000):
    return (f"rc={proc.returncode}\nstdout:\n"
            f"{proc.stdout[-limit:]}\nstderr:\n"
            f"{proc.stderr[-limit:]}")


def headless_phase():
    with tempfile.TemporaryDirectory(dir=ROOT) as tmp:
        prefix = pathlib.Path(tmp).relative_to(ROOT) / "studio"
        proc = run_cmd(
            [sys.executable, NOD3, "run", APP, "headless", prefix],
            ROOT, 600, headless_env())
        out = proc.stdout
        check("headless exit 0", proc.returncode == 0, tail(proc))
        check("headless ok line", "studio headless ok" in out,
              tail(proc))
        passes = [ln for ln in out.splitlines()
                  if ln.startswith("PASS ")]
        fails = [ln for ln in out.splitlines()
                 if ln.startswith("FAIL ")]
        check("headless checks pass", len(passes) >= 55 and
              not fails, f"{len(passes)} PASS, fails={fails}")
        for needle in (
                "a11y dark nodes 44 errors 0",
                "a11y light-dpi125 nodes 44 errors 0",
                "legacy_text 0",
                "os_clipboard headless get "
                "clipboard_unavailable set clipboard_unavailable",
                "drop:files->tree",
                "split sidebar_w 336",
                "menu:Informazioni su NOD3 Studio",
                "sorted:files:1:asc",
                "dialog-tab",
                "modal-blocked",
                "dialog:Chiudi",
                "toolbar:Tema",
                "backend headless size 1440 864"):
            check(f"headless prints {needle[:40]!r}",
                  needle in out, tail(proc))
        shots = re.findall(
            r"shot (\d) (\S+) hash ([0-9a-f]+) bytes (\d+) "
            r"size (\d+) (\d+) theme (\w+) dpi ([\d.]+)", out)
        check("three shots reported", len(shots) == 3,
              f"shots={shots}")
        expect = [(1440, 864, "dark"), (1440, 864, "dark"),
                  (1800, 1080, "light")]
        hashes = set()
        for (idx, rel, frame_hash, nbytes, w, h, theme,
             _dpi), (ew, eh, etheme) in zip(shots, expect):
            path = ROOT / rel
            check(f"shot {idx} exists", path.is_file(), str(path))
            check(f"shot {idx} png size",
                  png_size(path) == (ew, eh) ==
                  (int(w), int(h)),
                  f"{png_size(path)} vs {ew}x{eh}")
            check(f"shot {idx} bytes match",
                  path.stat().st_size == int(nbytes) > 100_000,
                  f"{path.stat().st_size} vs {nbytes}")
            check(f"shot {idx} theme", theme == etheme, theme)
            hashes.add(frame_hash)
        check("shot hashes distinct", len(hashes) == 3,
              str(hashes))


def cli_phase():
    proc = run_cmd([sys.executable, NOD3, "check", APP],
                   ROOT, 300, headless_env())
    check("check exit 0", proc.returncode == 0, tail(proc))
    proc = run_cmd([sys.executable, NOD3, "run", APP, "bogus"],
                   ROOT, 300, headless_env())
    check("invalid mode nonzero", proc.returncode != 0,
          tail(proc))
    # Explicit window refuses the headless fallback (only auto
    # falls back), like ledger/island.
    proc = run_cmd([sys.executable, NOD3, "run", APP,
                    "window", "build_general/studio_win_refused"],
                   ROOT, 300, headless_env())
    check("window+headless-env refused",
          proc.returncode == 1 and
          "window_unavailable" in proc.stdout and
          "studio headless ok" not in proc.stdout,
          tail(proc))


def window_phase():
    if not shutil.which("Xvfb") or not shutil.which("xdotool"):
        skip("x11 window/clipboard",
             "Xvfb or xdotool absent")
        return
    display = ":98"
    xvfb = subprocess.Popen(
        ["Xvfb", display, "-screen", "0", "1600x1000x24"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    app = None
    try:
        time.sleep(1.0)
        env = dict(os.environ, DISPLAY=display)
        env.pop("NOD3_GFX_HEADLESS", None)
        with tempfile.TemporaryDirectory(dir=ROOT) as tmp:
            prefix = (pathlib.Path(tmp).relative_to(ROOT) /
                      "studio_win")
            app = subprocess.Popen(
                [sys.executable, str(NOD3), "run", str(APP),
                 "window", str(prefix)],
                cwd=str(ROOT), env=env, text=True,
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            wid = ""
            deadline = time.monotonic() + 120
            while time.monotonic() < deadline:
                found = subprocess.run(
                    ["xdotool", "search", "--name",
                     "NOD3 Studio"],
                    env=env, text=True, capture_output=True)
                lines = found.stdout.split()
                if lines:
                    wid = lines[0]
                    break
                if app.poll() is not None:
                    break
                time.sleep(0.5)
            check("x11 window appears", bool(wid),
                  f"app rc={app.poll()}")
            geo = subprocess.run(
                ["xdotool", "getwindowgeometry", wid], env=env,
                text=True, capture_output=True).stdout
            m = re.search(r"Position: (\d+),(\d+)", geo)
            ox, oy = (int(m.group(1)), int(m.group(2))) \
                if m else (0, 0)

            def xdo(*args):
                subprocess.run(["xdotool", *args], env=env,
                               capture_output=True)
                time.sleep(0.7)

            # Project name -> Ctrl+C (OS clipboard), editor ->
            # End, Ctrl+V (paste from OS), wheel, Escape closes.
            xdo("mousemove", str(ox + 1240), str(oy + 234),
                "click", "1")
            xdo("key", "ctrl+c")
            xdo("mousemove", str(ox + 700), str(oy + 500),
                "click", "1")
            xdo("key", "End")
            xdo("key", "ctrl+v")
            xdo("mousemove", str(ox + 700), str(oy + 500),
                "click", "5")
            xdo("key", "Escape")
            out, _ = app.communicate(timeout=60)
            app = None
            check("x11 window exit 0", out is not None and
                  "backend x11 size 1440 864" in out, out[-2000:])
            check("x11 copy/paste actions",
                  "action window copy" in out and
                  "action window paste" in out, out[-2000:])
            check("x11 os clipboard synced",
                  "os_clipboard ok" in out, out[-2000:])
            shot = ROOT / f"{prefix}_00.png"
            check("x11 final frame saved",
                  shot.is_file() and
                  png_size(shot) == (1440, 864), str(shot))
    finally:
        if app is not None and app.poll() is None:
            app.kill()
            app.wait(timeout=10)
        xvfb.terminate()
        try:
            xvfb.wait(timeout=10)
        except subprocess.TimeoutExpired:
            xvfb.kill()


def main():
    headless_phase()
    cli_phase()
    window_phase()
    print(f"studio_integration: PASS {CHECKS} checks, "
          f"{SKIPS} skips")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
