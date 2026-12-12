#!/usr/bin/env python3
"""Leva5 bench: uncertainty-as-data vs plain agent under injected faults.

Same task/intent/budgets both sides (read a rate, write a report).
Faults: each of primary/mirror/archive missing (8 combos) plus
corrupt-primary and corrupt-all. Plain has one hard-coded source;
uncertain declares alternatives+fallback (std/uncertain.n3).
Also: replay determinism (same seed -> byte-identical outputs),
pick distribution sanity (weights 0.7/0.2/0.1, 20000 seeded draws),
run timing (median of 50), lines/tokens. Writes uncertain_results.json
next to this file. Exit 1 if the measured gain disappears.
Run: python3 bench/leve/uncertain_bench.py
"""
import itertools, json, math, os, pathlib, re, statistics, subprocess
import sys, tempfile, time

ROOT = pathlib.Path(__file__).resolve().parents[2]
HERE = pathlib.Path(__file__).resolve().parent
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
VALUES = {"primary": "125", "mirror": "124", "archive": "120"}
FALLBACK = "100"


def build(src, tmp):
    c = tmp / (src.stem + ".c"); exe = tmp / src.stem
    t0 = time.perf_counter()
    subprocess.run([str(ROOT / "build_general/nod3c"), "--general",
                    str(src), str(c)], check=True, env=ENV,
                   capture_output=True, text=True)
    subprocess.run(["gcc", "-O2", "-std=c11", "-I" + str(ROOT / "include"),
                    str(c), "-o", str(exe), "-lm", "-ldl"], check=True,
                   capture_output=True, text=True)
    return exe, round((time.perf_counter() - t0) * 1000, 1)


def fixture(work, state):
    """state: dict source -> 'up'|'missing'|'corrupt'"""
    (work / "data").mkdir(parents=True); (work / "out").mkdir()
    for name, val in VALUES.items():
        if state[name] == "up":
            (work / "data" / f"{name}.txt").write_text(val)
        elif state[name] == "corrupt":
            (work / "data" / f"{name}.txt").write_text("12x")


def run_agent(exe, state, tmp):
    work = pathlib.Path(tempfile.mkdtemp(dir=tmp))
    fixture(work, state)
    t0 = time.perf_counter()
    p = subprocess.run([str(exe)], cwd=work, capture_output=True,
                       text=True, timeout=30)
    ms = (time.perf_counter() - t0) * 1000
    report = work / "out/report.txt"
    text = report.read_text() if report.exists() else ""
    m = re.match(r"rate=(\d+) source=(\w+)\n$", text)
    ok = p.returncode == 0 and bool(m)
    degraded = bool(m) and m.group(2) == "fallback"
    if ok and not degraded:
        ok = VALUES.get(m.group(2)) == m.group(1)
    if ok and degraded:
        ok = m.group(1) == FALLBACK
    decision = work / "out/decision.txt"
    return {"exit": p.returncode, "ok": ok, "degraded": degraded,
            "source": m.group(2) if m else None, "ms": ms,
            "stdout": p.stdout, "report": text,
            "decision": decision.read_text() if decision.exists() else ""}


def size(path):
    text = path.read_text()
    return {"lines": text.count("\n"),
            "tokens": len(re.findall(r"\w+|[^\w\s]", text)),
            "bytes": len(text.encode())}


def main():
    scenarios = []
    for combo in itertools.product(["up", "missing"], repeat=3):
        scenarios.append(dict(zip(VALUES, combo)))
    scenarios.append({"primary": "corrupt", "mirror": "up", "archive": "up"})
    scenarios.append({k: "corrupt" for k in VALUES})
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        plain, plain_build = build(HERE / "plain_agent.n3", tmp)
        unc, unc_build = build(HERE / "uncertain_agent.n3", tmp)
        hand, hand_build = build(HERE / "handrolled_agent.n3", tmp)
        dist, _ = build(HERE / "uncertain_distribution.n3", tmp)
        rows = []
        for state in scenarios:
            label = ",".join(f"{k}={v}" for k, v in state.items())
            rows.append({"scenario": label,
                         "plain": {k: run_agent(plain, state, tmp)[k]
                                   for k in ("exit", "ok", "source")},
                         "uncertain": {k: run_agent(unc, state, tmp)[k]
                                       for k in ("exit", "ok", "degraded",
                                                 "source")},
                         "handrolled": {k: run_agent(hand, state, tmp)[k]
                                        for k in ("exit", "ok", "degraded",
                                                  "source")}})
        # replay: same seed + same faults -> byte-identical outputs
        state = {"primary": "missing", "mirror": "up", "archive": "up"}
        replays = [run_agent(unc, state, tmp) for _ in range(5)]
        replay_identical = len({(r["stdout"], r["report"], r["decision"])
                                for r in replays}) == 1
        # timing: median process run, all-up and primary-down
        timing = {}
        for name, exe in (("plain", plain), ("uncertain", unc),
                          ("handrolled", hand)):
            for scen, st in (("all_up", {k: "up" for k in VALUES}),
                             ("primary_down", state)):
                ms = [run_agent(exe, st, tmp)["ms"] for _ in range(50)]
                timing[f"{name}_{scen}_median_ms"] = round(
                    statistics.median(ms), 3)
        # distribution sanity
        n, seed = 20000, 12345
        out = subprocess.run([str(dist), str(n), str(seed)],
                             capture_output=True, text=True, check=True)
        counts = [int(x) for x in out.stdout.split()]
        weights = [0.7, 0.2, 0.1]
        z = [(c - n * w) / math.sqrt(n * w * (1 - w))
             for c, w in zip(counts, weights)]
        chi2 = sum((c - n * w) ** 2 / (n * w)
                   for c, w in zip(counts, weights))
    def tally(side):
        ok = sum(r[side]["ok"] for r in rows)
        deg = sum(r[side].get("degraded", False) for r in rows)
        return {"success": ok, "of": len(rows), "degraded": deg,
                "real_source": ok - deg}
    results = {
        "scenarios": rows,
        "plain": tally("plain"), "uncertain": tally("uncertain"),
        "handrolled": tally("handrolled"),
        "replay_identical_5_runs": replay_identical,
        "replay_decision_line": replays[0]["decision"].strip(),
        "timing": timing,
        "build_ms": {"plain": plain_build, "uncertain": unc_build,
                     "handrolled": hand_build},
        "distribution": {"n": n, "seed": seed, "weights": weights,
                         "counts": counts,
                         "observed": [round(c / n, 4) for c in counts],
                         "z": [round(x, 2) for x in z],
                         "chi2_df2": round(chi2, 3),
                         "sanity": all(abs(x) < 4 for x in z) and chi2 < 13.8},
        "size": {"plain_agent": size(HERE / "plain_agent.n3"),
                 "uncertain_agent": size(HERE / "uncertain_agent.n3"),
                 "handrolled_agent": size(HERE / "handrolled_agent.n3"),
                 "std_uncertain": size(ROOT / "std/uncertain.n3")},
    }
    (HERE / "uncertain_results.json").write_text(
        json.dumps(results, indent=2) + "\n")
    p, u = results["plain"], results["uncertain"]
    h = results["handrolled"]
    print(f"faults {len(rows)}: plain {p['success']}/{p['of']} "
          f"(real {p['real_source']}) | uncertain {u['success']}/{u['of']} "
          f"(real {u['real_source']}, degraded-fallback {u['degraded']}) | "
          f"handrolled {h['success']}/{h['of']} (real {h['real_source']}, "
          f"degraded {h['degraded']})")
    print(f"replay identical x5: {replay_identical} | "
          f"{results['replay_decision_line']}")
    print(f"distribution n={n} counts={counts} "
          f"observed={results['distribution']['observed']} "
          f"z={results['distribution']['z']} chi2={chi2:.3f} "
          f"sanity={results['distribution']['sanity']}")
    print(f"timing median ms: {timing}")
    print(f"size: {results['size']} build_ms={results['build_ms']}")
    gain = u["success"] > p["success"] and u["real_source"] > p["real_source"]
    ok = gain and replay_identical and results["distribution"]["sanity"]
    print("leva5 bench:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
