#!/usr/bin/env python3
"""Regenerate examples/app/island.gif from real Island frames.

    python3 tools/make_island_gif.py [--out PATH]

Runs the actual app (examples/app/island.n3) in `frames` mode,
which orbits the camera over the scene-as-data island and saves
12 real 960x600 PNGs, then assembles them into a looping GIF89a
with the ledger tool's encoder. Frames are median-cut quantised
to 255 colours first (the 3D shading has more than 256 colours;
the PNG screenshot stays exact, the GIF is a preview -- an
earlier 3-3-2 palette crushed the dark background to black).
Output is deterministic. Intermediate frames live in
build_general/.
"""
from __future__ import annotations

import argparse
import pathlib
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from make_ledger_gif import (encode_gif, quantize_median_cut,  # noqa: E402
                             read_png_rgb)

ROOT = pathlib.Path(__file__).resolve().parents[1]



def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default=str(
        ROOT / "examples" / "app" / "island.gif"))
    args = parser.parse_args()
    work = ROOT / "build_general" / "island_gif"
    work.mkdir(parents=True, exist_ok=True)
    prefix = work / "island_frame"
    proc = subprocess.run(
        [sys.executable, "tools/nod3.py", "run",
         "examples/app/island.n3", "frames",
         str(prefix.relative_to(ROOT))],
        cwd=ROOT, capture_output=True, text=True, timeout=900)
    print(proc.stdout, end="")
    if proc.returncode != 0:
        print(proc.stderr, file=sys.stderr)
        return proc.returncode
    frames = []
    width = height = 0
    for f in range(12):
        path = pathlib.Path(f"{prefix}_{f:02d}.png")
        width, height, rgb = read_png_rgb(path)
        if (width, height) != (960, 600):
            print(f"unexpected frame size {width}x{height}",
                  file=sys.stderr)
            return 2
        quantized, mean_err, max_err = quantize_median_cut(rgb)
        frames.append(quantized)
        print(f"frame {len(frames) - 1:02d} median-cut "
              f"mean channel error {mean_err:.2f}, max {max_err}")
    gif = encode_gif(frames, width, height, [220] * 12)
    out = pathlib.Path(args.out)
    out.write_bytes(gif)
    print(f"island gif {out} bytes {len(gif)} frames 12")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
