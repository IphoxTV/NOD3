#!/usr/bin/env python3
"""Leva2 locality bench: median wall, peak RSS (wait4), stdout.

Usage: python3 bench/leve/locality_bench.py [--runs N] [--label L]
       [--json PATH] [--asan] [name ...]
Builds nod3c + each bench/leve/*.n3 program once (gcc -O2, or
-fsanitize=address,undefined with --asan), then runs interleaved
rounds so slow drift hits every program alike. Checksum lines must
be identical across runs of a program (mem_* lines may differ only
between runtime versions, never between runs: asserted too).
"""
from __future__ import annotations
import argparse, json, os, pathlib, statistics, subprocess, sys, tempfile, time

ROOT = pathlib.Path(__file__).resolve().parents[2]
BENCH = ROOT / "bench" / "leve"
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}


def run_rss(cmd):
    """Run cmd, return (seconds, peak_rss_kib, stdout)."""
    r, w = os.pipe()
    start = time.perf_counter()
    pid = os.fork()
    if pid == 0:
        os.dup2(w, 1)
        os.close(r); os.close(w)
        devnull = os.open(os.devnull, os.O_WRONLY)
        os.dup2(devnull, 2)
        os.execvpe(cmd[0], cmd, ENV)
    os.close(w)
    out = b""
    while True:
        chunk = os.read(r, 65536)
        if not chunk:
            break
        out += chunk
    os.close(r)
    _, status, ru = os.wait4(pid, 0)
    elapsed = time.perf_counter() - start
    if os.waitstatus_to_exitcode(status) != 0:
        raise SystemExit(f"FAIL {cmd}: exit {os.waitstatus_to_exitcode(status)} out={out!r}")
    return elapsed, ru.ru_maxrss, out.decode()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", type=int, default=7)
    ap.add_argument("--label", default="run")
    ap.add_argument("--json")
    ap.add_argument("--asan", action="store_true")
    ap.add_argument("--ab-include",
                    help="baseline include dir: build a second variant "
                         "against it and interleave A(current)/B(baseline) "
                         "runs, reporting the paired median ratio")
    ap.add_argument("names", nargs="*")
    args = ap.parse_args()

    names = args.names or sorted(p.stem for p in BENCH.glob("*.n3"))
    with tempfile.TemporaryDirectory(prefix="leve2_") as td:
        tmp = pathlib.Path(td)
        nod3c = tmp / "nod3c"
        subprocess.run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                        "-Werror", "-I", str(ROOT / "include"),
                        str(ROOT / "src/nod3c.c"), "-lm", "-o", str(nod3c)],
                       check=True, env=ENV)
        variants = [("current", None)]
        if args.ab_include:
            variants.append(("baseline", args.ab_include))
        exes = {}
        for name in names:
            c = tmp / (name + ".c")
            subprocess.run([str(nod3c), "--general",
                            str(BENCH / (name + ".n3")), str(c)],
                           check=True, env=ENV, capture_output=True)
            for vname, vinc in variants:
                exe = tmp / (name + "." + vname)
                cmd = ["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                       "-Werror"]
                if vinc:
                    cmd += ["-I", vinc]
                cmd += ["-I", str(ROOT / "include"), str(c), "-lm",
                        "-ldl", "-o", str(exe)]
                if args.asan:
                    cmd[1:1] = ["-fsanitize=address,undefined",
                                "-fno-sanitize-recover=all", "-g"]
                subprocess.run(cmd, check=True, env=ENV)
                exes[(name, vname)] = str(exe)
        times = {(n, v): [] for n in names for v, _ in variants}
        rss = {(n, v): [] for n in names for v, _ in variants}
        outs = {}
        for rnd in range(args.runs):
            for name in names:
                # alternate order each round: drift hits both alike
                order = variants if rnd % 2 == 0 else variants[::-1]
                for vname, _ in order:
                    t, kib, out = run_rss([exes[(name, vname)]])
                    times[(name, vname)].append(t)
                    rss[(name, vname)].append(kib)
                    key = (name, vname)
                    # gc_ms_* lines are timings, not determinism
                    det = "\n".join(l for l in out.splitlines()
                                    if not l.startswith("gc_ms"))
                    if key in outs and outs[key] != det:
                        raise SystemExit(
                            f"NONDETERMINISTIC {key}: {outs[key]!r} vs {det!r}")
                    outs[key] = det
                    outs[(name, vname, "full")] = out
                    # checksum lines must match across variants
                    # checksum VALUE only: mem_after_gc on the same
                    # line legitimately changes with the layout
                    chk = [l.split()[1] for l in out.splitlines()
                           if l.startswith("checksum")]
                    ref = outs.get((name, "checksum"))
                    if ref is not None and ref != chk:
                        raise SystemExit(
                            f"CHECKSUM DIFF {name} {vname}: {chk} vs {ref}")
                    outs[(name, "checksum")] = chk
    result = {"label": args.label, "runs": args.runs, "programs": {}}
    print(f"== {args.label} (median of {args.runs}, gcc -O2"
          f"{', ASan+UBSan' if args.asan else ''}) ==")
    for name in names:
        entry = {}
        for vname, _ in variants:
            med = statistics.median(times[(name, vname)])
            entry[vname] = {
                "median_s": med, "min_s": min(times[(name, vname)]),
                "rss_kib_median": statistics.median(rss[(name, vname)]),
                "stdout": outs[(name, vname, "full")].strip().splitlines()}
            print(f"{name:16} {vname:8} {med*1000:8.1f} ms"
                  f"  min {min(times[(name, vname)])*1000:8.1f} ms"
                  f"  rss {statistics.median(rss[(name, vname)])/1024:6.1f} MiB"
                  f"  {' | '.join(outs[(name, vname, 'full')].strip().splitlines())}")
        if len(variants) == 2:
            ratios = [a / b for a, b in zip(times[(name, "current")],
                                            times[(name, "baseline")])]
            entry["paired_ratio_median"] = statistics.median(ratios)
            entry["paired_ratio_min"] = min(ratios)
            print(f"{name:16} ratio current/baseline paired-median "
                  f"{statistics.median(ratios):.3f}  "
                  f"min-ratio {entry['current']['min_s']/entry['baseline']['min_s']:.3f}")
        result["programs"][name] = entry
    if args.json:
        pathlib.Path(args.json).write_text(json.dumps(result, indent=1))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
