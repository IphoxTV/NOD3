#!/usr/bin/env python3
"""Integration tests for the internal __raster_shaded primitive.

    python3 tests/raster_shaded_integration.py

The primitive is the C replica of the shaded branch of
std/gfx3d.n3 g3_render_core (the specification). One NOD3
program differentially compares __raster_shaded against
g3_render_shaded on varied meshes -- cube/sphere/pyramid/
teapot/terrain, homogeneous clipping on every frustum side
(including vertices behind the camera), back-face culling
on/off, mirrored transforms with indices swapped upstream
(the scene3d convention), exact z ties, black faces,
viewport extremes and the too_many_spans bound -- requiring
identical command lists (field by field), identical
g3_commands_hash and identical drawn/spans/pixels/clipped.
A hostile table checks the defined error list
[nil, error_name, 0, 0, 0] for bad types/lengths/indices/
colors/matrix/viewport/background/cull and the caps.

The Python side additionally checks: wrong arity is a
compile-time error, the primitive is pure under an explicit
`capabilities;` declaration, PE64 IR79 refuses a program
using __raster_shaded at compile time by name while the
classic pure-NOD3 s3_render path still emits a PE64, and the
freestanding runtime builds and runs the same primitive
(small viewport, explicit arena). PE64/freestanding legs
skip with evidence when no suitable C compiler is present;
a skip is never counted as a pass.
Exit 0 = all checks passed (skips allowed, printed).
"""
from __future__ import annotations

import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3 as runner  # noqa: E402

FAILURES: list[str] = []
SKIPS: list[str] = []
CHECKS = 0


def check(name: str, ok: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    if ok:
        print(f"  ok   {name}")
    else:
        FAILURES.append(name)
        print(f"  FAIL {name} {detail}")


def skip(name: str, why: str) -> None:
    SKIPS.append(name)
    print(f"  SKIP {name}: {why}")


PROGRAM = r'''
import "std/gfx3d.n3";

fn flatten_verts(mesh: map) -> list {
    var out: list = list();
    var i: int = 0;
    while (i < len(mesh["vertices"])) {
        let v: list = mesh["vertices"][i];
        push(out, v[0]); push(out, v[1]); push(out, v[2]);
        i = i + 1;
    }
    return out;
}
fn flatten_faces(mesh: map) -> list {
    var out: list = list();
    var i: int = 0;
    while (i < len(mesh["faces"])) {
        let f: list = mesh["faces"][i];
        push(out, f[0]); push(out, f[1]); push(out, f[2]);
        i = i + 1;
    }
    return out;
}
fn flatten_colors(colors: list) -> list {
    var out: list = list();
    var i: int = 0;
    while (i < len(colors)) {
        push(out, colors[i][0]);
        push(out, colors[i][1]);
        push(out, colors[i][2]);
        i = i + 1;
    }
    return out;
}
fn make_colors(n: int, seed: int) -> list {
    var out: list = list();
    var i: int = 0;
    while (i < n) {
        push(out, list((i * 37 + seed) % 256,
                       (i * 91 + seed * 3) % 256,
                       (i * 53 + seed * 7) % 256));
        i = i + 1;
    }
    return out;
}
fn commands_equal(a: list, b: list) -> bool {
    if (len(a) != len(b)) { return false; }
    var i: int = 0;
    while (i < len(a)) {
        if (len(a[i]) != len(b[i])) { return false; }
        var k: int = 0;
        while (k < len(a[i])) {
            if (a[i][k] != b[i][k]) { return false; }
            k = k + 1;
        }
        i = i + 1;
    }
    return true;
}
# Differential check, precomposed-mvp form: the primitive
# gets the mesh vertices as-is and mvp = view_proj * model
# (the exact matrix g3_render_core composes internally).
fn compare(label: str, mesh: map, model: list,
           view_proj: list, ox: int, oy: int, w: int, h: int,
           bg: list, cull: bool, colors: list) -> int {
    let ref: map = g3_render_shaded(mesh, model, view_proj,
                                    ox, oy, w, h, bg, cull,
                                    colors);
    var cull_int: int = 0;
    if (cull) { cull_int = 1; }
    let prim: list = __raster_shaded(
        flatten_verts(mesh), flatten_faces(mesh),
        flatten_colors(colors),
        g3_mat_mul(view_proj, model), ox, oy, w, h,
        bg[0] * 65536 + bg[1] * 256 + bg[2], cull_int);
    return verdict(label, ref, prim);
}
# Differential check, world-space form (the scene3d compiled
# path): mesh vertices are already world, the reference runs
# with an identity model and the primitive gets view_proj
# directly as its mvp.
fn compare_world(label: str, mesh: map, view_proj: list,
                 ox: int, oy: int, w: int, h: int,
                 bg: list, cull: bool, colors: list) -> int {
    let ref: map = g3_render_shaded(mesh, g3_mat_identity(),
                                    view_proj, ox, oy, w, h,
                                    bg, cull, colors);
    var cull_int: int = 0;
    if (cull) { cull_int = 1; }
    let prim: list = __raster_shaded(
        flatten_verts(mesh), flatten_faces(mesh),
        flatten_colors(colors), view_proj, ox, oy, w, h,
        bg[0] * 65536 + bg[1] * 256 + bg[2], cull_int);
    return verdict(label, ref, prim);
}
fn verdict(label: str, ref: map, prim: list) -> int {
    if (len(prim) != 5) {
        print("FAIL", label, "result_len", len(prim));
        return 0;
    }
    if (not ref["ok"]) {
        if (type(prim[0]) == "nil" and
            prim[1] == ref["error"] and prim[2] == 0 and
            prim[3] == 0 and prim[4] == 0) {
            print("PASS", label, "error", ref["error"]);
            return 1;
        }
        print("FAIL", label, "ref_error", ref["error"],
              "prim", prim[1]);
        return 0;
    }
    let rv: map = ref["value"];
    if (type(prim[0]) != "list") {
        print("FAIL", label, "prim_error", prim[1]);
        return 0;
    }
    let hash_ref: int = g3_commands_hash(rv["commands"]);
    let hash_prim: int = g3_commands_hash(prim[0]);
    if (commands_equal(rv["commands"], prim[0]) and
        hash_ref == hash_prim and
        prim[1] == rv["drawn"] and prim[2] == rv["spans"] and
        prim[3] == rv["pixels"] and
        prim[4] == rv["clipped"]) {
        print("PASS", label, hash_prim, prim[1], prim[2],
              prim[3], prim[4]);
        return 1;
    }
    print("FAIL", label, "hash", hash_ref, hash_prim,
          "drawn", rv["drawn"], prim[1],
          "spans", rv["spans"], prim[2],
          "pixels", rv["pixels"], prim[3],
          "clipped", rv["clipped"], prim[4],
          "commands", len(rv["commands"]), len(prim[0]));
    return 0;
}
fn expect_err(label: str, r: list, name: str) -> int {
    if (len(r) == 5 and type(r[0]) == "nil" and
        r[1] == name and r[2] == 0 and r[3] == 0 and
        r[4] == 0) {
        print("PASS", label, name);
        return 1;
    }
    print("FAIL", label, "want", name, "got", r[1]);
    return 0;
}
fn vp(w: int, h: int, eye: list) -> list {
    let proj: list = g3_perspective(55, w / h, 0.1,
                                    100)["value"];
    let view: list = g3_look_at(eye, list(0, 0, 0),
                                list(0, 1, 0))["value"];
    return g3_mat_mul(proj, view);
}
fn quad_mesh() -> map {
    let built: map = g3_mesh(
        list(list(-1, -1, 0), list(1, -1, 0),
             list(1, 1, 0), list(-1, 1, 0)),
        list(list(0, 1, 2, 255, 255, 255),
             list(0, 2, 3, 255, 255, 255)));
    return built["value"];
}
fn tri_mesh(a: list, b: list, c: list) -> map {
    let built: map = g3_mesh(
        list(a, b, c),
        list(list(0, 1, 2, 255, 255, 255)));
    return built["value"];
}
fn terrain_mesh() -> map {
    let n: int = 24;
    var vertices: list = list();
    var iz: int = 0;
    while (iz <= n) {
        var ix: int = 0;
        while (ix <= n) {
            let x: num = (ix - n / 2) * 0.35;
            let z: num = (iz - n / 2) * 0.35;
            push(vertices, list(x,
                sin(x * 1.7) * cos(z * 1.3) * 0.55, z));
            ix = ix + 1;
        }
        iz = iz + 1;
    }
    var faces: list = list();
    iz = 0;
    while (iz < n) {
        var ix: int = 0;
        while (ix < n) {
            let a: int = iz * (n + 1) + ix;
            let b: int = a + 1;
            let c: int = a + n + 1;
            let d: int = c + 1;
            push(faces, list(a, c, b, 255, 255, 255));
            push(faces, list(b, c, d, 255, 255, 255));
            ix = ix + 1;
        }
        iz = iz + 1;
    }
    return g3_mesh(vertices, faces)["value"];
}
fn stripes_mesh() -> map {
    var vertices: list = list();
    var faces: list = list();
    var i: int = 0;
    while (i < 100) {
        let x0: num = -1 + i * 0.02;
        let x1: num = x0 + 0.02;
        let base: int = i * 4;
        push(vertices, list(x0, -1, 0));
        push(vertices, list(x1, -1, 0));
        push(vertices, list(x1, 1, 0));
        push(vertices, list(x0, 1, 0));
        push(faces, list(base, base + 1, base + 2,
                         255, 255, 255));
        push(faces, list(base, base + 2, base + 3,
                         255, 255, 255));
        i = i + 1;
    }
    return g3_mesh(vertices, faces)["value"];
}
fn swapped_mesh(mesh: map) -> map {
    var faces: list = list();
    var i: int = 0;
    while (i < len(mesh["faces"])) {
        let f: list = mesh["faces"][i];
        push(faces, list(f[0], f[2], f[1], f[3], f[4], f[5]));
        i = i + 1;
    }
    return g3_mesh(mesh["vertices"], faces)["value"];
}

fn main() -> int {
    var passed: int = 0;
    var total: int = 0;
    let bg: list = list(13, 27, 43);
    let cube: map = g3_cube(2)["value"];
    let cube_colors: list = make_colors(12, 5);
    let rot: list = g3_mat_mul(
        g3_translate(0.3, -0.2, 0),
        g3_mat_mul(g3_rot_y(0.6), g3_rot_x(0.35)));

    total = total + 1;
    passed = passed + compare(
        "cube_cull", cube, rot, vp(160, 120, list(0, 0, 5)),
        3, 5, 160, 120, bg, true, cube_colors);
    total = total + 1;
    passed = passed + compare(
        "cube_nocull", cube, rot, vp(160, 120, list(0, 0, 5)),
        0, 0, 160, 120, bg, false, cube_colors);
    # World-space form: bake the model into the vertices.
    let world_cube: map =
        g3_mesh_transform(cube, rot)["value"];
    total = total + 1;
    passed = passed + compare_world(
        "cube_world", world_cube, vp(160, 120, list(0, 0, 5)),
        3, 5, 160, 120, bg, true, cube_colors);
    total = total + 1;
    passed = passed + compare_world(
        "cube_world_nocull", world_cube,
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        false, cube_colors);

    let sphere: map = g3_sphere(1.2, 12, 18,
                                list(200, 200, 200))["value"];
    let sphere_colors: list =
        make_colors(len(sphere["faces"]), 11);
    total = total + 1;
    passed = passed + compare(
        "sphere_cull", sphere, g3_rot_y(0.4),
        vp(200, 150, list(0, 1, 5)), 0, 0, 200, 150, bg,
        true, sphere_colors);
    total = total + 1;
    passed = passed + compare(
        "sphere_nocull", sphere, g3_rot_y(0.4),
        vp(200, 150, list(0, 1, 5)), 0, 0, 200, 150, bg,
        false, sphere_colors);

    let pyramid: map = g3_pyramid(2, 1.6)["value"];
    total = total + 1;
    passed = passed + compare(
        "pyramid", pyramid, g3_rot_x(-0.3),
        vp(128, 96, list(2, 2, 5)), 0, 0, 128, 96, bg, true,
        make_colors(len(pyramid["faces"]), 3));

    let teapot: map = g3_teapot_simple()["value"];
    total = total + 1;
    passed = passed + compare(
        "teapot", teapot,
        g3_mat_mul(g3_translate(0, -0.6, 0), g3_rot_y(0.8)),
        vp(240, 180, list(0, 1, 4)), 0, 0, 240, 180, bg,
        true, make_colors(len(teapot["faces"]), 17));

    let terrain: map = terrain_mesh();
    total = total + 1;
    passed = passed + compare(
        "terrain", terrain, g3_mat_identity(),
        vp(320, 240, list(0, 5, 7)), 0, 0, 320, 240, bg,
        true, make_colors(len(terrain["faces"]), 23));

    # Clipping: near plane through the cube, cube crossing
    # each screen side, beyond far, fully behind the camera.
    total = total + 1;
    passed = passed + compare(
        "clip_near", cube, g3_translate(0, 0, 4.4),
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        true, cube_colors);
    total = total + 1;
    passed = passed + compare(
        "clip_near_nocull", cube, g3_translate(0, 0, 4.4),
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        false, cube_colors);
    total = total + 1;
    passed = passed + compare(
        "clip_left", cube, g3_translate(-3.4, 0, 0),
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        true, cube_colors);
    total = total + 1;
    passed = passed + compare(
        "clip_right_top", cube, g3_translate(3.4, 2.6, 0),
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        true, cube_colors);
    total = total + 1;
    passed = passed + compare(
        "clip_bottom", cube, g3_translate(0, -2.8, 0),
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        false, cube_colors);
    total = total + 1;
    passed = passed + compare(
        "clip_far", cube, g3_scale(30, 30, 30),
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        true, cube_colors);
    total = total + 1;
    passed = passed + compare(
        "behind_camera", cube, g3_translate(0, 0, 9),
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        true, cube_colors);
    total = total + 1;
    passed = passed + compare(
        "outside_left", cube, g3_translate(-30, 0, 0),
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        false, cube_colors);
    # One vertex behind the camera: the near plane cuts the
    # triangle into a polygon (fan of more than one tri).
    let big_tri: map = tri_mesh(list(-4, -3, -2),
                                list(4, -3, -2),
                                list(0, 3, 6));
    total = total + 1;
    passed = passed + compare(
        "tri_behind_vertex", big_tri, g3_mat_identity(),
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        false, list(list(255, 128, 0)));
    total = total + 1;
    passed = passed + compare(
        "tri_behind_vertex_cull", big_tri,
        g3_mat_identity(), vp(160, 120, list(0, 0, 5)),
        0, 0, 160, 120, bg, true, list(list(255, 128, 0)));

    # Back face, degenerate, tiny, viewport-filling and
    # on-the-frustum-corner triangles (identity mvp).
    let back_tri: map = tri_mesh(list(-0.8, -0.8, 0),
                                 list(-0.8, 0.8, 0),
                                 list(0.8, 0.8, 0));
    total = total + 1;
    passed = passed + compare_world(
        "backface_cull", back_tri, g3_mat_identity(),
        0, 0, 64, 48, bg, true, list(list(255, 0, 0)));
    total = total + 1;
    passed = passed + compare_world(
        "backface_nocull", back_tri, g3_mat_identity(),
        0, 0, 64, 48, bg, false, list(list(255, 0, 0)));
    let degen: map = tri_mesh(list(-0.5, 0, 0),
                              list(0, 0, 0), list(0.5, 0, 0));
    total = total + 1;
    passed = passed + compare_world(
        "degenerate_collinear", degen, g3_mat_identity(),
        0, 0, 64, 48, bg, false, list(list(255, 0, 0)));
    let tiny: map = tri_mesh(list(0, 0, 0),
                             list(0.001, 0, 0),
                             list(0, 0.001, 0));
    total = total + 1;
    passed = passed + compare_world(
        "tiny_subpixel", tiny, g3_mat_identity(),
        0, 0, 64, 48, bg, false, list(list(255, 0, 0)));
    let huge: map = tri_mesh(list(-10, -10, 0),
                             list(10, -10, 0),
                             list(0, 10, 0));
    total = total + 1;
    passed = passed + compare_world(
        "huge_cover", huge, g3_mat_identity(),
        0, 0, 64, 48, bg, true, list(list(0, 200, 100)));
    let corner: map = tri_mesh(list(-1, -1, -1),
                               list(1, -1, -1),
                               list(1, 1, -1));
    total = total + 1;
    passed = passed + compare_world(
        "frustum_corner_near", corner, g3_mat_identity(),
        0, 0, 64, 48, bg, true, list(list(10, 20, 30)));
    let quad: map = quad_mesh();
    total = total + 1;
    passed = passed + compare_world(
        "quad_full_black_bg", quad, g3_mat_identity(),
        0, 0, 64, 48, list(0, 0, 0), true,
        list(list(0, 0, 0), list(255, 255, 255)));

    # Exact z tie: identical quads, first color wins the
    # strict z test; swapped order swaps the winner.
    let tie_mesh: map = g3_mesh(
        list(list(-1, -1, 0), list(1, -1, 0),
             list(1, 1, 0), list(-1, 1, 0),
             list(-1, -1, 0), list(1, -1, 0),
             list(1, 1, 0), list(-1, 1, 0)),
        list(list(0, 1, 2, 255, 255, 255),
             list(0, 2, 3, 255, 255, 255),
             list(4, 5, 6, 255, 255, 255),
             list(4, 6, 7, 255, 255, 255)))["value"];
    total = total + 1;
    passed = passed + compare_world(
        "z_tie", tie_mesh, g3_mat_identity(), 0, 0, 64, 48,
        bg, true, list(list(255, 0, 0), list(255, 0, 0),
                       list(0, 255, 0), list(0, 255, 0)));
    total = total + 1;
    passed = passed + compare_world(
        "z_tie_swapped", tie_mesh, g3_mat_identity(),
        0, 0, 64, 48, bg, true,
        list(list(0, 255, 0), list(0, 255, 0),
             list(255, 0, 0), list(255, 0, 0)));
    # Crossing quads: per-pixel z, not painter order.
    let cross_mesh: map = g3_mesh(
        list(list(-1.5, -1, -1), list(1.5, -1, 1),
             list(1.5, 1, 1), list(-1.5, 1, -1),
             list(-1.5, -1, 1), list(1.5, -1, -1),
             list(1.5, 1, -1), list(-1.5, 1, 1)),
        list(list(0, 1, 2, 255, 255, 255),
             list(0, 2, 3, 255, 255, 255),
             list(4, 5, 6, 255, 255, 255),
             list(4, 6, 7, 255, 255, 255)))["value"];
    total = total + 1;
    passed = passed + compare(
        "crossing_quads", cross_mesh, g3_mat_identity(),
        vp(128, 96, list(0, 0, 5)), 0, 0, 128, 96, bg,
        false, list(list(255, 0, 0), list(255, 0, 0),
                    list(0, 255, 0), list(0, 255, 0)));

    # Mirrored transform: indices swapped upstream (the
    # scene3d convention) and, for contrast, not swapped.
    let mirror: list = g3_mat_mul(g3_scale(-1, 1, 1), rot);
    total = total + 1;
    passed = passed + compare(
        "mirrored_swapped", swapped_mesh(cube), mirror,
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        true, cube_colors);
    total = total + 1;
    passed = passed + compare(
        "mirrored_unswapped", cube, mirror,
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        true, cube_colors);
    let mirror_world: map =
        g3_mesh_transform(swapped_mesh(cube),
                          mirror)["value"];
    total = total + 1;
    passed = passed + compare_world(
        "mirrored_world", mirror_world,
        vp(160, 120, list(0, 0, 5)), 0, 0, 160, 120, bg,
        true, cube_colors);

    # Viewport extremes and negative origin.
    total = total + 1;
    passed = passed + compare(
        "viewport_min", cube, rot, vp(16, 16, list(0, 0, 5)),
        0, 0, 16, 16, bg, true, cube_colors);
    total = total + 1;
    passed = passed + compare(
        "viewport_max", cube, rot,
        vp(640, 480, list(0, 0, 5)), -7, 11, 640, 480, bg,
        true, cube_colors);

    # Span bound: 100 vertical stripes at 640x480 produce
    # far more than 9998 spans on both paths.
    let stripes: map = stripes_mesh();
    var stripe_colors: list = list();
    var si: int = 0;
    while (si < 200) {
        if (floor(si / 2) % 2 == 0) {
            push(stripe_colors, list(255, 0, 0));
        } else {
            push(stripe_colors, list(0, 255, 0));
        }
        si = si + 1;
    }
    total = total + 1;
    passed = passed + compare_world(
        "too_many_spans", stripes, g3_mat_identity(),
        0, 0, 640, 480, bg, true, stripe_colors);

    # cw == 0 plane (w = -z, triangle in the z == 0 plane):
    # whatever the reference does, the primitive must match.
    let w_mvp: list = list(1, 0, 0, 0, 0, 1, 0, 0,
                           0, 0, 1, 0, 0, 0, -1, 0);
    let flat_tri: map = tri_mesh(list(-0.5, -0.5, 0),
                                 list(0.5, -0.5, 0),
                                 list(0, 0.5, 0));
    total = total + 1;
    passed = passed + compare_world(
        "cw_zero_plane", flat_tri, w_mvp, 0, 0, 64, 48, bg,
        false, list(list(255, 255, 0)));

    # Empty input: background rect only, zero counters.
    let empty: list = __raster_shaded(
        list(), list(), list(), g3_mat_identity(),
        2, 3, 32, 24, 66051, 1);
    total = total + 1;
    if (len(empty) == 5 and len(empty[0]) == 1 and
        empty[1] == 0 and empty[2] == 0 and
        empty[3] == 0 and empty[4] == 0 and
        empty[0][0][0] == "rect" and empty[0][0][1] == 2 and
        empty[0][0][2] == 3 and empty[0][0][3] == 32 and
        empty[0][0][4] == 24 and empty[0][0][5] == 1 and
        empty[0][0][6] == 2 and empty[0][0][7] == 3) {
        print("PASS", "empty");
        passed = passed + 1;
    } else {
        print("FAIL", "empty");
    }

    # ---- hostile table: defined errors, never a crash ----
    let v_ok: list = list(-1, -1, 0, 1, -1, 0, 0, 1, 0);
    let f_ok: list = list(0, 1, 2);
    let c_ok: list = list(255, 0, 0);
    let m_ok: list = g3_mat_identity();
    total = total + 1;
    passed = passed + expect_err("hostile_verts_type",
        __raster_shaded(map(), f_ok, c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_vertices");
    total = total + 1;
    passed = passed + expect_err("hostile_verts_len",
        __raster_shaded(list(0, 0), f_ok, c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_vertices");
    total = total + 1;
    passed = passed + expect_err("hostile_verts_elem_str",
        __raster_shaded(list(0, 0, "x"), f_ok, c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_vertices");
    total = total + 1;
    passed = passed + expect_err("hostile_verts_elem_bool",
        __raster_shaded(list(0, 0, true), f_ok, c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_vertices");
    var many_verts: list = list();
    var mi: int = 0;
    while (mi < 36003) { push(many_verts, 0); mi = mi + 1; }
    total = total + 1;
    passed = passed + expect_err("hostile_verts_cap",
        __raster_shaded(many_verts, f_ok, c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_vertices");
    total = total + 1;
    passed = passed + expect_err("hostile_faces_type",
        __raster_shaded(v_ok, 7, c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_faces");
    total = total + 1;
    passed = passed + expect_err("hostile_faces_len",
        __raster_shaded(v_ok, list(0, 1), c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_faces");
    var many_faces: list = list();
    mi = 0;
    while (mi < 12003) { push(many_faces, 0); mi = mi + 1; }
    total = total + 1;
    passed = passed + expect_err("hostile_faces_cap",
        __raster_shaded(v_ok, many_faces, c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_faces");
    total = total + 1;
    passed = passed + expect_err("hostile_face_index_neg",
        __raster_shaded(v_ok, list(0, 1, -1), c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_faces");
    total = total + 1;
    passed = passed + expect_err("hostile_face_index_big",
        __raster_shaded(v_ok, list(0, 1, 3), c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_faces");
    total = total + 1;
    passed = passed + expect_err("hostile_face_index_frac",
        __raster_shaded(v_ok, list(0, 1, 1.5), c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_faces");
    total = total + 1;
    passed = passed + expect_err("hostile_face_index_str",
        __raster_shaded(v_ok, list(0, 1, "2"), c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_faces");
    total = total + 1;
    passed = passed + expect_err("hostile_face_repeated",
        __raster_shaded(v_ok, list(0, 2, 2), c_ok, m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_faces");
    total = total + 1;
    passed = passed + expect_err("hostile_colors_len",
        __raster_shaded(v_ok, f_ok, list(255, 0), m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_colors");
    total = total + 1;
    passed = passed + expect_err("hostile_color_big",
        __raster_shaded(v_ok, f_ok, list(256, 0, 0), m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_colors");
    total = total + 1;
    passed = passed + expect_err("hostile_color_neg",
        __raster_shaded(v_ok, f_ok, list(0, -1, 0), m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_colors");
    total = total + 1;
    passed = passed + expect_err("hostile_color_frac",
        __raster_shaded(v_ok, f_ok, list(0, 0, 12.5), m_ok,
                        0, 0, 64, 48, 0, 1),
        "invalid_colors");
    total = total + 1;
    passed = passed + expect_err("hostile_mvp_len",
        __raster_shaded(v_ok, f_ok, c_ok,
                        list(1, 0, 0, 0, 0, 1, 0, 0,
                             0, 0, 1, 0, 0, 0, 0),
                        0, 0, 64, 48, 0, 1),
        "invalid_mvp");
    total = total + 1;
    passed = passed + expect_err("hostile_mvp_elem",
        __raster_shaded(v_ok, f_ok, c_ok,
                        list(1, 0, 0, 0, 0, 1, 0, 0,
                             0, 0, 1, 0, 0, 0, 0, "x"),
                        0, 0, 64, 48, 0, 1),
        "invalid_mvp");
    total = total + 1;
    passed = passed + expect_err("hostile_mvp_type",
        __raster_shaded(v_ok, f_ok, c_ok, nil,
                        0, 0, 64, 48, 0, 1),
        "invalid_mvp");
    total = total + 1;
    passed = passed + expect_err("hostile_ox_frac",
        __raster_shaded(v_ok, f_ok, c_ok, m_ok,
                        0.5, 0, 64, 48, 0, 1),
        "invalid_viewport");
    total = total + 1;
    passed = passed + expect_err("hostile_ox_big",
        __raster_shaded(v_ok, f_ok, c_ok, m_ok,
                        100001, 0, 64, 48, 0, 1),
        "invalid_viewport");
    total = total + 1;
    passed = passed + expect_err("hostile_w_small",
        __raster_shaded(v_ok, f_ok, c_ok, m_ok,
                        0, 0, 15, 48, 0, 1),
        "invalid_viewport");
    total = total + 1;
    passed = passed + expect_err("hostile_w_big",
        __raster_shaded(v_ok, f_ok, c_ok, m_ok,
                        0, 0, 641, 48, 0, 1),
        "invalid_viewport");
    total = total + 1;
    passed = passed + expect_err("hostile_h_small",
        __raster_shaded(v_ok, f_ok, c_ok, m_ok,
                        0, 0, 64, 15, 0, 1),
        "invalid_viewport");
    total = total + 1;
    passed = passed + expect_err("hostile_h_big",
        __raster_shaded(v_ok, f_ok, c_ok, m_ok,
                        0, 0, 64, 481, 0, 1),
        "invalid_viewport");
    total = total + 1;
    passed = passed + expect_err("hostile_w_str",
        __raster_shaded(v_ok, f_ok, c_ok, m_ok,
                        0, 0, "64", 48, 0, 1),
        "invalid_viewport");
    total = total + 1;
    passed = passed + expect_err("hostile_bg_neg",
        __raster_shaded(v_ok, f_ok, c_ok, m_ok,
                        0, 0, 64, 48, -1, 1),
        "invalid_background");
    total = total + 1;
    passed = passed + expect_err("hostile_bg_big",
        __raster_shaded(v_ok, f_ok, c_ok, m_ok,
                        0, 0, 64, 48, 16777216, 1),
        "invalid_background");
    total = total + 1;
    passed = passed + expect_err("hostile_bg_frac",
        __raster_shaded(v_ok, f_ok, c_ok, m_ok,
                        0, 0, 64, 48, 1.5, 1),
        "invalid_background");
    total = total + 1;
    passed = passed + expect_err("hostile_cull_two",
        __raster_shaded(v_ok, f_ok, c_ok, m_ok,
                        0, 0, 64, 48, 0, 2),
        "invalid_cull");
    total = total + 1;
    passed = passed + expect_err("hostile_cull_bool",
        __raster_shaded(v_ok, f_ok, c_ok, m_ok,
                        0, 0, 64, 48, 0, true),
        "invalid_cull");
    total = total + 1;
    passed = passed + expect_err("hostile_geometry_huge",
        __raster_shaded(
            list(1e308, 0, 0, 0, 1, 0, 0, 0, 0),
            f_ok, c_ok, m_ok, 0, 0, 64, 48, 0, 1),
        "invalid_geometry");
    total = total + 1;
    passed = passed + expect_err("hostile_geometry_overflow",
        __raster_shaded(
            list(1e200, 0, 0, 0, 1, 0, 0, 0, 0),
            f_ok, c_ok,
            list(1e200, 0, 0, 0, 0, 1, 0, 0,
                 0, 0, 1, 0, 0, 0, 0, 1),
            0, 0, 64, 48, 0, 1),
        "invalid_geometry");

    print("RASTER", passed, total);
    if (passed == total) { return 0; }
    return 1;
}
'''

PE64_RASTER = r'''
fn main() -> int {
    let r: list = __raster_shaded(
        list(-1, -1, 0, 1, -1, 0, 0, 1, 0),
        list(0, 1, 2), list(255, 0, 0),
        list(1, 0, 0, 0, 0, 1, 0, 0,
             0, 0, 1, 0, 0, 0, 0, 1),
        0, 0, 64, 48, 0, 1);
    print(r[1]);
    return 0;
}
'''

S3_CLASSIC = r'''
import "std/scene3d.n3";
fn main() -> int {
    let camera: map = s3_camera(list(0, 0, 5), list(0, 0, 0),
                                 list(0, 1, 0), 55, 0.1, 100);
    let lights: list = list(
        s3_light_ambient(list(1, 1, 1), 0.3),
        s3_light_directional(list(-1, -2, -1),
                             list(1, 1, 1), 1));
    let cube: map = s3_node("cube", g3_cube(2)["value"],
        s3_mat_glossy(list(0.8, 0.3, 0.2)),
        list(0, 0, 0), list(0, 0.6, 0), list(1, 1, 1));
    let scene: map = s3_scene(camera, lights, list(cube),
                              list(0.1, 0.2, 0.3));
    let r: map = s3_render(scene, 0, 0, 64, 48);
    if (not r["ok"]) { print(r["error"]); return 1; }
    print(r["value"]["hash"], r["value"]["drawn"],
          r["value"]["pixels"]);
    return 0;
}
'''

CAPABILITIES_PROGRAM = r'''
capabilities;
fn main() -> int {
    let r: list = __raster_shaded(
        list(-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0),
        list(0, 1, 2, 0, 2, 3),
        list(255, 0, 0, 0, 255, 0),
        list(1, 0, 0, 0, 0, 1, 0, 0,
             0, 0, 1, 0, 0, 0, 0, 1),
        0, 0, 64, 48, 66051, 1);
    print(r[1], r[2], r[3], r[4], len(r[0]));
    return 0;
}
'''

ARITY_PROGRAM = r'''
fn main() -> int {
    let r: list = __raster_shaded(list(), list(), list());
    print(len(r));
    return 0;
}
'''


def build_and_run(tmp: pathlib.Path, name: str,
                  source: str) -> tuple[int, str, str]:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    generated = tmp / f"{name}.c"
    proc = subprocess.run(
        [str(runner.NOD3C), "--general", str(src),
         str(generated)],
        capture_output=True, text=True, env=runner.ENV,
        timeout=300)
    if proc.returncode != 0:
        return proc.returncode, proc.stdout, proc.stderr
    program = tmp / (name + runner.EXE)
    cc = runner.find_cc()
    if not cc or runner.cc_compile(cc, generated,
                                   program) != 0:
        return 2, "", "C compile failed"
    proc = subprocess.run([str(program)], capture_output=True,
                          text=True, cwd=tmp, timeout=300)
    return proc.returncode, proc.stdout, proc.stderr


def test_differential(tmp: pathlib.Path) -> None:
    print("differential vs g3_render_shaded:")
    rc, out, err = build_and_run(tmp, "raster_diff", PROGRAM)
    passes = [ln for ln in out.splitlines()
              if ln.startswith("PASS ")]
    fails = [ln for ln in out.splitlines()
             if ln.startswith("FAIL ")]
    summary = [ln for ln in out.splitlines()
               if ln.startswith("RASTER ")]
    for ln in passes:
        print(f"    {ln}")
    check("differential program exit 0", rc == 0,
          f"rc={rc} stderr={err[:300]}")
    check("no FAIL lines", not fails, "; ".join(fails[:5]))
    ok = False
    if summary:
        parts = summary[0].split()
        ok = (len(parts) == 3 and parts[1] == parts[2]
              and int(parts[2]) >= 60
              and len(passes) == int(parts[2]))
    check("all differential/hostile cases pass (>=60)", ok,
          f"summary={summary} passes={len(passes)}")


def test_compile_time(tmp: pathlib.Path) -> None:
    print("compile-time surface:")
    src = tmp / "raster_arity.n3"
    src.write_text(ARITY_PROGRAM, encoding="utf-8")
    proc = subprocess.run(
        [str(runner.NOD3C), "--check", str(src)],
        capture_output=True, text=True, env=runner.ENV,
        timeout=120)
    check("wrong arity is a compile-time error",
          proc.returncode != 0
          and "internal primitive arity" in proc.stderr,
          f"rc={proc.returncode} stderr={proc.stderr[:200]}")
    rc, out, err = build_and_run(tmp, "raster_caps",
                                 CAPABILITIES_PROGRAM)
    check("pure under capabilities; (no category needed)",
          rc == 0 and out.strip() == "2 96 3072 0 97",
          f"rc={rc} out={out.strip()!r} err={err[:200]}")


def test_pe64(tmp: pathlib.Path) -> None:
    print("PE64 boundary:")
    gcc = shutil.which("gcc")
    if not gcc:
        skip("pe64 refusal + classic s3_render",
             "gcc not available to build nod3c_unified")
        return
    unified = tmp / "nod3c_unified"
    proc = subprocess.run(
        [gcc, "-O1", "-std=gnu11", "-w",
         f"-I{ROOT / 'bench' / 'superare' / 'pe64_stub'}",
         f"-I{ROOT / 'include'}", f"-I{ROOT / 'src'}",
         str(ROOT / "src" / "nod3c_unified_entry.c"),
         str(ROOT / "src" / "nod3_typed_ir.c"),
         "-o", str(unified), "-lm"],
        capture_output=True, text=True, timeout=600)
    if proc.returncode != 0:
        skip("pe64 refusal + classic s3_render",
             f"unified build failed: {proc.stderr[:200]}")
        return
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    src = tmp / "pe64_raster.n3"
    src.write_text(PE64_RASTER, encoding="utf-8")
    exe = tmp / "pe64_raster.exe"
    proc = subprocess.run(
        [str(unified), "--ir79-native-auto-gc-aslr-unwind",
         str(src), str(exe)],
        capture_output=True, text=True, env=env, timeout=300)
    check("PE64 refuses __raster_shaded by name",
          proc.returncode != 0 and not exe.exists()
          and "__raster_shaded" in proc.stderr
          and "PE64" in proc.stderr,
          f"rc={proc.returncode} stderr={proc.stderr[:300]}")
    src = tmp / "s3_classic.n3"
    src.write_text(S3_CLASSIC, encoding="utf-8")
    exe = tmp / "s3_classic.exe"
    proc = subprocess.run(
        [str(unified), "--ir79-native-auto-gc-aslr-unwind",
         str(src), str(exe)],
        capture_output=True, text=True, env=env, timeout=300)
    check("classic s3_render still emits PE64",
          proc.returncode == 0 and exe.exists()
          and exe.stat().st_size > 0,
          f"rc={proc.returncode} stderr={proc.stderr[:300]}")


def test_freestanding(tmp: pathlib.Path) -> None:
    print("freestanding runtime:")
    if os.name == "nt":
        skip("freestanding raster", "Linux syscall board only")
        return
    src = tmp / "raster_caps.n3"
    src.write_text(CAPABILITIES_PROGRAM, encoding="utf-8")
    out = tmp / "raster_freestanding"
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3_embedded.py"),
         "build-freestanding", str(src),
         "--arena", "1048576", "--out", str(out)],
        capture_output=True, text=True, cwd=ROOT, timeout=300)
    if proc.returncode != 0:
        check("freestanding build", False,
              f"rc={proc.returncode} "
              f"stderr={proc.stderr[:300]} "
              f"stdout={proc.stdout[:200]}")
        return
    proc = subprocess.run([str(out)], capture_output=True,
                          text=True, cwd=tmp, timeout=60)
    check("freestanding raster result matches General",
          proc.returncode == 0
          and proc.stdout.strip() == "2 96 3072 0 97",
          f"rc={proc.returncode} out={proc.stdout.strip()!r} "
          f"err={proc.stderr[:200]}")


def main() -> int:
    if runner.ensure_compiler() != 0:
        print("nod3c unavailable")
        return 2
    with tempfile.TemporaryDirectory(
            prefix="nod3_raster_") as td:
        tmp = pathlib.Path(td)
        test_differential(tmp)
        test_compile_time(tmp)
        test_pe64(tmp)
        test_freestanding(tmp)
    print(f"\n{CHECKS - len(FAILURES)}/{CHECKS} checks passed"
          + (f", {len(SKIPS)} skipped" if SKIPS else ""))
    if FAILURES:
        print("FAILURES:", ", ".join(FAILURES))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
