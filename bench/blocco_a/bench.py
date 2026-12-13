#!/usr/bin/env python3
"""Blocco A bench: flat vs textured vs clipped software 3D.

Builds one NOD3 program that renders each scene in a loop and
prints fps/ms-per-frame/pixels/command-hash; runs it 3 times
and reports medians to results.json. Absolute numbers move
with machine load (shared VM); the hash/pixel columns are the
deterministic part. Reproduce: python3 bench/blocco_a/bench.py
"""
from __future__ import annotations

import json
import os
import pathlib
import statistics
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]

PROGRAM = r'''
import "std/gfx3d.n3";
fn bench(name: str, mesh: map, model: list, vp: list,
         tex: any, cull: bool, frames: int) -> nil {
    var hash: int = 0;
    var pixels: int = 0;
    var clipped: int = 0;
    let start: num = monotonic();
    var i: int = 0;
    while (i < frames) {
        let scene: map = g3_render_ex(mesh, model, vp, 0, 0,
            320, 240, list(1, 2, 3), list(10, 10, 20), cull,
            tex);
        hash = g3_commands_hash(scene["value"]["commands"]);
        pixels = scene["value"]["pixels"];
        clipped = scene["value"]["clipped"];
        i = i + 1;
    }
    let elapsed: num = monotonic() - start;
    print(name, floor(frames / elapsed),
          floor(elapsed * 10000 / frames) / 10, pixels,
          clipped, hash);
    return nil;
}
fn main() -> int {
    let vp: list = g3_mat_mul(
        g3_perspective(60, 320 / 240, 0.1, 100)["value"],
        g3_look_at(list(3, 2, 5), list(0, 0, 0),
                   list(0, 1, 0))["value"]);
    let checker: map = g3_texture_checker(64, 64, 8, 16711680,
                                          255)["value"];
    let checker_bi: map = g3_texture_ex(64, 64,
        checker["pixels"], "bilinear", "repeat")["value"];
    bench("cube_flat", g3_cube(2)["value"], g3_mat_identity(),
          vp, nil, true, 300);
    bench("cube_tex_nearest", g3_cube_textured(2)["value"],
          g3_rot_y(0.6), vp, checker, true, 300);
    bench("cube_tex_bilinear", g3_cube_textured(2)["value"],
          g3_rot_y(0.6), vp, checker_bi, true, 300);
    bench("teapot_flat", g3_teapot_simple()["value"],
          g3_mat_identity(), vp, nil, true, 100);
    bench("teapot_tex", g3_teapot_simple()["value"],
          g3_mat_identity(), vp, checker, true, 100);
    # Camera inside a textured cube, cull off: every face
    # crosses clip planes, the near plane cuts the walls.
    let vp_in: list = g3_perspective(70, 320 / 240, 0.1,
                                     100)["value"];
    bench("cube_clipped_inside", g3_cube_textured(4)["value"],
          g3_translate(0, 0, -0.5), vp_in, checker, false, 300);
    return 0;
}
'''


def main():
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        source = tmp / "bench3d.n3"
        source.write_text(PROGRAM)
        exe = tmp / "bench3d"
        subprocess.run(
            [sys.executable, str(ROOT / "tools/nod3.py"), "build",
             str(source), "-o", str(exe)],
            env=env, check=True, timeout=900)
        runs = []
        for _ in range(3):
            p = subprocess.run([str(exe)], env=env, text=True,
                               capture_output=True, check=True,
                               timeout=900)
            print(p.stdout)
            run = {}
            for line in p.stdout.splitlines():
                name, fps, ms, pixels, clipped, hashv = \
                    line.split()
                run[name] = {"fps": int(fps),
                             "ms_frame": float(ms),
                             "pixels": int(pixels),
                             "clipped": int(clipped),
                             "hash": int(hashv)}
            runs.append(run)
    results = {}
    for name in runs[0]:
        results[name] = {
            "fps_median": statistics.median(
                r[name]["fps"] for r in runs),
            "ms_frame_median": statistics.median(
                r[name]["ms_frame"] for r in runs),
            "pixels": runs[0][name]["pixels"],
            "clipped": runs[0][name]["clipped"],
            "hash": runs[0][name]["hash"],
        }
        assert all(r[name]["hash"] == results[name]["hash"]
                   for r in runs), name
    out = pathlib.Path(__file__).with_name("results.json")
    out.write_text(json.dumps(results, indent=2) + "\n")
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
