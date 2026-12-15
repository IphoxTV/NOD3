#!/usr/bin/env python3
"""Targeted gate: first contact (try60) + repository media.

    python3 tests/first_contact_integration.py [--quick]

Covers the Blocco A 2026-12-14 surface:
- committed screenshots are recompressed (not stored PNGs) and
  decode to the documented dimensions; `tools/optimize_png.py
  --check` agrees, and its recompression is pixel-identical on
  a synthetic stored PNG;
- committed GIFs have the documented frame counts/delays, and
  the median-cut quantiser is exact under the palette limit,
  bounded-error over it, and deterministic;
- try60 --help / usage errors / missing-compiler preflight exit
  codes and messages; unless --quick, a warm headless try60 run
  with a generous budget PASSes and prints the next-steps footer
  (compiles the Ledger --no-cache, so allow ~a minute on a
  throttled VM; the 60 s clean-copy claim is not asserted here).
"""
from __future__ import annotations

import os
import pathlib
import struct
import subprocess
import sys
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import make_ledger_gif  # noqa: E402
import optimize_png  # noqa: E402

FAILURES: list[str] = []
CHECKS = 0


def check(name: str, ok: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    print(f"  {'ok  ' if ok else 'FAIL'} {name}"
          + (f" {detail}" if detail and not ok else ""))
    if not ok:
        FAILURES.append(name)


def png_size(data: bytes):
    assert data[:8] == b"\x89PNG\r\n\x1a\n" and data[12:16] == b"IHDR"
    return struct.unpack(">II", data[16:24])


def gif_frames(data: bytes):
    """(frame_count, delays_cs) parsed from GIF89a blocks."""
    assert data[:6] == b"GIF89a"
    pos = 13
    packed = data[10]
    if packed & 0x80:
        pos += 3 * (2 ** ((packed & 0x07) + 1))
    frames, delays = 0, []
    while pos < len(data):
        marker = data[pos]
        if marker == 0x3B:
            break
        if marker == 0x21:  # extension
            label = data[pos + 1]
            if label == 0xF9:
                delays.append(struct.unpack(
                    "<H", data[pos + 4:pos + 6])[0])
                pos += 8
            else:
                pos += 2
                while data[pos]:
                    pos += 1 + data[pos]
                pos += 1
        elif marker == 0x2C:  # image descriptor
            frames += 1
            ipacked = data[pos + 9]
            pos += 10
            if ipacked & 0x80:
                pos += 3 * (2 ** ((ipacked & 0x07) + 1))
            pos += 1  # LZW minimum code size
            while data[pos]:
                pos += 1 + data[pos]
            pos += 1
        else:
            raise AssertionError(f"bad GIF marker {marker:#x} at {pos}")
    return frames, delays


def synthetic_stored_png() -> bytes:
    width, height = 64, 32
    row = b"".join(bytes((x * 4 % 256, 128, 255 - x * 4 % 256))
                   for x in range(width))
    raw = b"".join(b"\x00" + row for _ in range(height))
    def chunk(kind, payload):
        return (struct.pack(">I", len(payload)) + kind + payload
                + struct.pack(">I", zlib.crc32(kind + payload)
                              & 0xFFFFFFFF))
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr)
            + chunk(b"IDAT", zlib.compress(raw, 0))
            + chunk(b"IEND", b""))


def main() -> int:
    quick = "--quick" in sys.argv[1:]

    # --- committed screenshots: dimensions + not stored --------
    expected_png = {
        "examples/app/ledger.png": (960, 600),
        "examples/app/studio_00.png": (1440, 864),
        "examples/app/studio_01.png": (1440, 864),
        "examples/app/studio_02.png": (1800, 1080),
        "examples/app/island.png": (960, 600),
    }
    for rel, size in expected_png.items():
        data = (ROOT / rel).read_bytes()
        check(f"{rel} is {size[0]}x{size[1]}",
              png_size(data) == size, str(png_size(data)))
        check(f"{rel} recompressed (<200 KB, was MBs stored)",
              len(data) < 200_000, f"{len(data)} bytes")
    proc = subprocess.run(
        [sys.executable, "tools/optimize_png.py", "--check",
         *expected_png], cwd=ROOT, capture_output=True, text=True)
    check("optimize_png --check: committed PNGs compact",
          proc.returncode == 0, proc.stdout + proc.stderr)

    # --- optimizer: lossless on a synthetic stored PNG ---------
    stored = synthetic_stored_png()
    smaller = optimize_png.recompress(stored)
    check("optimizer shrinks stored PNG", len(smaller) < len(stored),
          f"{len(stored)} -> {len(smaller)}")
    check("optimizer scanlines identical",
          optimize_png.scanlines(smaller)
          == optimize_png.scanlines(stored))
    check("optimizer idempotent size",
          len(optimize_png.recompress(smaller)) == len(smaller))

    # --- committed GIFs -----------------------------------------
    ledger = (ROOT / "examples/app/ledger.gif").read_bytes()
    frames, delays = gif_frames(ledger)
    check("ledger.gif 10 frames", frames == 10, str(frames))
    check("ledger.gif delays sum 9800 ms",
          sum(delays) * 10 == 9800, str(delays))
    island = (ROOT / "examples/app/island.gif").read_bytes()
    frames, delays = gif_frames(island)
    check("island.gif 12 frames", frames == 12, str(frames))
    check("island.gif delays sum 2640 ms",
          sum(delays) * 10 == 2640, str(delays))

    # --- median-cut quantiser -----------------------------------
    flat = bytes((10, 20, 30)) * 100 + bytes((200, 0, 0)) * 50
    out, mean_err, max_err = make_ledger_gif.quantize_median_cut(flat)
    check("quantiser exact under palette limit",
          out == flat and mean_err == 0 and max_err == 0)
    busy = b"".join(bytes((i % 256, (i * 7) % 256, (i * 13) % 256))
                    for i in range(5000))
    out1, mean_err, max_err = make_ledger_gif.quantize_median_cut(busy)
    out2, _, _ = make_ledger_gif.quantize_median_cut(busy)
    colours = len({out1[i:i + 3] for i in range(0, len(out1), 3)})
    check("quantiser <=255 colours over limit", colours <= 255,
          str(colours))
    check("quantiser deterministic", out1 == out2)
    check("quantiser bounded error", 0 < mean_err < 20 and max_err < 128,
          f"mean {mean_err:.2f} max {max_err}")

    # --- try60 surface ------------------------------------------
    proc = subprocess.run([sys.executable, "tools/try60.py", "--help"],
                          cwd=ROOT, capture_output=True, text=True)
    check("try60 --help exit 0, names phases + next steps",
          proc.returncode == 0 and "preflight" in proc.stdout
          and "next steps" in proc.stdout)
    proc = subprocess.run([sys.executable, "tools/try60.py", "--bogus"],
                          cwd=ROOT, capture_output=True, text=True)
    check("try60 unknown arg exit 2",
          proc.returncode == 2 and "unknown argument" in proc.stderr)
    proc = subprocess.run(
        [sys.executable, "tools/try60.py", "--budget", "abc"],
        cwd=ROOT, capture_output=True, text=True)
    check("try60 bad budget exit 2", proc.returncode == 2)
    env = dict(os.environ, CC="/nonexistent-cc-blocco-a")
    proc = subprocess.run(
        [sys.executable, "tools/try60.py", "--headless"],
        cwd=ROOT, capture_output=True, text=True, env=env)
    check("try60 missing CC preflight exit 2, named",
          proc.returncode == 2 and "not found in PATH" in proc.stderr,
          proc.stdout + proc.stderr)

    if quick:
        print("  skip try60 warm headless run (--quick)")
    else:
        proc = subprocess.run(
            [sys.executable, "tools/try60.py", "--headless",
             "--budget", "600"],
            cwd=ROOT, capture_output=True, text=True, timeout=900)
        check("try60 warm headless PASS (generous budget)",
              proc.returncode == 0 and "PASS" in proc.stdout,
              proc.stdout[-2000:] + proc.stderr[-2000:])
        check("try60 next-steps footer",
              "next steps:" in proc.stdout
              and "INSTALL.md" in proc.stdout
              and "examples/public/README.md" in proc.stdout)
        check("try60 verified ledger rows/total",
              "rows=24" in proc.stdout
              and "total_cents=96550" in proc.stdout)

    print(f"{CHECKS - len(FAILURES)}/{CHECKS} checks passed")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())
