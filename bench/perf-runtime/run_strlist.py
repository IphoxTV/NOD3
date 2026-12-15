#!/usr/bin/env python3
"""String/list profile: NOD3 vs Python, interleaved CPU medians.

    python3 bench/perf-runtime/run_strlist.py [rounds] [op,...]
        [--old-include DIR --old-std DIR] [--new-include DIR]

Builds strlist.n3 once per variant (current tree, plus an old
variant when --old-include/--old-std point at backup copies: the
old std is staged by rewriting the idiom import to an absolute
path copy, so old idiom + old runtime run against the same bench
program). Each cell interleaves variants with rotating order,
asserts identical stdout, reports median+min CPU ms (rusage:
the shared VM throttles wall-clock in bursts). Python is the
strlist.py twin at the same reps; its interpreter startup and
data generation are inside the measured process, as NOD3's
generation is, and reps are sized so the op dominates both.
"""
from __future__ import annotations

import os
import pathlib
import resource
import shutil
import statistics
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
HERE = pathlib.Path(__file__).resolve().parent
# Reps per op: each cell lands roughly in the 50-600 ms CPU range
# on the VM for the slower side.
REPS = {"split": 40, "join": 200, "replace": 200, "contains": 1000,
        "index_of": 100, "upper": 200, "lower": 200, "trim": 40,
        "starts": 40, "ends": 40, "copy": 300, "take": 300,
        "drop": 300, "reverse": 300, "count_by": 40, "group_by": 40}


def build(tmp: pathlib.Path, label: str, include: pathlib.Path,
          std_dir: pathlib.Path | None) -> pathlib.Path:
    src = HERE / "strlist.n3"
    home = ROOT
    if std_dir is not None:
        # Stage an old tree (std copy + backup overlay, bench at
        # its root): absolute imports are refused, so the bench
        # keeps importing "std/idiom.n3" under a staged NOD3_HOME.
        home = tmp / ("tree-" + label)
        shutil.copytree(ROOT / "std", home / "std")
        for f in std_dir.iterdir():  # backup overlay (idiom/text/list)
            if f.is_file():
                shutil.copyfile(f, home / "std" / f.name)
        src = home / "strlist.n3"
        shutil.copyfile(HERE / "strlist.n3", src)
    c_src = tmp / ("strlist-" + label + ".c")
    subprocess.run([os.environ.get("NOD3C", str(ROOT / "build_general" / "nod3c")), "--general",
                    str(src), str(c_src)],
                   check=True, capture_output=True, text=True, cwd=ROOT,
                   env={**os.environ, "NOD3_HOME": str(home)})
    exe = tmp / ("strlist-" + label)
    subprocess.run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra",
                    "-I" + str(include), str(c_src), "-lm", "-ldl",
                    "-o", str(exe)],
                   check=True, capture_output=True, text=True)
    return exe


def run_cpu(cmd: list[str]) -> tuple[float, str, int]:
    c0 = resource.getrusage(resource.RUSAGE_CHILDREN)
    r = subprocess.run(cmd, capture_output=True, text=True)
    c1 = resource.getrusage(resource.RUSAGE_CHILDREN)
    cpu = (c1.ru_utime + c1.ru_stime) - (c0.ru_utime + c0.ru_stime)
    return cpu * 1000, r.stdout, r.returncode


def main() -> int:
    args = sys.argv[1:]
    rounds = 7
    ops = list(REPS)
    old_inc = old_std = None
    new_inc = ROOT / "include"
    i = 0
    while i < len(args):
        a = args[i]
        if a == "--old-include":
            old_inc = pathlib.Path(args[i + 1]).resolve(); i += 2
        elif a == "--old-std":
            old_std = pathlib.Path(args[i + 1]).resolve(); i += 2
        elif a == "--new-include":
            new_inc = pathlib.Path(args[i + 1]).resolve(); i += 2
        elif a.isdigit():
            rounds = int(a); i += 1
        else:
            ops = a.split(","); i += 1
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        variants: dict[str, list[str]] = {}
        variants["nod3"] = [str(build(tmp, "new", new_inc, None))]
        if old_inc is not None:
            variants["old"] = [str(build(tmp, "old", old_inc, old_std))]
        variants["py"] = [sys.executable, str(HERE / "strlist.py")]
        for op in ops:
            reps = REPS[op]
            times: dict[str, list[float]] = {k: [] for k in variants}
            outs: dict[str, str] = {}
            labels = list(variants)
            for rnd in range(rounds):
                order = labels[rnd % len(labels):] + labels[:rnd % len(labels)]
                for label in order:
                    cpu, out, rc = run_cpu(variants[label] + [op, str(reps)])
                    assert rc == 0, (op, label, out)
                    times[label].append(cpu)
                    outs.setdefault(label, out)
                    assert outs[label] == out, (op, label)
            assert len(set(outs.values())) == 1, (op, outs)
            med = {k: statistics.median(v) for k, v in times.items()}
            cells = " | ".join(
                f"{k} med={med[k]:.1f} min={min(times[k]):.1f}"
                for k in labels)
            ratio = med["py"] / med["nod3"]
            extra = ""
            if "old" in med:
                extra = f" new/old={med['nod3'] / med['old']:.3f}"
            print(f"{op} reps={reps} out={outs['nod3'].strip()} "
                  f"{cells} | py/nod3={ratio:.2f}x{extra}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
