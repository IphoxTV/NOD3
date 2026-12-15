#!/usr/bin/env python3
"""Integration tests for std/scene3d.n3 (docs/scene3d.md).

    python3 tests/scene3d_integration.py

Builds and runs one NOD3 program through tools/nod3.py (twice:
render hashes must be identical across runs). Shading is
checked against an independent Python implementation of the
documented standard-material formula (GGX / Smith-Schlick /
Schlick, ambient F0 term, point attenuation), rendered pixels
against the same oracle plus fog/exposure/rounding, occlusion
by node-order swaps and crossing quads (one z-buffer, not
painter's order), validation by a hostile table (error name +
repair field/problem), and the gfx3d extension by exact
face-color passthrough plus the pre-existing blocco A/B unit
programs, whose flat-scene hash anchors must not move.
Exit 0 = all checks passed.
"""
from __future__ import annotations

import math
import os
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
FAILURES: list[str] = []
CHECKS = 0


def check(name: str, ok: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    if ok:
        print(f"  ok   {name}")
    else:
        FAILURES.append(name)
        print(f"  FAIL {name} {detail}")


def close(a: float, b: float, tol: float = 1e-9) -> bool:
    return abs(a - b) <= tol * max(1.0, abs(b))


# ------------------------------------------------------------------
# Independent oracle: the formula documented in docs/scene3d.md,
# re-derived here, not transliterated from the NOD3 code layout.
# ------------------------------------------------------------------

def _sub(a, b):
    return [a[i] - b[i] for i in range(3)]


def _dot(a, b):
    return sum(a[i] * b[i] for i in range(3))


def _norm(a):
    length = math.sqrt(_dot(a, a))
    if length < 1e-7:
        return [0.0, 0.0, 0.0]
    return [x / length for x in a]


def oracle_shade(mat, lights, normal, point, eye):
    albedo = mat["albedo"]
    metallic = mat.get("metallic", 0.0)
    rough = max(mat.get("roughness", 0.8), 0.04)
    emissive = mat.get("emissive", [0, 0, 0])
    emissive_i = mat.get("emissive_intensity", 1.0)
    alpha = rough * rough
    alpha2 = alpha * alpha
    diffuse_albedo = [albedo[i] * (1 - metallic) for i in range(3)]
    f0 = [0.04 * (1 - metallic) + albedo[i] * metallic
          for i in range(3)]
    ambient = [0.0, 0.0, 0.0]
    for light in lights:
        if light["kind"] == "ambient":
            for i in range(3):
                ambient[i] += (light.get("color", [1, 1, 1])[i]
                               * light.get("intensity", 1.0))
    out = [emissive[i] * emissive_i
           + (diffuse_albedo[i] + f0[i]) * ambient[i]
           for i in range(3)]
    n = _norm(normal)
    if math.sqrt(_dot(n, n)) < 0.5:
        return out
    v = _norm(_sub(eye, point))
    if _dot(n, v) < 0:
        n = [-x for x in n]
    ndotv = max(_dot(n, v), 0.0)
    k = (rough + 1) ** 2 / 8
    for light in lights:
        if light["kind"] == "directional":
            d = light["direction"]
            l = _norm([-d[0], -d[1], -d[2]])
            attenuation = 1.0
        elif light["kind"] == "point":
            to_light = _sub(light["position"], point)
            dist = math.sqrt(_dot(to_light, to_light))
            if dist < 1e-7:
                continue
            l = [x / dist for x in to_light]
            rng = light.get("range", 0.0)
            if rng > 0:
                if dist >= rng:
                    attenuation = 0.0
                else:
                    attenuation = ((1 - dist / rng)
                                   ** light.get("decay", 1.0))
            else:
                attenuation = 1.0
        else:
            continue
        if attenuation <= 0:
            continue
        ndotl = _dot(n, l)
        if ndotl <= 0:
            continue
        h_raw = [l[i] + v[i] for i in range(3)]
        if math.sqrt(_dot(h_raw, h_raw)) <= 1e-7:
            continue
        h = _norm(h_raw)
        ndoth = max(_dot(n, h), 0.0)
        vdoth = max(_dot(v, h), 0.0)
        denom = ndoth * ndoth * (alpha2 - 1) + 1
        dist_ggx = alpha2 / (math.pi * denom * denom)
        g_l = ndotl / (ndotl * (1 - k) + k)
        g_v = ndotv / (ndotv * (1 - k) + k) if ndotv > 0 else 0.0
        spec_factor = (math.pi * dist_ggx * g_l * g_v
                       / (4 * ndotl * ndotv)) if ndotv > 0 else 0.0
        fresnel_pow = (1 - vdoth) ** 5
        for i in range(3):
            fresnel = f0[i] + (1 - f0[i]) * fresnel_pow
            radiance = (light.get("color", [1, 1, 1])[i]
                        * light.get("intensity", 1.0) * attenuation)
            out[i] += radiance * ndotl * (
                diffuse_albedo[i] + spec_factor * fresnel)
    return out


def to_byte(c: float) -> int:
    return math.floor(min(1.0, max(0.0, c)) * 255 + 0.5)


# Shade cases: (label, material, lights, normal, point, eye).
# The NOD3 calls are generated from this same data.
SHADE_CASES = [
    ("ambient_only",
     {"albedo": [0.8, 0.2, 0.1], "roughness": 0.9, "metallic": 0},
     [{"kind": "ambient", "color": [1, 0.9, 0.8],
       "intensity": 0.3}],
     [0, 0, 1], [0, 0, 0], [0, 0, 5]),
    ("dir_headon",
     {"albedo": [1, 0, 0], "roughness": 0.95, "metallic": 0},
     [{"kind": "directional", "direction": [0, 0, -1],
       "color": [1, 1, 1], "intensity": 1}],
     [0, 0, 1], [0, 0, 0], [0, 0, 5]),
    ("dir_angle_glossy",
     {"albedo": [0.1, 0.3, 0.9], "roughness": 0.25,
      "metallic": 0},
     [{"kind": "directional", "direction": [-0.5, -1, -0.5],
       "color": [1, 0.95, 0.9], "intensity": 1.4}],
     [0, 0, 1], [0, 0, 0], [1, 1, 5]),
    ("metal_gold",
     {"albedo": [1.0, 0.71, 0.29], "roughness": 0.3,
      "metallic": 1},
     [{"kind": "ambient", "color": [1, 1, 1], "intensity": 0.2},
      {"kind": "directional", "direction": [-1, -2, -1],
       "color": [1, 1, 1], "intensity": 1.2}],
     [0.3, 0.5, 0.8124038404635961], [0, 0, 0], [0, 1, 5]),
    ("metal_rough",
     {"albedo": [0.56, 0.57, 0.58], "roughness": 1,
      "metallic": 1},
     [{"kind": "directional", "direction": [0, -1, -1],
       "color": [0.9, 0.9, 1], "intensity": 2}],
     [0, 0, 1], [0, 0, 0], [2, 0, 5]),
    ("point_close",
     {"albedo": [0.7, 0.7, 0.7], "roughness": 0.6,
      "metallic": 0},
     [{"kind": "point", "position": [1, 2, 3],
       "color": [1, 0.8, 0.6], "intensity": 1.5,
       "range": 10, "decay": 1}],
     [0, 0, 1], [0, 0, 0], [0, 0, 5]),
    ("point_beyond_range",
     {"albedo": [0.7, 0.2, 0.2], "roughness": 0.6,
      "metallic": 0, "emissive": [0.1, 0, 0],
      "emissive_intensity": 2},
     [{"kind": "ambient", "color": [1, 1, 1],
       "intensity": 0.1},
      {"kind": "point", "position": [0, 0, 30],
       "color": [1, 1, 1], "intensity": 3,
       "range": 10, "decay": 1}],
     [0, 0, 1], [0, 0, 0], [0, 0, 5]),
    ("point_no_cutoff_decay",
     {"albedo": [0.2, 0.8, 0.3], "roughness": 0.4,
      "metallic": 0.2},
     [{"kind": "point", "position": [3, 0, 4],
       "color": [1, 1, 1], "intensity": 1,
       "range": 0, "decay": 2}],
     [0, 0, 1], [0, 0, 0], [0, 0, 5]),
    ("point_decay2",
     {"albedo": [0.9, 0.9, 0.9], "roughness": 0.5,
      "metallic": 0},
     [{"kind": "point", "position": [0, 0, 2],
       "color": [1, 1, 1], "intensity": 1,
       "range": 4, "decay": 2}],
     [0, 0, 1], [0, 0, 0], [0, 0, 5]),
    ("emissive_only",
     {"albedo": [0, 0, 0], "roughness": 1, "metallic": 0,
      "emissive": [0.2, 0.5, 1.0], "emissive_intensity": 1.5},
     [],
     [0, 0, 1], [0, 0, 0], [0, 0, 5]),
    ("backface_flip",
     {"albedo": [1, 0, 0], "roughness": 0.95, "metallic": 0},
     [{"kind": "directional", "direction": [0, 0, -1],
       "color": [1, 1, 1], "intensity": 1}],
     [0, 0, -1], [0, 0, 0], [0, 0, 5]),
    ("zero_normal",
     {"albedo": [0.5, 0.5, 0.5], "roughness": 0.5,
      "metallic": 0, "emissive": [0, 0.3, 0]},
     [{"kind": "ambient", "color": [1, 1, 1],
       "intensity": 0.4},
      {"kind": "directional", "direction": [0, 0, -1],
       "color": [1, 1, 1], "intensity": 2}],
     [0, 0, 0], [0, 0, 0], [0, 0, 5]),
    ("grazing",
     {"albedo": [0.3, 0.3, 0.35], "roughness": 0.15,
      "metallic": 0},
     [{"kind": "directional", "direction": [-1, 0, -0.2],
       "color": [1, 1, 1], "intensity": 1}],
     [0, 0, 1], [0, 0, 0], [5, 0, 0.5]),
    ("roughness_zero_clamp",
     {"albedo": [0.9, 0.9, 0.9], "roughness": 0,
      "metallic": 0},
     [{"kind": "directional", "direction": [0, 0, -1],
       "color": [1, 1, 1], "intensity": 1}],
     [0, 0, 1], [0, 0, 0], [0, 0, 5]),
    ("combo",
     {"albedo": [0.4, 0.6, 0.2], "roughness": 0.45,
      "metallic": 0.6, "emissive": [0.05, 0.02, 0]},
     [{"kind": "ambient", "color": [0.8, 0.85, 1],
       "intensity": 0.15},
      {"kind": "directional", "direction": [-2, -3, -1],
       "color": [1, 0.98, 0.92], "intensity": 1.1},
      {"kind": "point", "position": [2, 1, 3],
       "color": [1, 0.6, 0.4], "intensity": 0.8,
       "range": 8, "decay": 1.5},
      {"kind": "point", "position": [-3, 2, 1],
       "color": [0.4, 0.6, 1], "intensity": 0.7,
       "range": 0, "decay": 1}],
     [0.2672612419124244, 0.5345224838248488,
      0.8017837257372732], [0.5, -0.5, 0], [1, 2, 6]),
    ("light_behind",
     {"albedo": [0.8, 0.8, 0.8], "roughness": 0.8,
      "metallic": 0},
     [{"kind": "directional", "direction": [0, 0, 1],
       "color": [1, 1, 1], "intensity": 2}],
     [0, 0, 1], [0, 0, 0], [0, 0, 5]),
]


def _num(x) -> str:
    return repr(float(x))


def _vec(v) -> str:
    return "list(" + ", ".join(_num(x) for x in v) + ")"


def shade_program() -> str:
    lines = []
    for label, mat, lights, normal, point, eye in SHADE_CASES:
        emissive = mat.get("emissive", [0, 0, 0])
        lines.append(
            f'    let mat_{label}: map = s3_material_standard('
            f'{_vec(mat["albedo"])}, '
            f'{_num(mat.get("roughness", 0.8))}, '
            f'{_num(mat.get("metallic", 0))}, '
            f'{_vec(emissive)}, '
            f'{_num(mat.get("emissive_intensity", 1.0))});')
        light_exprs = []
        for light in lights:
            if light["kind"] == "ambient":
                light_exprs.append(
                    "s3_light_ambient("
                    f'{_vec(light.get("color", [1, 1, 1]))}, '
                    f'{_num(light.get("intensity", 1.0))})')
            elif light["kind"] == "directional":
                light_exprs.append(
                    "s3_light_directional("
                    f'{_vec(light["direction"])}, '
                    f'{_vec(light.get("color", [1, 1, 1]))}, '
                    f'{_num(light.get("intensity", 1.0))})')
            else:
                light_exprs.append(
                    "s3_light_point("
                    f'{_vec(light["position"])}, '
                    f'{_vec(light.get("color", [1, 1, 1]))}, '
                    f'{_num(light.get("intensity", 1.0))}, '
                    f'{_num(light.get("range", 0.0))}, '
                    f'{_num(light.get("decay", 1.0))})')
        lines.append(
            f'    show_shade("{label}", s3_shade_point('
            f'mat_{label}, list({", ".join(light_exprs)}), '
            f'{_vec(normal)}, {_vec(point)}, {_vec(eye)}));')
    return "\n".join(lines)


PROGRAM = r'''
import "std/scene3d.n3";

fn b2i(b: bool) -> int { if (b) { return 1; } return 0; }

fn show_shade(label: str, r: map) -> nil {
    if (r["ok"]) {
        print("S", label, r["value"][0], r["value"][1],
              r["value"][2]);
    } else {
        print("S", label, "ERR", r["error"]);
    }
    return nil;
}

fn show_err(label: str, r: map) -> nil {
    if (r["ok"]) {
        print("X", label, "OK", 0, "-", "-");
        return nil;
    }
    if (not has(r, "repairs")) {
        print("X", label, r["error"], 0, "-", "-");
        return nil;
    }
    var fields: str = "";
    var problems: str = "";
    var i: int = 0;
    while (i < len(r["repairs"])) {
        if (i > 0) { fields = fields + ","; }
        if (i > 0) { problems = problems + ","; }
        fields = fields + r["repairs"][i]["field"];
        problems = problems + r["repairs"][i]["problem"];
        i = i + 1;
    }
    if (fields == "") { fields = "-"; }
    if (problems == "") { problems = "-"; }
    print("X", label, r["error"], len(r["repairs"]), fields,
          problems);
    return nil;
}

fn show_render(label: str, r: map) -> nil {
    if (not r["ok"]) {
        print("R", label, "ERR", r["error"]);
        return nil;
    }
    let v: map = r["value"];
    print("R", label, v["hash"], v["pixels"], v["drawn"],
          v["triangles"], v["spans"], v["clipped"], v["nodes"],
          v["nodes_total"], v["lights"]);
    return nil;
}

fn pixel_at(commands: list, x: int, y: int) -> list {
    var color: list = list(-1, -1, -1);
    var i: int = 0;
    while (i < len(commands)) {
        let c: list = commands[i];
        if (x >= c[1] and x < c[1] + c[3] and
            y >= c[2] and y < c[2] + c[4]) {
            color = list(c[5], c[6], c[7]);
        }
        i = i + 1;
    }
    return color;
}

fn show_pixel(label: str, r: map, x: int, y: int) -> nil {
    if (not r["ok"]) {
        print("P", label, -1, -1, -1);
        return nil;
    }
    let c: list = pixel_at(r["value"]["commands"], x, y);
    print("P", label, c[0], c[1], c[2]);
    return nil;
}

fn same_render(a: map, b: map) -> bool {
    if (not a["ok"] or not b["ok"]) { return false; }
    let x: map = a["value"];
    let y: map = b["value"];
    return x["hash"] == y["hash"] and
        x["triangles"] == y["triangles"] and
        x["drawn"] == y["drawn"] and
        x["spans"] == y["spans"] and
        x["pixels"] == y["pixels"] and
        x["clipped"] == y["clipped"] and
        x["nodes"] == y["nodes"] and
        x["nodes_total"] == y["nodes_total"] and
        x["lights"] == y["lights"] and
        len(x["commands"]) == len(y["commands"]);
}

fn show_compiled(label: str, scene: map, w: int, h: int,
                 cull: bool) -> nil {
    let classic: map = s3_render_ex(scene, 0, 0, w, h, cull);
    let compiled: map = s3_compile(scene);
    if (not compiled["ok"]) {
        print("C", label, 0, compiled["error"]);
        return nil;
    }
    let fast: map = s3_render_compiled(compiled["value"],
                                       nil, 0, 0, w, h, cull);
    var hash: any = "err";
    if (fast["ok"]) { hash = fast["value"]["hash"]; }
    print("C", label, b2i(same_render(classic, fast)), hash);
    return nil;
}

fn quad_mesh(half_w: num, half_h: num) -> map {
    let built: map = g3_mesh(
        list(list(0 - half_w, 0 - half_h, 0),
             list(half_w, 0 - half_h, 0),
             list(half_w, half_h, 0),
             list(0 - half_w, half_h, 0)),
        list(list(0, 1, 2, 200, 100, 50),
             list(0, 2, 3, 200, 100, 50)));
    return built["value"];
}

fn emissive_node(name: str, mesh: map, color: list,
                 position: list, rotation: list) -> map {
    return s3_node(name, mesh, s3_mat_emissive(color, 1),
                   position, rotation, list(1, 1, 1));
}

fn scene_of(nodes: list, lights: list, bg: list, fog: any,
            exposure: num) -> map {
    let camera: map = s3_camera(list(0, 0, 5), list(0, 0, 0),
                                 list(0, 1, 0), 55, 0.1, 100);
    return s3_scene_ex(camera, lights, nodes, bg, fog,
                       exposure);
}

fn fresh_scene() -> map {
    let camera: map = s3_camera(list(0, 0, 5), list(0, 0, 0),
                                 list(0, 1, 0), 55, 0.1, 100);
    let lights: list = list(
        s3_light_ambient(list(1, 1, 1), 0.3),
        s3_light_directional(list(-1, -2, -1), list(1, 1, 1),
                             1));
    let cube: map = s3_node("cube", g3_cube(2)["value"],
        s3_mat_glossy(list(0.8, 0.3, 0.2)),
        list(0, 0, 0), list(0, 0.6, 0), list(1, 1, 1));
    return s3_scene(camera, lights, list(cube),
                    list(0.1, 0.2, 0.3));
}

fn quad_scene(fog: any, exposure: num) -> map {
    let node: map = s3_node("quad", quad_mesh(1, 1),
        s3_mat_matte(list(0.5, 0.25, 0.125)),
        list(0, 0, 0), list(0, 0, 0), list(1, 1, 1));
    let lights: list = list(
        s3_light_ambient(list(1, 1, 1), 0.4));
    return scene_of(list(node), lights, list(0.1, 0.2, 0.3),
                    fog, exposure);
}

fn main() -> int {
    # ---- shading oracle cases (generated) ----
__SHADE_CASES__

    # ---- exact rendered pixels vs oracle ----
    let plain: map = s3_render(quad_scene(nil, 1), 0, 0, 64, 64);
    show_render("quad_plain", plain);
    show_pixel("quad_plain_center", plain, 40, 24);
    show_pixel("quad_plain_corner", plain, 2, 2);
    let fog_lin: map = s3_render(
        quad_scene(s3_fog_linear(list(1, 1, 1), 0, 10), 1),
        0, 0, 64, 64);
    show_pixel("quad_fog_linear", fog_lin, 40, 24);
    let fog_exp: map = s3_render(
        quad_scene(s3_fog_exp2(list(1, 1, 1), 0.1), 1),
        0, 0, 64, 64);
    show_pixel("quad_fog_exp2", fog_exp, 40, 24);
    let exposed: map = s3_render(quad_scene(nil, 2), 0, 0,
                                 64, 64);
    show_pixel("quad_exposure2", exposed, 40, 24);
    show_pixel("quad_exposure2_bg", exposed, 2, 2);
    # Fully fogged face == background clear, even at
    # exposure 2 with posterize: fog color is display-space
    # and the clear byte is posterized the same way.
    var fog_full_scene: map = quad_scene(
        s3_fog_linear(list(0.1, 0.2, 0.3), 0, 1), 2);
    set(fog_full_scene, "posterize", 32);
    let fog_full: map = s3_render(fog_full_scene, 0, 0,
                                  64, 64);
    show_pixel("quad_fog_full_center", fog_full, 40, 24);
    show_pixel("quad_fog_full_corner", fog_full, 2, 2);

    # ---- occlusion: order swap + crossing quads ----
    let near_node: map = emissive_node("near",
        quad_mesh(0.8, 0.8), list(1, 0, 0),
        list(0, 0, 1), list(0, 0, 0));
    let far_node: map = emissive_node("far",
        quad_mesh(1.5, 1.5), list(0, 1, 0),
        list(0, 0, -1), list(0, 0, 0));
    let occ_a: map = s3_render(
        scene_of(list(near_node, far_node), list(),
                 list(0, 0, 0), nil, 1), 0, 0, 64, 64);
    let occ_b: map = s3_render(
        scene_of(list(far_node, near_node), list(),
                 list(0, 0, 0), nil, 1), 0, 0, 64, 64);
    show_render("occ_a", occ_a);
    show_render("occ_b", occ_b);
    show_pixel("occ_center", occ_a, 32, 32);
    show_pixel("occ_ring", occ_a, 18, 32);
    let cross_red: map = emissive_node("red",
        quad_mesh(1.5, 1), list(1, 0, 0),
        list(0, 0, 0), list(0, 0.7, 0));
    let cross_green: map = emissive_node("green",
        quad_mesh(1.5, 1), list(0, 1, 0),
        list(0, 0, 0), list(0, -0.7, 0));
    let cross_a: map = s3_render(
        scene_of(list(cross_red, cross_green), list(),
                 list(0, 0, 0), nil, 1), 0, 0, 128, 96);
    let cross_b: map = s3_render(
        scene_of(list(cross_green, cross_red), list(),
                 list(0, 0, 0), nil, 1), 0, 0, 128, 96);
    show_render("cross_a", cross_a);
    show_render("cross_b", cross_b);
    show_pixel("cross_left", cross_a, 44, 48);
    show_pixel("cross_right", cross_a, 84, 48);

    # ---- empty / invisible / mirrored ----
    let empty_r: map = s3_render(
        scene_of(list(), list(), list(0.1, 0.2, 0.3), nil, 1),
        0, 0, 64, 64);
    show_render("empty", empty_r);
    show_pixel("empty_corner", empty_r, 32, 32);
    var hidden: map = fresh_scene();
    set(hidden["nodes"][0], "visible", false);
    show_render("invisible", s3_render(hidden, 0, 0, 64, 64));
    show_render("visible", s3_render(fresh_scene(), 0, 0,
                                     64, 64));
    let mirror_node: map = s3_node("mirror",
        g3_cube(2)["value"],
        s3_mat_glossy(list(0.8, 0.3, 0.2)),
        list(0, 0, 0), list(0, 0.6, 0), list(-1, 1, 1));
    let mirror_scene: map = scene_of(list(mirror_node),
        list(s3_light_ambient(list(1, 1, 1), 0.5)),
        list(0, 0, 0), nil, 1);
    show_render("mirrored", s3_render(mirror_scene, 0, 0,
                                      64, 64));
    let normal_node: map = s3_node("normal",
        g3_cube(2)["value"],
        s3_mat_glossy(list(0.8, 0.3, 0.2)),
        list(0, 0, 0), list(0, 0.6, 0), list(1, 1, 1));
    let normal_scene: map = scene_of(list(normal_node),
        list(s3_light_ambient(list(1, 1, 1), 0.5)),
        list(0, 0, 0), nil, 1);
    show_render("unmirrored", s3_render(normal_scene, 0, 0,
                                        64, 64));

    # ---- ground + grid + determinism scene ----
    let ground: map = s3_ground_node("ground", 10,
        list(0.3, 0.3, 0.32))["value"];
    let grid: map = s3_grid_node("grid", 10, 4,
        list(0.5, 0.55, 0.6))["value"];
    let gg_camera: map = s3_camera(list(0, 4, 6),
        list(0, 0, 0), list(0, 1, 0), 55, 0.1, 100);
    let gg_lights: list = list(
        s3_light_ambient(list(1, 1, 1), 0.3),
        s3_light_directional(list(-1, -2, -1), list(1, 1, 1),
                             1));
    let gg_scene: map = s3_scene(gg_camera, gg_lights,
        list(ground, grid), list(0.05, 0.07, 0.1));
    show_render("ground_grid", s3_render(gg_scene, 0, 0,
                                         160, 120));
    print("D", "ground_grid", s3_describe(gg_scene)["value"]);
    let det_cube: map = s3_node("cube", g3_cube(2)["value"],
        s3_mat_glossy(list(0.8, 0.3, 0.2)),
        list(0, 1, 0), list(0, 0.6, 0), list(1, 1, 1));
    let ball_mesh: map = g3_sphere(0.8, 12, 18,
        list(255, 255, 255))["value"];
    let det_ball: map = s3_node("ball", ball_mesh,
        s3_mat_metal(list(0.9, 0.85, 0.8), 0.3),
        list(1.8, 0.8, 0.5), list(0, 0, 0), list(1, 1, 1));
    let det_lights: list = list(
        s3_light_ambient(list(1, 1, 1), 0.25),
        s3_light_directional(list(-1, -2, -1), list(1, 1, 1),
                             1),
        s3_light_point(list(2, 3, 2), list(1, 0.8, 0.6), 1,
                       12, 1));
    let det_scene: map = s3_scene_ex(gg_camera, det_lights,
        list(ground, grid, det_cube, det_ball),
        list(0.05, 0.07, 0.1),
        s3_fog_linear(list(0.05, 0.07, 0.1), 8, 40), 1);
    show_render("det_a", s3_render(det_scene, 0, 0, 160, 120));
    show_render("det_b", s3_render(det_scene, 0, 0, 160, 120));
    print("D", "det", s3_describe(det_scene)["value"]);

    # ---- compiled scene: identical to classic ----
    show_compiled("cube", fresh_scene(), 64, 64, true);
    show_compiled("cube_nocull", fresh_scene(), 64, 64, false);
    show_compiled("det_fog_point_metal", det_scene, 160, 120,
                  true);
    show_compiled("det_nocull", det_scene, 160, 120, false);
    show_compiled("ground_grid", gg_scene, 160, 120, true);
    show_compiled("mirrored", mirror_scene, 64, 64, true);
    show_compiled("mirrored_nocull", mirror_scene, 64, 64,
                  false);
    show_compiled("invisible", hidden, 64, 64, true);
    show_compiled("empty",
        scene_of(list(), list(), list(0.1, 0.2, 0.3), nil, 1),
        64, 64, true);
    show_compiled("fog_exp2_exposure",
        quad_scene(s3_fog_exp2(list(1, 1, 1), 0.1), 2),
        64, 64, true);
    show_compiled("crossing_nocull",
        scene_of(list(cross_red, cross_green), list(),
                 list(0, 0, 0), nil, 1), 128, 96, false);
    # Camera override: compiled once, moved camera per render
    # must equal the classic render of the moved-camera scene.
    let cam_compiled: map = s3_compile(fresh_scene());
    let moved_cam: map = s3_camera(list(3, 2, 4),
        list(0, 0, 0), list(0, 1, 0), 55, 0.1, 100);
    var moved_scene: map = fresh_scene();
    set(moved_scene, "camera", moved_cam);
    let cam_fast: map = s3_render_compiled(
        cam_compiled["value"], moved_cam, 0, 0, 64, 64, true);
    print("C", "camera_override",
          b2i(same_render(
              s3_render(moved_scene, 0, 0, 64, 64), cam_fast)),
          cam_fast["value"]["hash"]);
    # set_transform: move/rotate, mirrored flip and back, each
    # step compared with the classic scene carrying the same
    # node matrix.
    let move_compiled: map = s3_compile(fresh_scene());
    let move_m: list = g3_mat_mul(
        g3_translate(0.5, -0.25, 0.5), g3_rot_y(1.1));
    let move_r: map = s3_compiled_set_transform(
        move_compiled["value"], "cube", move_m);
    var move_node: map = s3_node_matrix("cube",
        g3_cube(2)["value"],
        s3_mat_glossy(list(0.8, 0.3, 0.2)), move_m);
    var move_scene: map = fresh_scene();
    set(move_scene, "nodes", list(move_node));
    let move_fast: map = s3_render_compiled(
        move_compiled["value"], nil, 0, 0, 64, 64, true);
    print("C", "set_transform_move",
          b2i(move_r["ok"] and same_render(
              s3_render(move_scene, 0, 0, 64, 64), move_fast)),
          move_fast["value"]["hash"]);
    let mirror_m: list = g3_mat_mul(g3_rot_y(0.6),
                                    g3_scale(-1, 1, 1));
    let mirror_r: map = s3_compiled_set_transform(
        move_compiled["value"], "cube", mirror_m);
    let mirror_fast: map = s3_render_compiled(
        move_compiled["value"], nil, 0, 0, 64, 64, true);
    var mirror_classic: map = fresh_scene();
    set(mirror_classic, "nodes", list(s3_node_matrix("cube",
        g3_cube(2)["value"],
        s3_mat_glossy(list(0.8, 0.3, 0.2)), mirror_m)));
    print("C", "set_transform_mirrored",
          b2i(mirror_r["ok"] and same_render(
              s3_render(mirror_classic, 0, 0, 64, 64),
              mirror_fast)),
          mirror_fast["value"]["hash"]);
    let back_r: map = s3_compiled_set_transform(
        move_compiled["value"], "cube", g3_rot_y(0.6));
    let back_fast: map = s3_render_compiled(
        move_compiled["value"], nil, 0, 0, 64, 64, true);
    var back_classic: map = fresh_scene();
    set(back_classic, "nodes", list(s3_node_matrix("cube",
        g3_cube(2)["value"],
        s3_mat_glossy(list(0.8, 0.3, 0.2)), g3_rot_y(0.6))));
    print("C", "set_transform_unmirrored",
          b2i(back_r["ok"] and same_render(
              s3_render(back_classic, 0, 0, 64, 64),
              back_fast)),
          back_fast["value"]["hash"]);
    # Invisible node: set_transform is a defined ok and the
    # frame does not change.
    let hidden_compiled: map = s3_compile(hidden);
    let hidden_before: map = s3_render_compiled(
        hidden_compiled["value"], nil, 0, 0, 64, 64, true);
    let hidden_r: map = s3_compiled_set_transform(
        hidden_compiled["value"], "cube", move_m);
    let hidden_after: map = s3_render_compiled(
        hidden_compiled["value"], nil, 0, 0, 64, 64, true);
    print("C", "set_transform_invisible",
          b2i(hidden_r["ok"] and
              same_render(hidden_before, hidden_after)),
          hidden_after["value"]["hash"]);
    # Compiled-path errors.
    var bad_scene: map = fresh_scene();
    set(bad_scene["nodes"][0]["material"], "roughness", 2);
    show_err("compile_invalid", s3_compile(bad_scene));
    show_err("compiled_forged", s3_render_compiled(
        map(), nil, 0, 0, 64, 64, true));
    show_err("compiled_viewport", s3_render_compiled(
        cam_compiled["value"], nil, 0, 0, 8, 64, true));
    show_err("compiled_bad_camera", s3_render_compiled(
        cam_compiled["value"],
        s3_camera(list(0, 0, 5), list(0, 0, 5), list(0, 1, 0),
                  55, 0.1, 100), 0, 0, 64, 64, true));
    show_err("set_transform_unknown",
        s3_compiled_set_transform(cam_compiled["value"],
                                  "nope", move_m));
    show_err("set_transform_short",
        s3_compiled_set_transform(cam_compiled["value"],
                                  "cube", list(1, 0, 0)));
    show_err("set_transform_range",
        s3_compiled_set_transform(cam_compiled["value"],
            "cube",
            list(2000000, 0, 0, 0, 0, 1, 0, 0,
                 0, 0, 1, 0, 0, 0, 0, 1)));

    # ---- shadows, procedural textures, posterize ----
    # Ground subdivided by hand (4x4 quads) so per-face shadow
    # factors have somewhere to land; a cube floats over it
    # under a steep directional light.
    var gverts: list = list();
    var gfaces: list = list();
    var gz: int = 0;
    while (gz <= 4) {
        var gx: int = 0;
        while (gx <= 4) {
            push(gverts, list(gx * 2 - 4, 0, gz * 2 - 4));
            gx = gx + 1;
        }
        gz = gz + 1;
    }
    gz = 0;
    while (gz < 4) {
        var gx2: int = 0;
        while (gx2 < 4) {
            let a: int = gz * 5 + gx2;
            push(gfaces, list(a, a + 5, a + 6, 255, 255, 255));
            push(gfaces, list(a, a + 6, a + 1, 255, 255, 255));
            gx2 = gx2 + 1;
        }
        gz = gz + 1;
    }
    let shadow_ground: map = s3_node_shadow(s3_node("ground",
        g3_mesh(gverts, gfaces)["value"],
        s3_mat_textured(s3_mat_matte(list(0.7, 0.7, 0.7)),
            "checker", 0.5, list(0.4, 0.4, 0.4), 0.5),
        list(0, 0, 0), list(0, 0, 0), list(1, 1, 1)),
        false, true);
    let shadow_cube: map = s3_node("cube", g3_cube(2)["value"],
        s3_mat_glossy(list(0.8, 0.3, 0.2)),
        list(0, 2, 0), list(0, 0.4, 0), list(1, 1, 1));
    let shadow_lights: list = list(
        s3_light_ambient(list(1, 1, 1), 0.25),
        s3_light_directional(list(0.3, -1, 0.2),
                             list(1, 1, 1), 1.2));
    let shadow_cam: map = s3_camera(list(0, 6, 9),
        list(0, 0, 0), list(0, 1, 0), 55, 0.1, 100);
    var shadow_scene: map = s3_scene_full(shadow_cam,
        shadow_lights, list(shadow_ground, shadow_cube),
        list(0.1, 0.2, 0.3), nil, 1,
        s3_shadows(0.7, 0.03, 0.15));
    set(shadow_scene, "posterize", 32);
    show_compiled("shadow_texture_posterize", shadow_scene,
                  160, 120, true);
    let shadow_render: map = s3_render(shadow_scene, 0, 0,
                                       160, 120);
    var lit_scene: map = s3_scene_full(shadow_cam,
        shadow_lights, list(shadow_ground, shadow_cube),
        list(0.1, 0.2, 0.3), nil, 1, nil);
    set(lit_scene, "posterize", 32);
    let lit_render: map = s3_render(lit_scene, 0, 0, 160, 120);
    print("F", "shadow_faces",
          shadow_render["value"]["shadowed_faces"],
          b2i(shadow_render["value"]["hash"] !=
              lit_render["value"]["hash"]));
    # cast_shadow=false on the cube: nothing is shadowed and
    # the frame equals the no-shadows frame.
    let ghost_cube: map = s3_node_shadow(s3_node("cube",
        g3_cube(2)["value"],
        s3_mat_glossy(list(0.8, 0.3, 0.2)),
        list(0, 2, 0), list(0, 0.4, 0), list(1, 1, 1)),
        false, true);
    var ghost_scene: map = s3_scene_full(shadow_cam,
        shadow_lights, list(shadow_ground, ghost_cube),
        list(0.1, 0.2, 0.3), nil, 1,
        s3_shadows(0.7, 0.03, 0.15));
    set(ghost_scene, "posterize", 32);
    let ghost_render: map = s3_render(ghost_scene, 0, 0,
                                      160, 120);
    print("F", "shadow_cast_off",
          ghost_render["value"]["shadowed_faces"],
          b2i(ghost_render["value"]["hash"] ==
              lit_render["value"]["hash"]));
    # Stale + rebake: move the caster, stale flips, rebake
    # clears it and matches the classic moved scene.
    let sh_compiled: map = s3_compile(shadow_scene);
    let sh_before: map = s3_render_compiled(
        sh_compiled["value"], nil, 0, 0, 160, 120, true);
    let cube_m: list = s3_trs_matrix(list(2, 2, 0),
        list(0, 0.4, 0), list(1, 1, 1));
    let sh_move: map = s3_compiled_set_transform(
        sh_compiled["value"], "cube", cube_m);
    let sh_stale: map = s3_render_compiled(
        sh_compiled["value"], nil, 0, 0, 160, 120, true);
    let sh_rebake: map = s3_compiled_rebake_shadows(
        sh_compiled["value"]);
    let sh_after: map = s3_render_compiled(
        sh_compiled["value"], nil, 0, 0, 160, 120, true);
    var moved_shadow_scene: map = s3_scene_full(shadow_cam,
        shadow_lights,
        list(shadow_ground, s3_node_matrix("cube",
            g3_cube(2)["value"],
            s3_mat_glossy(list(0.8, 0.3, 0.2)), cube_m)),
        list(0.1, 0.2, 0.3), nil, 1,
        s3_shadows(0.7, 0.03, 0.15));
    set(moved_shadow_scene, "posterize", 32);
    print("F", "shadow_stale_rebake",
          b2i(not sh_before["value"]["shadows_stale"]),
          b2i(sh_move["ok"]),
          b2i(sh_stale["value"]["shadows_stale"]),
          b2i(sh_rebake["ok"]),
          b2i(not sh_after["value"]["shadows_stale"]),
          b2i(same_render(
              s3_render(moved_shadow_scene, 0, 0, 160, 120),
              sh_after)));
    # Texture pattern reaches shade_point: checker cells at
    # two points give different albedos, none gives the base.
    let tex_mat: map = s3_mat_textured(
        s3_mat_matte(list(0.2, 0.2, 0.2)), "checker", 1,
        list(0.9, 0.9, 0.9), 1);
    let tex_lights: list = list(
        s3_light_ambient(list(1, 1, 1), 1));
    let tex_a: map = s3_shade_point(tex_mat, tex_lights,
        list(0, 1, 0), list(0.2, 0, 0.2), list(0, 5, 0));
    let tex_b: map = s3_shade_point(tex_mat, tex_lights,
        list(0, 1, 0), list(1.2, 0, 0.2), list(0, 5, 0));
    print("F", "texture_checker",
          b2i(tex_a["value"][0] != tex_b["value"][0]),
          tex_a["value"][0], tex_b["value"][0]);
    # Waves/radial patterns reach the full texture_color at
    # their peak (quantization rounds, never caps at 3/4).
    let waves_mat: map = s3_mat_textured(
        s3_mat_matte(list(0.2, 0.2, 0.2)), "waves", 1,
        list(0.9, 0.9, 0.9), 1);
    let waves_peak: map = s3_shade_point(waves_mat,
        tex_lights, list(0, 1, 0),
        list(1.9634954084936207, 0, 0), list(0, 5, 0));
    let radial_mat: map = s3_mat_textured(
        s3_mat_matte(list(0.2, 0.2, 0.2)), "radial", 0.1,
        list(0.9, 0.9, 0.9), 1);
    let radial_peak: map = s3_shade_point(radial_mat,
        tex_lights, list(0, 1, 0), list(10, 0, 0),
        list(0, 5, 0));
    print("F", "texture_peak",
          b2i(waves_peak["value"][0] > 0.9),
          b2i(radial_peak["value"][0] > 0.9),
          waves_peak["value"][0], radial_peak["value"][0]);
    # Shadow coverage: one big ground quad (2 faces), cube
    # shadow covering part of a face but neither centroid;
    # and the same ground wound inward (normal down, an
    # open surface seen from behind) must still receive
    # the shadow.
    let big_ground: map = g3_mesh(
        list(list(-4, 0, -4), list(4, 0, -4),
             list(4, 0, 4), list(-4, 0, 4)),
        list(list(0, 2, 1, 255, 255, 255),
             list(0, 3, 2, 255, 255, 255)))["value"];
    let inward_ground: map = g3_mesh(
        list(list(-4, 0, -4), list(4, 0, -4),
             list(4, 0, 4), list(-4, 0, 4)),
        list(list(0, 1, 2, 255, 255, 255),
             list(0, 2, 3, 255, 255, 255)))["value"];
    let cov_lights: list = list(
        s3_light_ambient(list(1, 1, 1), 0.25),
        s3_light_directional(list(0, -1, 0),
                             list(1, 1, 1), 1.2));
    let cov_cube: map = s3_node("cube",
        g3_cube(1.6)["value"], s3_mat_matte(list(0.8, 0.3, 0.2)),
        list(2.2, 1.6, 1.2), list(0, 0, 0), list(1, 1, 1));
    let cov_scene: map = s3_scene_full(shadow_cam, cov_lights,
        list(s3_node_shadow(s3_node("ground", big_ground,
            s3_mat_matte(list(0.7, 0.7, 0.7)),
            list(0, 0, 0), list(0, 0, 0), list(1, 1, 1)),
            false, true), cov_cube),
        list(0.1, 0.2, 0.3), nil, 1,
        s3_shadows(0.8, 0.03, 0));
    let cov_render: map = s3_render(cov_scene, 0, 0, 160, 120);
    let inward_scene: map = s3_scene_full(shadow_cam,
        cov_lights,
        list(s3_node_shadow(s3_node("ground", inward_ground,
            s3_mat_matte(list(0.7, 0.7, 0.7)),
            list(0, 0, 0), list(0, 0, 0), list(1, 1, 1)),
            false, true), cov_cube),
        list(0.1, 0.2, 0.3), nil, 1,
        s3_shadows(0.8, 0.03, 0.15));
    let inward_render: map = s3_render(inward_scene, 0, 0,
                                       160, 120);
    print("F", "shadow_coverage",
          cov_render["value"]["shadowed_faces"],
          inward_render["value"]["shadowed_faces"]);
    # cull=true shading skip: outward cube renders identical
    # culled or not.
    let cull_scene: map = fresh_scene();
    let culled: map = s3_render_ex(cull_scene, 0, 0, 64, 64,
                                   true);
    let unculled: map = s3_render_ex(cull_scene, 0, 0, 64, 64,
                                     false);
    print("F", "cull_same",
          b2i(culled["value"]["hash"] ==
              unculled["value"]["hash"]),
          culled["value"]["drawn"],
          unculled["value"]["drawn"]);
    # Hostile: bad texture kind / shadow strength / posterize.
    var hs: map = fresh_scene();
    set(hs["nodes"][0]["material"], "texture_kind", "plaid");
    show_err("texture_kind_bad", s3_validate(hs));
    hs = fresh_scene();
    set(hs, "shadows", s3_shadows(2, 0.02, 0));
    show_err("shadow_strength_range", s3_validate(hs));
    hs = fresh_scene();
    set(hs, "posterize", 1);
    show_err("posterize_range", s3_validate(hs));
    hs = fresh_scene();
    set(hs["nodes"][0], "cast_shadow", "yes");
    show_err("cast_shadow_type", s3_validate(hs));

    # ---- bounds ----
    let cube_l: map = s3_node("left", g3_cube(2)["value"],
        s3_mat_matte(list(1, 0, 0)), list(-3, 0, 0),
        list(0, 0, 0), list(1, 1, 1));
    let cube_r: map = s3_node("right", g3_cube(2)["value"],
        s3_mat_matte(list(0, 1, 0)), list(3, 0, 0),
        list(0, 0, 0), list(1, 1, 1));
    let bounds_scene: map = scene_of(list(cube_l, cube_r),
        list(), list(0, 0, 0), nil, 1);
    let bounds: map = s3_bounds(bounds_scene);
    let bv: map = bounds["value"];
    print("B", "two_cubes", bv["min"][0], bv["min"][1],
          bv["min"][2], bv["max"][0], bv["max"][1],
          bv["max"][2], bv["center"][0], bv["center"][1],
          bv["center"][2], bv["radius"]);
    show_err("bounds_empty", s3_bounds(
        scene_of(list(), list(), list(0, 0, 0), nil, 1)));

    # ---- canonical form, mutation immunity ----
    var minimal: map = map();
    set(minimal, "kind", "scene3d");
    set(minimal, "version", 1);
    var min_cam: map = map();
    set(min_cam, "eye", list(0, 0, 5));
    set(min_cam, "target", list(0, 0, 0));
    set(minimal, "camera", min_cam);
    var min_node: map = map();
    set(min_node, "mesh", g3_cube(1)["value"]);
    set(min_node, "material", map());
    set(minimal, "nodes", list(min_node));
    let canonical: map = s3_validate(minimal);
    let revalidated: map = s3_validate(canonical["value"]);
    let canon_node: map = canonical["value"]["nodes"][0];
    print("F", "canonical", b2i(canonical["ok"]),
          b2i(revalidated["ok"]), b2i(has(canon_node, "matrix")),
          b2i(has(canon_node, "position")),
          canonical["value"]["camera"]["fov_deg"],
          canon_node["material"]["roughness"]);
    var mut_scene: map = fresh_scene();
    let mut_valid: map = s3_validate(mut_scene);
    let before: map = s3_render(mut_valid["value"], 0, 0,
                                64, 64);
    set(mut_scene["nodes"][0]["material"], "albedo",
        list(0, 0, 1));
    mut_scene["nodes"][0]["mesh"]["faces"][0][0] = 1;
    let after: map = s3_render(mut_valid["value"], 0, 0,
                               64, 64);
    print("F", "mutation_immune",
          b2i(before["value"]["hash"] ==
              after["value"]["hash"]));
    print("F", "input_untouched",
          b2i(has(mut_scene["nodes"][0], "position")),
          b2i(has(mut_scene["nodes"][0], "matrix")));

    # ---- gfx3d shaded extension ----
    let proj: list = g3_perspective(55, 1, 0.1, 100)["value"];
    let view: list = g3_look_at(list(0, 0, 5), list(0, 0, 0),
                                list(0, 1, 0))["value"];
    let vp: list = g3_mat_mul(proj, view);
    let shaded: map = g3_render_shaded(quad_mesh(1, 1),
        g3_mat_identity(), vp, 0, 0, 64, 64, list(0, 0, 0),
        true, list(list(255, 0, 0), list(0, 255, 0)));
    var shaded_wrap: map = map();
    set(shaded_wrap, "ok", shaded["ok"]);
    set(shaded_wrap, "value", shaded["value"]);
    show_pixel("gfx_shaded_tri0", shaded_wrap, 40, 40);
    show_pixel("gfx_shaded_tri1", shaded_wrap, 24, 24);
    let lit: map = g3_render(quad_mesh(1, 1),
        g3_mat_identity(), vp, 0, 0, 64, 64, list(1, 0, 0),
        list(0, 0, 0), true);
    var lit_wrap: map = map();
    set(lit_wrap, "ok", lit["ok"]);
    set(lit_wrap, "value", lit["value"]);
    show_pixel("gfx_lit", lit_wrap, 24, 40);
    show_err("gfx_colors_count", g3_render_shaded(
        quad_mesh(1, 1), g3_mat_identity(), vp, 0, 0, 64, 64,
        list(0, 0, 0), true, list(list(255, 0, 0))));
    show_err("gfx_colors_range", g3_render_shaded(
        quad_mesh(1, 1), g3_mat_identity(), vp, 0, 0, 64, 64,
        list(0, 0, 0), true,
        list(list(256, 0, 0), list(0, 255, 0))));
    show_err("gfx_colors_type", g3_render_shaded(
        quad_mesh(1, 1), g3_mat_identity(), vp, 0, 0, 64, 64,
        list(0, 0, 0), true, "red"));

    # ---- hostile validation table ----
    var s: map = fresh_scene();
    set(s, "kind", "scene");
    show_err("kind_wrong", s3_validate(s));
    s = fresh_scene();
    set(s, "version", 2);
    show_err("version_2", s3_validate(s));
    s = fresh_scene();
    set(s, "shadow", true);
    show_err("unknown_top", s3_validate(s));
    s = fresh_scene();
    set(s, "camera", nil);
    show_err("camera_nil", s3_validate(s));
    s = fresh_scene();
    set(s["camera"], "target", list(0, 0, 5));
    show_err("eye_eq_target", s3_validate(s));
    s = fresh_scene();
    set(s["camera"], "up", list(0, 0, 1));
    show_err("up_parallel", s3_validate(s));
    s = fresh_scene();
    set(s["camera"], "fov_deg", 179);
    show_err("fov_179", s3_validate(s));
    s = fresh_scene();
    set(s["camera"], "fov_deg", "wide");
    show_err("fov_type", s3_validate(s));
    s = fresh_scene();
    set(s["camera"], "near", 0);
    show_err("near_zero", s3_validate(s));
    s = fresh_scene();
    set(s["camera"], "far", 0.05);
    show_err("far_below_near", s3_validate(s));
    s = fresh_scene();
    set(s["camera"], "eye", list("x", 0, 5));
    show_err("eye_type", s3_validate(s));
    s = fresh_scene();
    set(s, "background", list(1.5, 0, 0));
    show_err("background_range", s3_validate(s));
    s = fresh_scene();
    set(s, "background", list(0.1, 0.2));
    show_err("background_len", s3_validate(s));
    s = fresh_scene();
    set(s, "exposure", 0);
    show_err("exposure_zero", s3_validate(s));
    s = fresh_scene();
    set(s, "exposure", 17);
    show_err("exposure_high", s3_validate(s));
    s = fresh_scene();
    set(s, "lights", "many");
    show_err("lights_type", s3_validate(s));
    s = fresh_scene();
    set(s["lights"][0], "kind", "spot");
    show_err("light_kind", s3_validate(s));
    s = fresh_scene();
    set(s["lights"][1], "direction", list(0, 0, 0));
    show_err("direction_zero", s3_validate(s));
    s = fresh_scene();
    push(s["lights"], s3_light_point(list(0, 0, 3),
        list(1, 1, 1), 1, -1, 1));
    show_err("point_range", s3_validate(s));
    s = fresh_scene();
    push(s["lights"], s3_light_point(list(0, 0, 3),
        list(1, 1, 1), 1, 5, 9));
    show_err("point_decay", s3_validate(s));
    s = fresh_scene();
    set(s["lights"][0], "intensity", 17);
    show_err("intensity_high", s3_validate(s));
    s = fresh_scene();
    let dup_node: map = s3_node("cube", g3_cube(1)["value"],
        s3_mat_matte(list(0, 1, 0)), list(2, 0, 0),
        list(0, 0, 0), list(1, 1, 1));
    push(s["nodes"], dup_node);
    show_err("duplicate_name", s3_validate(s));
    s = fresh_scene();
    set(s["nodes"][0], "shadow_cast", true);
    show_err("node_unknown", s3_validate(s));
    s = fresh_scene();
    set(s["nodes"][0]["material"], "roughness", 1.5);
    show_err("roughness_range", s3_validate(s));
    s = fresh_scene();
    set(s["nodes"][0]["material"], "metallic", -0.1);
    show_err("metallic_range", s3_validate(s));
    s = fresh_scene();
    set(s["nodes"][0]["material"], "albedo",
        list(-0.2, 0, 0));
    show_err("albedo_range", s3_validate(s));
    s = fresh_scene();
    set(s["nodes"][0]["material"], "emissive",
        list(5, 0, 0));
    show_err("emissive_range", s3_validate(s));
    s = fresh_scene();
    set(s["nodes"][0]["material"], "roughness", true);
    show_err("roughness_bool", s3_validate(s));
    s = fresh_scene();
    var forged: map = map();
    set(forged, "vertices",
        list(list(0, 0, 0), list(1, 0, 0), list(0, 1, 0)));
    set(forged, "faces", list(list(0, 1, 7, 255, 0, 0)));
    set(s["nodes"][0], "mesh", forged);
    show_err("mesh_bad_index", s3_validate(s));
    s = fresh_scene();
    set(s["nodes"][0]["mesh"], "normals", list());
    show_err("mesh_unknown_key", s3_validate(s));
    s = fresh_scene();
    var huge_vertex: map = map();
    set(huge_vertex, "vertices",
        list(list(1000000000, 0, 0), list(1, 0, 0),
             list(0, 1, 0)));
    set(huge_vertex, "faces", list(list(0, 1, 2, 255, 0, 0)));
    set(s["nodes"][0], "mesh", huge_vertex);
    show_err("mesh_huge_vertex", s3_validate(s));
    s = fresh_scene();
    set(s["nodes"][0], "matrix", g3_mat_identity());
    show_err("matrix_and_trs", s3_validate(s));
    s = fresh_scene();
    var matrix_node: map = s3_node_matrix("m",
        g3_cube(1)["value"], s3_mat_matte(list(1, 0, 0)),
        list(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0));
    set(s, "nodes", list(matrix_node));
    show_err("matrix_len", s3_validate(s));
    s = fresh_scene();
    set(s["nodes"][0], "scale", list("big", 1, 1));
    show_err("scale_type", s3_validate(s));
    s = fresh_scene();
    set(s["nodes"][0], "visible", "yes");
    show_err("visible_type", s3_validate(s));
    s = fresh_scene();
    var long_name: str = "";
    var li: int = 0;
    while (li < 65) { long_name = long_name + "x"; li = li + 1; }
    set(s["nodes"][0], "name", long_name);
    show_err("name_long", s3_validate(s));
    s = fresh_scene();
    set(s["nodes"][0], "mesh", nil);
    show_err("mesh_nil", s3_validate(s));
    s = fresh_scene();
    set(s["nodes"][0], "material", nil);
    show_err("material_nil", s3_validate(s));
    s = fresh_scene();
    set(s, "fog", s3_fog_linear(list(0, 0, 0), 10, 5));
    show_err("fog_far", s3_validate(s));
    s = fresh_scene();
    var bad_fog: map = s3_fog_linear(list(0, 0, 0), 1, 5);
    set(bad_fog, "mode", "exp");
    set(s, "fog", bad_fog);
    show_err("fog_mode", s3_validate(s));
    s = fresh_scene();
    var ni: int = 0;
    while (ni < 256) {
        push(s["nodes"], s3_node("", g3_cube(1)["value"],
            s3_mat_matte(list(1, 1, 1)), list(0, 0, 0),
            list(0, 0, 0), list(1, 1, 1)));
        ni = ni + 1;
    }
    show_err("nodes_too_many", s3_validate(s));
    s = fresh_scene();
    ni = 0;
    while (ni < 63) {
        push(s["lights"],
             s3_light_ambient(list(1, 1, 1), 0.1));
        ni = ni + 1;
    }
    show_err("lights_too_many", s3_validate(s));
    s = fresh_scene();
    let sphere_mesh: map = g3_sphere(1, 24, 50,
        list(255, 255, 255))["value"];
    let sphere_a: map = s3_node("sa", sphere_mesh,
        s3_mat_matte(list(1, 0, 0)), list(-1, 0, 0),
        list(0, 0, 0), list(1, 1, 1));
    let sphere_b: map = s3_node("sb", sphere_mesh,
        s3_mat_matte(list(0, 1, 0)), list(1, 0, 0),
        list(0, 0, 0), list(1, 1, 1));
    set(s, "nodes", list(sphere_a, sphere_b));
    show_err("faces_too_many", s3_validate(s));
    s = fresh_scene();
    var many_faces: list = list();
    ni = 0;
    while (ni < 4001) {
        push(many_faces, list(0, 1, 2, 255, 0, 0));
        ni = ni + 1;
    }
    var forged_many: map = map();
    set(forged_many, "vertices",
        list(list(0, 0, 0), list(1, 0, 0), list(0, 1, 0)));
    set(forged_many, "faces", many_faces);
    set(s["nodes"][0], "mesh", forged_many);
    show_err("mesh_faces_forged", s3_validate(s));
    show_err("scene_list", s3_validate(list(1, 2)));
    show_err("scene_nil", s3_validate(nil));
    show_err("scene_str", s3_validate("scene"));
    s = fresh_scene();
    set(s, "shadow", true);
    set(s["camera"], "fov_deg", 200);
    set(s["nodes"][0]["material"], "roughness", 2);
    show_err("collect_all", s3_validate(s));
    show_err("render_invalid", s3_render(s, 0, 0, 64, 64));
    show_err("viewport_small",
             s3_render(fresh_scene(), 0, 0, 8, 64));
    show_err("viewport_big",
             s3_render(fresh_scene(), 0, 0, 641, 64));
    show_err("shade_invalid", s3_shade_point(
        s3_material(list(1, 0, 0), 2, 0), list(),
        list(0, 0, 1), list(0, 0, 0), list(0, 0, 5)));
    show_err("ground_invalid",
             s3_ground_node("g", -1, list(1, 0, 0)));
    show_err("grid_invalid",
             s3_grid_node("g", 10, 65, list(1, 0, 0)));
    show_err("grid_color",
             s3_grid_node("g", 10, 4, list(2, 0, 0)));
    return 0;
}
'''


def run_program():
    program = PROGRAM.replace("__SHADE_CASES__", shade_program())
    with tempfile.TemporaryDirectory() as tmp:
        src = pathlib.Path(tmp) / "scene3d_case.n3"
        src.write_text(program, encoding="utf-8")
        proc = subprocess.run(
            [sys.executable, str(ROOT / "tools" / "nod3.py"),
             "run", str(src)],
            capture_output=True, text=True, cwd=ROOT, timeout=600,
            env=dict(os.environ))
    if proc.returncode != 0:
        print(proc.stdout)
        print(proc.stderr, file=sys.stderr)
        raise SystemExit(
            f"NOD3 program failed rc={proc.returncode}")
    shades, renders, pixels, errors = {}, {}, {}, {}
    bounds, describes, flags, compiled = {}, {}, {}, {}
    for line in proc.stdout.splitlines():
        parts = line.split()
        if not parts:
            continue
        kind = parts[0]
        if kind == "S":
            shades[parts[1]] = parts[2:]
        elif kind == "R":
            renders[parts[1]] = parts[2:]
        elif kind == "P":
            pixels[parts[1]] = [int(x) for x in parts[2:5]]
        elif kind == "X":
            errors[parts[1]] = {
                "error": parts[2],
                "nrepairs": int(parts[3]),
                "fields": parts[4].split(","),
                "problems": parts[5].split(","),
            }
        elif kind == "B":
            bounds[parts[1]] = [float(x) for x in parts[2:]]
        elif kind == "D":
            describes[parts[1]] = " ".join(parts[2:])
        elif kind == "F":
            flags[parts[1]] = parts[2:]
        elif kind == "C":
            compiled[parts[1]] = parts[2:]
    return shades, renders, pixels, errors, bounds, describes, \
        flags, compiled, proc.stdout


# Hostile table: label -> (error, field-or-problem substring).
HOSTILE = {
    "kind_wrong": ("scene_invalid", "kind"),
    "version_2": ("scene_invalid", "version"),
    "unknown_top": ("scene_invalid", "shadow"),
    "camera_nil": ("scene_invalid", "camera"),
    "eye_eq_target": ("scene_invalid", "degenerate"),
    "up_parallel": ("scene_invalid", "degenerate"),
    "fov_179": ("scene_invalid", "camera.fov_deg"),
    "fov_type": ("scene_invalid", "camera.fov_deg"),
    "near_zero": ("scene_invalid", "camera.near"),
    "far_below_near": ("scene_invalid", "camera.far"),
    "eye_type": ("scene_invalid", "camera.eye[0]"),
    "background_range": ("scene_invalid", "background[0]"),
    "background_len": ("scene_invalid", "background"),
    "exposure_zero": ("scene_invalid", "exposure"),
    "exposure_high": ("scene_invalid", "exposure"),
    "lights_type": ("scene_invalid", "lights"),
    "light_kind": ("scene_invalid", "lights[0].kind"),
    "direction_zero": ("scene_invalid", "lights[1].direction"),
    "point_range": ("scene_invalid", "range"),
    "point_decay": ("scene_invalid", "decay"),
    "intensity_high": ("scene_invalid", "lights[0].intensity"),
    "duplicate_name": ("scene_invalid", "duplicate_name"),
    "node_unknown": ("scene_invalid", "shadow_cast"),
    "roughness_range": ("scene_invalid", "roughness"),
    "metallic_range": ("scene_invalid", "metallic"),
    "albedo_range": ("scene_invalid", "albedo[0]"),
    "emissive_range": ("scene_invalid", "emissive[0]"),
    "roughness_bool": ("scene_invalid", "type:bool"),
    "mesh_bad_index": ("scene_invalid", "invalid_mesh"),
    "mesh_unknown_key": ("scene_invalid", "normals"),
    "mesh_huge_vertex": ("scene_invalid", "vertices[0]"),
    "matrix_and_trs": ("scene_invalid", "matrix"),
    "matrix_len": ("scene_invalid", "matrix"),
    "scale_type": ("scene_invalid", "scale[0]"),
    "visible_type": ("scene_invalid", "visible"),
    "name_long": ("scene_invalid", "name"),
    "mesh_nil": ("scene_invalid", "mesh"),
    "material_nil": ("scene_invalid", "material"),
    "fog_far": ("scene_invalid", "fog.far"),
    "fog_mode": ("scene_invalid", "fog.mode"),
    "nodes_too_many": ("scene_invalid", "too_many"),
    "lights_too_many": ("scene_invalid", "too_many"),
    "faces_too_many": ("scene_too_large", "too_many"),
    "mesh_faces_forged": ("scene_invalid", "mesh_too_large"),
    "scene_list": ("scene_invalid", "scene"),
    "scene_nil": ("scene_invalid", "scene"),
    "scene_str": ("scene_invalid", "scene"),
    "render_invalid": ("scene_invalid", "roughness"),
    "viewport_small": ("invalid_viewport", "viewport"),
    "viewport_big": ("invalid_viewport", "viewport"),
    "shade_invalid": ("shade_invalid", "roughness"),
    "ground_invalid": ("invalid_ground", "size"),
    "grid_invalid": ("invalid_grid", "divisions"),
    "grid_color": ("invalid_grid", "color[0]"),
    "bounds_empty": ("empty_scene", "nodes"),
    "gfx_colors_count": ("invalid_face_colors", None),
    "gfx_colors_range": ("invalid_face_colors", None),
    "gfx_colors_type": ("invalid_face_colors", None),
    "compile_invalid": ("scene_invalid", "roughness"),
    "compiled_forged": ("compiled_invalid", "compiled"),
    "compiled_viewport": ("invalid_viewport", "viewport"),
    "compiled_bad_camera": ("scene_invalid", "camera"),
    "set_transform_unknown": ("unknown_node", "name"),
    "set_transform_short": ("invalid_transform", "matrix"),
    "set_transform_range": ("invalid_transform", "matrix[0]"),
    "texture_kind_bad": ("scene_invalid", "texture_kind"),
    "shadow_strength_range": ("scene_invalid",
                              "shadows.strength"),
    "posterize_range": ("scene_invalid", "posterize"),
    "cast_shadow_type": ("scene_invalid", "cast_shadow"),
}


def main() -> int:
    shades, renders, pixels, errors, bounds, describes, flags, \
        compiled, _ = run_program()
    # Second run: every render hash must reproduce exactly.
    _, renders2, _, _, _, _, _, compiled2, _ = run_program()

    for label, mat, lights, normal, point, eye in SHADE_CASES:
        want = oracle_shade(mat, lights, normal, point, eye)
        got_raw = shades.get(label, [])
        ok = (len(got_raw) == 3 and got_raw[0] != "ERR" and
              all(close(float(g), w)
                  for g, w in zip(got_raw, want)))
        check(f"shade {label}", ok,
              f"got {got_raw} want {want}")

    # Exact pixels: ambient-only quad through fog/exposure.
    quad_mat = {"albedo": [0.5, 0.25, 0.125],
                "roughness": 0.95, "metallic": 0}
    quad_lights = [{"kind": "ambient", "color": [1, 1, 1],
                    "intensity": 0.4}]
    base = oracle_shade(quad_mat, quad_lights, [0, 0, 1],
                        [1 / 3, -1 / 3, 0], [0, 0, 5])
    centroid_dist = math.sqrt((1 / 3) ** 2 + (1 / 3) ** 2 + 25)
    check("pixel quad plain",
          pixels.get("quad_plain_center")
          == [to_byte(c) for c in base],
          f"got {pixels.get('quad_plain_center')} "
          f"want {[to_byte(c) for c in base]}")
    check("pixel background",
          pixels.get("quad_plain_corner") == [26, 51, 77],
          f"got {pixels.get('quad_plain_corner')}")
    factor = centroid_dist / 10
    fogged = [base[i] * (1 - factor) + factor for i in range(3)]
    check("pixel fog linear (centroid)",
          pixels.get("quad_fog_linear")
          == [to_byte(c) for c in fogged],
          f"got {pixels.get('quad_fog_linear')} "
          f"want {[to_byte(c) for c in fogged]}")
    factor_e = 1 - math.exp(-(0.1 * centroid_dist) ** 2)
    fogged_e = [base[i] * (1 - factor_e) + factor_e
                for i in range(3)]
    check("pixel fog exp2 (centroid)",
          pixels.get("quad_fog_exp2")
          == [to_byte(c) for c in fogged_e],
          f"got {pixels.get('quad_fog_exp2')} "
          f"want {[to_byte(c) for c in fogged_e]}")
    check("pixel exposure x2",
          pixels.get("quad_exposure2")
          == [to_byte(c * 2) for c in base],
          f"got {pixels.get('quad_exposure2')}")
    check("exposure leaves background",
          pixels.get("quad_exposure2_bg") == [26, 51, 77],
          f"got {pixels.get('quad_exposure2_bg')}")

    def render_field(label, index):
        raw = renders.get(label, [])
        if not raw or raw[0] == "ERR":
            return None
        return int(raw[index])

    # Occlusion is per-pixel z, not node order.
    check("occlusion order-invariant hash",
          renders.get("occ_a", [None])[0]
          == renders.get("occ_b", [None])[0]
          and renders.get("occ_a", ["ERR"])[0] != "ERR",
          f"{renders.get('occ_a')} vs {renders.get('occ_b')}")
    check("occlusion near wins center",
          pixels.get("occ_center") == [255, 0, 0],
          f"got {pixels.get('occ_center')}")
    check("occlusion far visible in ring",
          pixels.get("occ_ring") == [0, 255, 0],
          f"got {pixels.get('occ_ring')}")
    check("crossing order-invariant hash",
          renders.get("cross_a", [None])[0]
          == renders.get("cross_b", [None])[0]
          and renders.get("cross_a", ["ERR"])[0] != "ERR")
    check("crossing left/right split",
          pixels.get("cross_left") == [255, 0, 0]
          and pixels.get("cross_right") == [0, 255, 0],
          f"left {pixels.get('cross_left')} "
          f"right {pixels.get('cross_right')}")

    check("empty scene background only",
          render_field("empty", 1) == 0
          and render_field("empty", 2) == 0
          and pixels.get("empty_corner") == [26, 51, 77],
          f"{renders.get('empty')} {pixels.get('empty_corner')}")
    check("invisible node excluded",
          render_field("invisible", 1) == 0
          and render_field("invisible", 6) == 0
          and render_field("invisible", 7) == 1)
    check("visible cube drawn",
          (render_field("visible", 1) or 0) > 500
          and render_field("visible", 2) == 4)
    check("mirrored cube culls correctly",
          render_field("mirrored", 2) == 4
          and render_field("unmirrored", 2) == 4
          and (render_field("mirrored", 1) or 0) > 500,
          f"mirrored {renders.get('mirrored')} "
          f"plain {renders.get('unmirrored')}")
    check("ground+grid faces and pixels",
          render_field("ground_grid", 3) == 22
          and (render_field("ground_grid", 1) or 0) > 1000,
          f"{renders.get('ground_grid')}")
    check("describe ground_grid",
          describes.get("ground_grid") ==
          "scene3d nodes=2 visible=2 lights=2 faces=22 "
          "fov_deg=55 fog=none exposure=1",
          f"got {describes.get('ground_grid')}")
    check("determinism within run",
          renders.get("det_a") == renders.get("det_b")
          and renders.get("det_a", ["ERR"])[0] != "ERR")
    check("determinism across runs (all hashes)",
          all(renders.get(k, [None])[0]
              == renders2.get(k, [None])[0] for k in renders)
          and len(renders) >= 10,
          f"{ {k: v[0] for k, v in renders.items()} } vs "
          f"{ {k: v[0] for k, v in renders2.items()} }")
    check("describe det scene",
          (describes.get("det") or "").startswith(
              "scene3d nodes=4 visible=4 lights=3")
          and "fog=linear" in (describes.get("det") or ""),
          f"got {describes.get('det')}")

    got_bounds = bounds.get("two_cubes", [])
    want_bounds = [-4, -1, -1, 4, 1, 1, 0, 0, 0,
                   math.sqrt(18)]
    check("bounds two cubes",
          len(got_bounds) == 10 and all(
              close(g, w, 1e-12)
              for g, w in zip(got_bounds, want_bounds)),
          f"got {got_bounds}")

    check("canonical defaults + revalidate",
          flags.get("canonical") == ["1", "1", "1", "0",
                                     "55", "0.8"],
          f"got {flags.get('canonical')}")
    check("validated scene immune to caller mutation",
          flags.get("mutation_immune") == ["1"])
    check("validate does not mutate input",
          flags.get("input_untouched") == ["1", "0"],
          f"got {flags.get('input_untouched')}")

    check("gfx shaded exact face colors",
          pixels.get("gfx_shaded_tri0") == [255, 0, 0]
          and pixels.get("gfx_shaded_tri1") == [0, 255, 0],
          f"{pixels.get('gfx_shaded_tri0')} "
          f"{pixels.get('gfx_shaded_tri1')}")
    check("gfx lit path unchanged (0.28 ambient floor)",
          pixels.get("gfx_lit") == [56, 28, 14],
          f"got {pixels.get('gfx_lit')}")

    for label in ("cube", "cube_nocull", "det_fog_point_metal",
                  "det_nocull", "ground_grid", "mirrored",
                  "mirrored_nocull", "invisible", "empty",
                  "fog_exp2_exposure", "crossing_nocull",
                  "camera_override", "set_transform_move",
                  "set_transform_mirrored",
                  "set_transform_unmirrored",
                  "set_transform_invisible",
                  "shadow_texture_posterize"):
        got = compiled.get(label, [])
        check(f"compiled identical {label}",
              len(got) == 2 and got[0] == "1",
              f"got {got}")
    check("compiled determinism across runs",
          compiled == compiled2 and len(compiled) == 17,
          f"{len(compiled)} labels")

    for label, (want_error, needle) in HOSTILE.items():
        got = errors.get(label, {})
        ok = got.get("error") == want_error
        if needle is not None:
            haystack = ",".join(got.get("fields", [])) + "|" \
                + ",".join(got.get("problems", []))
            ok = ok and needle in haystack \
                and got.get("nrepairs", 0) >= 1
        check(f"hostile {label}", ok, f"got {got}")
    check("shadow darkens ground faces",
          int(flags.get("shadow_faces", ["0"])[0]) > 0
          and flags.get("shadow_faces", ["", "0"])[1] == "1",
          f"got {flags.get('shadow_faces')}")
    check("cast_shadow=false casts nothing",
          flags.get("shadow_cast_off") == ["0", "1"],
          f"got {flags.get('shadow_cast_off')}")
    check("shadow stale then rebake matches classic",
          flags.get("shadow_stale_rebake")
          == ["1", "1", "1", "1", "1", "1"],
          f"got {flags.get('shadow_stale_rebake')}")
    check("texture checker reaches shade_point",
          flags.get("texture_checker", ["0"])[0] == "1",
          f"got {flags.get('texture_checker')}")
    check("fully fogged face equals background",
          pixels.get("quad_fog_full_center") is not None
          and pixels.get("quad_fog_full_center")
          == pixels.get("quad_fog_full_corner"),
          f"center {pixels.get('quad_fog_full_center')} "
          f"corner {pixels.get('quad_fog_full_corner')}")
    check("waves/radial texture reaches full color",
          flags.get("texture_peak", ["0", "0"])[:2]
          == ["1", "1"],
          f"got {flags.get('texture_peak')}")
    check("shadow coverage samples + inward receiver",
          int(flags.get("shadow_coverage", ["0"])[0]) > 0
          and int(flags.get("shadow_coverage",
                            ["0", "0"])[1]) > 0,
          f"got {flags.get('shadow_coverage')}")
    check("cull=true identical for outward cube",
          flags.get("cull_same", ["0"])[0] == "1",
          f"got {flags.get('cull_same')}")

    collect = errors.get("collect_all", {})
    collect_fields = ",".join(collect.get("fields", []))
    check("validation collects all repairs",
          collect.get("error") == "scene_invalid"
          and collect.get("nrepairs", 0) >= 3
          and "shadow" in collect_fields
          and "camera.fov_deg" in collect_fields
          and "roughness" in collect_fields,
          f"got {collect}")

    # Pre-existing gfx3d unit programs: hash anchors inside
    # them must not move under the g3_render_shaded extension.
    for unit, min_pass in [("blocco_a_unit.n3", 25),
                           ("blocco_b_unit.n3", 19)]:
        proc = subprocess.run(
            [sys.executable, str(ROOT / "tools" / "nod3.py"),
             "run", str(ROOT / "tests" / unit)],
            capture_output=True, text=True, cwd=ROOT,
            timeout=600, env=dict(os.environ))
        passes = proc.stdout.count("PASS")
        check(f"gfx3d regression {unit}",
              proc.returncode == 0 and passes >= min_pass
              and "FAIL" not in proc.stdout,
              f"rc={proc.returncode} pass={passes} "
              f"stderr={proc.stderr[:200]}")

    print(f"\n{CHECKS - len(FAILURES)}/{CHECKS} checks passed")
    if FAILURES:
        print("FAILURES:", ", ".join(FAILURES))
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
