#!/usr/bin/env python3
"""SUPERARE2 blocco 6 bench: dictionary-encoded string categories
+ full aggregates (count/sum/avg/min/max) and sparse hash join,
vs pandas and Python sqlite3 on the same dataset/method, plus
breakout fps/size vs the Python equivalent (reused verbatim from
blocco68_bench) and the dashboard example. Oracle-checked.
Writes blocco6_results.json next to this file."""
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
RESULTS = {}

sys.path.insert(0, str(pathlib.Path(__file__).parent))
from blocco68_bench import PY_BREAKOUT  # noqa: E402


def run(cmd, cwd=None, timeout=300):
    started = time.perf_counter()
    p = subprocess.run([str(c) for c in cmd], cwd=cwd, env=ENV,
                       text=True, capture_output=True,
                       timeout=timeout)
    return p, time.perf_counter() - started


def build_nod3(source: pathlib.Path, name: str) -> pathlib.Path:
    generated = BUILD / f"{name}.c"
    p, _ = run([BUILD / "nod3c", "--general", source, generated])
    assert p.returncode == 0, (p.stdout, p.stderr)
    exe = BUILD / name
    p, _ = run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra",
                "-Werror", f"-I{ROOT / 'include'}", generated,
                "-o", exe, "-lm", "-ldl"])
    assert p.returncode == 0, (p.stdout, p.stderr)
    return exe


def oracle():
    groups = {}
    for i in range(N):
        k = (i * 37) % 100
        amount = (i * 91 + 13) % 1000
        if amount < 500:
            continue
        joined = amount * (1 + (k % 7) * 0.5)
        g = groups.setdefault(k, [0, 0.0, joined, joined])
        g[0] += 1
        g[1] += joined
        g[2] = min(g[2], joined)
        g[3] = max(g[3], joined)
    return groups


def check_groups(groups, expected, arm):
    assert set(groups) == set(expected), (arm, "group keys")
    for k, (n, total, mn, mx) in expected.items():
        gn, gtotal, gavg, gmin, gmax = groups[k]
        assert gn == n, (arm, k, gn, n)
        assert abs(gtotal - total) < 1e-6 * max(1, total), (arm, k)
        assert abs(gavg - total / n) < 1e-9 * max(1, total / n), (arm, k)
        assert gmin == mn and gmax == mx, (arm, k, gmin, mn, gmax, mx)


def parse_rows(stdout):
    groups, times = {}, {}
    for line in stdout.splitlines():
        parts = line.split()
        if not parts:
            continue
        if parts[0] == "row":
            groups[int(parts[1])] = (int(float(parts[2])),
                                     float(parts[3]), float(parts[4]),
                                     float(parts[5]), float(parts[6]))
        elif parts[0] in ("times", "encode_times", "join_times"):
            times[parts[0]] = [float(x) for x in parts[1].split(",")]
        elif parts[0] == "join_sum":
            times["join_sum"] = float(parts[1])
    return groups, times


def bench_data(tmp: pathlib.Path):
    expected = oracle()

    # --- NOD3: string labels -> dict encode -> groupby_agg ---
    prog = tmp / "b6_data.n3"
    prog.write_text(f'''
import "std/data.n3";
import "std/list.n3";
capabilities file_read ".", file_write ".";
fn main() -> int {{
    var names: list = list();
    var k: int = 0;
    while (k < 100) {{
        var label: str = "cat_";
        if (k < 10) {{ label = label + "0"; }}
        push(names, label + str(k));
        k = k + 1;
    }}
    var labels: list = list();
    var values: list = list();
    var i: int = 0;
    while (i < {N}) {{
        push(labels, names[(i * 37) % 100]);
        push(values, (i * 91 + 13) % 1000);
        i = i + 1;
    }}
    var encode_times: list = list();
    var enc: map = map();
    var r: int = 0;
    while (r < 5) {{
        let started: num = monotonic();
        enc = data_dict_encode(labels);
        push(encode_times, (monotonic() - started) * 1000);
        r = r + 1;
    }}
    # Dictionary order is first-appearance; rebuild rates per code
    # by parsing the category number back out of each label.
    let dict: list = enc["value"]["dict"];
    var rates: list = list();
    k = 0;
    while (k < len(dict)) {{
        let cat: int = try_parse_int(slice(dict[k], 4,
                                           len(dict[k])))["value"];
        push(rates, 1 + (cat % 7) * 0.5);
        k = k + 1;
    }}
    let values_col: int = data_col_from_list(values)["value"];
    let frame: int = data_col_frame(enc["value"]["codes"],
                                    values_col)["value"];
    let dim: int = data_col_from_list(rates)["value"];
    var times: list = list();
    var rows: list = list();
    r = 0;
    while (r < {REPEATS}) {{
        let started: num = monotonic();
        let agg: int = data_groupby_agg(frame, dim, 500)["value"];
        push(times, (monotonic() - started) * 1000);
        rows = data_agg_rows(agg, dict)["value"];
        data_col_close(agg);
        r = r + 1;
    }}
    i = 0;
    while (i < len(rows)) {{
        let cat: int = try_parse_int(
            slice(rows[i]["label"], 4,
                  len(rows[i]["label"])))["value"];
        print("row", cat, rows[i]["count"], rows[i]["sum"],
              rows[i]["avg"], rows[i]["min"], rows[i]["max"]);
        i = i + 1;
    }}
    print("times", join(map_list(times, fn(x: any) -> any {{
        return str(x);
    }}), ","));
    print("encode_times", join(map_list(encode_times,
        fn(x: any) -> any {{ return str(x); }}), ","));

    # Sparse hash join: 200k keys in [-50000,50000), dim 100k rows.
    var sparse: list = list();
    i = 0;
    while (i < {N}) {{
        push(sparse, (i * 7919) % 100000 - 50000);
        i = i + 1;
    }}
    let keys_handle: int = data_col_from_list(sparse)["value"];
    var dim_flat: list = list();
    k = 0;
    while (k < 100000) {{
        push(dim_flat, k - 50000);
        push(dim_flat, k * 0.5);
        k = k + 1;
    }}
    let dim2: int = try_arr_create(100000, 2, dim_flat)["value"];
    var join_times: list = list();
    var join_sum: num = 0;
    r = 0;
    while (r < {REPEATS}) {{
        let started: num = monotonic();
        let joined: int = data_join_lookup(keys_handle,
                                           dim2)["value"];
        push(join_times, (monotonic() - started) * 1000);
        join_sum = try_arr_stats("sum", joined)["value"];
        data_col_close(joined);
        r = r + 1;
    }}
    print("join_sum", join_sum);
    print("join_times", join(map_list(join_times,
        fn(x: any) -> any {{ return str(x); }}), ","));
    return 0;
}}
''')
    exe = build_nod3(prog, "bench_b6_data")
    p, wall = run([exe], cwd=tmp)
    assert p.returncode == 0, (p.stdout, p.stderr)
    groups, times = parse_rows(p.stdout)
    check_groups(groups, expected, "nod3")
    RESULTS["nod3"] = {
        "agg_ms_median": statistics.median(times["times"]),
        "encode_ms_median": statistics.median(times["encode_times"]),
        "join_lookup_ms_median": statistics.median(times["join_times"]),
        "join_sum": times["join_sum"], "cold_wall_s": wall,
        "exe_bytes": exe.stat().st_size}

    # --- pandas: string groupby agg + merge join ---
    prog = tmp / "b6_pandas.py"
    prog.write_text(f'''
import time
import numpy as np
import pandas as pd
i = np.arange({N})
labels = np.array([f"cat_{{k:02d}}" for k in range(100)])
sales = pd.DataFrame({{"label": labels[(i * 37) % 100],
                       "amount": (i * 91 + 13) % 1000}})
dim = pd.DataFrame({{"label": labels,
                     "rate": 1.0 + (np.arange(100) % 7) * 0.5}})
encode_times = []
for _ in range(5):
    started = time.perf_counter()
    codes, uniques = pd.factorize(sales.label, sort=False)
    encode_times.append((time.perf_counter() - started) * 1000)
times = []
result = None
for _ in range({REPEATS}):
    started = time.perf_counter()
    merged = sales[sales.amount >= 500].merge(dim, on="label")
    merged = merged.assign(weighted=merged.amount * merged.rate)
    result = merged.groupby("label").agg(
        n=("weighted", "count"), total=("weighted", "sum"),
        avg=("weighted", "mean"), mn=("weighted", "min"),
        mx=("weighted", "max"))
    times.append((time.perf_counter() - started) * 1000)
for label, row in result.iterrows():
    print("row", int(label[4:]), int(row.n), float(row.total),
          float(row.avg), float(row.mn), float(row.mx))
print("times", ",".join(str(t) for t in times))
print("encode_times", ",".join(str(t) for t in encode_times))
keys = pd.DataFrame({{"k": (i * 7919) % 100000 - 50000}})
dim2 = pd.DataFrame({{"k": np.arange(100000) - 50000,
                      "v": np.arange(100000) * 0.5}})
join_times = []
join_sum = 0.0
for _ in range({REPEATS}):
    started = time.perf_counter()
    joined = keys.merge(dim2, on="k", how="left")
    join_times.append((time.perf_counter() - started) * 1000)
    join_sum = float(joined.v.sum())
print("join_sum", join_sum)
print("join_times", ",".join(str(t) for t in join_times))
''')
    p, wall = run([sys.executable, prog], cwd=tmp)
    assert p.returncode == 0, (p.stdout, p.stderr)
    groups, times = parse_rows(p.stdout)
    check_groups(groups, expected, "pandas")
    RESULTS["pandas"] = {
        "agg_ms_median": statistics.median(times["times"]),
        "encode_ms_median": statistics.median(times["encode_times"]),
        "join_lookup_ms_median": statistics.median(times["join_times"]),
        "join_sum": times["join_sum"], "cold_wall_s": wall}

    # --- Python sqlite3: TEXT label, index, group by ---
    prog = tmp / "b6_sqlite.py"
    prog.write_text(f'''
import sqlite3, time
db = sqlite3.connect(":memory:")
db.execute("CREATE TABLE sales(label TEXT, amount INTEGER)")
db.execute("CREATE TABLE dim(label TEXT PRIMARY KEY, rate REAL)")
db.executemany("INSERT INTO dim VALUES (?,?)",
               [(f"cat_{{k:02d}}", 1 + (k % 7) * 0.5)
                for k in range(100)])
db.executemany("INSERT INTO sales VALUES (?,?)",
               [(f"cat_{{(i * 37) % 100:02d}}", (i * 91 + 13) % 1000)
                for i in range({N})])
db.execute("CREATE INDEX idx_sales_label ON sales(label)")
query = """SELECT s.label, count(*), sum(s.amount*d.rate),
    avg(s.amount*d.rate), min(s.amount*d.rate),
    max(s.amount*d.rate)
    FROM sales s JOIN dim d ON d.label = s.label
    WHERE s.amount >= 500 GROUP BY s.label"""
times = []
rows = []
for _ in range({REPEATS}):
    started = time.perf_counter()
    rows = db.execute(query).fetchall()
    times.append((time.perf_counter() - started) * 1000)
for label, n, total, avg, mn, mx in rows:
    print("row", int(label[4:]), n, total, avg, mn, mx)
print("times", ",".join(str(t) for t in times))
db.execute("CREATE TABLE keys(k INTEGER)")
db.execute("CREATE TABLE dim2(k INTEGER PRIMARY KEY, v REAL)")
db.executemany("INSERT INTO dim2 VALUES (?,?)",
               [(k - 50000, k * 0.5) for k in range(100000)])
db.executemany("INSERT INTO keys VALUES (?)",
               [((i * 7919) % 100000 - 50000,) for i in range({N})])
join_times = []
join_sum = 0.0
for _ in range({REPEATS}):
    started = time.perf_counter()
    join_sum = db.execute(
        "SELECT sum(d.v) FROM keys JOIN dim2 d ON d.k = keys.k"
    ).fetchone()[0]
    join_times.append((time.perf_counter() - started) * 1000)
print("join_sum", join_sum)
print("join_times", ",".join(str(t) for t in join_times))
''')
    p, wall = run([sys.executable, prog], cwd=tmp)
    assert p.returncode == 0, (p.stdout, p.stderr)
    groups, times = parse_rows(p.stdout)
    check_groups(groups, expected, "sqlite3")
    RESULTS["sqlite3"] = {
        "agg_ms_median": statistics.median(times["times"]),
        "join_lookup_ms_median": statistics.median(times["join_times"]),
        "join_sum": times["join_sum"], "cold_wall_s": wall}

    sums = {RESULTS[a]["join_sum"] for a in RESULTS}
    assert len(sums) == 1, sums
    RESULTS["rows"] = N
    RESULTS["groups"] = len(expected)


def bench_game_dashboard(tmp: pathlib.Path):
    frames = 3600
    exe = build_nod3(ROOT / "examples/general/breakout.n3",
                     "bench_b6_breakout")
    walls, out = [], ""
    for _ in range(3):
        p, wall = run([exe, "headless", frames, 0], cwd=tmp)
        assert p.returncode == 0, (p.stdout, p.stderr)
        walls.append(wall)
        out = p.stdout.strip().splitlines()[-1]
    RESULTS["breakout_nod3"] = {
        "frames": frames, "fps": frames / statistics.median(walls),
        "exe_bytes": exe.stat().st_size, "output": out}
    py = tmp / "breakout.py"
    py.write_text(PY_BREAKOUT)
    walls = []
    for _ in range(3):
        p, wall = run([sys.executable, py, frames], cwd=tmp)
        assert p.returncode == 0, (p.stdout, p.stderr)
        walls.append(wall)
        out = p.stdout.strip()
    RESULTS["breakout_python"] = {
        "frames": frames, "fps": frames / statistics.median(walls),
        "script_bytes": py.stat().st_size, "output": out}
    exe = build_nod3(ROOT / "examples/general/dashboard.n3",
                     "bench_b6_dashboard")
    walls = []
    for _ in range(3):
        p, wall = run([exe, N], cwd=tmp)
        assert p.returncode == 0, (p.stdout, p.stderr)
        walls.append(wall)
    RESULTS["dashboard_nod3"] = {
        "rows": N, "wall_s_median": statistics.median(walls),
        "exe_bytes": exe.stat().st_size,
        "first_line": p.stdout.strip().splitlines()[0]}


def main():
    BUILD.mkdir(exist_ok=True)
    if not (BUILD / "nod3c").exists():
        subprocess.run(["cc", "-O2", "-std=c11",
                        f"-I{ROOT / 'include'}",
                        str(ROOT / "src/nod3c.c"),
                        "-o", str(BUILD / "nod3c"), "-lm"], check=True)
    sections = sys.argv[1:] or ["data", "game"]
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        if "data" in sections:
            bench_data(tmp)
        if "game" in sections:
            bench_game_dashboard(tmp)
    out = ROOT / "bench/superare/blocco6_results.json"
    merged = {}
    if out.exists():
        merged = json.loads(out.read_text())
    merged.update(RESULTS)
    out.write_text(json.dumps(merged, indent=2) + "\n")
    print(json.dumps(RESULTS, indent=2))


if __name__ == "__main__":
    main()
