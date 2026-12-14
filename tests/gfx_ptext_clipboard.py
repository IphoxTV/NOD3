#!/usr/bin/env python3
"""Graphics backend upgrade tests: ptext / rrect / wheel+modifiers /
OS clipboard (General C11, local only).

Layers, honestly separated:
  1. Headless everywhere: ptext+rrect draw, atomic validation,
     gfx_text_width exactness against the embedded font table,
     PNG pixel checks (AA edges, ink width), clipboard headless
     defined errors, capability enforcement, GCC+Clang -Werror
     with identical frame hash when both compilers exist.
  2. Font generator: --check + graphics.n3 table sync, when
     Pillow/numpy and the Liberation Sans file are present.
  3. Real X11 under Xvfb when present: window clipboard set/get,
     selection served to an independent X client, external owner
     read back, synthetic wheel/key/mouse events with modifiers.
     Absent Xvfb/libX11 is a printed SKIP, never a PASS.
Win32/Cocoa branches are compile-checked by
tests/blocco_a_integration.py (stub SDKs); no Windows/Mac runtime
is claimed here.

Usage: python3 tests/gfx_ptext_clipboard.py
Exit 0 = all checks passed (skips allowed, printed).
"""
from __future__ import annotations

import ctypes
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zlib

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


def build(tmp: pathlib.Path, name: str, source: str,
          cc_name: str | None = None) -> pathlib.Path:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    generated = tmp / f"{name}.c"
    proc = subprocess.run(
        [str(runner.NOD3C), "--general", str(src), str(generated)],
        capture_output=True, text=True, env=runner.ENV)
    if proc.returncode != 0:
        raise RuntimeError(f"{name}: nod3c failed:\n{proc.stderr}")
    program = tmp / (name + runner.EXE)
    cc = [cc_name] if cc_name else runner.find_cc()
    assert cc
    if cc_name:
        proc = subprocess.run(
            [cc_name, "-O2", "-std=c11", "-Wall", "-Wextra",
             "-Werror", f"-I{ROOT / 'include'}", str(generated),
             "-lm", "-o", str(program)],
            capture_output=True, text=True)
        if proc.returncode != 0:
            raise RuntimeError(f"{name}/{cc_name}:\n{proc.stderr}")
    else:
        assert runner.cc_compile(cc, generated, program) == 0, name
    return program


HEADLESS = r'''
import "std/graphics.n3";
capabilities graphics, file_write ".";
fn main() -> int {
    let opened: map = gfx_open(640, 300, "gfx test", "headless");
    assert(opened["ok"]);
    let h: int = opened["value"]["handle"];
    var cmds: list = list();
    push(cmds, list("clear", 24, 26, 34));
    push(cmds, list("rrect", 20, 20, 300, 80, 16, 52, 84, 140));
    push(cmds, list("rrect", 20, 120, 300, 40, 0, 200, 60, 60));
    push(cmds, list("ptext", 40, 40, 24, 255, 255, 255,
                    "Perché è già così? €12,50"));
    push(cmds, list("ptext", 40, 180, 14, 235, 238, 245,
                    "città, caffè — «già»… 1234567890"));
    push(cmds, list("ptext", 40, 210, 11, 235, 238, 245,
                    "àèéìòù çñü ¡¿ €£ °· —– ‘’ “” …"));
    push(cmds, list("text", 40, 250, 2, 140, 150, 170, "OLD 42"));
    let drawn: map = gfx_draw(h, cmds);
    print("draw", drawn["ok"], drawn["value"]);
    let first: map = gfx_present(h);
    print("hash", first["value"]["hash"]);
    print("events", len(first["value"]["events"]));
    # Atomic validation: bad batches draw nothing.
    var bad: list = list();
    push(bad, list("clear", 255, 0, 0));
    push(bad, list("ptext", 0, 0, 8, 255, 255, 255, "too small"));
    print("bad_size", gfx_draw(h, bad)["error"]);
    bad = list();
    push(bad, list("ptext", 0, 0, 29, 255, 255, 255, "too big"));
    print("bad_size29", gfx_draw(h, bad)["error"]);
    bad = list();
    push(bad, list("rrect", 0, 0, 100, 40, -1, 255, 0, 0));
    print("bad_radius", gfx_draw(h, bad)["error"]);
    bad = list();
    push(bad, list("ptext", 0, 0, 14, 255, 255, 255));
    print("bad_arity", gfx_draw(h, bad)["error"]);
    let second: map = gfx_present(h);
    print("hash_after_bad", second["value"]["hash"]);
    # Exact widths (checked against the font table by the test).
    print("w1", gfx_text_width("Perché è già così? €12,50", 24));
    print("w2", gfx_text_width("città, caffè — «già»…", 14));
    print("w3", gfx_text_width("illi mmm WWW 111", 11));
    print("w4", gfx_text_width("a\tb", 14));
    print("w5", gfx_text_width("", 14));
    print("w6", gfx_text_width("€", 28));
    print("w7", gfx_text_width("Perché", 9));
    # Clipboard: headless is a defined error, never faked.
    print("clip_get", gfx_clipboard_get(h)["error"]);
    print("clip_set", gfx_clipboard_set(h, "ciao")["error"]);
    print("clip_op", try_gfx_clipboard(h, "bogus", "")["error"]);
    print("clip_handle", gfx_clipboard_get(9999)["error"]);
    var big: str = "x";
    var i: int = 0;
    while (i < 16) { big = big + big; i = i + 1; }
    print("clip_big", gfx_clipboard_set(h, big)["error"], len(big));
    let saved: map = try_gfx_save(h, "frame.png", "png");
    print("save", saved["ok"]);
    print("close", gfx_close(h)["ok"]);
    return 0;
}
'''

WINDOW = r'''
import "std/graphics.n3";
capabilities graphics;
fn main() -> int {
    let opened: map = gfx_open(320, 200, "gfx window test", "window");
    if (not opened["ok"]) {
        print("open_error", opened["error"]);
        return 2;
    }
    let h: int = opened["value"]["handle"];
    print("backend", opened["value"]["backend"]);
    print("native_handle", opened["value"]["native_handle"]);
    let set: map = gfx_clipboard_set(h, "Ciao € àè — NOD3");
    print("clip_set", set["ok"], set["error"]);
    let got: map = gfx_clipboard_get(h);
    print("clip_self", got["ok"], got["value"]);
    print("READY");
    var frame: int = 0;
    while (frame < 600) {
        var cmds: list = list();
        push(cmds, list("clear", 24, 26, 34));
        push(cmds, list("ptext", 16, 16, 14, 255, 255, 255,
                        "finestra vera"));
        gfx_draw(h, cmds);
        let presented: map = gfx_present(h);
        let events: list = presented["value"]["events"];
        var e: int = 0;
        while (e < len(events)) {
            let ev: map = events[e];
            if (ev["kind"] == "wheel") {
                print("EVENT wheel", ev["delta"], ev["x"], ev["y"],
                      ev["shift"], ev["ctrl"], ev["alt"], ev["meta"]);
            } else if (ev["kind"] == "key") {
                print("EVENT key", ev["key"], ev["down"],
                      ev["shift"], ev["ctrl"], ev["alt"], ev["meta"]);
            } else if (ev["kind"] == "mouse") {
                print("EVENT mouse", ev["button"], ev["down"],
                      ev["x"], ev["y"], ev["shift"], ev["ctrl"]);
            } else {
                print("EVENT", ev["kind"]);
            }
            e = e + 1;
        }
        if (frame % 40 == 39) {
            let clip: map = gfx_clipboard_get(h);
            print("CLIP", clip["ok"], clip["value"]);
        }
        sleep_ms(10);
        frame = frame + 1;
    }
    print("DONE");
    gfx_close(h);
    return 0;
}
'''


def font_advances() -> dict[int, int]:
    header = (ROOT / "include" / "nod3_font_ptext.h").read_text()
    return {int(code): int(adv) for code, adv in
            re.findall(r"\{(\d+),(\d+),-?\d+,-?\d+,\d+,\d+,", header)}


def expected_width(text: str, size: int, adv: dict[int, int]) -> int:
    total = 0
    for ch in text:
        if ch in "\r\n":
            continue
        if ch == "\t":
            total += 4 * (adv[32] * size // 4)
            continue
        total += adv.get(ord(ch), adv[63]) * size // 4
    return (total + 255) // 256


def decode_png(path: pathlib.Path):
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos, idat, w, h = 8, b"", 0, 0
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        chunk = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            w, h = struct.unpack(">II", chunk[:8])
        elif kind == b"IDAT":
            idat += chunk
        pos += 12 + length
    raw = zlib.decompress(idat)
    stride = w * 3 + 1
    px = []
    for y in range(h):
        row = raw[y * stride:(y + 1) * stride]
        assert row[0] == 0, "own encoder writes filter 0"
        px.append([tuple(row[1 + x * 3:1 + x * 3 + 3])
                   for x in range(w)])
    return w, h, px


def headless_layer(tmp: pathlib.Path) -> None:
    program = build(tmp, "gfx_headless", HEADLESS)
    outs = []
    for _ in range(2):
        proc = subprocess.run([str(program)], capture_output=True,
                              text=True, cwd=tmp, timeout=60)
        check("headless program exits 0", proc.returncode == 0,
              proc.stderr)
        outs.append(proc.stdout)
    out = outs[0]
    print(out)
    check("deterministic hash across runs", outs[0] == outs[1])
    fields = {}
    for line in out.splitlines():
        parts = line.split(" ", 1)
        if len(parts) == 2:
            fields[parts[0]] = parts[1]
    check("draw ok 7 commands", fields.get("draw") == "true 7")
    check("headless events empty", fields.get("events") == "0")
    check("ptext size 8 invalid", fields.get("bad_size") ==
          "invalid_command")
    check("ptext size 29 invalid", fields.get("bad_size29") ==
          "invalid_command")
    check("rrect radius -1 invalid", fields.get("bad_radius") ==
          "invalid_command")
    check("ptext arity invalid", fields.get("bad_arity") ==
          "invalid_command")
    check("bad batches atomic (hash unchanged)",
          fields.get("hash") == fields.get("hash_after_bad"))
    adv = font_advances()
    check("font table has 152 glyphs", len(adv) == 152,
          str(len(adv)))
    cases = [("w1", "Perché è già così? €12,50", 24),
             ("w2", "città, caffè — «già»…", 14),
             ("w3", "illi mmm WWW 111", 11),
             ("w4", "a\tb", 14), ("w5", "", 14),
             ("w6", "€", 28), ("w7", "Perché", 9)]
    for name, text, size in cases:
        want = expected_width(text, size, adv)
        check(f"gfx_text_width {name} exact ({want})",
              fields.get(name) == str(want),
              f"got {fields.get(name)}")
    check("clipboard headless get",
          fields.get("clip_get") == "clipboard_unavailable")
    check("clipboard headless set",
          fields.get("clip_set") == "clipboard_unavailable")
    check("clipboard bad op", fields.get("clip_op") == "invalid_op")
    check("clipboard bad handle",
          fields.get("clip_handle") == "invalid_handle")
    check("clipboard too large",
          fields.get("clip_big", "").startswith("clipboard_too_large"))
    # PNG pixels: rrect corner is background, center filled, AA
    # edge intermediate; ptext ink width matches gfx_text_width.
    w, h, px = decode_png(tmp / "frame.png")
    check("png size", (w, h) == (640, 300))
    check("rrect corner cut (bg)", px[20][20] == (24, 26, 34),
          str(px[20][20]))
    check("rrect center filled", px[90][170] == (52, 84, 140),
          str(px[90][170]))
    edge = [px[y][x] for y in range(20, 40) for x in range(20, 45)]
    check("rrect AA edge pixels exist",
          any(p not in ((24, 26, 34), (52, 84, 140)) for p in edge))
    check("rrect radius 0 exact rect corner",
          px[120][20] == (200, 60, 60), str(px[120][20]))
    ink = [x for y in range(175, 205) for x in range(640)
           if px[y][x] != (24, 26, 34)]
    want = expected_width("città, caffè — «già»… 1234567890", 14, adv)
    ink_w = max(ink) - min(ink) + 1
    check(f"ptext ink width ~ gfx_text_width ({ink_w} vs {want})",
          abs(ink_w - want) <= 4 and min(ink) >= 38)
    # Capability: clipboard without `graphics` is a compile error.
    src = tmp / "gfx_nocap.n3"
    src.write_text(
        'fn main() -> int { let r: map = '
        'try_gfx_clipboard(1, "get", ""); return 0; }\n')
    proc = subprocess.run([str(runner.NOD3C), "--check", str(src)],
                          capture_output=True, text=True,
                          env=runner.ENV)
    check("clipboard requires graphics capability",
          proc.returncode != 0 and "graphics" in proc.stderr,
          proc.stderr)
    # GCC + Clang -Werror, identical hash.
    hashes = {}
    for cc in ("gcc", "clang"):
        if not shutil.which(cc):
            skip(f"{cc} compile", "compiler absent")
            continue
        prog = build(tmp, f"gfx_headless_{cc}", HEADLESS, cc_name=cc)
        proc = subprocess.run([str(prog)], capture_output=True,
                              text=True, cwd=tmp, timeout=60)
        m = re.search(r"hash ([0-9a-f]+)", proc.stdout)
        hashes[cc] = m.group(1) if m else None
        check(f"{cc} -Werror build runs", proc.returncode == 0,
              proc.stderr)
    if len(hashes) == 2:
        check("gcc/clang identical frame hash",
              hashes["gcc"] == hashes["clang"] and hashes["gcc"],
              str(hashes))


def generator_layer() -> None:
    try:
        import PIL  # noqa: F401
        import numpy  # noqa: F401
    except ImportError:
        skip("font generator check", "Pillow/numpy absent")
        return
    font = pathlib.Path(
        "/usr/share/fonts/truetype/liberation/"
        "LiberationSans-Regular.ttf")
    if not font.exists() and not os.environ.get("NOD3_GFX_FONT"):
        skip("font generator check", "Liberation Sans absent")
        return
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "gen_gfx_font.py"),
         "--check"], capture_output=True, text=True)
    check("font header current (gen --check)",
          proc.returncode == 0, proc.stderr)
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "gen_gfx_font.py"),
         "--emit-nod3"], capture_output=True, text=True)
    graphics = (ROOT / "std" / "graphics.n3").read_text(
        encoding="utf-8")
    check("graphics.n3 advance table in sync",
          proc.returncode == 0 and proc.stdout in graphics)


# ---- real X11 under Xvfb -------------------------------------------

class X11Client:
    """Minimal independent X client over ctypes libX11."""

    _threads_ready = False

    def __init__(self, display_name: bytes):
        self.lib = ctypes.CDLL("libX11.so.6")
        if not X11Client._threads_ready:
            # Two connections on two threads (client + clipboard
            # server) need Xlib thread support initialized first.
            self.lib.XInitThreads()
            X11Client._threads_ready = True
        lib = self.lib
        lib.XOpenDisplay.restype = ctypes.c_void_p
        lib.XDefaultRootWindow.restype = ctypes.c_ulong
        lib.XCreateSimpleWindow.restype = ctypes.c_ulong
        lib.XInternAtom.restype = ctypes.c_ulong
        lib.XKeysymToKeycode.restype = ctypes.c_ubyte
        self.d = lib.XOpenDisplay(display_name)
        assert self.d, "XOpenDisplay failed"
        self.root = lib.XDefaultRootWindow(self.d)
        self.win = lib.XCreateSimpleWindow(
            self.d, self.root, 0, 0, 10, 10, 0, 0, 0)
        self.clipboard = lib.XInternAtom(self.d, b"CLIPBOARD", 0)
        self.utf8 = lib.XInternAtom(self.d, b"UTF8_STRING", 0)
        self.targets = lib.XInternAtom(self.d, b"TARGETS", 0)
        self.prop = lib.XInternAtom(self.d, b"GFX_TEST_PROP", 0)
        lib.XFlush(self.d)

    def serve_pending(self, text: str) -> None:
        """Serve SelectionRequests for owned CLIPBOARD (non-blocking;
        called from the main thread -- XOpenDisplay on a worker
        thread segfaults in this environment even with
        XInitThreads, so the test stays single-threaded for X)."""
        lib = self.lib
        ev = ctypes.create_string_buffer(192)
        while lib.XPending(self.d) > 0:
            lib.XNextEvent(self.d, ev)
            etype = struct.unpack_from("i", ev.raw, 0)[0]
            if etype != 30:  # SelectionRequest
                continue
            requestor = struct.unpack_from("Q", ev.raw, 40)[0]
            selection = struct.unpack_from("Q", ev.raw, 48)[0]
            target = struct.unpack_from("Q", ev.raw, 56)[0]
            prop = struct.unpack_from("Q", ev.raw, 64)[0]
            when = struct.unpack_from("Q", ev.raw, 72)[0]
            answer = 0
            if target == self.utf8 and prop:
                data = text.encode("utf-8")
                lib.XChangeProperty(self.d, requestor, prop,
                                    self.utf8, 8, 0, data, len(data))
                answer = prop
            reply = bytearray(192)
            struct.pack_into("i", reply, 0, 31)
            struct.pack_into("Q", reply, 32, requestor)
            struct.pack_into("Q", reply, 40, selection)
            struct.pack_into("Q", reply, 48, target)
            struct.pack_into("Q", reply, 56, answer)
            struct.pack_into("Q", reply, 64, when)
            buf = ctypes.create_string_buffer(bytes(reply), 192)
            lib.XSendEvent(self.d, requestor, 0, 0, buf)
            lib.XFlush(self.d)


    def convert_and_read(self, timeout=5.0):
        lib = self.lib
        lib.XConvertSelection(self.d, self.clipboard, self.utf8,
                              self.prop, self.win, 0)
        lib.XFlush(self.d)
        deadline = time.time() + timeout
        ev = ctypes.create_string_buffer(192)
        while time.time() < deadline:
            if lib.XPending(self.d) > 0:
                lib.XNextEvent(self.d, ev)
                etype = struct.unpack_from("i", ev.raw, 0)[0]
                if etype == 31:  # SelectionNotify
                    prop = struct.unpack_from("Q", ev.raw, 56)[0]
                    if prop == 0:
                        return None
                    return self.read_property()
            time.sleep(0.01)
        return None

    def read_property(self):
        lib = self.lib
        actual_type = ctypes.c_ulong()
        actual_format = ctypes.c_int()
        nitems = ctypes.c_ulong()
        bytes_after = ctypes.c_ulong()
        data = ctypes.POINTER(ctypes.c_ubyte)()
        status = lib.XGetWindowProperty(
            self.d, self.win, self.prop, 0, 65536, 1, 0,
            ctypes.byref(actual_type), ctypes.byref(actual_format),
            ctypes.byref(nitems), ctypes.byref(bytes_after),
            ctypes.byref(data))
        if status != 0 or not data:
            return None
        raw = ctypes.string_at(data, nitems.value)
        lib.XFree(data)
        return raw.decode("utf-8", "replace")

    def send_event(self, target, etype, x, y, state, code, mask):
        ev = bytearray(192)
        struct.pack_into("i", ev, 0, etype)
        struct.pack_into("Q", ev, 32, target)
        struct.pack_into("Q", ev, 40, self.root)
        struct.pack_into("i", ev, 64, x)
        struct.pack_into("i", ev, 68, y)
        struct.pack_into("i", ev, 72, x)
        struct.pack_into("i", ev, 76, y)
        struct.pack_into("I", ev, 80, state)
        struct.pack_into("I", ev, 84, code)
        buf = ctypes.create_string_buffer(bytes(ev), 192)
        self.lib.XSendEvent(self.d, target, 0, mask, buf)
        self.lib.XFlush(self.d)

    def keycode(self, ch: str) -> int:
        return self.lib.XKeysymToKeycode(self.d, ord(ch))


def x11_layer(tmp: pathlib.Path) -> None:
    if not shutil.which("Xvfb"):
        skip("x11 window/clipboard/events", "Xvfb absent")
        return
    try:
        ctypes.CDLL("libX11.so.6")
    except OSError as exc:
        skip("x11 window/clipboard/events", f"libX11 absent: {exc}")
        return
    display = ":97"
    xvfb = subprocess.Popen(
        ["Xvfb", display, "-screen", "0", "1024x768x24"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    proc = None
    try:
        for _ in range(100):
            if pathlib.Path(f"/tmp/.X11-unix/X{display[1:]}").exists():
                break
            time.sleep(0.05)
        program = build(tmp, "gfx_window", WINDOW)
        env = dict(os.environ, DISPLAY=display)
        env.pop("NOD3_GFX_HEADLESS", None)
        # Line-buffered stdout: the test must see READY while the
        # window program is still presenting.
        argv = [str(program)]
        if shutil.which("stdbuf"):
            argv = ["stdbuf", "-oL", str(program)]
        proc = subprocess.Popen(argv, cwd=tmp, env=env,
                                stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True)
        lines: list[str] = []
        lock = threading.Lock()

        def reader():
            assert proc.stdout
            for line in proc.stdout:
                with lock:
                    lines.append(line.rstrip("\n"))

        thread = threading.Thread(target=reader, daemon=True)
        thread.start()

        def wait_for(pred, timeout=20.0):
            deadline = time.time() + timeout
            while time.time() < deadline:
                with lock:
                    snapshot = list(lines)
                if pred(snapshot):
                    return snapshot
                if proc.poll() is not None:
                    break
                time.sleep(0.02)
            with lock:
                return list(lines)

        lines = wait_for(lambda ls: any(l == "READY" for l in ls))
        print("\n".join(lines))
        check("x11 backend", any(l == "backend x11" for l in lines))
        check("x11 clipboard set ok",
              any(l.startswith("clip_set true") for l in lines))
        check("x11 clipboard self get",
              any(l == "clip_self true Ciao € àè — NOD3"
                  for l in lines), str(lines))
        handle = None
        for line in lines:
            if line.startswith("native_handle "):
                handle = int(float(line.split()[1]))
        check("x11 native handle", bool(handle))
        if not handle:
            return
        client = X11Client(display.encode())
        served = client.convert_and_read()
        check("x11 selection served to independent client",
              served == "Ciao € àè — NOD3", repr(served))
        # Synthetic events: wheel down+shift, wheel up, ctrl+c,
        # shift+a, mouse press+ctrl, motion.
        client.send_event(handle, 4, 50, 60, 1, 5, 4)   # btn5 shift
        client.send_event(handle, 4, 50, 60, 0, 4, 4)   # btn4
        client.send_event(handle, 2, 0, 0, 4,
                          client.keycode("c"), 1)        # ctrl+c
        client.send_event(handle, 3, 0, 0, 4,
                          client.keycode("c"), 2)
        client.send_event(handle, 2, 0, 0, 1,
                          client.keycode("a"), 1)        # shift+a
        client.send_event(handle, 4, 30, 40, 4, 1, 4)   # mouse+ctrl
        client.send_event(handle, 6, 31, 41, 0, 0, 64)  # motion
        lines = wait_for(
            lambda ls: sum(l.startswith("EVENT") for l in ls) >= 6)
        events = [l for l in lines if l.startswith("EVENT")]
        print("\n".join(events))
        check("wheel down delta +1 shift",
              any(l.startswith("EVENT wheel 1 50 60 true false")
                  for l in events), str(events))
        check("wheel up delta -1",
              any(l.startswith("EVENT wheel -1 50 60 false false")
                  for l in events), str(events))
        check("ctrl+c key with ctrl",
              any(l.startswith("EVENT key c true false true")
                  for l in events), str(events))
        check("shift+A key with shift",
              any(l.startswith("EVENT key A true true false")
                  for l in events), str(events))
        check("mouse press with ctrl",
              any(l.startswith("EVENT mouse 1 true 30 40 false true")
                  for l in events), str(events))
        check("mouse motion button 0",
              any(l.startswith("EVENT mouse 0 false 31 41")
                  for l in events), str(events))
        # External owner: program must read the new clipboard.
        # Served from this thread while waiting (see serve_pending).
        owner = X11Client(display.encode())
        owner.lib.XSetSelectionOwner(owner.d, owner.clipboard,
                                     owner.win, 0)
        owner.lib.XFlush(owner.d)
        deadline = time.time() + 20
        snapshot: list[str] = []
        while time.time() < deadline:
            owner.serve_pending("esterno à€")
            with lock:
                snapshot = list(lines)
            if any(l == "CLIP true esterno à€" for l in snapshot):
                break
            time.sleep(0.01)
        lines = snapshot
        check("x11 clipboard external owner read",
              any(l == "CLIP true esterno à€" for l in lines),
              str(lines[-8:]))
        lines = wait_for(lambda ls: any(l == "DONE" for l in ls),
                         timeout=15)
        check("x11 program completes",
              any(l == "DONE" for l in lines))
    finally:
        if proc and proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
        xvfb.terminate()
        try:
            xvfb.wait(timeout=5)
        except subprocess.TimeoutExpired:
            xvfb.kill()


def main() -> int:
    runner.ensure_compiler()
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        headless_layer(tmp)
        generator_layer()
        x11_layer(tmp)
    print(f"\n{CHECKS} checks, {len(FAILURES)} failures, "
          f"{len(SKIPS)} skips")
    if FAILURES:
        print("FAIL:", ", ".join(FAILURES))
        return 1
    print("[PASS] gfx ptext/rrect/wheel/clipboard")
    return 0


if __name__ == "__main__":
    sys.exit(main())
