#!/usr/bin/env python3
"""Cinque-b JSON native parse benchmark: same 1.49MB file (the
maturita2 synthetic rows), NOD3 parse_json vs Python json.loads,
interleaved repetitions, median ms/parse. The NOD3 program reads
the file once and parses it K times in-process (monotonic), so
startup/read are excluded on both sides; a checksum over the
parsed rows is printed so the work is observable.

Usage: bench_json.py [--reps K] [--rounds R] [--cc gcc]
Builds nod3c + the bench program in a temp dir from the current
tree, so running it before/after a change measures that tree.
"""
import argparse, json, pathlib, re, statistics, subprocess, sys, tempfile, time

ROOT = pathlib.Path(__file__).resolve().parents[2]

PROG = """
import "std/json.n3";
fn main() -> int {
    let a: list = args();
    let text: str = read_text(a[0]);
    let reps: int = try_parse_int(a[1])["value"];
    var total: num = 0;
    var rows: int = 0;
    let t0: num = monotonic();
    var i: int = 0;
    while (i < reps) {
        let r: map = parse_json(text);
        if (not r["ok"]) { print("ERR", r["error"]); return 2; }
        let v: list = r["value"];
        rows = len(v);
        total = total + v[0]["credito_max"] + v[rows - 1]["sconto"];
        i = i + 1;
    }
    let t1: num = monotonic();
    print("ms_per_parse", (t1 - t0) * 1000 / reps, "rows", rows,
          "checksum", total, "mem", memory_used());
    return 0;
}
"""


def make_big_json(path: pathlib.Path) -> int:
    rows, i, size = [], 0, 2
    while size < 1_490_000:
        row = {"id": f"C{i}", "nome": f"Cliente numero {i}",
               "citta": "Torino", "sconto": i % 30,
               "credito_max": 100000 + i, "attivo": i % 3 != 0,
               "note": "x" * 40}
        rows.append(row)
        size += len(json.dumps(row)) + 2
        i += 1
    text = json.dumps(rows)
    path.write_text(text)
    return len(text)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--reps", type=int, default=20)
    ap.add_argument("--rounds", type=int, default=5)
    ap.add_argument("--cc", default="gcc")
    ap.add_argument("--old", action="store_true",
                    help="measure the former interpreted std parser "
                         "from ~/workspace/nod3/backup-cinque-b")
    a = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix="cinque_b_") as t:
        d = pathlib.Path(t)
        big = d / "big.json"
        nbytes = make_big_json(big)
        subprocess.run([a.cc, "-O2", "-std=c11", "-Wall", "-Wextra",
                        "-Werror", "-I" + str(ROOT / "include"),
                        str(ROOT / "src/nod3c.c"), "-lm", "-ldl",
                        "-o", str(d / "nod3c")], check=True)
        prog = PROG
        if a.old:
            src = (ROOT.parent / "backup-cinque-b/std/json.n3").read_text()
            src = src.replace('import "bytes.n3";',
                              'import "std/bytes.n3";')
            for name in ["parse_json", "to_json", "read_json_file",
                         "write_json_atomic"]:
                src = re.sub(rf"\b{name}\b", name + "_old", src)
            src = re.sub(r"\bjson_", "oldjson_", src)
            (d / "oldjson.n3").write_text(src)
            prog = prog.replace('import "std/json.n3";',
                                'import "oldjson.n3";')
            prog = prog.replace("parse_json(text)",
                                "parse_json_old(text)")
        (d / "bench.n3").write_text(prog)
        env = {"NOD3_HOME": str(ROOT), "PATH": "/usr/bin:/bin"}
        subprocess.run([str(d / "nod3c"), "--general", str(d / "bench.n3"),
                        str(d / "bench.c")], check=True, env=env)
        subprocess.run([a.cc, "-O2", "-std=c11", "-Wall", "-Wextra",
                        "-Werror", "-I" + str(ROOT / "include"),
                        str(d / "bench.c"), "-lm", "-ldl",
                        "-o", str(d / "bench")], check=True)
        text = big.read_text()
        nod3_ms, py_ms = [], []
        out = ""
        for r in range(a.rounds):
            order = ["nod3", "py"] if r % 2 == 0 else ["py", "nod3"]
            for which in order:
                if which == "nod3":
                    p = subprocess.run([str(d / "bench"), str(big),
                                        str(a.reps)],
                                       capture_output=True, text=True)
                    assert p.returncode == 0, p.stdout + p.stderr
                    out = p.stdout.strip()
                    nod3_ms.append(float(out.split()[1]))
                else:
                    t0 = time.perf_counter()
                    for _ in range(a.reps):
                        v = json.loads(text)
                    py_ms.append((time.perf_counter() - t0) * 1000 / a.reps)
                    assert len(v) > 0
        nm, pm = statistics.median(nod3_ms), statistics.median(py_ms)
        print(f"file {nbytes} B reps {a.reps} rounds {a.rounds} cc {a.cc}")
        print(f"NOD3 parse_json median {nm:.2f} ms/parse  rounds "
              + " ".join(f"{x:.1f}" for x in nod3_ms))
        print(f"Python json.loads median {pm:.2f} ms/parse  rounds "
              + " ".join(f"{x:.1f}" for x in py_ms))
        print(f"ratio NOD3/Python {nm/pm:.2f}x   last: {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
