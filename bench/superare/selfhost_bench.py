#!/usr/bin/env python3
"""SUPERARE blocco 9: self-hosting parity + timing.

tools/nod3fmt.n3 (formatter/docgen written in NOD3, autonomous exe)
vs tools/nod3fmt.py (Python original) on every .n3 file in the repo:
format mode and --docs mode, byte comparison. Plus synthetic edge
cases, --write on a copy, and timing (per-file corpus invocation and
one concatenated corpus file). Results: selfhost_results.json.
"""
import json
import statistics
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build_general" / "nod3fmt"
PYFMT = ROOT / "tools" / "nod3fmt.py"


def run(cmd, cwd=ROOT):
    p = subprocess.run(cmd, cwd=cwd, capture_output=True)
    return p.returncode, p.stdout, p.stderr


def corpus():
    return sorted(
        str(p.relative_to(ROOT))
        for p in ROOT.rglob("*.n3")
        if "build_general" not in p.parts
    )


EDGE = {
    "empty": "",
    "only_comment": "# hello\n// world\n",
    "numbers": "fn main() -> int { let a: num = .5e3; let b: num = 1.;"
               " let c: num = 1.5e-3; let d: num = 1e; return 0; }\n",
    "strings": 'fn main() -> int { print("a\\"b\\\\c\\n", "x"); return 0; }\n',
    "ops": "fn f(a: int, b: int) -> bool { return a == b && a != 1 ||"
           " a <= 2 && b >= 3; }\n",
    "arrow": "fn f() -> int { return 1; }\n",
    "crlf": "fn main() -> int {\r\n    print(1);\r\n    return 0;\r\n}\r\n",
    "nested": "fn main() -> int { if (true) { if (false) { print(1); } }"
              " else { print(2); } return 0; }\n",
    "unformattable": "fn main() -> int { let x: int = 1 ? 2; return x; }\n",
    "unterminated": 'fn main() -> int { print("abc); return 0; }\n',
    "docs_mix": "# Doc one.\n# More.\nfn a() -> int { return 1; }\n"
                "fn b() -> int { return 2; }\n# trailing\n",
}


def main():
    if not EXE.exists():
        print("build first: python3 tools/nod3.py build tools/nod3fmt.n3")
        return 2
    files = corpus()
    res = {"corpus_files": len(files)}
    for mode in ([], ["--docs"]):
        same = both_fail = differ = 0
        diffs = []
        for f in files:
            rc1, out1, _ = run([str(EXE), *mode, f])
            rc2, out2, _ = run([sys.executable, str(PYFMT), *mode, f])
            if rc1 != 0 and rc2 != 0:
                both_fail += 1
            elif rc1 == 0 and rc2 == 0 and out1 == out2:
                same += 1
            else:
                differ += 1
                diffs.append({"file": f, "rc_nod3": rc1, "rc_py": rc2,
                              "bytes_nod3": len(out1), "bytes_py": len(out2)})
        key = "docs" if mode else "format"
        res[key] = {"identical": same, "both_fail": both_fail,
                    "differ": differ, "diffs": diffs[:10]}
        print(f"{key}: {same} identical, {both_fail} both-fail, "
              f"{differ} differ / {len(files)}")

    # Edge cases (files under build_general/, relative path for caps).
    edge_dir = ROOT / "build_general" / "selfhost_edge"
    edge_dir.mkdir(exist_ok=True)
    edge_res = {}
    for name, src in EDGE.items():
        rel = f"build_general/selfhost_edge/{name}.n3"
        (ROOT / rel).write_text(src)
        for mode in ([], ["--docs"]):
            rc1, out1, _ = run([str(EXE), *mode, rel])
            rc2, out2, _ = run([sys.executable, str(PYFMT), *mode, rel])
            ok = (out1 == out2) and ((rc1 == 0) == (rc2 == 0))
            edge_res[f"{name}{' docs' if mode else ''}"] = {
                "parity": ok, "rc_nod3": rc1, "rc_py": rc2}
    res["edge"] = edge_res
    print("edge parity:", sum(1 for v in edge_res.values() if v["parity"]),
          "/", len(edge_res))

    # --write on a copy, compare with Python --write on another copy.
    src = (ROOT / "tools" / "nod3fmt.n3").read_bytes()
    a = ROOT / "build_general" / "selfhost_edge" / "write_a.n3"
    b = ROOT / "build_general" / "selfhost_edge" / "write_b.n3"
    a.write_bytes(src); b.write_bytes(src)
    run([str(EXE), "--write", "build_general/selfhost_edge/write_a.n3"])
    run([sys.executable, str(PYFMT), "--write",
         "build_general/selfhost_edge/write_b.n3"])
    res["write_parity"] = a.read_bytes() == b.read_bytes()
    print("write parity:", res["write_parity"])

    # Idempotence on the formatter's own source (both implementations).
    once = run([str(EXE), "tools/nod3fmt.n3"])[1]
    tmp = ROOT / "build_general" / "selfhost_edge" / "once.n3"
    tmp.write_bytes(once)
    twice = run([str(EXE), "build_general/selfhost_edge/once.n3"])[1]
    res["idempotent_self"] = once == twice
    print("idempotent (own source):", res["idempotent_self"])

    # Timing: whole corpus, one invocation per file, median of 3 rounds.
    def corpus_time(cmd0):
        rounds = []
        for _ in range(3):
            t0 = time.perf_counter()
            for f in files:
                subprocess.run([*cmd0, f], cwd=ROOT,
                               stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL)
            rounds.append(time.perf_counter() - t0)
        return statistics.median(rounds)

    res["corpus_time_s"] = {
        "nod3_exe": round(corpus_time([str(EXE)]), 3),
        "python": round(corpus_time([sys.executable, str(PYFMT)]), 3),
    }
    print("corpus invocation time:", res["corpus_time_s"])

    # Throughput: concatenated corpus (files both accept) as one file.
    parts = []
    for f in files:
        rc, _, _ = run([str(EXE), f])
        if rc == 0:
            parts.append((ROOT / f).read_bytes())
    big = b"\n".join(parts)
    big_rel = "build_general/selfhost_edge/corpus_all.n3"
    (ROOT / big_rel).write_bytes(big)
    res["concat_bytes"] = len(big)

    def big_time(cmd):
        times, out = [], b""
        for _ in range(5):
            t0 = time.perf_counter()
            _, out, _ = run(cmd)
            times.append(time.perf_counter() - t0)
        return statistics.median(times), out

    t_n, out_n = big_time([str(EXE), big_rel])
    t_p, out_p = big_time([sys.executable, str(PYFMT), big_rel])
    res["concat"] = {"nod3_s": round(t_n, 4), "python_s": round(t_p, 4),
                     "identical": out_n == out_p,
                     "out_bytes": len(out_n)}
    print("concat:", res["concat"])

    res["sizes"] = {
        "nod3_source_bytes": (ROOT / "tools" / "nod3fmt.n3").stat().st_size,
        "python_source_bytes": PYFMT.stat().st_size,
        "exe_bytes": EXE.stat().st_size,
    }
    print("sizes:", res["sizes"])
    (ROOT / "bench" / "superare" / "selfhost_results.json").write_text(
        json.dumps(res, indent=2) + "\n")
    ok = (res["format"]["differ"] == 0 and res["docs"]["differ"] == 0
          and all(v["parity"] for v in edge_res.values())
          and res["write_parity"] and res["concat"]["identical"])
    print("SELFHOST", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
