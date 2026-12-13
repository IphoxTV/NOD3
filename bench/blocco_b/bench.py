#!/usr/bin/env python3
"""Blocco B bench: clipping/texture hardening cost, measured.

Scenes: textured cube (validation + raster), a near-plane
crossing textured triangle, camera-inside clipped fill, the
duplicate-clip-vertex polygon, and a 256x256 texture on a
small viewport (isolates per-render texture re-validation).
Medians of 3 runs; hash/pixels/clipped are deterministic,
fps moves with machine load. Reproduce:
python3 bench/blocco_b/bench.py
"""
from __future__ import annotations
import json, os, pathlib, statistics, subprocess, sys, tempfile
ROOT = pathlib.Path(__file__).resolve().parents[2]
PROGRAM = r'''
import "std/gfx3d.n3";
fn bench(name: str, mesh: map, model: list, vp: list,
         tex: any, cull: bool, w: int, h: int,
         frames: int) -> nil {
    var hash: int = 0;
    var pixels: int = 0;
    var clipped: int = 0;
    let start: num = monotonic();
    var i: int = 0;
    while (i < frames) {
        let scene: map = g3_render_ex(mesh, model, vp, 0, 0,
            w, h, list(1, 2, 3), list(10, 10, 20), cull, tex);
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
    let checker: map = g3_texture_checker(64, 64, 8,
        16711680, 255)["value"];
    bench("cube_tex_nearest", g3_cube_textured(2)["value"],
          g3_rot_y(0.6), vp, checker, true, 320, 240, 300);
    let cross: map = g3_mesh_uv(
        list(list(-2, -2, -3), list(2, -2, -3),
             list(0, 2, 1)),
        list(list(0, 1, 2, 255, 255, 255)),
        list(list(0, 0), list(1, 0), list(0.5, 1)))["value"];
    bench("near_cross_tex", cross, g3_mat_identity(),
          g3_perspective(60, 1, 0.5, 100)["value"],
          g3_texture(2, 1, list(16711680, 255))["value"],
          false, 160, 160, 300);
    bench("cube_clipped_inside", g3_cube_textured(4)["value"],
          g3_translate(0, 0, -0.5),
          g3_perspective(70, 320 / 240, 0.1, 100)["value"],
          checker, false, 320, 240, 300);
    let dup: map = g3_mesh(
        list(list(-2, 0, 0), list(0, -2, 0), list(0, 2, 0)),
        list(list(0, 1, 2, 255, 0, 0)))["value"];
    bench("dup_clip_verts", dup, g3_mat_identity(),
          g3_mat_identity(), nil, true, 160, 160, 300);
    let big: map = g3_texture_checker(256, 256, 16,
        16711680, 255)["value"];
    bench("tex256_small_viewport", g3_cube_textured(2)["value"],
          g3_rot_y(0.6), vp, big, true, 64, 64, 300);
    return 0;
}
'''
def main():
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        src = tmp / "bench_b.n3"; src.write_text(PROGRAM)
        exe = tmp / "bench_b"
        p = subprocess.run([sys.executable, str(ROOT/"tools/nod3.py"),
            "build", str(src), "-o", str(exe)], env=env,
            text=True, capture_output=True, timeout=900)
        assert p.returncode == 0, (p.stdout, p.stderr)
        runs = []
        for _ in range(3):
            p = subprocess.run([str(exe)], cwd=tmp, env=env,
                text=True, capture_output=True, timeout=900)
            assert p.returncode == 0, (p.stdout, p.stderr)
            rows = {}
            for line in p.stdout.splitlines():
                f = line.split()
                rows[f[0]] = {"fps": int(f[1]),
                    "ms_per_frame": float(f[2]),
                    "pixels": int(f[3]), "clipped": int(f[4]),
                    "hash": int(f[5])}
            runs.append(rows)
    results = {}
    for name in runs[0]:
        results[name] = {
            "fps_median": statistics.median(r[name]["fps"] for r in runs),
            "ms_per_frame_median": statistics.median(
                r[name]["ms_per_frame"] for r in runs),
            "pixels": runs[0][name]["pixels"],
            "clipped": runs[0][name]["clipped"],
            "hash": runs[0][name]["hash"],
            "hash_stable": len({r[name]["hash"] for r in runs}) == 1}
    out = pathlib.Path(__file__).with_name("results.json")
    out.write_text(json.dumps(results, indent=2) + "\n")
    for name, r in results.items():
        print(name, r["fps_median"], "fps",
              r["ms_per_frame_median"], "ms/frame pixels",
              r["pixels"], "clipped", r["clipped"],
              "hash", r["hash"], "stable", r["hash_stable"])
if __name__ == "__main__":
    main()
