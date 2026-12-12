#!/usr/bin/env python3
"""SUPERARE blocco 6-8 bench: data vs SQL/pandas, game vs Python,
mobile ARM64/qemu + embedded arena. Same dataset/method per arm,
oracle-checked. Results -> blocco68_results.json + printed table.

Dataset (identical formulas everywhere): N=200000 sales rows,
key=(i*37)%100, amount=(i*91+13)%1000; dim 100 rows
rate=1+(k%7)*0.5. Query: filter amount>=500, join dim,
group by key -> count, sum(amount*rate), ordered by key.
Per-query time is measured in-process over repeats (median);
cold process wall is reported separately.
"""
from __future__ import annotations

import json
import os
import pathlib
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
BUILD = ROOT / "build_general"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
N = 200_000
REPEATS = 15
RESULTS: dict = {}


def run(cmd, cwd=None, env=None, timeout=300):
    started = time.perf_counter()
    p = subprocess.run([str(c) for c in cmd], cwd=cwd,
                       env=env or ENV, text=True,
                       capture_output=True, timeout=timeout)
    return p, time.perf_counter() - started


def build_nod3(source: pathlib.Path, name: str) -> pathlib.Path:
    generated = BUILD / f"{name}.c"
    p, _ = run([BUILD / "nod3c", "--general", source, generated])
    assert p.returncode == 0, (p.stdout, p.stderr)
    exe = BUILD / name
    p, _ = run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra",
                f"-I{ROOT / 'include'}", generated, "-o", exe,
                "-lm", "-ldl"])
    assert p.returncode == 0, (p.stdout, p.stderr)
    return exe


def oracle():
    groups = {}
    for i in range(N):
        key = (i * 37) % 100
        amount = (i * 91 + 13) % 1000
        if amount >= 500:
            rate = 1 + (key % 7) * 0.5
            count, total = groups.get(key, (0, 0.0))
            groups[key] = (count + 1, total + amount * rate)
    return groups


SETUP_SQL = f"""
CREATE TABLE sales(k INTEGER, amount INTEGER);
CREATE TABLE dim(k INTEGER PRIMARY KEY, rate REAL);
WITH RECURSIVE c(i) AS (SELECT 0 UNION ALL SELECT i+1 FROM c
                        WHERE i < {N - 1})
INSERT INTO sales SELECT (i*37)%100, (i*91+13)%1000 FROM c;
WITH RECURSIVE c(i) AS (SELECT 0 UNION ALL SELECT i+1 FROM c
                        WHERE i < 99)
INSERT INTO dim SELECT i, 1.0 + (i%7)*0.5 FROM c;
CREATE INDEX idx_sales_k ON sales(k);
CREATE INDEX idx_sales_amount ON sales(amount);
"""
QUERY_SQL = ("SELECT s.k AS k, COUNT(s.amount) AS n, "
             "SUM(s.amount * d.rate) AS total FROM sales AS s "
             "JOIN dim AS d ON d.k = s.k WHERE s.amount >= ? "
             "GROUP BY s.k ORDER BY s.k")


def check_groups(groups, expected, arm):
    assert len(groups) == len(expected), (arm, len(groups))
    for key, (count, total) in expected.items():
        got_count, got_total = groups[key]
        assert got_count == count, (arm, key, got_count, count)
        assert abs(got_total - total) < 0.01, (arm, key, got_total,
                                               total)


def bench_data(tmp: pathlib.Path):
    expected = oracle()
    # --- NOD3 declarative data_query over SQLite ---
    nod3_sqlite = tmp / "data_sqlite.n3"
    nod3_sqlite.write_text(f'''
import "std/data.n3";
capabilities file_read, file_write ".";
fn main() -> int {{
    let db: int = sqlite_open(":memory:")["value"];
    sqlite_exec(db, {json.dumps(SETUP_SQL)}, list());
    var spec: map = map();
    set(spec, "from", "sales");
    set(spec, "as", "s");
    var join_spec: map = map();
    set(join_spec, "table", "dim");
    set(join_spec, "as", "d");
    set(join_spec, "on_left", "s.k");
    set(join_spec, "on_right", "d.k");
    set(spec, "join", join_spec);
    var cond: map = map();
    set(cond, "col", "s.amount");
    set(cond, "op", ">=");
    set(cond, "value", 500);
    set(spec, "where", list(cond));
    set(spec, "group_by", list("s.k"));
    var sel_k: map = map();
    set(sel_k, "col", "s.k");
    set(sel_k, "as", "k");
    var sel_n: map = map();
    set(sel_n, "agg", "count");
    set(sel_n, "col", "s.amount");
    set(sel_n, "as", "n");
    var sel_t: map = map();
    set(sel_t, "agg", "sum");
    set(sel_t, "col", "s.amount * d.rate");
    set(sel_t, "as", "total");
    set(spec, "select", list(sel_k, sel_n, sel_t));
    set(spec, "order_by", list("k"));
    var times: list = list();
    var rows: list = list();
    var r: int = 0;
    while (r < {REPEATS}) {{
        let started: num = monotonic();
        let result: map = data_query(db, spec);
        push(times, (monotonic() - started) * 1000);
        if (not result["ok"]) {{
            print("error", result["error"]);
            return 1;
        }}
        rows = result["value"];
        r = r + 1;
    }}
    var i: int = 0;
    while (i < len(rows)) {{
        print("row", rows[i]["k"], rows[i]["n"], rows[i]["total"]);
        i = i + 1;
    }}
    print("times", join(map_list(times, fn(x: any) -> any {{
        return str(x);
    }}), ","));
    sqlite_close(db);
    return 0;
}}
'''.replace("map_list", "map_list"))
    # map_list lives in std/list.n3; add the import.
    src = nod3_sqlite.read_text().replace(
        'import "std/data.n3";',
        'import "std/data.n3";\nimport "std/list.n3";')
    nod3_sqlite.write_text(src)
    exe = build_nod3(nod3_sqlite, "bench_data_sqlite")
    p, wall = run([exe], cwd=tmp)
    assert p.returncode == 0, (p.stdout, p.stderr)
    groups, times = {}, []
    for line in p.stdout.splitlines():
        parts = line.split()
        if parts[0] == "row":
            groups[int(float(parts[1]))] = (int(float(parts[2])),
                                            float(parts[3]))
        elif parts[0] == "times":
            times = [float(x) for x in parts[1].split(",")]
    check_groups(groups, expected, "nod3-sqlite")
    RESULTS["data_nod3_sqlite"] = {
        "query_ms_median": statistics.median(times),
        "cold_wall_s": wall, "exe_bytes": exe.stat().st_size}

    # --- NOD3 columnar dataframe over dense arrays ---
    nod3_col = tmp / "data_columnar.n3"
    nod3_col.write_text(f'''
import "std/data.n3";
import "std/list.n3";
capabilities file_read, file_write ".";
fn main() -> int {{
    let key_col: int = data_col_seq({N}, 37, 0, 100)["value"];
    let amounts: int = data_col_seq({N}, 91, 13, 1000)["value"];
    let frame: int = data_col_frame(key_col, amounts)["value"];
    var rates: list = list();
    var k: int = 0;
    while (k < 100) {{
        push(rates, 1 + (k % 7) * 0.5);
        k = k + 1;
    }}
    let dim: int = try_arr_create(100, 1, rates)["value"];
    var times: list = list();
    var rows: list = list();
    var r: int = 0;
    while (r < {REPEATS}) {{
        let started: num = monotonic();
        let grouped: int =
            data_col_join_groupby(frame, dim, 500)["value"];
        push(times, (monotonic() - started) * 1000);
        rows = data_col_get(grouped)["value"];
        data_col_close(grouped);
        r = r + 1;
    }}
    var i: int = 0;
    while (i < len(rows)) {{
        print("row", rows[i][0], rows[i][1], rows[i][2]);
        i = i + 1;
    }}
    print("times", join(map_list(times, fn(x: any) -> any {{
        return str(x);
    }}), ","));
    return 0;
}}
''')
    exe = build_nod3(nod3_col, "bench_data_columnar")
    p, wall = run([exe], cwd=tmp)
    assert p.returncode == 0, (p.stdout, p.stderr)
    groups, times = {}, []
    for line in p.stdout.splitlines():
        parts = line.split()
        if parts[0] == "row":
            groups[int(float(parts[1]))] = (int(float(parts[2])),
                                            float(parts[3]))
        elif parts[0] == "times":
            times = [float(x) for x in parts[1].split(",")]
    check_groups(groups, expected, "nod3-columnar")
    RESULTS["data_nod3_columnar"] = {
        "query_ms_median": statistics.median(times),
        "cold_wall_s": wall, "exe_bytes": exe.stat().st_size}

    # --- Python sqlite3, same SQL ---
    py_sqlite = tmp / "data_sqlite.py"
    py_sqlite.write_text(f'''
import sqlite3, time
db = sqlite3.connect(":memory:")
db.executescript({SETUP_SQL!r})
times = []
rows = []
for _ in range({REPEATS}):
    started = time.perf_counter()
    rows = db.execute({QUERY_SQL!r}, (500,)).fetchall()
    times.append((time.perf_counter() - started) * 1000)
for k, n, total in rows:
    print("row", k, n, total)
print("times", ",".join(str(t) for t in times))
''')
    p, wall = run([sys.executable, py_sqlite], cwd=tmp)
    assert p.returncode == 0, (p.stdout, p.stderr)
    groups, times = {}, []
    for line in p.stdout.splitlines():
        parts = line.split()
        if parts[0] == "row":
            groups[int(parts[1])] = (int(parts[2]), float(parts[3]))
        elif parts[0] == "times":
            times = [float(x) for x in parts[1].split(",")]
    check_groups(groups, expected, "python-sqlite3")
    RESULTS["data_python_sqlite3"] = {
        "query_ms_median": statistics.median(times),
        "cold_wall_s": wall}

    # --- pandas merge/filter/groupby ---
    py_pandas = tmp / "data_pandas.py"
    py_pandas.write_text(f'''
import time
import numpy as np
import pandas as pd
i = np.arange({N})
sales = pd.DataFrame({{"k": (i * 37) % 100,
                       "amount": (i * 91 + 13) % 1000}})
dim = pd.DataFrame({{"k": np.arange(100),
                     "rate": 1.0 + (np.arange(100) % 7) * 0.5}})
times = []
result = None
for _ in range({REPEATS}):
    started = time.perf_counter()
    merged = sales[sales.amount >= 500].merge(dim, on="k")
    merged = merged.assign(weighted=merged.amount * merged.rate)
    result = merged.groupby("k").agg(
        n=("amount", "count"), total=("weighted", "sum"))
    times.append((time.perf_counter() - started) * 1000)
for k, row in result.iterrows():
    print("row", int(k), int(row.n), float(row.total))
print("times", ",".join(str(t) for t in times))
''')
    p, wall = run([sys.executable, py_pandas], cwd=tmp)
    assert p.returncode == 0, (p.stdout, p.stderr)
    groups, times = {}, []
    for line in p.stdout.splitlines():
        parts = line.split()
        if parts[0] == "row":
            groups[int(parts[1])] = (int(parts[2]), float(parts[3]))
        elif parts[0] == "times":
            times = [float(x) for x in parts[1].split(",")]
    check_groups(groups, expected, "pandas")
    RESULTS["data_pandas"] = {
        "query_ms_median": statistics.median(times),
        "cold_wall_s": wall}
    RESULTS["data_rows"] = N
    RESULTS["data_groups"] = len(expected)


PY_BREAKOUT = '''
import sys, time
W, H = 640, 480
frames = int(sys.argv[1])
fb = bytearray(W * H * 3)
bricks = [1] * 40
bricks_left = 40
score = lives = beeps = 0
lives = 3
level = 1
alive = True
paddle = 275
ball_x, ball_y, vx, vy = 320, 300, 3, -4

def rect(x, y, w, h, r, g, b):
    row = bytes((r, g, b)) * w
    for yy in range(max(0, y), min(H, y + h)):
        start = (yy * W + max(0, x)) * 3
        fb[start:start + len(row)] = row

def circle(cx, cy, rad, r, g, b):
    for yy in range(cy - rad, cy + rad + 1):
        if 0 <= yy < H:
            dx = int((rad * rad - (yy - cy) ** 2) ** 0.5)
            rect(cx - dx, yy, dx * 2 + 1, 1, r, g, b)

started = time.perf_counter()
for frame in range(frames):
    target = ball_x - 45
    if paddle < target:
        paddle = min(paddle + 6, target)
    elif paddle > target:
        paddle = max(paddle - 6, target)
    paddle = max(0, min(550, paddle))
    if alive:
        x, y = ball_x + vx, ball_y + vy
        if x < 8: x, vx, beeps = 8, -vx, beeps + 1
        if x > 632: x, vx, beeps = 632, -vx, beeps + 1
        if y < 48: y, vy, beeps = 48, -vy, beeps + 1
        if vy > 0 and 432 <= y <= 452 and paddle <= x <= paddle + 90:
            y, vy = 432, -vy
            vx = (x - paddle - 45) // 15 or 1
            beeps += 1
        if 64 <= y < 64 + 130 and 16 <= x < 16 + 608:
            col, row = (x - 16) // 76, (y - 64) // 26
            at = row * 8 + col
            if bricks[at]:
                bricks[at] = 0
                bricks_left -= 1
                score += (5 - row) * 10
                vy = -vy
                beeps += 1
                if bricks_left == 0:
                    level += 1
                    bricks = [1] * 40
                    bricks_left = 40
                    ball_x, ball_y = 320, 300
                    speed = min(3 + level, 7)
                    vx, vy = speed - 1, -speed
                    x, y = ball_x, ball_y
        if y > 472:
            lives -= 1
            beeps += 1
            if lives <= 0:
                alive = False
            else:
                ball_x, ball_y = 320, 300
                speed = min(3 + level, 7)
                vx, vy = speed - 1, -speed
                x, y = ball_x, ball_y
        ball_x, ball_y = x, y
    # render: clear + box + bricks + paddle + ball (no text glyphs:
    # favors Python, declared in the report)
    fb[:] = bytes((12, 14, 28)) * (W * H)
    rect(0, 40, 640, 3, 90, 120, 200)
    rect(0, 477, 640, 3, 90, 120, 200)
    for row in range(5):
        for col in range(8):
            if bricks[row * 8 + col]:
                rect(16 + col * 76, 64 + row * 26, 72, 20,
                     230 - row * 30, 80 + row * 30, 90 + col * 15)
    rect(paddle, 440, 90, 12, 240, 240, 240)
    circle(ball_x, ball_y, 7, 255, 220, 60)
elapsed = time.perf_counter() - started
h = 1469598103934665603
for byte in fb:
    h = ((h ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
print("frames", frames, "score", score, "lives", lives,
      "level", level, "bricks_left", bricks_left,
      "alive", alive, "beeps", beeps, "hash", format(h, "016x"),
      "elapsed", elapsed)
'''


def bench_game(tmp: pathlib.Path):
    frames = 3600
    exe = build_nod3(ROOT / "examples/general/breakout.n3",
                     "bench_breakout")
    walls = []
    out = ""
    for _ in range(3):
        p, wall = run([exe, "headless", frames, 0], cwd=tmp)
        assert p.returncode == 0, (p.stdout, p.stderr)
        walls.append(wall)
        out = p.stdout.strip().splitlines()[-1]
    RESULTS["game_nod3"] = {
        "frames": frames, "wall_s_median": statistics.median(walls),
        "fps": frames / statistics.median(walls),
        "exe_bytes": exe.stat().st_size, "output": out}
    py = tmp / "breakout.py"
    py.write_text(PY_BREAKOUT)
    walls = []
    for _ in range(3):
        p, wall = run([sys.executable, py, frames], cwd=tmp)
        assert p.returncode == 0, (p.stdout, p.stderr)
        walls.append(wall)
        out = p.stdout.strip()
    RESULTS["game_python"] = {
        "frames": frames, "wall_s_median": statistics.median(walls),
        "fps": frames / statistics.median(walls),
        "script_bytes": py.stat().st_size, "output": out}
    # X11 window under Xvfb, 120 frames paced at 60fps.
    p, wall = run(["xvfb-run", "-a", exe, "window", 120, 60],
                   cwd=tmp, timeout=120)
    RESULTS["game_x11"] = {"returncode": p.returncode,
                           "wall_s": wall,
                           "output": p.stdout.strip().splitlines()}


def bench_mobile_embedded(tmp: pathlib.Path):
    tc = ROOT.parent / "toolchains"
    qemu = tc / "qemu-extract/usr/bin/qemu-aarch64-static"
    cross = tc / "apt-root/usr/bin/aarch64-linux-gnu-gcc"
    RESULTS["mobile_toolchain"] = {
        "qemu": str(qemu), "qemu_present": qemu.exists(),
        "cross_gcc": str(cross), "cross_present": cross.exists()}
    if qemu.exists() and cross.exists():
        env = {**ENV,
               "PATH": f"{tc / 'apt-root/usr/bin'}:{os.environ['PATH']}",
               "LD_LIBRARY_PATH":
                   str(tc / "apt-root/usr/lib/x86_64-linux-gnu")}
        for name, source, argv in (
                ("embedded_control",
                 ROOT / "examples/general/embedded_control.n3",
                 ["100000"]),
                ("ml_demo",
                 ROOT / "examples/general/ml_demo.n3", [])):
            generated = BUILD / f"{name}_arm64.c"
            p, _ = run([BUILD / "nod3c", "--general", source,
                        generated])
            assert p.returncode == 0, (p.stdout, p.stderr)
            exe = BUILD / f"{name}_arm64"
            p, build_wall = run(
                [cross, f"--sysroot={tc / 'apt-root'}", "-static",
                 "-O2", "-std=c11", "-Wall", "-Wextra",
                 f"-I{ROOT / 'include'}", generated, "-o", exe,
                 "-lm"], env=env)
            assert p.returncode == 0, (p.stdout, p.stderr)
            p, wall = run([qemu, exe, *argv], cwd=tmp, env=env)
            assert p.returncode == 0, (p.stdout, p.stderr)
            RESULTS[f"arm64_{name}"] = {
                "exe_bytes": exe.stat().st_size,
                "qemu_wall_s": wall,
                "output": p.stdout.strip().splitlines()[-3:]}
        # Arena profile cross-compiled: static ARM64, stripped.
        generated = BUILD / "embedded_control_arm64_arena.c"
        exe = BUILD / "embedded_control_arm64_arena"
        p, _ = run([cross, f"--sysroot={tc / 'apt-root'}", "-static",
                    "-O2", "-std=c11", "-Wall", "-Wextra",
                    f"-I{ROOT / 'include'}",
                    "-DN3G_EMBEDDED_ARENA_BYTES=65536",
                    "-DN3G_MAX_ALLOC=65536",
                    BUILD / "embedded_control_arm64.c",
                    "-o", exe, "-lm"], env=env)
        assert p.returncode == 0, (p.stdout, p.stderr)
        strip = tc / "apt-root/usr/bin/aarch64-linux-gnu-strip"
        p, _ = run([strip, exe], env=env)
        assert p.returncode == 0, (p.stdout, p.stderr)
        p, wall = run([qemu, exe, "100000"], cwd=tmp, env=env)
        assert p.returncode == 0, (p.stdout, p.stderr)
        RESULTS["arm64_embedded_arena"] = {
            "exe_bytes_stripped_static": exe.stat().st_size,
            "arena_bytes": 65536, "qemu_wall_s": wall,
            "output": p.stdout.strip()}
    # Embedded arena on x86_64: build, run, RSS, exhaustion.
    arena_exe = BUILD / "embedded_control_embedded"
    p, _ = run([sys.executable, ROOT / "tools/nod3_embedded.py",
                "build",
                ROOT / "examples/general/embedded_control.n3",
                "--arena", "65536", "--out", arena_exe])
    assert p.returncode == 0, (p.stdout, p.stderr)
    wrapper = ("import resource,subprocess,sys;"
               "p=subprocess.run(sys.argv[1:]);"
               "print('rss_kb', resource.getrusage("
               "resource.RUSAGE_CHILDREN).ru_maxrss, file=sys.stderr);"
               "sys.exit(p.returncode)")
    p, wall = run([sys.executable, "-c", wrapper, arena_exe,
                   "1000000"], cwd=tmp)
    rss = [line for line in p.stderr.splitlines()
           if line.startswith("rss_kb")]
    RESULTS["embedded_arena"] = {
        "arena_bytes": 65536, "exe_bytes": arena_exe.stat().st_size,
        "wall_s_1m_steps": wall,
        "rss_kb": int(rss[0].split()[1]) if rss else None,
        "output": p.stdout.strip()}
    churn = tmp / "churn.n3"
    churn.write_text("""
capabilities;
fn main() -> int {
    var i: int = 0;
    var total: int = 0;
    while (i < 200000) {
        let xs: list = list(i, i + 1, i + 2, i + 3);
        total = total + xs[0];
        i = i + 1;
    }
    print("total", total, "memory_used", memory_used());
    return 0;
}
""")
    churn_arena = BUILD / "churn_embedded"
    p, _ = run([sys.executable, ROOT / "tools/nod3_embedded.py",
                "build", churn, "--arena", "262144",
                "--out", churn_arena])
    assert p.returncode == 0, (p.stdout, p.stderr)
    p, _ = run([churn_arena], cwd=tmp)
    RESULTS["embedded_churn_arena"] = {
        "returncode": p.returncode,
        "stderr": p.stderr.strip().splitlines()[:1]}
    churn_gc = build_nod3(churn, "bench_churn_gc")
    p, wall = run([churn_gc], cwd=tmp)
    RESULTS["embedded_churn_gc"] = {
        "returncode": p.returncode, "wall_s": wall,
        "output": p.stdout.strip()}


def main():
    BUILD.mkdir(exist_ok=True)
    sections = sys.argv[1:] or ["data", "game", "mobile"]
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        if "data" in sections:
            bench_data(tmp)
        if "game" in sections:
            bench_game(tmp)
        if "mobile" in sections:
            bench_mobile_embedded(tmp)
    out = ROOT / "bench/superare/blocco68_results.json"
    merged = {}
    if out.exists():
        merged = json.loads(out.read_text())
    merged.update(RESULTS)
    out.write_text(json.dumps(merged, indent=2) + "\n")
    print(json.dumps(RESULTS, indent=2))


if __name__ == "__main__":
    main()
