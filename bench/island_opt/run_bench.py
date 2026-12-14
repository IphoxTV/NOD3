#!/usr/bin/env python3
"""Differential bench / regression harness for the NOD3 Island demo.

Why this exists
---------------
An interleaved AB/BA before/after comparison is impossible on a single
working tree: once the optimization lands, the "before" code is gone.
So the protocol is sequential and frozen:

  1. BEFORE optimizing, record the baseline once:

         python3 bench/island_opt/run_bench.py --record-baseline

     This runs the headless frame once (screenshot -> before.png, the
     byte-exact reference copy) and the island `bench` mode N times
     (default 3), then writes baseline.json with every number, the
     PNG hash, the source fingerprint of the measured tree, the
     loadavg around each run, and the boundaries of the measurement.
     --record-baseline refuses to overwrite an existing baseline
     unless --force is given, so the "before" reference cannot be
     silently replaced by an "after" run.

  2. AFTER optimizing, re-measure with the identical protocol:

         python3 bench/island_opt/run_bench.py [--runs 3] [--label after]

     Same commands, same parse, same statistics (min / median / mean /
     max of the internal ms_per_frame). The run is checked against
     baseline.json: frames, triangles and spans_total must be
     unchanged, the headless PNG hash must match the recorded hash,
     and the screenshot is compared pixel by pixel against before.png
     (when present). Results land in results-<label>.json; the timing
     delta vs baseline min/median is reported, never hidden.

Boundaries (also written into baseline.json)
--------------------------------------------
* Timing is the program's own internal monotonic() measurement over
  60 orbit frames (warm-up frame excluded by island.n3 itself); it
  excludes process start-up and any compile/cache work in
  tools/nod3.py. Subprocess wall time is recorded separately.
* The headless run goes first, so the compile cache is warm before
  the timed bench runs.
* This machine is shared: loadavg is recorded before/after every run
  and the MINIMUM is the least-contaminated headline number; the
  median is reported alongside. A timing delta under very different
  load is not evidence of a speedup or a regression by itself.
* Invariants (frames / triangles / spans_total / PNG bytes+hash /
  pixels) are hard checks: any change means the rendered scene or
  the amount of raster work changed, and the timing comparison is
  no longer apples-to-apples until that is explained.
* Only files under bench/island_opt/ are written by this script
  (baseline.json, before.png, current.png, results-*.json). The
  island program itself may use its normal build cache.

Exit codes: 0 = invariants hold, 1 = invariant mismatch,
2 = usage / run / parse error.

Stdlib only (the PNG decoder below handles 8/16-bit gray, RGB,
palette, gray+alpha and RGBA, non-interlaced; Adam7 is reported as
unsupported instead of guessed).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import shutil
import statistics
import struct
import subprocess
import sys
import time
import zlib
from datetime import datetime, timezone
from pathlib import Path

HERE = Path(__file__).resolve().parent          # bench/island_opt/
ROOT = HERE.parents[1]                          # repo root
BASELINE = HERE / "baseline.json"
BEFORE_PNG = HERE / "before.png"
CURRENT_PNG = HERE / "current.png"

# Scene invariants known before this harness existed (task brief).
# When baseline.json is present its recorded values win, so a future
# intentional scene change only needs a fresh --record-baseline.
DEFAULT_INVARIANTS = {
    "frames": 60,
    "triangles": 3148,
    "spans_total": 487524,
    "canvas": [960, 600],
    "viewport": [576, 432],
}
PRIOR_KNOWN = {
    "ms_per_frame": 323.2,
    "frames": 60,
    "loadavg_1m": 5.07,
    "earlier_declared_ms_per_frame": 209,
    "spans_total": 487524,
    "triangles": 3148,
    "viewport": [576, 432],
    "source": "task brief (pre-harness measurement, shared machine)",
}
# Files whose content defines what was measured. Hashed into the
# baseline so an "after" run can prove exactly which tree changed.
FINGERPRINT_FILES = [
    "examples/app/island.n3",
    "std/scene3d.n3",
    "std/gfx3d.n3",
    "std/graphics.n3",
    "std/scene_backend.n3",
    "tools/nod3.py",
]

BENCH_RE = re.compile(
    r"bench frames (?P<frames>\d+) ms (?P<ms>\d+(?:\.\d+)?) "
    r"ms_per_frame (?P<ms_per_frame>\d+(?:\.\d+)?) "
    r"fps (?P<fps>\d+(?:\.\d+)?) "
    r"triangles (?P<triangles>\d+) spans_total (?P<spans_total>\d+)")
HEADLESS_RE = re.compile(
    r"island png (?P<png>\S+) bytes (?P<bytes>\d+) "
    r"triangles (?P<triangles>\d+) drawn (?P<drawn>\d+) "
    r"spans (?P<spans>\d+) nodes (?P<nodes>\d+) hash (?P<hash>\S+)")
BACKEND_RE = re.compile(r"^backend (?P<backend>\S+) (?P<reason>.*)$", re.M)


# ---------------------------------------------------------------- PNG
def decode_png(path: Path):
    """Return (width, height, channels, bytes) with rows unfiltered.

    16-bit samples are reduced to their high byte (enough for a
    difference check; the byte hash remains the exact check).
    Raises ValueError on anything unsupported instead of guessing.
    """
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")
    pos, idat, plte = 8, bytearray(), None
    width = height = bit_depth = color_type = interlace = None
    while pos + 8 <= len(data):
        (length,) = struct.unpack(">I", data[pos:pos + 4])
        ctype = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        if ctype == b"IHDR":
            (width, height, bit_depth, color_type, _comp, _filt,
             interlace) = struct.unpack(">IIBBBBB", chunk[:13])
        elif ctype == b"PLTE":
            plte = chunk
        elif ctype == b"IDAT":
            idat += chunk
        elif ctype == b"IEND":
            break
        pos += 12 + length
    if width is None:
        raise ValueError(f"{path}: missing IHDR")
    if interlace != 0:
        raise ValueError(f"{path}: Adam7 interlace unsupported")
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(color_type)
    if channels is None or bit_depth not in (8, 16):
        raise ValueError(
            f"{path}: unsupported color_type={color_type} "
            f"bit_depth={bit_depth}")
    raw = zlib.decompress(bytes(idat))
    bpp = channels * (bit_depth // 8)          # bytes per pixel
    stride = width * bpp
    if len(raw) < height * (stride + 1):
        raise ValueError(f"{path}: truncated IDAT")
    out = bytearray(height * stride)
    prev = bytearray(stride)
    p = 0
    for y in range(height):
        ftype = raw[p]
        line = bytearray(raw[p + 1:p + 1 + stride])
        p += stride + 1
        if ftype == 1:      # Sub
            for i in range(bpp, stride):
                line[i] = (line[i] + line[i - bpp]) & 0xFF
        elif ftype == 2:    # Up
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 0xFF
        elif ftype == 3:    # Average
            for i in range(stride):
                left = line[i - bpp] if i >= bpp else 0
                line[i] = (line[i] + ((left + prev[i]) >> 1)) & 0xFF
        elif ftype == 4:    # Paeth
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                pred = a if (pa <= pb and pa <= pc) else (
                    b if pb <= pc else c)
                line[i] = (line[i] + pred) & 0xFF
        elif ftype != 0:
            raise ValueError(f"{path}: bad filter {ftype}")
        out[y * stride:(y + 1) * stride] = line
        prev = line
    if bit_depth == 16:
        out = out[0::2]
    if color_type == 3:     # palette -> RGB
        if plte is None:
            raise ValueError(f"{path}: palette PNG without PLTE")
        rgb = bytearray(width * height * 3)
        for i, idx in enumerate(out):
            rgb[i * 3:i * 3 + 3] = plte[idx * 3:idx * 3 + 3]
        return width, height, 3, bytes(rgb)
    return width, height, channels, bytes(out)


def compare_pixels(before: Path, current: Path) -> dict:
    """Pixel-exact comparison of two screenshots (before vs current)."""
    bw, bh, bc, bp = decode_png(before)
    cw, ch, cc, cp = decode_png(current)
    result = {
        "before": str(before.relative_to(ROOT)),
        "current": str(current.relative_to(ROOT)),
        "before_size": [bw, bh], "current_size": [cw, ch],
        "before_channels": bc, "current_channels": cc,
    }
    if (bw, bh, bc) != (cw, ch, cc):
        result.update(identical=False,
                      reason="dimensions/channels differ")
        return result
    if bp == cp:
        result.update(identical=True, differing_pixels=0,
                      max_channel_delta=0, mean_abs_channel_delta=0.0)
        return result
    differing = 0
    max_delta = 0
    total_delta = 0
    first = []
    min_x, min_y, max_x, max_y = bw, bh, -1, -1
    for px in range(bw * bh):
        base = px * bc
        deltas = [abs(bp[base + k] - cp[base + k]) for k in range(bc)]
        if any(deltas):
            differing += 1
            total_delta += sum(deltas)
            max_delta = max(max_delta, max(deltas))
            x, y = px % bw, px // bw
            min_x, min_y = min(min_x, x), min(min_y, y)
            max_x, max_y = max(max_x, x), max(max_y, y)
            if len(first) < 5:
                first.append({
                    "x": x, "y": y,
                    "before": list(bp[base:base + bc]),
                    "current": list(cp[base:base + bc])})
    result.update(
        identical=False,
        differing_pixels=differing,
        total_pixels=bw * bh,
        differing_pct=round(100.0 * differing / (bw * bh), 4),
        max_channel_delta=max_delta,
        mean_abs_channel_delta=round(
            total_delta / (bw * bh * bc), 6),
        diff_bbox=[min_x, min_y, max_x, max_y],
        first_differences=first)
    return result


# ------------------------------------------------------------- helpers
def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for block in iter(lambda: fh.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def loadavg():
    try:
        return [round(v, 2) for v in os.getloadavg()]
    except (AttributeError, OSError):
        return None


def fingerprint() -> dict:
    out = {}
    for rel in FINGERPRINT_FILES:
        p = ROOT / rel
        if p.exists():
            st = p.stat()
            out[rel] = {
                "sha256": sha256_file(p),
                "bytes": st.st_size,
                "mtime_utc": datetime.fromtimestamp(
                    st.st_mtime, timezone.utc).isoformat(),
            }
        else:
            out[rel] = None
    return out


def run_island(args: list, timeout: int) -> dict:
    """One island invocation; records load, wall time, raw output."""
    cmd = [sys.executable, "tools/nod3.py", "run",
           "examples/app/island.n3", *args]
    load_before = loadavg()
    started = time.monotonic()
    proc = subprocess.run(cmd, cwd=ROOT, capture_output=True,
                          text=True, timeout=timeout)
    wall = time.monotonic() - started
    record = {
        "command": " ".join(cmd),
        "returncode": proc.returncode,
        "wall_seconds": round(wall, 3),
        "loadavg_before": load_before,
        "loadavg_after": loadavg(),
        "stdout": proc.stdout.strip(),
        "stderr": proc.stderr.strip()[-2000:],
    }
    m = BACKEND_RE.search(proc.stdout)
    if m:
        record["backend"] = m.group("backend")
        record["backend_reason"] = m.group("reason").strip()
    return record


def parse_bench(record: dict) -> dict:
    m = BENCH_RE.search(record["stdout"])
    if record["returncode"] != 0 or not m:
        raise ValueError(
            "bench run failed/unparseable: rc="
            f"{record['returncode']} stdout={record['stdout']!r} "
            f"stderr={record['stderr']!r}")
    return {
        "frames": int(m.group("frames")),
        "ms": float(m.group("ms")),
        "ms_per_frame": float(m.group("ms_per_frame")),
        "fps": float(m.group("fps")),
        "triangles": int(m.group("triangles")),
        "spans_total": int(m.group("spans_total")),
    }


def parse_headless(record: dict) -> dict:
    m = HEADLESS_RE.search(record["stdout"])
    if record["returncode"] != 0 or not m:
        raise ValueError(
            "headless run failed/unparseable: rc="
            f"{record['returncode']} stdout={record['stdout']!r} "
            f"stderr={record['stderr']!r}")
    return {
        "png": m.group("png"),
        "bytes": int(m.group("bytes")),
        "triangles": int(m.group("triangles")),
        "drawn": int(m.group("drawn")),
        "spans": int(m.group("spans")),
        "nodes": int(m.group("nodes")),
        "frame_hash": m.group("hash"),
    }


def stats(values: list) -> dict:
    return {
        "n": len(values),
        "min": min(values),
        "median": statistics.median(values),
        "mean": round(statistics.fmean(values), 3),
        "max": max(values),
        "stdev": round(statistics.pstdev(values), 3)
        if len(values) > 1 else 0.0,
        "values": values,
    }


def measure(runs: int, timeout: int, headless: bool) -> dict:
    """The frozen protocol: 1 headless frame, then N bench runs."""
    result = {"protocol": {
        "headless_first_warms_compile_cache": headless,
        "bench_runs": runs,
        "bench_command": "python3 tools/nod3.py run "
                         "examples/app/island.n3 bench",
        "headless_command": "python3 tools/nod3.py run "
                            "examples/app/island.n3 headless "
                            "bench/island_opt/current.png",
        "timing_source": "island.n3 internal monotonic() over 60 "
                         "orbit frames, warm-up frame excluded; "
                         "excludes start-up and compile/cache",
        "headline_statistic": "min ms_per_frame (least "
                              "load-contaminated), median alongside",
    }}
    if headless:
        rec = run_island(
            ["headless", "bench/island_opt/current.png"], timeout)
        parsed = parse_headless(rec)
        if not CURRENT_PNG.exists():
            raise ValueError("headless run produced no current.png")
        w, h, channels, _ = decode_png(CURRENT_PNG)
        parsed.update({
            "png_sha256": sha256_file(CURRENT_PNG),
            "png_bytes_on_disk": CURRENT_PNG.stat().st_size,
            "width": w, "height": h, "channels": channels,
        })
        result["headless"] = {**parsed, "run": rec}
    bench_runs = []
    for i in range(runs):
        rec = run_island(["bench"], timeout)
        bench_runs.append({**parse_bench(rec), "run": rec})
        print(f"  bench {i + 1}/{runs}: "
              f"{bench_runs[-1]['ms_per_frame']} ms/frame "
              f"(load {rec['loadavg_before']} -> "
              f"{rec['loadavg_after']})", flush=True)
    result["bench"] = {
        "runs": bench_runs,
        "ms_per_frame": stats([r["ms_per_frame"]
                               for r in bench_runs]),
        "ms_total": stats([r["ms"] for r in bench_runs]),
        "fps": stats([r["fps"] for r in bench_runs]),
    }
    return result


def check_invariants(measurement: dict, invariants: dict,
                     baseline: dict | None) -> list:
    """Return list of mismatch strings; empty means all hold."""
    problems = []
    for i, run in enumerate(measurement["bench"]["runs"]):
        for key in ("frames", "triangles", "spans_total"):
            if run[key] != invariants[key]:
                problems.append(
                    f"bench run {i + 1}: {key}={run[key]} "
                    f"!= expected {invariants[key]}")
    head = measurement.get("headless")
    if head:
        if [head["width"], head["height"]] != invariants["canvas"]:
            problems.append(
                f"canvas {head['width']}x{head['height']} != "
                f"{invariants['canvas']}")
        if head["triangles"] != invariants["triangles"]:
            problems.append(
                f"headless triangles={head['triangles']} != "
                f"{invariants['triangles']}")
        if baseline and baseline.get("headless"):
            ref = baseline["headless"]
            # A baseline recorded from prior-known numbers may carry
            # nulls for values nobody captured (e.g. frame_hash);
            # null means "not recorded", never "must equal null".
            if ref.get("png_sha256") and \
                    head["png_sha256"] != ref["png_sha256"]:
                problems.append(
                    "PNG sha256 differs from baseline: "
                    f"{head['png_sha256']} != {ref['png_sha256']}")
            if ref.get("frame_hash") and \
                    head["frame_hash"] != ref["frame_hash"]:
                problems.append(
                    "frame hash differs from baseline: "
                    f"{head['frame_hash']} != {ref['frame_hash']}")
            if ref.get("spans") is not None and \
                    head["spans"] != ref["spans"]:
                problems.append(
                    f"headless spans={head['spans']} != "
                    f"baseline {ref['spans']}")
    return problems


def environment() -> dict:
    return {
        "recorded_at_utc": datetime.now(timezone.utc).isoformat(),
        "recorded_at_local": datetime.now().astimezone().isoformat(),
        "platform": platform.platform(),
        "python": sys.version.split()[0],
        "cpu_count": os.cpu_count(),
        "loadavg_at_start": loadavg(),
    }


BOUNDARIES = [
    "Sequential before/after on one tree; interleaved AB/BA is "
    "impossible once the optimization replaces the old code, so "
    "baseline.json + before.png are the frozen 'before'.",
    "Shared machine: loadavg recorded around every run; min "
    "ms_per_frame is the headline, median reported alongside. "
    "Timing deltas under different load are not proof by themselves.",
    "Internal timing excludes process start-up and compile/cache; "
    "headless runs first to warm the cache. Wall time is separate.",
    "frames/triangles/spans_total/PNG hash/pixels are hard "
    "invariants: if they move, the scene or raster work changed "
    "and timings stop being apples-to-apples until explained.",
    "Source fingerprint hashes pin exactly which tree was measured; "
    "parallel edits to std/ or examples/ during a run would show "
    "up as a fingerprint that matches neither before nor after.",
    "This script writes only under bench/island_opt/ (plus the "
    "program's own normal build cache).",
]


def self_test() -> int:
    """Parser + PNG decoder checks without running the bench."""
    sample = ("backend software llvmpipe fallback\n"
              "bench frames 60 ms 19392 ms_per_frame 323.2 fps 3.1 "
              "triangles 3148 spans_total 487524")
    parsed = parse_bench({"returncode": 0, "stdout": sample,
                          "stderr": ""})
    assert parsed == {"frames": 60, "ms": 19392.0,
                      "ms_per_frame": 323.2, "fps": 3.1,
                      "triangles": 3148, "spans_total": 487524}, parsed
    sample_h = ("island png x.png bytes 1728798 triangles 3148 "
                "drawn 3000 spans 8123 nodes 41 hash abc123")
    parsed_h = parse_headless({"returncode": 0, "stdout": sample_h,
                               "stderr": ""})
    assert parsed_h["triangles"] == 3148 and \
        parsed_h["frame_hash"] == "abc123", parsed_h

    def png_bytes(w, h, rows):  # RGB8, filter 0 rows
        raw = b"".join(b"\x00" + bytes(r) for r in rows)

        def chunk(typ, payload):
            return (struct.pack(">I", len(payload)) + typ + payload +
                    struct.pack(">I", zlib.crc32(typ + payload)
                                & 0xFFFFFFFF))
        return (b"\x89PNG\r\n\x1a\n" +
                chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2,
                                           0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw)) +
                chunk(b"IEND", b""))

    import tempfile
    with tempfile.TemporaryDirectory(dir=HERE) as td:
        a, b = Path(td) / "a.png", Path(td) / "b.png"
        a.write_bytes(png_bytes(2, 1, [[10, 20, 30, 40, 50, 60]]))
        b.write_bytes(png_bytes(2, 1, [[10, 20, 30, 41, 50, 60]]))
        # compare_pixels reports paths relative to ROOT; td is inside
        # HERE so this works, and the diff math is what is tested.
        diff = compare_pixels(a, b)
        assert diff["identical"] is False
        assert diff["differing_pixels"] == 1, diff
        assert diff["max_channel_delta"] == 1, diff
        assert diff["first_differences"][0]["x"] == 1, diff
        same = compare_pixels(a, a)
        assert same["identical"] is True and \
            same["differing_pixels"] == 0, same
    print("self-test PASS (bench/headless parse, PNG pixel diff)")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(
        description="Island differential bench (see module docstring)")
    ap.add_argument("--runs", type=int, default=3,
                    help="bench repetitions (default 3, protocol cap "
                         "under load; max 9)")
    ap.add_argument("--record-baseline", action="store_true",
                    help="write baseline.json + before.png (the "
                         "frozen 'before'); refuses to overwrite "
                         "without --force")
    ap.add_argument("--force", action="store_true",
                    help="allow --record-baseline to overwrite")
    ap.add_argument("--label", default="current",
                    help="label for results-<label>.json in check "
                         "mode (default: current)")
    ap.add_argument("--before", type=Path, default=BEFORE_PNG,
                    help="before screenshot for pixel comparison "
                         "(default bench/island_opt/before.png if "
                         "present)")
    ap.add_argument("--no-headless", action="store_true",
                    help="skip screenshot/hash/pixel checks")
    ap.add_argument("--timeout", type=int, default=900,
                    help="per-invocation timeout seconds")
    ap.add_argument("--self-test", action="store_true",
                    help="parser/PNG checks only, no bench runs")
    args = ap.parse_args()

    if args.self_test:
        return self_test()
    if not 1 <= args.runs <= 9:
        ap.error("--runs must be 1..9 (protocol: 3 under load)")
    if args.record_baseline and BASELINE.exists() and not args.force:
        print(f"refusing to overwrite {BASELINE} without --force: "
              "the recorded 'before' must survive the optimization",
              file=sys.stderr)
        return 2

    baseline = None
    invariants = dict(DEFAULT_INVARIANTS)
    if BASELINE.exists() and not args.record_baseline:
        baseline = json.loads(BASELINE.read_text())
        invariants.update(baseline.get("invariants", {}))

    env = environment()
    print(f"loadavg {env['loadavg_at_start']} "
          f"({env['cpu_count']} cpus), runs={args.runs}, "
          f"mode={'record-baseline' if args.record_baseline else 'check'}")
    try:
        measurement = measure(args.runs, args.timeout,
                              headless=not args.no_headless)
    except (ValueError, subprocess.TimeoutExpired) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2

    problems = check_invariants(
        measurement, invariants,
        None if args.record_baseline else baseline)

    pixel_diff = None
    if not args.no_headless and not args.record_baseline:
        if args.before.exists():
            try:
                pixel_diff = compare_pixels(args.before, CURRENT_PNG)
                if not pixel_diff["identical"]:
                    problems.append(
                        "pixels differ from before.png: "
                        f"{pixel_diff.get('differing_pixels')} "
                        "differing pixels, max delta "
                        f"{pixel_diff.get('max_channel_delta')}")
            except ValueError as exc:
                problems.append(f"pixel comparison failed: {exc}")
        else:
            pixel_diff = {"identical": None,
                          "reason": f"no before copy at {args.before}"}

    report = {
        "schema": 1,
        "kind": "baseline" if args.record_baseline else "check",
        "label": "baseline" if args.record_baseline else args.label,
        "environment": env,
        "loadavg_at_end": loadavg(),
        "invariants_expected": invariants,
        "prior_known": PRIOR_KNOWN,
        **measurement,
        "source_fingerprint": fingerprint(),
        "boundaries": BOUNDARIES,
        "invariant_problems": problems,
        "verdict": "PASS" if not problems else "FAIL",
    }
    if pixel_diff is not None:
        report["pixel_diff_vs_before"] = pixel_diff

    if args.record_baseline:
        report["invariants"] = invariants
        if measurement.get("headless"):
            shutil.copyfile(CURRENT_PNG, BEFORE_PNG)
            report["before_png"] = {
                "path": "bench/island_opt/before.png",
                "sha256": sha256_file(BEFORE_PNG),
                "bytes": BEFORE_PNG.stat().st_size,
                "note": "byte-exact copy of the baseline headless "
                        "frame; pixel reference for after runs",
            }
        BASELINE.write_text(json.dumps(report, indent=2) + "\n")
        out = BASELINE
    else:
        if baseline:
            base_stats = baseline["bench"]["ms_per_frame"]
            cur_stats = measurement["bench"]["ms_per_frame"]
            report["timing_vs_baseline"] = {
                "baseline_min_ms_per_frame": base_stats["min"],
                "baseline_median_ms_per_frame": base_stats["median"],
                "current_min_ms_per_frame": cur_stats["min"],
                "current_median_ms_per_frame": cur_stats["median"],
                "min_delta_pct": round(
                    100.0 * (cur_stats["min"] - base_stats["min"])
                    / base_stats["min"], 2),
                "median_delta_pct": round(
                    100.0 * (cur_stats["median"]
                             - base_stats["median"])
                    / base_stats["median"], 2),
                "note": "negative = faster; read with the loadavg "
                        "recorded around each run on both sides",
            }
            base_fp = baseline.get("source_fingerprint") or {}
            changed, unknown = [], []
            for rel, fp in report["source_fingerprint"].items():
                if base_fp.get(rel) is None:
                    unknown.append(rel)
                elif base_fp[rel].get("sha256") != fp.get("sha256"):
                    # Hash decides; mtime string precision must not
                    # manufacture a "changed" file.
                    changed.append(rel)
            report["source_files_changed_vs_baseline"] = changed
            if unknown:
                report["source_files_unknown_vs_baseline"] = unknown
        out = HERE / f"results-{args.label}.json"
        out.write_text(json.dumps(report, indent=2) + "\n")

    ms = measurement["bench"]["ms_per_frame"]
    print(f"ms_per_frame min={ms['min']} median={ms['median']} "
          f"mean={ms['mean']} max={ms['max']} (n={ms['n']})")
    if measurement.get("headless"):
        head = measurement["headless"]
        print(f"png sha256={head['png_sha256']} bytes="
              f"{head['png_bytes_on_disk']} "
              f"{head['width']}x{head['height']} "
              f"frame_hash={head['frame_hash']}")
    if "timing_vs_baseline" in report:
        t = report["timing_vs_baseline"]
        print(f"vs baseline: min {t['min_delta_pct']:+.2f}%  "
              f"median {t['median_delta_pct']:+.2f}%")
    print(f"verdict {report['verdict']} -> {out.relative_to(ROOT)}")
    for problem in problems:
        print(f"  MISMATCH: {problem}")
    return 0 if not problems else 1


if __name__ == "__main__":
    raise SystemExit(main())
