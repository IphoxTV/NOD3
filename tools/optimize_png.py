#!/usr/bin/env python3
"""Losslessly recompress PNG screenshots for the repository.

    python3 tools/optimize_png.py examples/app/ledger.png [...]
    python3 tools/optimize_png.py --check examples/app/ledger.png

The NOD3 graphics pack writes stored (uncompressed) DEFLATE PNGs --
a declared limit (docs/COVERAGE.md) -- so a 960x600 frame is 1.7 MB and
a Studio frame 3.7-5.8 MB even though the pixels are mostly flat
colour. The copies kept in the repository are recompressed with
this tool: the IDAT payload is decompressed and re-deflated at
zlib level 9, every other chunk is preserved byte for byte, and
the result is written only if it is smaller AND its decompressed
scanlines are identical to the original's. Pixels, dimensions and
the app's frame hash do not change; only the file bytes do, so a
freshly regenerated screenshot (stored, larger) and the committed
copy (recompressed, smaller) show exactly the same frame.

Standard library only, no packages, no network. `--check` reports
without writing and exits 1 if any file would shrink by more than
10% (i.e. is still a stored PNG that was never recompressed).
"""
from __future__ import annotations

import argparse
import pathlib
import struct
import sys
import zlib

PNG_MAGIC = b"\x89PNG\r\n\x1a\n"


def _chunks(data: bytes):
    """Yield (kind, payload) for each PNG chunk, CRC verified."""
    if data[:8] != PNG_MAGIC:
        raise ValueError("not a PNG (bad magic)")
    pos = 8
    while pos + 8 <= len(data):
        (length,) = struct.unpack(">I", data[pos:pos + 4])
        kind = data[pos + 4:pos + 8]
        payload = data[pos + 8:pos + 8 + length]
        if len(payload) != length or pos + 12 + length > len(data):
            raise ValueError(f"truncated {kind!r} chunk")
        (crc,) = struct.unpack(
            ">I", data[pos + 8 + length:pos + 12 + length])
        if zlib.crc32(kind + payload) & 0xFFFFFFFF != crc:
            raise ValueError(f"CRC mismatch in {kind!r} chunk")
        yield kind, payload
        pos += 12 + length
        if kind == b"IEND":
            return
    raise ValueError("no IEND chunk")


def _chunk(kind: bytes, payload: bytes) -> bytes:
    return (struct.pack(">I", len(payload)) + kind + payload
            + struct.pack(">I",
                          zlib.crc32(kind + payload) & 0xFFFFFFFF))


def recompress(data: bytes) -> bytes:
    """Return the same PNG with its IDAT re-deflated at level 9.

    Raises ValueError on a malformed PNG. The decompressed IDAT
    (filter byte + scanline per row) is preserved exactly, which
    is what makes this lossless by construction; callers verify
    it again before writing.
    """
    out = bytearray(PNG_MAGIC)
    idat = bytearray()
    idat_written = False
    for kind, payload in _chunks(data):
        if kind == b"IDAT":
            idat += payload
            continue
        if idat and not idat_written:
            raw = zlib.decompress(bytes(idat))
            out += _chunk(b"IDAT", zlib.compress(raw, 9))
            idat_written = True
        out += _chunk(kind, payload)
    if not idat:
        raise ValueError("no IDAT chunk")
    if not idat_written:  # IDAT was the last chunk before EOF
        raw = zlib.decompress(bytes(idat))
        out += _chunk(b"IDAT", zlib.compress(raw, 9))
        out += _chunk(b"IEND", b"")
    return bytes(out)


def scanlines(data: bytes) -> bytes:
    """Decompressed IDAT payload: the exact pixel rows + filters."""
    idat = b"".join(payload for kind, payload in _chunks(data)
                    if kind == b"IDAT")
    return zlib.decompress(idat)


def optimize(path: pathlib.Path, check_only: bool) -> bool:
    """Recompress one file in place. Returns True if it is (or,
    with check_only, would be) at most 90% of its current size
    after recompression -- i.e. False means 'still stored'."""
    data = path.read_bytes()
    try:
        smaller = recompress(data)
    except (ValueError, zlib.error) as exc:
        print(f"optimize_png: {path}: {exc}", file=sys.stderr)
        raise SystemExit(2)
    if scanlines(smaller) != scanlines(data):
        print(f"optimize_png: {path}: scanlines changed, refusing",
              file=sys.stderr)
        raise SystemExit(2)
    ratio = len(smaller) / len(data) if data else 1.0
    if check_only:
        state = "stored (needs recompression)" if ratio <= 0.9 \
            else "already compact"
        print(f"{path}: {len(data)} -> {len(smaller)} bytes "
              f"({ratio:.1%}) {state}")
        return ratio > 0.9
    if len(smaller) < len(data):
        path.write_bytes(smaller)
        print(f"{path}: {len(data)} -> {len(smaller)} bytes "
              f"({ratio:.1%}), pixels identical")
    else:
        print(f"{path}: {len(data)} bytes, already compact, kept")
    return True


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(
        description="Losslessly recompress PNG screenshots "
                    "(stored IDAT -> zlib level 9, pixels identical).")
    parser.add_argument("--check", action="store_true",
                        help="report only; exit 1 if any file is "
                             "still a stored PNG (>10% shrinkable)")
    parser.add_argument("files", nargs="+", type=pathlib.Path,
                        help="PNG files to recompress in place")
    args = parser.parse_args(argv)
    ok = True
    for path in args.files:
        if not path.is_file():
            print(f"optimize_png: {path}: no such file",
                  file=sys.stderr)
            return 2
        ok = optimize(path, args.check) and ok
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
