#!/usr/bin/env python3
"""SUPERARE blocco 6-8 integration: data declarative+columnar,
UI layout/input, audio synthesis, breakout determinism, embedded
arena subset. Bench numbers live in bench/superare/blocco68_bench.py.
"""
from __future__ import annotations

import os
import pathlib
import struct
import subprocess
import sys
import tempfile
import wave

ROOT = pathlib.Path(__file__).resolve().parents[1]
BUILD = ROOT / "build_general"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
CHECKS = 0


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
                        str(generated), "-o", str(exe),
                        "-lm", "-ldl"],
                       text=True, capture_output=True)
    assert p.returncode == 0, (p.stdout, p.stderr)
    return exe


def run(exe, *args, cwd=None):
    return subprocess.run([str(exe), *args], cwd=cwd, env=ENV,
                          text=True, capture_output=True, timeout=120)


def main():
    BUILD.mkdir(exist_ok=True)
    if not (BUILD / "nod3c").exists():
        subprocess.run(["cc", "-O2", "-std=c11",
                        f"-I{ROOT / 'include'}",
                        str(ROOT / "src/nod3c.c"),
                        "-o", str(BUILD / "nod3c"), "-lm"],
                       check=True)
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)

        # ---- data: declarative SQL + columnar + hostile spec ----
        prog = tmp / "data.n3"
        prog.write_text("""
import "std/data.n3";
capabilities file_read, file_write ".";
fn main() -> int {
    let db: int = sqlite_open(":memory:")["value"];
    sqlite_exec(db, "CREATE TABLE sales(k INTEGER, amount INTEGER);"
        + "CREATE TABLE dim(k INTEGER PRIMARY KEY, rate REAL);"
        + "INSERT INTO dim VALUES (0, 1.5), (1, 2.0);"
        + "INSERT INTO sales VALUES (0,600),(0,100),(1,700),(1,800);",
        list());
    var spec: map = map();
    set(spec, "from", "sales"); set(spec, "as", "s");
    var join_spec: map = map();
    set(join_spec, "table", "dim"); set(join_spec, "as", "d");
    set(join_spec, "on_left", "s.k");
    set(join_spec, "on_right", "d.k");
    set(spec, "join", join_spec);
    var cond: map = map();
    set(cond, "col", "s.amount"); set(cond, "op", ">=");
    set(cond, "value", 500);
    set(spec, "where", list(cond));
    set(spec, "group_by", list("s.k"));
    var sel_k: map = map();
    set(sel_k, "col", "s.k"); set(sel_k, "as", "k");
    var sel_n: map = map();
    set(sel_n, "agg", "count"); set(sel_n, "col", "s.amount");
    set(sel_n, "as", "n");
    var sel_t: map = map();
    set(sel_t, "agg", "sum");
    set(sel_t, "col", "s.amount * d.rate"); set(sel_t, "as", "total");
    set(spec, "select", list(sel_k, sel_n, sel_t));
    set(spec, "order_by", list("k"));
    let rows: list = data_query(db, spec)["value"];
    print("sql", len(rows), rows[0]["n"], rows[0]["total"],
          rows[1]["n"], rows[1]["total"]);
    # Hostile identifier: rejected, nothing executed.
    set(spec, "from", "sales; DROP TABLE sales");
    let hostile: map = data_query(db, spec);
    print("hostile", hostile["ok"], hostile["error"]);
    let still: map = sqlite_query(db,
        "SELECT COUNT(*) AS n FROM sales", list());
    print("still", still["value"][0]["n"]);
    sqlite_close(db);
    # Columnar: same shape, dense arrays.
    let key_col: int = data_col_seq(4, 1, 0, 2)["value"];
    let amounts: int = try_arr_create(4, 1,
        list(600, 700, 100, 800))["value"];
    let frame: int = data_col_frame(key_col, amounts)["value"];
    let dim: int = try_arr_create(2, 1, list(1.5, 2.0))["value"];
    let grouped: int =
        data_col_join_groupby(frame, dim, 500)["value"];
    let grows: list = data_col_get(grouped)["value"];
    print("col", grows[0][1], grows[0][2], grows[1][1],
          grows[1][2]);
    # Invalid key (5 with G=2) and invalid seq spec are defined.
    let bad_keys: int = try_arr_create(1, 1, list(5))["value"];
    let bad_frame: int = data_col_frame(bad_keys,
        try_arr_create(1, 1, list(900))["value"])["value"];
    let bad: map = data_col_join_groupby(bad_frame, dim, 500);
    print("badkey", bad["ok"], bad["error"]);
    let bad_seq: map = try_arr_create(4, 1, "seq:1:2:0");
    print("badseq", bad_seq["ok"], bad_seq["error"]);
    return 0;
}
""")
        exe = build(prog, "blocco68_data")
        p = run(exe, cwd=tmp)
        check("data runs", p.returncode == 0, p.stderr)
        check("declarative sql oracle",
              "sql 2 1 900 2 3000" in p.stdout, p.stdout)
        check("hostile identifier rejected",
              "hostile false invalid_identifier" in p.stdout
              and "still 4" in p.stdout, p.stdout)
        check("columnar oracle",
              "col 1 900 2 3000" in p.stdout, p.stdout)
        check("invalid key/seq defined",
              "badkey false invalid_data" in p.stdout
              and "badseq false invalid_data" in p.stdout, p.stdout)

        # ---- UI layout/input + audio synthesis ----
        prog = tmp / "ui_audio.n3"
        prog.write_text("""
import "std/ui.n3";
import "std/audio.n3";
capabilities graphics, file_write ".";
fn main() -> int {
    let nodes: list = list(
        ui_label(ui_node("button", 0, 0, 100, 30), "PLAY", "play"),
        ui_label(ui_node("button", 0, 0, 100, 30), "QUIT", "quit"));
    let extent: map = ui_layout_row(nodes, 10, 20, 5, 10);
    print("layout", nodes[0]["x"], nodes[1]["x"], extent["w"],
          extent["h"]);
    var state: map = ui_input_new();
    var tab: map = map();
    set(tab, "kind", "key"); set(tab, "key", "Tab");
    set(tab, "down", true);
    ui_input_event(state, nodes, tab);
    print("focus1", state["focus"]);
    ui_input_event(state, nodes, tab);
    print("focus2", state["focus"]);
    var enter: map = map();
    set(enter, "kind", "key"); set(enter, "key", "Return");
    set(enter, "down", true);
    ui_input_event(state, nodes, enter);
    print("pressed", state["pressed"]);
    var click: map = map();
    set(click, "kind", "mouse"); set(click, "x", 20);
    set(click, "y", 30); set(click, "button", 1);
    set(click, "down", true);
    ui_input_event(state, nodes, click);
    print("clicked", state["clicked"], state["focus"]);
    let rendered: map = ui_render_focus(nodes, list(0, 0, 0),
                                        state["focus"]);
    print("render", rendered["ok"], len(rendered["value"]));
    let tone: map = audio_tone(440, 100, 22050, "sine", 7);
    let saved: map = audio_save_wav("tone.wav", tone["value"],
                                    22050);
    print("wav", saved["ok"], saved["value"]);
    let bad: map = audio_tone(10, 100, 22050, "sine", 7);
    print("badtone", bad["ok"], bad["error"]);
    return 0;
}
""")
        exe = build(prog, "blocco68_ui_audio")
        p = run(exe, cwd=tmp)
        check("ui/audio runs", p.returncode == 0, p.stderr)
        check("layout row", "layout 15 125 220 40" in p.stdout,
              p.stdout)
        check("input focus/press/click",
              "focus1 play" in p.stdout
              and "focus2 quit" in p.stdout
              and "pressed quit" in p.stdout
              and "clicked play play" in p.stdout, p.stdout)
        check("render focus", "render true" in p.stdout, p.stdout)
        check("bad tone defined",
              "badtone false invalid_tone" in p.stdout, p.stdout)
        with wave.open(str(tmp / "tone.wav")) as wav:
            frames = wav.readframes(wav.getnframes())
            check("wav format", wav.getframerate() == 22050
                  and wav.getnchannels() == 1
                  and wav.getsampwidth() == 2
                  and wav.getnframes() == 2205,
                  f"{wav.getparams()}")
        samples = struct.unpack(f"<{len(frames) // 2}h", frames)
        crossings = sum(1 for a, b in zip(samples, samples[1:])
                        if (a < 0) != (b < 0))
        # 440 Hz for 0.1 s -> ~88 zero crossings.
        check("wav is 440Hz", 80 <= crossings <= 96, str(crossings))
        check("wav envelope decays",
              max(abs(s) for s in samples[:200])
              > max(abs(s) for s in samples[-200:]) * 2)

        # ---- breakout deterministic headless ----
        exe = build(ROOT / "examples/general/breakout.n3",
                    "blocco68_breakout")
        outs = []
        for _ in range(2):
            p = run(exe, "headless", "1200", "0", cwd=tmp)
            check("breakout runs", p.returncode == 0, p.stderr)
            outs.append(p.stdout.strip().splitlines()[-1])
        check("breakout deterministic", outs[0] == outs[1], outs)
        check("breakout playable state",
              "score" in outs[0] and "beeps" in outs[0]
              and (tmp / "breakout.png").exists()
              and (tmp / "breakout.wav").exists(), outs[0])

        # ---- embedded arena subset ----
        tool = [sys.executable, str(ROOT / "tools/nod3_embedded.py")]
        p = subprocess.run(tool + ["check", str(
            ROOT / "examples/general/embedded_control.n3")],
            text=True, capture_output=True)
        check("embedded accepts control", p.returncode == 0,
              p.stderr)
        bad = tmp / "bad_embedded.n3"
        bad.write_text('capabilities;\nfn main() -> int {\n'
                       '    print(read_text("x"));\n'
                       '    return 0;\n}\n')
        p = subprocess.run(tool + ["check", str(bad)],
                           text=True, capture_output=True)
        check("embedded rejects file io", p.returncode != 0
              and "read_text" in p.stderr, p.stderr)
        arena_exe = BUILD / "blocco68_arena"
        p = subprocess.run(tool + ["build", str(
            ROOT / "examples/general/embedded_control.n3"),
            "--arena", "65536", "--out", str(arena_exe)],
            text=True, capture_output=True)
        check("arena builds", p.returncode == 0, p.stderr)
        p = run(arena_exe, "100000", cwd=tmp)
        check("arena runs gc=0", p.returncode == 0
              and "gc 0" in p.stdout, p.stdout + p.stderr)

    print(f"blocco68 integration: {CHECKS}/{CHECKS} PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
