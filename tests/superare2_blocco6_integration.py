#!/usr/bin/env python3
"""SUPERARE2 blocco 6 integration: dictionary encoding, full
columnar aggregates (count/sum/avg/min/max), sparse hash join,
UI disabled/hover/wrap, PCM tools + WAV oracle, ALSA typed-FFI
probe (declared skip when libasound is absent), dashboard
determinism. Bench numbers: bench/superare/blocco6_bench.py."""
from __future__ import annotations

import ctypes.util
import math
import os
import pathlib
import struct
import subprocess
import tempfile
import wave

ROOT = pathlib.Path(__file__).resolve().parents[1]
BUILD = ROOT / "build_general"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
CHECKS = 0
SKIPS = 0


def check(name, cond, detail=""):
    global CHECKS
    CHECKS += 1
    if not cond:
        raise AssertionError(f"{name}: {detail}")
    print(f"ok {name}")


def build(source: pathlib.Path, name: str) -> pathlib.Path:
    generated = BUILD / f"{name}.c"
    p = subprocess.run([str(BUILD / "nod3c"), "--general",
                        str(source), str(generated)],
                       env=ENV, text=True, capture_output=True)
    assert p.returncode == 0, (p.stdout, p.stderr)
    exe = BUILD / name
    p = subprocess.run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra",
                        "-Werror", f"-I{ROOT / 'include'}",
                        str(generated), "-o", str(exe), "-lm", "-ldl"],
                       text=True, capture_output=True)
    assert p.returncode == 0, (p.stdout, p.stderr)
    return exe


def run(exe, *args, cwd=None):
    return subprocess.run([str(exe), *args], cwd=cwd, env=ENV,
                          text=True, capture_output=True, timeout=180)


def main():
    BUILD.mkdir(exist_ok=True)
    if not (BUILD / "nod3c").exists():
        subprocess.run(["cc", "-O2", "-std=c11",
                        f"-I{ROOT / 'include'}",
                        str(ROOT / "src/nod3c.c"),
                        "-o", str(BUILD / "nod3c"), "-lm"], check=True)
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)

        # ---- data: dict encode, groupby_agg, join_lookup ----
        prog = tmp / "data6.n3"
        prog.write_text("""
import "std/data.n3";
capabilities file_read ".", file_write ".";
fn main() -> int {
    let labels: list = list("b", "a", "b", "c", "a", "b", "d");
    let enc: map = data_dict_encode(labels);
    print(enc["value"]["dict"][0], enc["value"]["dict"][1],
          enc["value"]["dict"][2], enc["value"]["dict"][3]);
    let codes: list = data_dict_codes_list(
        enc["value"]["codes"])["value"];
    print(codes[0], codes[1], codes[2], codes[6]);
    let back: map = data_dict_decode(enc["value"]["dict"], codes);
    print(back["value"][0], back["value"][3], back["value"][6]);
    print(data_dict_encode(list("x", 3))["error"]);
    print(data_dict_decode(enc["value"]["dict"], list(9))["error"]);
    # b: 10,30,50 rate2 thr10 -> 20,60,100; a: 20 rate1;
    # c: 40 rate0.5 -> 20; d: 1 rate3 filtered out -> empty group.
    let frame: int = data_col_frame(enc["value"]["codes"],
        data_col_from_list(list(10, 20, 30, 40, 5, 50, 1))
            ["value"])["value"];
    let dim: int = data_col_from_list(list(2, 1, 0.5, 3))["value"];
    let agg: int = data_groupby_agg(frame, dim, 10)["value"];
    let rows: list = data_agg_rows(agg, enc["value"]["dict"])["value"];
    var i: int = 0;
    while (i < len(rows)) {
        let r: map = rows[i];
        print(r["label"], r["count"], r["sum"], r["avg"],
              r["min"], r["max"]);
        i = i + 1;
    }
    # Sparse hash join: unsorted dim, negative/large keys.
    let sparse: int = data_col_from_list(
        list(100000, -7, 42, -7))["value"];
    let dim2: int = try_arr_create(3, 2,
        list(42, 1.5, 100000, 2.5, -7, 3.5))["value"];
    let joined: list = data_col_get(
        data_join_lookup(sparse, dim2)["value"])["value"];
    print(joined[0][0], joined[1][0], joined[2][0], joined[3][0]);
    print(data_join_lookup(
        data_col_from_list(list(9))["value"], dim2)["error"]);
    let dup: int = try_arr_create(2, 2,
        list(1, 1, 1, 2))["value"];
    print(data_join_lookup(
        data_col_from_list(list(1))["value"], dup)["error"]);
    print(data_join_lookup(
        data_col_from_list(list(1.5))["value"], dim2)["error"]);
    # Key out of dense range in groupby_agg: defined error.
    let bad: int = data_frame_from_lists(list(0, 7),
                                         list(10, 10))["value"];
    print(data_groupby_agg(bad, dim, 0)["error"]);
    return 0;
}
""")
        out = run(build(prog, "b6_data")).stdout.strip().splitlines()
        check("dict first-appearance order", out[0] == "b a c d", out)
        check("dict codes", out[1] == "0 1 0 3", out)
        check("dict decode roundtrip", out[2] == "b c d", out)
        check("dict non-string label refused",
              out[3] == "invalid_data", out)
        check("dict decode out of range refused",
              out[4] == "invalid_data", out)
        check("agg b count/sum/avg/min/max",
              out[5] == "b 3 180 60 20 100", out)
        check("agg a", out[6] == "a 1 20 20 20 20", out)
        check("agg c", out[7] == "c 1 20 20 20 20", out)
        check("agg empty group all-zero declared",
              out[8] == "d 0 0 0 0 0", out)
        check("join_lookup sparse order preserved",
              out[9] == "2.5 3.5 1.5 3.5", out)
        check("join_lookup missing key refused",
              out[10] == "invalid_data", out)
        check("join_lookup duplicate dim key refused",
              out[11] == "invalid_data", out)
        check("join_lookup non-integer key refused",
              out[12] == "invalid_data", out)
        check("groupby_agg dense key out of range refused",
              out[13] == "invalid_data", out)

        # ---- UI: disabled, hover, wrap, Home/End ----
        prog = tmp / "ui6.n3"
        prog.write_text("""
import "std/ui.n3";
fn ev(kind: str, key: str, x: int, y: int, down: bool) -> map {
    var e: map = map();
    set(e, "kind", kind); set(e, "key", key);
    set(e, "x", x); set(e, "y", y);
    set(e, "button", 1); set(e, "down", down);
    return e;
}
fn main() -> int {
    var nodes: list = list();
    push(nodes, ui_label(ui_node("button", 0, 0, 100, 30),
                         "one", "one"));
    push(nodes, ui_set_disabled(
        ui_label(ui_node("button", 0, 0, 100, 30), "two", "two"),
        true));
    push(nodes, ui_label(ui_node("button", 0, 0, 100, 30),
                         "three", "three"));
    let extent: map = ui_layout_wrap(nodes, 0, 0, 240, 10, 10);
    print(extent["lines"], extent["w"], extent["h"]);
    print(nodes[0]["x"], nodes[0]["y"], nodes[1]["x"],
          nodes[2]["x"], nodes[2]["y"]);
    var state: map = ui_input_new();
    ui_input_event(state, nodes, ev("key", "Tab", 0, 0, true));
    print("focus1", state["focus"]);
    ui_input_event(state, nodes, ev("key", "Tab", 0, 0, true));
    print("focus2 skips disabled", state["focus"]);
    ui_input_event(state, nodes, ev("key", "Home", 0, 0, true));
    print("home", state["focus"]);
    ui_input_event(state, nodes, ev("key", "End", 0, 0, true));
    print("end", state["focus"]);
    # Hover over disabled "two" (x=120..220,y=10..40): no hover.
    ui_input_event(state, nodes, ev("mouse", "", 130, 20, false));
    print("hover disabled", len(state["hover"]));
    ui_input_event(state, nodes, ev("mouse", "", 20, 20, false));
    print("hover one", state["hover"], len(state["clicked"]));
    ui_input_event(state, nodes, ev("mouse", "", 130, 20, true));
    print("click disabled", len(state["clicked"]), state["focus"]);
    ui_input_event(state, nodes, ev("mouse", "", 20, 20, true));
    print("click one", state["clicked"], state["focus"]);
    let rendered: map = ui_render_state(nodes, list(0, 0, 0),
                                        state["focus"],
                                        state["hover"]);
    print("cmds", len(rendered["value"]));
    return 0;
}
""")
        out = run(build(prog, "b6_ui")).stdout.strip().splitlines()
        check("wrap lines/extent", out[0] == "2 230 90", out)
        check("wrap positions", out[1] == "10 10 120 10 50", out)
        check("tab focus first", out[2] == "focus1 one", out)
        check("tab skips disabled",
              out[3] == "focus2 skips disabled three", out)
        check("home", out[4] == "home one", out)
        check("end", out[5] == "end three", out)
        check("hover disabled none", out[6] == "hover disabled 0", out)
        check("hover move no click", out[7] == "hover one one 0", out)
        check("click disabled ignored",
              out[8] == "click disabled 0 three", out)
        check("click enabled", out[9] == "click one one one", out)
        # clear + 3 rect + 3 text + hover box + focus box
        check("render_state cmds", out[10] == "cmds 9", out)

        # ---- audio: stats/gain/concat + WAV oracle ----
        prog = tmp / "audio6.n3"
        prog.write_text("""
import "std/audio.n3";
capabilities file_write ".";
fn main() -> int {
    let tone: map = audio_tone(440, 100, 22050, "sine", 1);
    let stats: map = audio_stats(tone["value"]);
    print(stats["value"]["frames"], stats["value"]["peak"]);
    let quiet: map = audio_gain(tone["value"], 0.5);
    let qstats: map = audio_stats(quiet["value"]);
    print(qstats["value"]["peak"]);
    let loud: map = audio_gain(tone["value"], 4);
    let lstats: map = audio_stats(loud["value"]);
    print(lstats["value"]["peak"]);
    let both: map = audio_concat(tone["value"], quiet["value"]);
    print(audio_stats(both["value"])["value"]["frames"]);
    print(audio_stats(list(1, 2, 3))["error"]);
    print(audio_gain(tone["value"], -1)["error"]);
    let wav: map = audio_save_wav("tone6.wav", tone["value"], 22050);
    print(wav["value"]);
    return 0;
}
""")
        exe = build(prog, "b6_audio")
        out = run(exe, cwd=tmp).stdout.strip().splitlines()
        frames, peak = out[0].split()
        check("tone frames 2205", frames == "2205", out)
        check("tone peak near 26000 envelope",
              24000 < int(peak) <= 26000, out)
        check("gain 0.5 halves peak",
              abs(int(out[1]) * 2 - int(peak)) <= 2, out)
        check("gain 4 clamps full-scale", out[2] == "32768", out)
        check("concat doubles frames", out[3] == "4410", out)
        check("odd pcm refused", out[4] == "invalid_pcm", out)
        check("negative gain refused", out[5] == "invalid_pcm", out)
        with wave.open(str(tmp / "tone6.wav")) as w:
            check("wav params", (w.getnchannels(), w.getsampwidth(),
                                 w.getframerate(), w.getnframes())
                  == (1, 2, 22050, 2205))
            raw = w.readframes(2205)
        samples = struct.unpack("<2205h", raw)
        check("wav peak matches stats",
              max(abs(s) for s in samples) == int(peak))
        # Zero crossings of a 440 Hz sine over 100 ms ~= 88.
        crossings = sum(1 for a, b in zip(samples, samples[1:])
                        if (a < 0) != (b < 0))
        check("wav frequency ~440Hz by zero crossings",
              80 <= crossings <= 96, crossings)
        rms = math.sqrt(sum(s * s for s in samples) / len(samples))
        check("wav rms sane for decaying sine", 4000 < rms < 16000, rms)

        # ---- ALSA via typed FFI (probe only, declared) ----
        global SKIPS
        if ctypes.util.find_library("asound"):
            prog = tmp / "alsa6.n3"
            prog.write_text("""
capabilities native;
native fn alsa_version() -> str from "asound"
    symbol "snd_asoundlib_version";
fn main() -> int { print(alsa_version()); return 0; }
""")
            out = run(build(prog, "b6_alsa")).stdout.strip()
            check("libasound probed via typed FFI",
                  out[:2] == "1.", out)
        else:
            SKIPS += 1
            print("skip libasound absent (declared)")

        # ---- floor/ceil on boxed fractional (pre-existing bug
        # found by m14_blocco_c: identity elision on unproved
        # kind-3 pair dropped the floor) ----
        prog = tmp / "floor6.n3"
        prog.write_text("""
fn main() -> int {
    var m: map = map(); set(m, "v", 2.7);
    print(floor(m["v"] * 1000000), ceil(m["v"] * 1000000),
          floor(m["v"] + 1000000), ceil(m["v"] - 1000000));
    let i: int = 7;
    print(floor(i * 3), ceil(i + 1));
    return 0;
}
""")
        out = run(build(prog, "b6_floor")).stdout.strip().splitlines()
        check("floor/ceil boxed fractional applied",
              out[0] == "2700000 2700000 1000002 -999997"
              or out[0].startswith("2699999"), out)
        check("floor/ceil proved int identity",
              out[1] == "21 8", out)

        # ---- dashboard example deterministic ----
        exe = build(ROOT / "examples/general/dashboard.n3",
                    "b6_dashboard")
        r1 = run(exe, "20000", cwd=tmp)
        r2 = run(exe, "20000", cwd=tmp)
        check("dashboard exit 0", r1.returncode == 0, r1.stderr)
        check("dashboard deterministic", r1.stdout == r2.stdout)
        check("dashboard categories+input",
              "categories 12" in r1.stdout
              and "clicked games" in r1.stdout, r1.stdout[:200])
        check("dashboard png/wav written",
              (tmp / "dashboard.png").exists()
              and (tmp / "dashboard.wav").exists())
    print(f"PASS {CHECKS} checks, {SKIPS} skipped (declared)")


if __name__ == "__main__":
    main()
