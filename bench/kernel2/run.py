#!/usr/bin/env python3
"""bench/kernel2 orchestrator (Blocco C): matmul vs tuned BLAS,
elementwise executor pool vs spawn-per-op.

Builds the harness twice: --before-header (pre-Blocco-C copy of
include/nod3_pack_array.h) and the current header. Rounds are
interleaved with rotated/reversed contender order so VM contention
hits everyone; min and median of per-process min/median are
reported. Checksums must agree: add exact, matmul within 1e-9
relative (BLAS reduction order differs in the last ulps; nod3
before vs after must be bit-identical as printed).

Usage: python3 bench/kernel2/run.py --before-header /path/orig.h
           [--rounds 5]
Writes bench/kernel2/results.json."""
import argparse
import json
import os
import pathlib
import statistics
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
HERE = pathlib.Path(__file__).resolve().parent
OPENBLAS = "/usr/lib/x86_64-linux-gnu/openblas-pthread/libopenblasp-r0.3.26.so"

TASKS = [  # (mode, n, reps)
    ("mm", 256, 15),
    ("mm", 512, 11),
    ("mm", 1000, 7),
    ("addop", 1000000, 30),
]


def build(header, out):
    subprocess.run(
        ["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
         f'-DHDRFILE="{header}"', "-o", str(out),
         str(HERE / "harness.c"), "-lm", OPENBLAS, "-lpthread"],
        check=True, capture_output=True, text=True)


def contenders(before_bin, after_bin):
    def c(name, argv, env):
        return {"name": name, "argv": argv, "env": env}
    out = []
    for mode, n, reps in TASKS:
        cs = [
            c("before_1t", [str(before_bin), mode, str(n), str(reps)],
              {"NOD3_THREADS": "1"}),
            c("after_1t", [str(after_bin), mode, str(n), str(reps)],
              {"NOD3_THREADS": "1"}),
            c("before_4t", [str(before_bin), mode, str(n), str(reps)],
              {"NOD3_THREADS": "4"}),
            c("after_4t", [str(after_bin), mode, str(n), str(reps)],
              {"NOD3_THREADS": "4"}),
        ]
        if mode == "mm":
            cs += [
                c("blas_1t", [str(after_bin), "blas", str(n), str(reps)],
                  {"OPENBLAS_NUM_THREADS": "1"}),
                c("blas_4t", [str(after_bin), "blas", str(n), str(reps)],
                  {"OPENBLAS_NUM_THREADS": "4"}),
                c("c_o2", [str(after_bin), "cmm", str(n), str(max(3, reps // 3))],
                  {}),
            ]
        cs += [
            c("numpy_1t", [sys.executable, str(HERE / "py_bench.py"),
                           mode, str(n), str(reps)],
              {"OPENBLAS_NUM_THREADS": "1", "OMP_NUM_THREADS": "1"}),
            c("numpy_4t", [sys.executable, str(HERE / "py_bench.py"),
                           mode, str(n), str(reps)],
              {"OPENBLAS_NUM_THREADS": "4", "OMP_NUM_THREADS": "4"}),
        ]
        out.append((f"{mode}_{n}", cs))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--before-header", required=True)
    ap.add_argument("--rounds", type=int, default=5)
    ap.add_argument("--only", default="")
    args = ap.parse_args()

    blas_link = os.readlink("/etc/alternatives/libblas.so.3-x86_64-linux-gnu")
    print(f"libblas alternative -> {blas_link}")
    print(f"loadavg start: {os.getloadavg()}")

    with tempfile.TemporaryDirectory() as td:
        before_bin = pathlib.Path(td) / "h_before"
        after_bin = pathlib.Path(td) / "h_after"
        build(str(pathlib.Path(args.before_header).resolve()), before_bin)
        build(str(ROOT / "include" / "nod3_pack_array.h"), after_bin)

        results = {}
        for task, cs in contenders(before_bin, after_bin):
            if args.only and args.only not in task:
                continue
            per = {c["name"]: {"min": [], "med": [], "cs": []} for c in cs}
            for rnd in range(args.rounds):
                order = cs[rnd % len(cs):] + cs[:rnd % len(cs)]
                if rnd % 2:
                    order = list(reversed(order))
                for c in order:
                    env = dict(os.environ)
                    env.update(c["env"])
                    r = subprocess.run(c["argv"], capture_output=True,
                                       text=True, env=env, check=True)
                    d = json.loads(r.stdout.strip().splitlines()[-1])
                    assert d["bad"] == 0, (task, c["name"], d)
                    per[c["name"]]["min"].append(d["min"])
                    per[c["name"]]["med"].append(d["med"])
                    per[c["name"]]["cs"].append(d["cs"])
            # checksum verification
            ref = per["after_1t"]["cs"][0]
            for name, v in per.items():
                for cs in v["cs"]:
                    if name.startswith(("before", "after")):
                        assert cs == ref, (task, name, cs, ref)
                    else:
                        assert abs(cs - ref) <= 1e-9 * abs(ref), \
                            (task, name, cs, ref)
            results[task] = {
                name: {"min_of_min": min(v["min"]),
                       "med_of_med": statistics.median(v["med"]),
                       "cs": v["cs"][0]}
                for name, v in per.items()}
            print(f"\n{task}  (ms; min-of-min / median-of-medians, "
                  f"{args.rounds} rounds)")
            for name, v in results[task].items():
                print(f"  {name:12s} {v['min_of_min']:10.3f} / "
                      f"{v['med_of_med']:10.3f}")
    print(f"\nloadavg end: {os.getloadavg()}")
    (HERE / "results.json").write_text(json.dumps(
        {"blas_alternative": blas_link, "rounds": args.rounds,
         "results": results}, indent=1))
    print("checksums OK; wrote results.json")


if __name__ == "__main__":
    main()
