#!/usr/bin/env python3
"""Regenerate examples/app/ledger.gif from real Ledger frames.

    python3 tools/make_ledger_gif.py [--out PATH]

The frames are not drawn here: this script runs the actual app
(examples/app/ledger.n3) in its `frames` mode on a fresh seed
database, which drives the same scripted events as headless mode
one step at a time -- opening frame, EXPENSES tab click, FOOD row
selection, chart-income toggle, budget slider, amount field focus,
typing -12.50, submit -- and saves one real 960x600 rendered PNG
per step. This script then assembles those PNGs into an animated
GIF89a (looping, per-frame delays, frame differencing with a
transparent index for unchanged pixels, per-frame palettes, text
at native resolution, nothing rescaled). Frames with at most 255
colours are stored exactly; the current Ledger frame has ~1,000
(anti-aliased text and gradients), so it is median-cut quantised
to 255 colours first -- deterministic, with the per-frame colour
error printed. The PNG screenshot stays exact; the GIF is the
preview. (Before 2026-12-14 the app was flat-coloured and this
script failed loudly once it stopped being so; quantisation is
the declared fix, not a silent quality drop.)

Python 3 standard library only, like the rest of the repository:
PNG decoding (zlib + unfiltering) and GIF LZW encoding are done
here, so regeneration needs no packages and no network. Output is
deterministic: same app source and seed database -> same frames ->
byte-identical GIF (no timestamps are embedded).

The intermediate database and frame PNGs live in
build_general/gif/ (generated area, safe to delete; the short
path keeps the app's own DB/PNG/WAV footer line untruncated); the
GIF itself is a build artefact excluded from source snapshots --
see examples/app/GIF.md.
"""
from __future__ import annotations

import argparse
import collections
import hashlib
import os
import pathlib
import re
import struct
import subprocess
import sys
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
APP_REL = "examples/app/ledger.n3"
WORK_REL = pathlib.Path("build_general") / "gif"
DEFAULT_OUT = ROOT / "examples" / "app" / "ledger.gif"

# One entry per frame the app's `frames` mode must produce, in
# order: (label, delay in milliseconds). The delays are chosen for
# reading: long holds on the opening frame and on the submitted
# result, short steps while typing.
FRAMES = [
    ("opening frame (ALL tab, seed data)", 1200),
    ("EXPENSES tab clicked", 1000),
    ("FOOD row selected", 800),
    ("CHART INCOME off (income bar leaves the chart)", 1000),
    ("budget slider set to 2100", 800),
    ("amount field focused", 700),
    ('typed "-"', 500),
    ('typed "-12"', 500),
    ('typed "-12.50"', 900),
    ("submitted: -12.50 FOOD row added, totals/chart updated", 2400),
]

# The end state the scripted sequence must reach from a fresh seed
# database; if the app or the seed changes, this fails loudly
# instead of silently publishing a stale animation.
EXPECTED_SUMMARY = {
    "backend": "headless",
    "rows": 24,
    "total_cents": 96550,
    "added": 1,
    "added_cents": -1250,
    "tab": 1,
    "budget": 2100,
    "frames": len(FRAMES),
}
EXPECTED_SIZE = (960, 600)


def fail(message: str) -> "SystemExit":
    return SystemExit(f"make_ledger_gif: {message}")


# ------------------------------------------------------------------ app run

def run_app_frames() -> tuple[list[pathlib.Path], list[str], dict]:
    """Run ledger.n3 in frames mode on a fresh DB; return frame
    PNG paths, their printed frame hashes, and the run summary."""
    work = ROOT / WORK_REL
    work.mkdir(parents=True, exist_ok=True)
    for stale in work.iterdir():
        if stale.is_file():
            stale.unlink()
    db_rel = WORK_REL / "ledger.db"
    prefix_rel = WORK_REL / "frame"
    env = dict(os.environ)
    for var in ("DISPLAY", "WAYLAND_DISPLAY"):
        env.pop(var, None)  # frames mode must need no display
    proc = subprocess.run(
        [sys.executable, "tools/nod3.py", "run", APP_REL, "frames",
         str(db_rel), str(prefix_rel)],
        cwd=ROOT, env=env, text=True, capture_output=True, timeout=300)
    sys.stdout.write(proc.stdout)
    if proc.returncode != 0:
        sys.stderr.write(proc.stderr)
        raise fail(f"ledger frames run exited {proc.returncode}")

    frame_lines = re.findall(r"^frame (\d+) (\S+) ([0-9a-f]+)$",
                             proc.stdout, flags=re.MULTILINE)
    if len(frame_lines) != len(FRAMES):
        raise fail(f"app printed {len(frame_lines)} frame lines, "
                   f"expected {len(FRAMES)}:\n{proc.stdout}")
    paths, hashes = [], []
    for index, (printed_index, printed_path, frame_hash) in \
            enumerate(frame_lines):
        if int(printed_index) != index:
            raise fail(f"frame order broken at {printed_index}")
        path = ROOT / printed_path
        if not path.is_file():
            raise fail(f"frame PNG missing: {printed_path}")
        paths.append(path)
        hashes.append(frame_hash)
    if len(set(hashes)) != len(hashes):
        raise fail(f"frame hashes not all distinct: {hashes} "
                   "(a scripted step changed nothing on screen)")

    summary = {}
    for key in EXPECTED_SUMMARY:
        hits = re.findall(rf"^{key} (\S+)$", proc.stdout,
                          flags=re.MULTILINE)
        if not hits:
            raise fail(f"summary line '{key}' missing:\n{proc.stdout}")
        raw = hits[-1]
        summary[key] = raw if key == "backend" else int(raw)
    for key, expected in EXPECTED_SUMMARY.items():
        if summary[key] != expected:
            raise fail(f"summary {key}={summary[key]}, expected "
                       f"{expected} (app/seed changed? update "
                       "EXPECTED_SUMMARY and GIF.md together)")
    return paths, hashes, summary


# ---------------------------------------------------------------- PNG decode

def read_png_rgb(path: pathlib.Path) -> tuple[int, int, bytes]:
    """Decode an 8-bit RGB/RGBA non-interlaced PNG to packed RGB."""
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise fail(f"{path}: not a PNG")
    width = height = bit_depth = color_type = interlace = None
    idat = bytearray()
    pos = 8
    while pos < len(data):
        (length,) = struct.unpack(">I", data[pos:pos + 4])
        kind = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            (width, height, bit_depth, color_type, _comp, _filt,
             interlace) = struct.unpack(">IIBBBBB", chunk)
        elif kind == b"IDAT":
            idat += chunk
        elif kind == b"IEND":
            break
        pos += 12 + length
    if (bit_depth, interlace) != (8, 0) or color_type not in (2, 6):
        raise fail(f"{path}: unsupported PNG (bit_depth={bit_depth}, "
                   f"color_type={color_type}, interlace={interlace})")
    channels = 3 if color_type == 2 else 4
    raw = zlib.decompress(bytes(idat))
    stride = width * channels
    if len(raw) != height * (stride + 1):
        raise fail(f"{path}: decompressed {len(raw)} bytes, expected "
                   f"{height * (stride + 1)}")
    out = bytearray(height * stride)
    prev = bytearray(stride)
    for y in range(height):
        row_start = y * (stride + 1)
        filter_type = raw[row_start]
        row = bytearray(raw[row_start + 1:row_start + 1 + stride])
        if filter_type == 0:
            pass
        elif filter_type == 1:  # Sub
            for i in range(channels, stride):
                row[i] = (row[i] + row[i - channels]) & 0xFF
        elif filter_type == 2:  # Up
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif filter_type == 3:  # Average
            for i in range(stride):
                left = row[i - channels] if i >= channels else 0
                row[i] = (row[i] + (left + prev[i]) // 2) & 0xFF
        elif filter_type == 4:  # Paeth
            for i in range(stride):
                a = row[i - channels] if i >= channels else 0
                b = prev[i]
                c = prev[i - channels] if i >= channels else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                predictor = a if (pa <= pb and pa <= pc) else \
                    (b if pb <= pc else c)
                row[i] = (row[i] + predictor) & 0xFF
        else:
            raise fail(f"{path}: unknown PNG filter {filter_type}")
        out[y * stride:(y + 1) * stride] = row
        prev = row
    if channels == 4:  # drop alpha; the app renders opaque frames
        rgb = bytearray(width * height * 3)
        rgb[0::3] = out[0::4]
        rgb[1::3] = out[1::4]
        rgb[2::3] = out[2::4]
        out = rgb
    return width, height, bytes(out)


# ---------------------------------------------------------------- GIF encode

def _lzw_encode(indices: bytes, min_code_size: int) -> bytes:
    """GIF LZW: variable-width codes packed LSB-first, in
    255-byte sub-blocks, terminated by a zero-length block."""
    clear = 1 << min_code_size
    eoi = clear + 1
    code_size = min_code_size + 1
    next_code = eoi + 1
    table = {(i,): i for i in range(clear)}
    out = bytearray()
    bit_buffer = 0
    bit_count = 0

    def emit(code: int) -> None:
        nonlocal bit_buffer, bit_count
        bit_buffer |= code << bit_count
        bit_count += code_size
        while bit_count >= 8:
            out.append(bit_buffer & 0xFF)
            bit_buffer >>= 8
            bit_count -= 8

    emit(clear)
    prefix: tuple = ()
    for symbol in indices:
        candidate = prefix + (symbol,)
        if candidate in table:
            prefix = candidate
            continue
        emit(table[prefix])
        if next_code < 4096:
            table[candidate] = next_code
            next_code += 1
            if next_code - 1 >= (1 << code_size) and code_size < 12:
                code_size += 1
        else:
            emit(clear)
            table = {(i,): i for i in range(clear)}
            next_code = eoi + 1
            code_size = min_code_size + 1
        prefix = (symbol,)
    if prefix:
        emit(table[prefix])
    emit(eoi)
    if bit_count:
        out.append(bit_buffer & 0xFF)
    blocks = bytearray()
    for i in range(0, len(out), 255):
        chunk = out[i:i + 255]
        blocks.append(len(chunk))
        blocks += chunk
    blocks.append(0)
    return bytes(blocks)


def _palette_size(count: int) -> int:
    size = 2
    while size < count:
        size <<= 1
    return size


def quantize_median_cut(rgb: bytes, max_colours: int = 255):
    """Median-cut quantise packed RGB to at most max_colours.

    Returns (quantised_rgb, mean_abs_error, max_abs_error) with
    errors per channel in 0-255 units, weighted by pixel count.
    Deterministic: boxes split on the channel with the widest
    range (ties: larger pixel count, then first box), colours
    sort by (channel value, colour), each box maps to its
    count-weighted average. Already-small palettes pass through
    unchanged with zero error, so exact frames stay exact.
    """
    counts = collections.Counter(
        rgb[i:i + 3] for i in range(0, len(rgb), 3))
    if len(counts) <= max_colours:
        return rgb, 0.0, 0
    # A box is a list of (colour_bytes, count).
    boxes = [sorted(counts.items())]
    while len(boxes) < max_colours:
        best = None  # (range, pixels, box_index, channel)
        for idx, box in enumerate(boxes):
            if len(box) < 2:
                continue
            pixels = sum(n for _c, n in box)
            for channel in range(3):
                values = [c[channel] for c, _n in box]
                span = max(values) - min(values)
                key = (span, pixels, -idx)
                if best is None or key > best[0]:
                    best = (key, idx, channel)
        if best is None:
            break
        _key, idx, channel = best
        box = sorted(boxes.pop(idx),
                     key=lambda item: (item[0][channel], item[0]))
        total = sum(n for _c, n in box)
        acc = 0
        cut = len(box) - 1
        for i, (_c, n) in enumerate(box):
            acc += n
            if acc * 2 >= total:
                cut = max(1, min(i + 1, len(box) - 1))
                break
        boxes.append(box[:cut])
        boxes.append(box[cut:])
    mapping = {}
    for box in boxes:
        total = sum(n for _c, n in box)
        average = bytes(
            round(sum(c[ch] * n for c, n in box) / total)
            for ch in range(3))
        for colour, _n in box:
            mapping[colour] = average
    total_pixels = sum(counts.values())
    weighted = sum(
        n * sum(abs(colour[ch] - mapping[colour][ch])
                for ch in range(3))
        for colour, n in counts.items())
    mean_error = weighted / (total_pixels * 3)
    max_error = max(
        abs(colour[ch] - mapping[colour][ch])
        for colour in counts for ch in range(3))
    out = bytearray(len(rgb))
    for i in range(0, len(rgb), 3):
        out[i:i + 3] = mapping[rgb[i:i + 3]]
    return bytes(out), mean_error, max_error



def encode_gif(frames_rgb: list[bytes], width: int, height: int,
               delays_ms: list[int]) -> bytes:
    """Animated GIF89a, looping forever. Frame 0 is stored whole;
    later frames store only the bounding box of changed pixels,
    with unchanged pixels inside the box transparent (disposal:
    keep). Palettes are exact per frame (flat UI colours)."""
    gif = bytearray(b"GIF89a")
    gif += struct.pack("<HHBBB", width, height, 0x70, 0, 0)
    # NETSCAPE2.0 looping extension, loop count 0 = forever.
    gif += b"\x21\xff\x0bNETSCAPE2.0\x03\x01\x00\x00\x00"
    previous = None
    for frame_no, rgb in enumerate(frames_rgb):
        pixels = [rgb[i:i + 3] for i in range(0, len(rgb), 3)]
        if previous is None:
            left = top = 0
            box_w, box_h = width, height
            changed = [True] * (width * height)
        else:
            min_x, min_y, max_x, max_y = width, height, -1, -1
            changed = [False] * (width * height)
            for i, (now, before) in enumerate(zip(pixels, previous)):
                if now != before:
                    changed[i] = True
                    x, y = i % width, i // width
                    min_x = min(min_x, x)
                    max_x = max(max_x, x)
                    min_y = min(min_y, y)
                    max_y = max(max_y, y)
            if max_x < 0:
                raise fail(f"frame {frame_no} identical to previous")
            left, top = min_x, min_y
            box_w, box_h = max_x - min_x + 1, max_y - min_y + 1

        # Exact palette of the changed pixels, first-seen order;
        # one extra slot for transparency when diffing.
        palette: list[bytes] = []
        index_of: dict[bytes, int] = {}
        for i, pixel in enumerate(pixels):
            if changed[i] and pixel not in index_of:
                index_of[pixel] = len(palette)
                palette.append(pixel)
        transparent_index = None
        if previous is not None:
            if len(palette) >= 256:
                raise fail(f"frame {frame_no}: {len(palette)} changed "
                           "colours, no room for a transparent index")
            transparent_index = len(palette)
            palette.append(b"\x00\x00\x00")
        elif len(palette) > 256:
            raise fail(f"frame 0: {len(palette)} colours exceed the "
                       "GIF palette (app no longer flat-coloured?)")
        palette_size = _palette_size(len(palette))
        palette_bits = palette_size.bit_length() - 1

        indices = bytearray()
        for y in range(top, top + box_h):
            row = y * width
            for x in range(left, left + box_w):
                i = row + x
                indices.append(index_of[pixels[i]] if changed[i]
                               else transparent_index)

        delay_cs = max(2, round(delays_ms[frame_no] / 10))
        packed_gce = 0x04 | (1 if transparent_index is not None else 0)
        gif += b"\x21\xf9\x04" + bytes([packed_gce]) + \
            struct.pack("<H", delay_cs) + \
            bytes([transparent_index or 0]) + b"\x00"
        gif += b"\x2c" + struct.pack("<HHHH", left, top, box_w, box_h)
        gif += bytes([0x80 | (palette_bits - 1)])
        for colour in palette:
            gif += colour
        gif += b"\x00\x00\x00" * (palette_size - len(palette))
        min_code_size = max(2, palette_bits)
        gif += bytes([min_code_size])
        gif += _lzw_encode(bytes(indices), min_code_size)
        previous = pixels
    gif += b"\x3b"
    return bytes(gif)


# ---------------------------------------------------------------------- main

def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", type=pathlib.Path, default=DEFAULT_OUT,
                        help="GIF to write (default examples/app/ledger.gif)")
    args = parser.parse_args()

    paths, hashes, summary = run_app_frames()
    frames_rgb = []
    for (label, _delay), path in zip(FRAMES, paths):
        width, height, rgb = read_png_rgb(path)
        if (width, height) != EXPECTED_SIZE:
            raise fail(f"{path}: {width}x{height}, expected "
                       f"{EXPECTED_SIZE[0]}x{EXPECTED_SIZE[1]}")
        colours = len({rgb[i:i + 3] for i in range(0, len(rgb), 3)})
        rgb, mean_err, max_err = quantize_median_cut(rgb)
        frames_rgb.append(rgb)
        note = ("exact palette" if max_err == 0 else
                f"median-cut to <=255 colours, mean channel error "
                f"{mean_err:.2f}, max {max_err}")
        print(f"frame {len(frames_rgb) - 1:02d} {label}: "
              f"{width}x{height}, {colours} colours, {note}, "
              f"hash {hashes[len(frames_rgb) - 1]}")

    gif = encode_gif(frames_rgb, *EXPECTED_SIZE,
                     [delay for _label, delay in FRAMES])
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(gif)
    total_ms = sum(delay for _label, delay in FRAMES)
    print(f"gif {args.out} {EXPECTED_SIZE[0]}x{EXPECTED_SIZE[1]} "
          f"{len(FRAMES)} frames {total_ms} ms loop "
          f"{len(gif)} bytes sha256 {hashlib.sha256(gif).hexdigest()}")
    print(f"summary rows={summary['rows']} "
          f"total_cents={summary['total_cents']} "
          f"added={summary['added']} "
          f"added_cents={summary['added_cents']} "
          f"final_frame_hash={hashes[-1]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
