#!/usr/bin/env python3
"""Sistema GUI bench: software 3D (cube + teapot, 320x240,
z-buffer spans) in pure NOD3 vs a pure-Python rasterizer running
the identical algorithm on the identical mesh (the teapot mesh
is exported by the NOD3 program and parsed here; both arms must
produce the same command hash for the same frame). Also widget
render+input throughput and audio decode/resample/mix, NOD3
only. Writes results.json next to this file with attribution
and boundaries. Median of 3 runs."""
from __future__ import annotations

import json
import math
import os
import pathlib
import platform
import statistics
import subprocess
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
HERE = pathlib.Path(__file__).resolve().parent

NOD3_PROG = r'''
import "std/graphics.n3";
import "std/ui.n3";
import "std/gfx3d.n3";
import "std/audio.n3";
capabilities graphics, file_write ".";

fn scene_bench(mesh: map, vp: list, frames: int,
               teapot: bool) -> map {
    var started: num = monotonic();
    var r: map = map();
    var frame: int = 0;
    while (frame < frames) {
        var model: list = list();
        if (teapot) {
            model = g3_mat_mul(g3_translate(0, -0.7, 0),
                g3_mat_mul(g3_rot_y(-0.5 + frame * 0.04),
                           g3_scale(1.4, 1.4, 1.4)));
        } else {
            model = g3_mat_mul(g3_rot_y(0.6 + frame * 0.05),
                               g3_rot_x(0.4));
        }
        r = g3_render(mesh, model, vp, 0, 0, 320, 240,
                      list(0.5, 0.8, 0.6), list(10, 12, 18), true);
        frame = frame + 1;
    }
    var value: map = map();
    set(value, "seconds", monotonic() - started);
    set(value, "hash", g3_commands_hash(r["value"]["commands"]));
    set(value, "spans", r["value"]["spans"]);
    set(value, "pixels", r["value"]["pixels"]);
    set(value, "drawn", r["value"]["drawn"]);
    return value;
}
fn main() -> int {
    let proj: list = g3_perspective(55, 320 / 240, 0.1,
                                    100)["value"];
    let view: list = g3_look_at(list(0, 0, 5), list(0, 0, 0),
                                list(0, 1, 0))["value"];
    let vp: list = g3_mat_mul(proj, view);
    let cube: map = g3_cube(2)["value"];
    let cube_r: map = scene_bench(cube, vp, 90, false);
    print("cube_seconds", cube_r["seconds"]);
    print("cube_hash", cube_r["hash"], "cube_spans",
          cube_r["spans"], "cube_pixels", cube_r["pixels"],
          "cube_drawn", cube_r["drawn"]);
    let teapot: map = g3_teapot_simple()["value"];
    let tea_r: map = scene_bench(teapot, vp, 45, true);
    print("teapot_seconds", tea_r["seconds"]);
    print("teapot_hash", tea_r["hash"], "teapot_spans",
          tea_r["spans"], "teapot_pixels", tea_r["pixels"],
          "teapot_drawn", tea_r["drawn"]);
    # Export the teapot mesh for the Python arm (identical input).
    var i: int = 0;
    while (i < len(teapot["vertices"])) {
        let v: list = teapot["vertices"][i];
        print("v", v[0], v[1], v[2]);
        i = i + 1;
    }
    i = 0;
    while (i < len(teapot["faces"])) {
        let f: list = teapot["faces"][i];
        print("f", f[0], f[1], f[2], f[3], f[4], f[5]);
        i = i + 1;
    }
    # Widgets: render + one input event, 2000 iterations.
    var nodes: list = list();
    push(nodes, ui_tabs("tabs", 16, 32, 300, 24,
        list("GAME", "AUDIO", "VIDEO"), 0)["value"]);
    push(nodes, ui_checkbox("cb", 16, 66, 150, 22, "SOUND",
                            true)["value"]);
    push(nodes, ui_slider("vol", 16, 124, 200, 32, "VOLUME",
                          40, 0, 100, 5)["value"]);
    push(nodes, ui_textinput("name", 16, 164, 200, 26, "IPHOX",
                             "NAME", 16)["value"]);
    push(nodes, ui_listbox("levels", 232, 124, 120, 96,
        list("L1", "L2", "L3", "L4", "L5", "L6"), 0, 5)["value"]);
    push(nodes, ui_menu("menu", 16, 198, 160, 24, "FILE",
        list("NEW", "OPEN", "SAVE"))["value"]);
    push(nodes, ui_progress("load", 16, 232, 200, 18, "LOAD",
                            0.5)["value"]);
    var state: map = ui_input_new();
    var event: map = map();
    set(event, "kind", "mouse"); set(event, "x", 100);
    set(event, "y", 148); set(event, "button", 1);
    set(event, "down", true);
    var started: num = monotonic();
    var iter: int = 0;
    var cmd_count: int = 0;
    while (iter < 2000) {
        ui_input_event(state, nodes, event);
        let rendered: map = ui_render_state(nodes,
            list(18, 22, 30), state["focus"], state["hover"]);
        cmd_count = len(rendered["value"]);
        iter = iter + 1;
    }
    print("widget_seconds", monotonic() - started,
          "widget_commands", cmd_count);
    # Audio: decode + resample + stereo mix of 1 s, 20 iterations.
    let lead: list = audio_tone_adsr(440, 1000, 22050, "sine",
        1, 20, 100, 0.7, 150)["value"];
    let bass: list = audio_tone_adsr(110, 1000, 22050, "sawtooth",
        2, 10, 100, 0.5, 150)["value"];
    let wav: list = audio_wav_stereo(audio_mix_stereo(list(
        audio_channel(0.8, -0.4, lead),
        audio_channel(0.5, 0.4, bass)))["value"], 22050)["value"];
    started = monotonic();
    iter = 0;
    var out_frames: int = 0;
    while (iter < 20) {
        let dec: map = audio_decode_wav(wav)["value"];
        let rs: list = audio_resample(dec["pcm"], 22050,
                                      44100)["value"];
        out_frames = floor(len(rs) / 2);
        iter = iter + 1;
    }
    print("audio_seconds", monotonic() - started,
          "audio_frames", out_frames);
    return 0;
}
'''


# ---- Python arm: identical algorithm, identical mesh ----
def mat_mul(a, b):
    return [sum(a[r * 4 + k] * b[k * 4 + c] for k in range(4))
            for r in range(4) for c in range(4)]


def transform(m, v):
    return [m[r * 4] * v[0] + m[r * 4 + 1] * v[1] +
            m[r * 4 + 2] * v[2] + m[r * 4 + 3] for r in range(4)]


def perspective(fov_deg, aspect, near, far):
    f = 1 / math.tan(math.radians(fov_deg) / 2)
    return [f / aspect, 0, 0, 0, 0, f, 0, 0,
            0, 0, (far + near) / (near - far),
            2 * far * near / (near - far), 0, 0, -1, 0]


def look_at(eye, target, up):
    def sub(a, b):
        return [a[i] - b[i] for i in range(3)]

    def cross(a, b):
        return [a[1] * b[2] - a[2] * b[1],
                a[2] * b[0] - a[0] * b[2],
                a[0] * b[1] - a[1] * b[0]]

    def norm(a):
        ln = math.sqrt(sum(x * x for x in a))
        return [x / ln for x in a]

    def dot(a, b):
        return sum(a[i] * b[i] for i in range(3))

    fwd = norm(sub(target, eye))
    right = norm(cross(fwd, up))
    true_up = cross(right, fwd)
    return [right[0], right[1], right[2], -dot(right, eye),
            true_up[0], true_up[1], true_up[2], -dot(true_up, eye),
            -fwd[0], -fwd[1], -fwd[2], dot(fwd, eye),
            0, 0, 0, 1]


def rot_x(a):
    c, s = math.cos(a), math.sin(a)
    return [1, 0, 0, 0, 0, c, -s, 0, 0, s, c, 0, 0, 0, 0, 1]


def rot_y(a):
    c, s = math.cos(a), math.sin(a)
    return [c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0, 0, 0, 0, 1]


def translate(x, y, z):
    return [1, 0, 0, x, 0, 1, 0, y, 0, 0, 1, z, 0, 0, 0, 1]


def scale(x, y, z):
    return [x, 0, 0, 0, 0, y, 0, 0, 0, 0, z, 0, 0, 0, 0, 1]


def cube_mesh():
    s = 1.0
    verts = [(-s, -s, -s), (s, -s, -s), (s, s, -s), (-s, s, -s),
             (-s, -s, s), (s, -s, s), (s, s, s), (-s, s, s)]
    faces = []
    for quad, color in [((4, 5, 6, 7), (220, 80, 60)),
                        ((1, 0, 3, 2), (60, 120, 220)),
                        ((5, 1, 2, 6), (80, 200, 90)),
                        ((0, 4, 7, 3), (230, 190, 60)),
                        ((7, 6, 2, 3), (200, 200, 210)),
                        ((0, 1, 5, 4), (120, 80, 180))]:
        a, b, c, d = quad
        faces.append((a, b, c, *color))
        faces.append((a, c, d, *color))
    return verts, faces


def render(verts, faces, model, vp, w=320, h=240):
    light = [0.5, 0.8, 0.6]
    ln = math.sqrt(sum(x * x for x in light))
    light = [x / ln for x in light]
    mvp = mat_mul(vp, model)
    screen, world = [], []
    for v in verts:
        wp = transform(model, v)
        world.append(wp[:3])
        clip = transform(mvp, v)
        if clip[3] <= 1e-7:
            screen.append((0, 0, 0, 0))
        else:
            screen.append(((clip[0] / clip[3] + 1) * w / 2,
                           (1 - clip[1] / clip[3]) * h / 2,
                           clip[2] / clip[3], 1))
    zbuf = [2.0] * (w * h)
    cbuf = [-1] * (w * h)
    ranges = [[w, -1] for _ in range(h)]
    drawn = pixels = 0
    for face in faces:
        a, b, c = screen[face[0]], screen[face[1]], screen[face[2]]
        if not (a[3] and b[3] and c[3]):
            continue
        area2 = (b[0] - a[0]) * (c[1] - a[1]) - \
                (b[1] - a[1]) * (c[0] - a[0])
        if abs(area2) <= 0.001 or area2 >= 0:
            continue
        wa, wb, wc = world[face[0]], world[face[1]], world[face[2]]
        e1 = [wb[i] - wa[i] for i in range(3)]
        e2 = [wc[i] - wa[i] for i in range(3)]
        n = [e1[1] * e2[2] - e1[2] * e2[1],
             e1[2] * e2[0] - e1[0] * e2[2],
             e1[0] * e2[1] - e1[1] * e2[0]]
        nl = math.sqrt(sum(x * x for x in n))
        if nl < 1e-7:
            n = [0, 0, 0]
        else:
            n = [x / nl for x in n]
        diffuse = max(0.0, sum(n[i] * light[i] for i in range(3)))
        shade = 0.28 + 0.72 * diffuse
        packed = 0
        for ch in face[3:6]:
            packed = packed * 256 + min(
                255, max(0, math.floor(ch * shade + 0.5)))
        drawn += 1
        pixels += raster(zbuf, cbuf, ranges, w, h, a, b, c, packed)
    commands = [("rect", 0, 0, w, h, 10, 12, 18)]
    spans = 0
    for y in range(h):
        x, x_end = ranges[y]
        while x <= x_end:
            packed = cbuf[y * w + x]
            if packed < 0:
                x += 1
            else:
                run = 1
                while x + run <= x_end and \
                        cbuf[y * w + x + run] == packed:
                    run += 1
                commands.append(("rect", x, y, run, 1,
                                 packed // 65536,
                                 (packed // 256) % 256, packed % 256))
                spans += 1
                x += run
    return commands, drawn, spans, pixels


def raster(zbuf, cbuf, ranges, w, h, a, b, c, packed):
    min_y = min(a[1], b[1], c[1])
    max_y = max(a[1], b[1], c[1])
    y0 = max(0, math.ceil(min_y - 0.5))
    y1 = min(h - 1, math.floor(max_y - 0.5))
    written = 0
    for y in range(y0, y1 + 1):
        py = y + 0.5
        hits = []
        for p, q in ((a, b), (b, c), (c, a)):
            if (p[1] <= py < q[1]) or (q[1] <= py < p[1]):
                t = (py - p[1]) / (q[1] - p[1])
                hits.append((p[0] + t * (q[0] - p[0]),
                             p[2] + t * (q[2] - p[2])))
        if len(hits) != 2:
            continue
        (x_left, z_left), (x_right, z_right) = sorted(hits)
        x0 = max(0, math.ceil(x_left - 0.5))
        x1 = min(w - 1, math.floor(x_right - 0.5))
        if x1 < x0:
            continue
        if x0 < ranges[y][0]:
            ranges[y][0] = x0
        if x1 > ranges[y][1]:
            ranges[y][1] = x1
        dz = (z_right - z_left) / (x_right - x_left) \
            if x_right > x_left else 0.0
        z = z_left + dz * (x0 + 0.5 - x_left)
        index = y * w + x0
        for _x in range(x0, x1 + 1):
            if -1 <= z <= 1 and z < zbuf[index]:
                zbuf[index] = z
                cbuf[index] = packed
                written += 1
            z += dz
            index += 1
    return written


def commands_hash(commands):
    h = 2166136261 % 2147483647
    for cmd in commands:
        for v in cmd[1:]:
            h = (h * 131 + int(v) % 2147483647) % 2147483647
    return h


def python_scene(verts, faces, frames, teapot):
    vp = mat_mul(perspective(55, 320 / 240, 0.1, 100),
                 look_at([0, 0, 5], [0, 0, 0], [0, 1, 0]))
    started = time.perf_counter()
    result = None
    for frame in range(frames):
        if teapot:
            model = mat_mul(translate(0, -0.7, 0),
                            mat_mul(rot_y(-0.5 + frame * 0.04),
                                    scale(1.4, 1.4, 1.4)))
        else:
            model = mat_mul(rot_y(0.6 + frame * 0.05), rot_x(0.4))
        result = render(verts, faces, model, vp)
    seconds = time.perf_counter() - started
    commands, drawn, spans, pixels = result
    return {"seconds": seconds, "hash": commands_hash(commands),
            "spans": spans, "pixels": pixels, "drawn": drawn}


def parse_nod3(out):
    data = {}
    verts, faces = [], []
    for line in out.splitlines():
        parts = line.split()
        if not parts:
            continue
        if parts[0] == "v":
            verts.append(tuple(float(x) for x in parts[1:4]))
        elif parts[0] == "f":
            faces.append(tuple(int(float(x)) for x in parts[1:7]))
        elif parts[0].endswith("_seconds"):
            data[parts[0]] = float(parts[1])
            if len(parts) > 2:
                data[parts[2]] = int(float(parts[3]))
        elif parts[0] in ("cube_hash", "teapot_hash"):
            data[parts[0]] = int(parts[1])
            data[parts[2]] = int(parts[3])
            data[parts[4]] = int(parts[5])
            data[parts[6]] = int(parts[7])
    return data, verts, faces


def main():
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        nod3c = os.environ.get("NOD3C")
        if not nod3c:
            candidate = ROOT / "build_general" / "nod3c"
            if candidate.exists():
                nod3c = str(candidate)
            else:
                nod3c = str(tmp / "nod3c")
                subprocess.run(
                    ["cc", "-O2", "-std=c11", f"-I{ROOT / 'include'}",
                     f"-I{ROOT / 'src'}", str(ROOT / "src/nod3c.c"),
                     "-o", nod3c, "-lm"], check=True)
        source = tmp / "bench_gui.n3"
        source.write_text(NOD3_PROG)
        generated = tmp / "bench_gui.c"
        subprocess.run([nod3c, "--general", str(source),
                        str(generated)], env=env, check=True,
                       capture_output=True, text=True)
        exe = tmp / "bench_gui"
        subprocess.run(["cc", "-O2", "-std=c11",
                        f"-I{ROOT / 'include'}", str(generated),
                        "-o", str(exe), "-lm", "-ldl"], check=True)
        runs = []
        verts = faces = None
        for _ in range(3):
            p = subprocess.run([str(exe)], cwd=tmp, env=env,
                               capture_output=True, text=True,
                               timeout=300)
            assert p.returncode == 0, p.stderr
            data, verts, faces = parse_nod3(p.stdout)
            runs.append(data)
    nod3 = {key: statistics.median(r[key] for r in runs)
            for key in runs[0]}
    cube_v, cube_f = cube_mesh()
    py_cube = [python_scene(cube_v, cube_f, 90, False)
               for _ in range(3)]
    py_tea = [python_scene(verts, faces, 45, True)
              for _ in range(3)]

    def arm(nod3_seconds, frames, py_runs):
        py_seconds = statistics.median(r["seconds"] for r in py_runs)
        return {
            "frames": frames,
            "nod3_seconds_median": round(nod3_seconds, 4),
            "nod3_fps": round(frames / nod3_seconds, 1),
            "python_seconds_median": round(py_seconds, 4),
            "python_fps": round(frames / py_seconds, 1),
            "speedup_nod3_vs_python": round(py_seconds /
                                            nod3_seconds, 2),
        }

    results = {
        "bench": "sistema_gui",
        "date": time.strftime("%Y-%m-%d"),
        "machine": f"{platform.system()} {platform.machine()} "
                   f"python {platform.python_version()}",
        "attribution": "NOD3 std/gfx3d.n3 pure rasterizer vs "
                       "pure-Python rasterizer in this file, "
                       "identical algorithm/mesh/viewport "
                       "(320x240, z-buffer, flat shading, "
                       "backface culling, span RLE); teapot "
                       "mesh exported by the NOD3 program. "
                       "Median of 3 runs; NOD3 time measured "
                       "inside the program (monotonic), "
                       "excluding startup/compile."' Shared VM under parallel load: absolute fps varies between runs, the NOD3/Python ratio inside one run is the stable figure.',
        "boundary": "Software rasterization in NOD3 lists: no GPU, "
                    "no pack triangle command (that needs a "
                    "frontend builtin). Python arm has no numpy "
                    "by design (no-dependency comparison, same "
                    "as earlier graphics benches); pygame/SDL "
                    "would be faster and is the dependency this "
                    "design refuses.",
        "cube_12_triangles": {
            **arm(nod3["cube_seconds"], 90, py_cube),
            "nod3_hash": int(nod3["cube_hash"]),
            "python_hash": py_cube[0]["hash"],
            "hash_equal": int(nod3["cube_hash"]) ==
                          py_cube[0]["hash"],
            "spans": int(nod3["cube_spans"]),
            "pixels": int(nod3["cube_pixels"]),
            "drawn": int(nod3["cube_drawn"]),
        },
        "teapot_simple": {
            **arm(nod3["teapot_seconds"], 45, py_tea),
            "vertices": len(verts),
            "faces": len(faces),
            "nod3_hash": int(nod3["teapot_hash"]),
            "python_hash": py_tea[0]["hash"],
            "hash_equal": int(nod3["teapot_hash"]) ==
                          py_tea[0]["hash"],
            "spans": int(nod3["teapot_spans"]),
            "pixels": int(nod3["teapot_pixels"]),
            "drawn": int(nod3["teapot_drawn"]),
        },
        "widgets_render_input": {
            "iterations": 2000,
            "widgets": 7,
            "commands_per_frame": int(nod3["widget_commands"]),
            "nod3_seconds_median": round(nod3["widget_seconds"], 4),
            "iterations_per_second": round(
                2000 / nod3["widget_seconds"]),
        },
        "audio_decode_resample": {
            "iterations": 20,
            "work": "decode 1s stereo WAV to mono + resample "
                    "22050->44100",
            "output_frames": int(nod3["audio_frames"]),
            "nod3_seconds_median": round(nod3["audio_seconds"], 4),
            "ms_per_iteration": round(
                nod3["audio_seconds"] * 1000 / 20, 2),
        },
    }
    (HERE / "results.json").write_text(
        json.dumps(results, indent=2) + "\n")
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
