#!/usr/bin/env python3
"""Sistema GUI integration: real widgets as data (checkbox, radio
group, slider drag, textinput edit, listbox, scrollbar, progress,
menu dropdown, tabs), software 3D (z-buffer spans, cube/teapot,
deterministic hash), audio decode/resample/ADSR/mixer with a
Python `wave` oracle, native-window backend selection (X11 under
Xvfb when present, defined window_unavailable without a display),
and a syntax compile of the Win32 branch against a faithful stub
SDK (the branch itself is only proven on real Windows/MSVC CI).
Bench numbers: bench/sistema_gui/bench.py -> results.json."""
from __future__ import annotations

import os
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile
import wave

ROOT = pathlib.Path(__file__).resolve().parents[1]
CHECKS = 0
SKIPS = 0


def check(name, cond, detail=""):
    global CHECKS
    CHECKS += 1
    if not cond:
        raise AssertionError(f"{name}: {detail}")
    print(f"ok {name}")


def skip(name, why):
    global SKIPS
    SKIPS += 1
    print(f"skip {name}: {why}")


class Builder:
    def __init__(self, tmp: pathlib.Path):
        self.tmp = tmp
        self.env = {**os.environ, "NOD3_HOME": str(ROOT)}
        nod3c = os.environ.get("NOD3C")
        if nod3c:
            self.nod3c = pathlib.Path(nod3c)
        elif (ROOT / "build_general" / "nod3c").exists():
            self.nod3c = ROOT / "build_general" / "nod3c"
        else:
            self.nod3c = tmp / "nod3c"
            subprocess.run(
                ["cc", "-O2", "-std=c11", f"-I{ROOT / 'include'}",
                 f"-I{ROOT / 'src'}", str(ROOT / "src/nod3c.c"),
                 "-o", str(self.nod3c), "-lm"], check=True)

    def build(self, source: pathlib.Path, name: str) -> pathlib.Path:
        generated = self.tmp / f"{name}.c"
        p = subprocess.run([str(self.nod3c), "--general",
                            str(source), str(generated)],
                           env=self.env, text=True,
                           capture_output=True)
        assert p.returncode == 0, (p.stdout, p.stderr)
        exe = self.tmp / name
        p = subprocess.run(
            ["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
             f"-I{ROOT / 'include'}", str(generated), "-o", str(exe),
             "-lm", "-ldl"], text=True, capture_output=True)
        assert p.returncode == 0, (p.stdout, p.stderr)
        return exe

    def build_text(self, text: str, name: str) -> pathlib.Path:
        source = self.tmp / f"{name}.n3"
        source.write_text(text)
        return self.build(source, name)

    def run(self, exe, *args, cwd=None, env=None):
        return subprocess.run([str(exe), *args], cwd=cwd,
                              env=env or self.env, text=True,
                              capture_output=True, timeout=300)


UNIT = r'''
import "std/graphics.n3";
import "std/ui.n3";
import "std/gfx3d.n3";
import "std/audio.n3";
capabilities graphics, file_write ".";

fn expect(name: str, cond: bool) -> int {
    if (cond) { print("PASS", name); return 0; }
    print("FAIL", name);
    return 1;
}
fn key(state: map, nodes: list, k: str) -> nil {
    var e: map = map();
    set(e, "kind", "key"); set(e, "key", k); set(e, "down", true);
    ui_input_event(state, nodes, e);
    return nil;
}
fn mouse(state: map, nodes: list, x: int, y: int, button: int,
         down: bool) -> nil {
    var e: map = map();
    set(e, "kind", "mouse"); set(e, "x", x); set(e, "y", y);
    set(e, "button", button); set(e, "down", down);
    ui_input_event(state, nodes, e);
    return nil;
}
fn main() -> int {
    var failures: int = 0;
    # ---- constructors: defined validation errors ----
    failures = failures + expect("slider range error",
        ui_slider("s", 0, 0, 100, 20, "", 0, 5, 5, 1)["error"] ==
        "invalid_slider_range");
    failures = failures + expect("listbox selection error",
        ui_listbox("l", 0, 0, 100, 60, list("A"), 3, 2)["error"] ==
        "invalid_selection");
    failures = failures + expect("items error",
        ui_menu("m", 0, 0, 100, 20, "F", list())["error"] ==
        "invalid_items");
    failures = failures + expect("geometry error",
        ui_checkbox("c", 0, 0, 10, 10, "X", false)["error"] ==
        "invalid_widget_geometry");
    failures = failures + expect("textinput error",
        ui_textinput("t", 0, 0, 100, 20, "TOOLONG", "", 3)["error"] ==
        "invalid_textinput");
    failures = failures + expect("value clamped",
        ui_slider("s", 0, 0, 100, 20, "", 999, 0, 10, 1)
            ["value"]["value"] == 10);

    var nodes: list = list();
    push(nodes, ui_checkbox("cb", 10, 10, 160, 22, "SOUND",
                            false)["value"]);
    push(nodes, ui_radio("r1", 10, 40, 160, 22, "EASY", "diff",
                         true)["value"]);
    push(nodes, ui_radio("r2", 10, 64, 160, 22, "HARD", "diff",
                         false)["value"]);
    push(nodes, ui_slider("vol", 10, 92, 200, 30, "VOLUME",
                          30, 0, 100, 5)["value"]);
    push(nodes, ui_textinput("name", 10, 130, 200, 26, "IPHOX",
                             "NAME", 8)["value"]);
    push(nodes, ui_listbox("levels", 230, 10, 140, 90,
        list("ONE", "TWO", "THREE", "FOUR", "FIVE", "SIX"),
        0, 4)["value"]);
    push(nodes, ui_scrollbar("scr", 390, 10, 18, 120, 0, 100,
                             25, 5)["value"]);
    push(nodes, ui_progress("prog", 10, 166, 200, 18, "LOAD",
                            0.4)["value"]);
    push(nodes, ui_menu("menu", 230, 110, 140, 24, "FILE",
        list("NEW", "OPEN", "SAVE"))["value"]);
    push(nodes, ui_tabs("tabs", 10, 194, 300, 24,
        list("GAME", "AUDIO", "VIDEO"), 0)["value"]);
    let locked: map = ui_checkbox("locked", 390, 150, 80, 22,
                                  "LOCKED", false)["value"];
    ui_set_disabled(locked, true);
    push(nodes, locked);

    var state: map = ui_input_new();
    mouse(state, nodes, 15, 20, 1, true);
    failures = failures + expect("checkbox click toggles",
        ui_widget_value(ui_find(nodes, "cb")) == true and
        state["changed"] == "cb" and state["focus"] == "cb");
    key(state, nodes, "space");
    failures = failures + expect("checkbox space toggles back",
        ui_widget_value(ui_find(nodes, "cb")) == false);
    mouse(state, nodes, 15, 74, 1, true);
    failures = failures + expect("radio group exclusivity",
        ui_widget_value(ui_find(nodes, "r1")) == false and
        ui_widget_value(ui_find(nodes, "r2")) == true);
    key(state, nodes, "Up");
    failures = failures + expect("radio arrow selects previous and focuses it",
        ui_widget_value(ui_find(nodes, "r1")) == true and
        state["focus"] == "r1");
    mouse(state, nodes, 160, 118, 1, true);
    failures = failures + expect("slider click sets snapped value",
        ui_widget_value(ui_find(nodes, "vol")) == 75 and
        state["dragging"] == "vol");
    mouse(state, nodes, 60, 118, 0, false);
    failures = failures + expect("slider drag follows motion",
        ui_widget_value(ui_find(nodes, "vol")) == 25);
    mouse(state, nodes, 60, 118, 1, false);
    failures = failures + expect("drag ends on release", len(state["dragging"]) == 0);
    key(state, nodes, "Right");
    failures = failures + expect("slider arrow steps",
        ui_widget_value(ui_find(nodes, "vol")) == 30);
    key(state, nodes, "Tab");
    failures = failures + expect("tab traverses to textinput", state["focus"] == "name");
    key(state, nodes, "space");
    key(state, nodes, "T");
    key(state, nodes, "V");
    failures = failures + expect("textinput typing", ui_widget_value(
        ui_find(nodes, "name")) == "IPHOX TV");
    key(state, nodes, "BackSpace");
    key(state, nodes, "Left");
    key(state, nodes, "Delete");
    failures = failures + expect("textinput edit keys", ui_widget_value(
        ui_find(nodes, "name")) == "IPHOX ");
    key(state, nodes, "Return");
    failures = failures + expect("textinput submit", state["submitted"] == "name");
    failures = failures + expect("set_text too long",
        ui_set_text(ui_find(nodes, "name"),
                    "123456789")["error"] == "text_too_long");
    mouse(state, nodes, 240, 60, 1, true);
    failures = failures + expect("listbox click selects row",
        ui_widget_value(ui_find(nodes, "levels")) == 2);
    key(state, nodes, "End");
    failures = failures + expect("listbox End + offset follows",
        ui_widget_value(ui_find(nodes, "levels")) == 5 and
        get(ui_find(nodes, "levels"), "offset") == 2);
    key(state, nodes, "PageUp");
    failures = failures + expect("listbox PageUp",
        ui_widget_value(ui_find(nodes, "levels")) == 1);
    mouse(state, nodes, 399, 120, 1, true);
    failures = failures + expect("scrollbar track click pages",
        ui_widget_value(ui_find(nodes, "scr")) == 25);
    key(state, nodes, "Down");
    failures = failures + expect("scrollbar arrow steps",
        ui_widget_value(ui_find(nodes, "scr")) == 30);
    failures = failures + expect("progress never focusable",
        not contains(str(ui_focus_ids(nodes)), "prog"));
    mouse(state, nodes, 240, 120, 1, true);
    failures = failures + expect("menu opens, dropdown is hit area",
        get(ui_find(nodes, "menu"), "open") == true and
        ui_hit(nodes, 240, 160) == "menu");
    mouse(state, nodes, 240, 160, 1, true);
    failures = failures + expect("menu item picks and closes",
        ui_widget_value(ui_find(nodes, "menu")) == 1 and
        get(ui_find(nodes, "menu"), "open") == false and
        state["pressed"] == "menu");
    mouse(state, nodes, 220, 205, 1, true);
    failures = failures + expect("tabs click", ui_widget_value(
        ui_find(nodes, "tabs")) == 2);
    key(state, nodes, "Right");
    failures = failures + expect("tabs arrow wraps", ui_widget_value(
        ui_find(nodes, "tabs")) == 0);
    mouse(state, nodes, 400, 160, 1, true);
    failures = failures + expect("disabled widget ignores click",
        ui_widget_value(ui_find(nodes, "locked")) == false and
        state["focus"] != "locked");
    # Mutated-invalid widget state fails the whole render.
    set(ui_find(nodes, "vol"), "value", 9999);
    let bad_render: map = ui_render(nodes, list(0, 0, 0));
    failures = failures + expect("invalid widget state render error",
        bad_render["ok"] == false and
        bad_render["error"] == "invalid_widget:vol:range");
    set(ui_find(nodes, "vol"), "value", 30);
    let rendered: map = ui_render_state(nodes, list(16, 20, 28),
                                        state["focus"],
                                        state["hover"]);
    failures = failures + expect("widget render commands", rendered["ok"] and
        len(rendered["value"]) > 40);
    # Rounded controls never get a square "box" border (its
    # corners stick out over the rounded fill): borders, focus
    # and hover are "rbox" rings at the control radius.
    var square_boxes: int = 0;
    var rounded_borders: int = 0;
    var ci: int = 0;
    while (ci < len(rendered["value"])) {
        if (rendered["value"][ci][0] == "box") {
            square_boxes = square_boxes + 1;
        }
        if (rendered["value"][ci][0] == "rbox") {
            rounded_borders = rounded_borders + 1;
        }
        ci = ci + 1;
    }
    failures = failures + expect("no square box over rounded controls",
        square_boxes == 0 and rounded_borders > 5);
    # Segmented tabs: selected and unselected segments share the
    # exact inset geometry and radius, only colours differ.
    let tab_node: map = ui_tabs("seg", 0, 0, 312, 30,
        list("Generale", "Build", "Debug"), 0)["value"];
    let tab_cmds: list = ui_render(list(tab_node),
                                   list(0, 0, 0))["value"];
    var seg_shapes: list = list();
    ci = 0;
    while (ci < len(tab_cmds)) {
        let cmd: list = tab_cmds[ci];
        if (cmd[0] == "rrect") {
            push(seg_shapes, str(cmd[2]) + "," + str(cmd[3]) +
                 "," + str(cmd[4]) + "," + str(cmd[5]));
        }
        ci = ci + 1;
    }
    failures = failures + expect("tab segments identical shape",
        len(seg_shapes) == 3 and seg_shapes[0] == seg_shapes[1] and
        seg_shapes[1] == seg_shapes[2]);
    # Old node kinds keep their exact behavior.
    var old_nodes: list = list(
        ui_label(ui_node("button", 0, 0, 80, 24), "OK", "ok"));
    var old_state: map = ui_input_new();
    key(old_state, old_nodes, "Tab");
    key(old_state, old_nodes, "Return");
    failures = failures + expect("legacy button focus/press unchanged",
        old_state["focus"] == "ok" and
        old_state["pressed"] == "ok");

    # ---- graphics pack: atomic batch, hash, chunked draw ----
    let opened: map = gfx_open(480, 260, "W", "headless");
    let handle: int = opened["value"]["handle"];
    failures = failures + expect("headless backend declared",
        opened["value"]["backend"] == "headless");
    gfx_draw(handle, rendered["value"]);
    let rbox_ok: map = gfx_draw(handle, list(
        list("rbox", 10, 10, 100, 30, 6, 2, 255, 255, 255)));
    failures = failures + expect("rbox command draws", rbox_ok["ok"]);
    let rbox_bad: map = gfx_draw(handle, list(
        list("rbox", 10, 10, 100, 30, 6, 0, 255, 255, 255)));
    failures = failures + expect("rbox thickness validated",
        rbox_bad["ok"] == false);
    let hash1: str = gfx_present(handle)["value"]["hash"];
    let bad_batch: map = gfx_draw(handle, list(
        list("clear", 255, 0, 0), list("bogus", 1)));
    let hash2: str = gfx_present(handle)["value"]["hash"];
    failures = failures + expect("invalid batch draws nothing",
        bad_batch["ok"] == false and hash1 == hash2);
    var many: list = list();
    var mi: int = 0;
    while (mi < 10001) {
        push(many, list("pixel", mi % 480, floor(mi / 480),
                        255, 255, 255));
        mi = mi + 1;
    }
    let chunked: map = gfx_draw_chunked(handle, many);
    failures = failures + expect("chunked draw over batch limit",
        chunked["ok"] and chunked["value"] == 10001);
    gfx_close(handle);
    failures = failures + expect("double close is invalid_handle",
        gfx_close(handle)["error"] == "invalid_handle");

    # ---- 3D: projection, culling, z-buffer, determinism ----
    let proj: list = g3_perspective(55, 320 / 240, 0.1,
                                    100)["value"];
    let view: list = g3_look_at(list(0, 0, 5), list(0, 0, 0),
                                list(0, 1, 0))["value"];
    let vp: list = g3_mat_mul(proj, view);
    let center: map = g3_project(vp, list(0, 0, 0), 320, 240);
    failures = failures + expect("origin projects to center",
        center["visible"] and abs(center["x"] - 160) < 0.01 and
        abs(center["y"] - 120) < 0.01);
    failures = failures + expect("behind camera not visible",
        not g3_project(vp, list(0, 0, 10), 320, 240)["visible"]);
    failures = failures + expect("projection validation",
        g3_perspective(0, 1, 0.1, 10)["error"] ==
        "invalid_projection" and
        g3_look_at(list(0, 0, 0), list(0, 0, 0),
                   list(0, 1, 0))["error"] == "invalid_view");
    let cube: map = g3_cube(2)["value"];
    let model: list = g3_mat_mul(g3_rot_y(0.6), g3_rot_x(0.4));
    let scene: map = g3_render(cube, model, vp, 0, 0, 320, 240,
        list(0.5, 0.8, 0.6), list(10, 12, 18), true);
    failures = failures + expect("cube renders 6 of 12 triangles (culled)",
        scene["ok"] and scene["value"]["drawn"] == 6 and
        scene["value"]["pixels"] > 5000 and
        scene["value"]["spans"] < 1000);
    let scene2: map = g3_render(cube, model, vp, 0, 0, 320, 240,
        list(0.5, 0.8, 0.6), list(10, 12, 18), true);
    failures = failures + expect("3d commands deterministic",
        g3_commands_hash(scene["value"]["commands"]) ==
        g3_commands_hash(scene2["value"]["commands"]));
    let unculled: map = g3_render(cube, model, vp, 0, 0, 320,
        240, list(0.5, 0.8, 0.6), list(10, 12, 18), false);
    failures = failures + expect("unculled draws all, z-buffer same pixels",
        unculled["value"]["drawn"] == 12 and
        unculled["value"]["pixels"] >= scene["value"]["pixels"]);
    let teapot: map = g3_teapot_simple();
    failures = failures + expect("teapot mesh builds", teapot["ok"] and
        len(teapot["value"]["faces"]) > 400);
    let tm: list = g3_mat_mul(g3_translate(0, -0.7, 0),
        g3_mat_mul(g3_rot_y(-0.5), g3_scale(1.4, 1.4, 1.4)));
    let tscene: map = g3_render(teapot["value"], tm, vp, 0, 0,
        320, 240, list(0.5, 0.8, 0.6), list(10, 12, 18), true);
    failures = failures + expect("teapot renders", tscene["ok"] and
        tscene["value"]["drawn"] > 200 and
        tscene["value"]["pixels"] > 3000);
    failures = failures + expect("viewport validation",
        g3_render(cube, model, vp, 0, 0, 800, 240,
                  list(0, 1, 0), list(0, 0, 0),
                  true)["error"] == "invalid_viewport");
    failures = failures + expect("mesh validation",
        g3_mesh(list(list(0, 0, 0), list(1, 0, 0),
                     list(0, 1, 0)),
                list(list(0, 1, 9, 255, 0, 0)))["error"] ==
        "invalid_mesh");

    # ---- audio: decode/resample/ADSR/mixer ----
    let tone: list = audio_tone(440, 200, 22050, "sine",
                                7)["value"];
    let wav: list = audio_wav(tone, 22050)["value"];
    let dec: map = audio_decode_wav(wav);
    failures = failures + expect("wav roundtrip decode", dec["ok"] and
        dec["value"]["rate"] == 22050 and
        dec["value"]["frames"] == 4410 and
        dec["value"]["pcm"][100] == tone[100]);
    failures = failures + expect("truncated wav error",
        audio_decode_wav(list(82, 73, 70))["error"] ==
        "truncated_wav");
    let rs: map = audio_resample(tone, 22050, 44100);
    failures = failures + expect("resample doubles frames",
        rs["ok"] and floor(len(rs["value"]) / 2) == 8820);
    failures = failures + expect("resample rate error",
        audio_resample(tone, 100, 44100)["error"] ==
        "invalid_rate");
    let adsr: map = audio_tone_adsr(330, 300, 22050, "sawtooth",
                                    1, 20, 50, 0.6, 80);
    failures = failures + expect("adsr tone", adsr["ok"] and
        audio_stats(adsr["value"])["value"]["peak"] > 10000);
    failures = failures + expect("adsr validation",
        audio_tone_adsr(330, 100, 22050, "sine", 1, 60, 60,
                        0.5, 60)["error"] == "invalid_adsr");
    let env: map = audio_envelope_adsr(tone, 22050, 10, 20,
                                       0.5, 30);
    failures = failures + expect("adsr envelope applies", env["ok"] and
        audio_stats(env["value"])["value"]["peak"] <=
        audio_stats(tone)["value"]["peak"]);
    let chirp: map = audio_chirp(200, 1200, 250, 22050,
                                 "triangle");
    failures = failures + expect("chirp", chirp["ok"] and
        floor(len(chirp["value"]) / 2) == 5512);
    failures = failures + expect("sawtooth/pulse in audio_tone",
        audio_tone(220, 50, 22050, "sawtooth", 1)["ok"] and
        audio_tone(220, 50, 22050, "pulse", 1)["ok"]);
    let mixed: map = audio_mix_channels(list(
        audio_channel(0.5, -1, tone),
        audio_channel(0.5, 1, adsr["value"])));
    failures = failures + expect("mixer mono longest wins", mixed["ok"] and
        audio_stats(mixed["value"])["value"]["frames"] == 6615);
    failures = failures + expect("mixer channel validation",
        audio_mix_channels(list(audio_channel(0.5, 2,
            tone)))["error"] == "invalid_channel");
    let stereo: map = audio_mix_stereo(list(
        audio_channel(1, -1, tone),
        audio_channel(1, 1, adsr["value"])));
    let swav: map = audio_wav_stereo(stereo["value"], 22050);
    let sdec: map = audio_decode_wav(swav["value"]);
    failures = failures + expect("stereo wav roundtrip", stereo["ok"] and swav["ok"] and
        sdec["ok"] and sdec["value"]["channels"] == 2 and
        sdec["value"]["frames"] == 6615);
    failures = failures + expect("normalize peak",
        audio_stats(audio_normalize(tone, 30000)["value"])
            ["value"]["peak"] >= 29990);
    failures = failures + expect("fade/trim/reverse",
        audio_fade(tone, 22050, 10, 10)["ok"] and
        floor(len(audio_trim(tone, 22050, 50, 100)["value"])
              / 2) == 1103 and
        audio_reverse(tone)["ok"] and
        audio_trim(tone, 22050, 100, 50)["error"] ==
        "invalid_trim");
    print("failures", failures);
    return failures;
}
'''

DECODE_FILE = r'''
import "std/audio.n3";
capabilities file_read ".";
fn main() -> int {
    let argv = args();
    let bytes: map = try_read_bytes(argv[0]);
    if (not bytes["ok"]) { print("read failed"); return 1; }
    let dec: map = audio_decode_wav(bytes["value"]);
    if (not dec["ok"]) { print("decode", dec["error"]); return 1; }
    let stats: map = audio_stats(dec["value"]["pcm"])["value"];
    print("rate", dec["value"]["rate"],
          "channels", dec["value"]["channels"],
          "bits", dec["value"]["bits"],
          "frames", dec["value"]["frames"],
          "peak", stats["peak"]);
    return 0;
}
'''

WINDOW = r'''
import "std/graphics.n3";
capabilities graphics;
fn main() -> int {
    let opened: map = gfx_open(320, 200, "WIN", "window");
    print("open", opened["ok"], opened["error"]);
    if (not opened["ok"]) { return 1; }
    print("backend", opened["value"]["backend"]);
    let handle: int = opened["value"]["handle"];
    var frame: int = 0;
    while (frame < 20) {
        gfx_draw(handle, list(list("clear", 20, 30, 40),
            list("rect", frame * 4, 80, 40, 40, 255, 128, 0)));
        gfx_present(handle);
        frame = frame + 1;
    }
    print("close", gfx_close(handle)["ok"]);
    return 0;
}
'''

WIN32_STUB = r'''
#ifndef STUB_WINDOWS_H
#define STUB_WINDOWS_H
#include <stdint.h>
#include <stddef.h>
#include <wchar.h>
typedef void* HWND; typedef void* HDC; typedef void* HINSTANCE;
typedef void* HCURSOR; typedef void* HBRUSH; typedef void* HICON;
typedef uintptr_t WPARAM; typedef intptr_t LPARAM;
typedef intptr_t LRESULT; typedef intptr_t LONG_PTR;
typedef unsigned UINT; typedef unsigned long DWORD;
typedef int BOOL; typedef long LONG;
#define CALLBACK
#define FALSE 0
#define TRUE 1
typedef LRESULT (CALLBACK *WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef struct { UINT style; WNDPROC lpfnWndProc;
    int cbClsExtra; int cbWndExtra; HINSTANCE hInstance;
    HICON hIcon; HCURSOR hCursor; HBRUSH hbrBackground;
    const wchar_t* lpszMenuName; const wchar_t* lpszClassName;
} WNDCLASSW;
typedef struct { LONG left; LONG top; LONG right; LONG bottom; } RECT;
typedef struct { HWND hwnd; UINT message; WPARAM wParam;
    LPARAM lParam; DWORD time; LONG pt_x; LONG pt_y; } MSG;
typedef struct { DWORD biSize; LONG biWidth; LONG biHeight;
    unsigned short biPlanes; unsigned short biBitCount;
    DWORD biCompression; DWORD biSizeImage; LONG biXPelsPerMeter;
    LONG biYPelsPerMeter; DWORD biClrUsed; DWORD biClrImportant;
} BITMAPINFOHEADER;
typedef struct { BITMAPINFOHEADER bmiHeader; unsigned bmiColors[1];
} BITMAPINFO;
#define LOWORD(l) ((unsigned short)((uintptr_t)(l) & 0xffff))
#define HIWORD(l) ((unsigned short)(((uintptr_t)(l) >> 16) & 0xffff))
#define GWLP_USERDATA (-21)
#define WM_DESTROY 0x0002
#define WM_PAINT 0x000F
#define WM_CLOSE 0x0010
#define WM_KEYDOWN 0x0100
#define WM_KEYUP 0x0101
#define WM_CHAR 0x0102
#define WM_SYSKEYDOWN 0x0104
#define WM_SYSKEYUP 0x0105
#define WM_MOUSEMOVE 0x0200
#define WM_LBUTTONDOWN 0x0201
#define WM_LBUTTONUP 0x0202
#define WM_RBUTTONDOWN 0x0204
#define WM_RBUTTONUP 0x0205
#define WM_MBUTTONDOWN 0x0207
#define WM_MBUTTONUP 0x0208
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_ESCAPE 0x1B
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_DELETE 0x2E
#define CS_OWNDC 0x0020
#define WS_OVERLAPPEDWINDOW 0x00CF0000L
#define WS_THICKFRAME 0x00040000L
#define WS_MAXIMIZEBOX 0x00010000L
#define CW_USEDEFAULT ((int)0x80000000)
#define SW_SHOW 5
#define BLACK_BRUSH 4
#define IDC_ARROW ((const wchar_t*)(uintptr_t)32512)
#define MAKEINTRESOURCEW(i) ((const wchar_t*)(uintptr_t)(i))
#define BI_RGB 0
#define DIB_RGB_COLORS 0
#define SRCCOPY 0x00CC0020
#define PM_REMOVE 0x0001
LONG_PTR GetWindowLongPtrW(HWND, int);
LONG_PTR SetWindowLongPtrW(HWND, int, LONG_PTR);
LRESULT DefWindowProcW(HWND, UINT, WPARAM, LPARAM);
BOOL ValidateRect(HWND, const RECT*);
HWND SetCapture(HWND);
BOOL ReleaseCapture(void);
HINSTANCE GetModuleHandleW(const wchar_t*);
HCURSOR LoadCursorW(HINSTANCE, const wchar_t*);
void* GetStockObject(int);
unsigned short RegisterClassW(const WNDCLASSW*);
BOOL AdjustWindowRect(RECT*, DWORD, BOOL);
HWND CreateWindowExW(DWORD, const wchar_t*, const wchar_t*, DWORD,
    int, int, int, int, HWND, void*, HINSTANCE, void*);
BOOL DestroyWindow(HWND);
BOOL ShowWindow(HWND, int);
BOOL UpdateWindow(HWND);
HDC GetDC(HWND);
int ReleaseDC(HWND, HDC);
int StretchDIBits(HDC, int, int, int, int, int, int, int, int,
    const void*, const BITMAPINFO*, UINT, DWORD);
BOOL PeekMessageW(MSG*, HWND, UINT, UINT, UINT);
BOOL TranslateMessage(const MSG*);
LRESULT DispatchMessageW(const MSG*);
/* Clipboard / wheel / modifiers (try_gfx_clipboard backend). */
typedef void* HANDLE; typedef void* HGLOBAL;
typedef struct { LONG x; LONG y; } POINT;
#define WM_SYSCHAR 0x0106
#define WM_MOUSEWHEEL 0x020A
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_LWIN 0x5B
#define VK_RWIN 0x5C
#define CF_UNICODETEXT 13
#define GMEM_MOVEABLE 0x0002
#define CP_UTF8 65001
short GetKeyState(int);
BOOL ScreenToClient(HWND, POINT*);
BOOL OpenClipboard(HWND);
BOOL CloseClipboard(void);
BOOL EmptyClipboard(void);
HANDLE SetClipboardData(UINT, HANDLE);
HANDLE GetClipboardData(UINT);
HGLOBAL GlobalAlloc(UINT, size_t);
void* GlobalLock(HGLOBAL);
BOOL GlobalUnlock(HGLOBAL);
HGLOBAL GlobalFree(HGLOBAL);
int WideCharToMultiByte(UINT, DWORD, const wchar_t*, int,
                        char*, int, const char*, int*);
#endif
'''

WIN32_HARNESS = r'''
#define _WIN32 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "windows.h"
#define N3G_COLD static
enum { N3G_NIL, N3G_NUMBER, N3G_STRING, N3G_LIST, N3G_MAP, N3G_BOOL };
typedef struct N3GValue N3GValue;
typedef struct { size_t len; N3GValue* data; } N3GList;
struct N3GValue { int kind; union { double number;
    const char* str; N3GList* list; int boolean; } as; };
N3GValue n3g_map(void); N3GValue n3g_list(void); N3GValue n3g_nil(void);
N3GValue n3g_str(const char*); N3GValue n3g_num(double);
N3GValue n3g_bool(int); void n3g_set(N3GValue, N3GValue, N3GValue);
void n3g_push(N3GValue, N3GValue);
N3GValue n3g_io_result(int, N3GValue, const char*);
const char* n3g_copy(const char*);
const char* n3g_str_flat_c(const char*);
size_t n3g_str_len_c(const char*);
double n3g_native_handle_encode(void*);
FILE* n3g_fopen(const char*, const char*);
wchar_t* n3g_utf8_to_wide(const char*);
#include "nod3_pack_graphics.h"
int main(void) { return 0; }
'''


def main():
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        builder = Builder(tmp)

        unit = builder.build_text(UNIT, "sistema_gui_unit")
        p = builder.run(unit, cwd=tmp)
        print(p.stdout)
        check("unit program passes", p.returncode == 0 and
              "FAIL" not in p.stdout and "failures 0" in p.stdout,
              p.stderr)
        passes = [ln for ln in p.stdout.splitlines()
                  if ln.startswith("PASS ")]
        check("unit assertion count", len(passes) >= 45,
              str(len(passes)))

        # Python wave oracle: files NOD3 must decode (8/16/24-bit,
        # mono/stereo), peaks computed independently here.
        decoder = builder.build_text(DECODE_FILE, "sistema_gui_decode")
        cases = []
        # 16-bit stereo, peak 20000 in left, 10000 right -> mono
        # downmix peak 15000.
        frames = b"".join(struct.pack("<hh", 20000, 10000)
                           for _ in range(100))
        cases.append(("stereo16.wav", 2, 2, 44100, frames,
                      "rate 44100 channels 2 bits 16 frames 100 "
                      "peak 15000"))
        # 8-bit mono unsigned: 255 -> (255-128)*256 = 32512.
        cases.append(("mono8.wav", 1, 1, 8000, bytes([255] * 50),
                      "rate 8000 channels 1 bits 8 frames 50 "
                      "peak 32512"))
        # 24-bit mono: 0x400000 -> 4194304/256 = 16384.
        frames24 = b"".join(struct.pack("<i", 0x400000)[:3]
                             for _ in range(40))
        cases.append(("mono24.wav", 1, 3, 48000, frames24,
                      "rate 48000 channels 1 bits 24 frames 40 "
                      "peak 16384"))
        for name, channels, width, rate, data, expected in cases:
            path = tmp / name
            with wave.open(str(path), "wb") as wf:
                wf.setnchannels(channels)
                wf.setsampwidth(width)
                wf.setframerate(rate)
                wf.writeframes(data)
            p = builder.run(decoder, name, cwd=tmp)
            check(f"decode {name}", p.returncode == 0 and
                  expected in p.stdout, p.stdout + p.stderr)

        # gui_demo: deterministic headless, artifacts decodable.
        demo = builder.build(
            ROOT / "examples/general/gui_demo.n3", "gui_demo")
        outs = []
        for _ in range(2):
            p = builder.run(demo, cwd=tmp)
            check("gui_demo runs", p.returncode == 0, p.stderr)
            outs.append(p.stdout)
        check("gui_demo deterministic", outs[0] == outs[1], outs)
        for needle in ("backend headless", "music true hard true",
                       "name IPHOX TV", "submitted name",
                       "audio wav_bytes"):
            check(f"gui_demo prints {needle!r}",
                  needle in outs[0], outs[0])
        check("gui_demo png written",
              (tmp / "gui_demo.png").read_bytes()[:8] ==
              b"\x89PNG\r\n\x1a\n")
        with wave.open(str(tmp / "gui_demo.wav")) as wf:
            check("gui_demo wav is stereo 22050",
                  wf.getnchannels() == 2 and
                  wf.getframerate() == 22050 and
                  wf.getnframes() == 6615)

        # Native window: defined error without a display; real
        # X11 window under Xvfb when available.
        window = builder.build_text(WINDOW, "sistema_gui_window")
        env = {k: v for k, v in builder.env.items()
               if k != "DISPLAY"}
        p = builder.run(window, cwd=tmp, env=env)
        if os.name == "nt":
            check("win32 window opens", p.returncode == 0 and
                  "backend win32" in p.stdout, p.stdout)
        elif sys.platform == "darwin":
            # Blocco A: macOS has a real Cocoa backend now; a
            # GUI session is expected on the runner.
            check("cocoa window opens", p.returncode == 0 and
                  "backend cocoa" in p.stdout, p.stdout)
        else:
            check("window without display is defined error",
                  "window_unavailable" in p.stdout, p.stdout)
            if shutil.which("xvfb-run"):
                p = subprocess.run(
                    ["xvfb-run", "-a", str(window)], cwd=tmp,
                    env=builder.env, text=True,
                    capture_output=True, timeout=120)
                check("x11 window under Xvfb",
                      p.returncode == 0 and
                      "backend x11" in p.stdout and
                      "close true" in p.stdout,
                      p.stdout + p.stderr)
            else:
                skip("x11 window", "xvfb-run not installed")

        # Win32 branch syntax against a faithful stub SDK. This
        # proves the branch parses/type-checks as C11; it does not
        # prove runtime behavior on Windows (MSVC CI does that).
        clang = shutil.which("clang") or shutil.which("cc")
        if clang:
            stub_dir = tmp / "winstub"
            stub_dir.mkdir()
            (stub_dir / "windows.h").write_text(WIN32_STUB)
            harness = stub_dir / "harness.c"
            harness.write_text(WIN32_HARNESS)
            p = subprocess.run(
                [clang, "-std=c11", "-Wall", "-Wextra", "-Werror",
                 "-Wno-unused-function", f"-I{stub_dir}",
                 f"-I{ROOT / 'include'}", "-c", str(harness),
                 "-o", str(stub_dir / "harness.o")],
                text=True, capture_output=True)
            check("win32 branch compiles (stub SDK)",
                  p.returncode == 0, p.stderr)
        else:
            skip("win32 branch compile", "no C compiler")

    print(f"sistema_gui: {CHECKS} checks, {SKIPS} skips, all ok")


if __name__ == "__main__":
    main()
