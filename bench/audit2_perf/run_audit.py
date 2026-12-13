#!/usr/bin/env python3
"""Audit2 performance bench: NOD3 vs Python 3.12 / Node 24 / C GCC /
sqlite3 CLI on fresh workloads (see REPORT.md for boundaries).

Builds and inputs go to --work (default /tmp/audit2-build), never in
the repo. --repo points at the NOD3 tree whose std/ is under test
(use a /tmp copy to A/B std variants without touching the repo).
Every workload takes its size from argv, outputs must be byte
identical across languages, runs are interleaved round-robin with
rotating order, and the reported figure is the median wall time
(startup included) plus median peak RSS (wait4 ru_maxrss).
"""
import argparse
import json
import os
import statistics
import subprocess
import sys
import threading
import warnings
warnings.filterwarnings('ignore')
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent

# name -> (nod3 file, py file, js file, c file, argv) ; None = no
# counterpart (declared in REPORT.md, never an invented number).
WORKLOADS = {
    "upper":          ("upper", "upper", "upper", "upper", ["20000"]),
    "words_count":    ("words_count", "words_count", "words_count", None, ["20000"]),
    "map_mixed":      ("map_mixed", "map_mixed", "map_mixed", None, ["100000"]),
    "rows_filter_sort": ("rows_filter_sort", "rows_filter_sort",
                         "rows_filter_sort", None, ["30000"]),
    "json_parse":     ("json_parse", "json_parse", "json_parse", None, ["@json@"]),
    "json_write":     ("json_write", "json_write", "json_write", None, ["20000"]),
    "csv_roundtrip":  ("csv_roundtrip", "csv_roundtrip", "csv_roundtrip",
                       None, ["@csv@"]),
    "sort_closure":   ("sort_closure", "sort_closure", "sort_closure",
                       "sort_closure", ["50000"]),
    "tree_closure":   ("tree_closure", "tree_closure", "tree_closure",
                       "tree_closure", ["17"]),
    "sqlite_groupby": ("sqlite_groupby", "sqlite_groupby", "sqlite_groupby",
                       "sqlite_cli", ["20000"]),
    "http_client":    ("http_client", "http_client", "http_client",
                       None, ["@base@", "200"]),
}


LAUNCHER = None  # set in main(): compiled rss_launch.c


def run_timed(cmd, stdin_path=None, timeout=120):
    """Run via the tiny C launcher (clean ru_maxrss); returns
    wall seconds (launcher-measured), stdout, peak RSS KiB, rc, err."""
    rfd, wfd = os.pipe()
    mfd, mwr = os.pipe()
    err_path = f"/tmp/audit2-err-{os.getpid()}.log"
    pid = os.fork()
    if pid == 0:  # child: set up fds, exec launcher
        try:
            os.dup2(wfd, 1)
            os.dup2(mwr, 3)
            efd = os.open(err_path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC)
            os.dup2(efd, 2)
            if stdin_path:
                os.dup2(os.open(stdin_path, os.O_RDONLY), 0)
            for fd in (rfd, wfd, mfd, mwr):
                if fd > 3:
                    os.close(fd)
            full = [LAUNCHER] + cmd if LAUNCHER else cmd
            os.execvp(full[0], full)
        except BaseException:
            os._exit(127)
    os.close(wfd)
    os.close(mwr)
    chunks = []
    deadline = time.monotonic() + timeout
    os.set_blocking(rfd, False)
    status = None
    while True:
        try:
            data = os.read(rfd, 65536)
            if data:
                chunks.append(data)
        except BlockingIOError:
            pass
        done, status, _ru = os.wait4(pid, os.WNOHANG)
        if done:
            break
        if time.monotonic() > deadline:
            os.kill(pid, 9)
            _, status, _ru = os.wait4(pid, 0)
            break
        time.sleep(0.0005)
    while True:
        try:
            data = os.read(rfd, 65536)
        except BlockingIOError:
            break
        if not data:
            break
        chunks.append(data)
    os.close(rfd)
    meta = b""
    while True:
        data = os.read(mfd, 4096)
        if not data:
            break
        meta += data
    os.close(mfd)
    wall, peak, rc = 0.0, 0, -1
    parts = meta.decode().split()
    if len(parts) == 3:
        wall, peak, rc = float(parts[0]), int(parts[1]), int(parts[2])
    err = Path(err_path).read_text(errors="replace")[-500:]
    return wall, b"".join(chunks), peak, rc, err


def gen_inputs(work):
    x = 12345
    items = []
    for i in range(20000):
        x = (x * 1664525 + 1013904223) % 2147483648
        items.append({"id": i, "name": f"item-{i}", "val": x % 1000, "ok": True})
    (work / "input.json").write_text(json.dumps({"items": items},
                                                separators=(",", ":")))
    x = 12345
    lines = ["id,name,grp,val"]
    sql = ["CREATE TABLE t(id INTEGER, grp INTEGER, val INTEGER, name TEXT);",
           "BEGIN;"]
    for i in range(30000):
        x = (x * 1664525 + 1013904223) % 2147483648
        lines.append(f"{i},item-{i},{i % 50},{x % 1000}")
    (work / "input.csv").write_text("\n".join(lines) + "\n")
    x = 12345
    for i in range(20000):
        x = (x * 1664525 + 1013904223) % 2147483648
        sql.append(f"INSERT INTO t VALUES ({i},{i % 20},{x % 1000},'item-{i}');")
    sql += ["COMMIT;",
            "SELECT grp, COUNT(*), SUM(val) FROM t GROUP BY grp ORDER BY grp;"]
    (work / "input.sql").write_text("\n".join(sql) + "\n")


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    body = (b'{"status":"ok","items":[1,2,3,4,5],"name":"audit2",'
            b'"pad":"' + b"x" * 120 + b'"}')

    def setup(self):
        super().setup()
        import socket
        self.connection.setsockopt(socket.IPPROTO_TCP,
                                   socket.TCP_NODELAY, 1)

    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(self.body)))
        self.end_headers()
        self.wfile.write(self.body)

    def log_message(self, *a):
        pass


def build_all(repo, work, only):
    bins = {}
    names = set()
    for name, (n3, py, js, c, _a) in WORKLOADS.items():
        if only and name not in only:
            continue
        if n3:
            names.add(("nod3", n3))
        if c and c != "sqlite_cli":
            names.add(("c", c))
    names.add(("nod3", "hello"))
    names.add(("nod3", "hello_std"))
    names.add(("c", "hello"))
    for kind, stem in sorted(names):
        out = work / f"{kind}-{stem}"
        if kind == "nod3":
            cmd = [sys.executable, str(repo / "tools/nod3.py"), "build",
                   str(HERE / "nod3" / f"{stem}.n3"), "-o", str(out)]
        else:
            cmd = ["gcc", "-O2", "-o", str(out), str(HERE / "c" / f"{stem}.c")]
        t0 = time.monotonic()
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            print(f"BUILD FAIL {kind} {stem}:\n{r.stdout}\n{r.stderr}")
            sys.exit(1)
        bins[(kind, stem)] = out
        print(f"built {kind} {stem}: {out.stat().st_size} B "
              f"in {time.monotonic()-t0:.2f}s", flush=True)
    return bins


def commands_for(name, bins, work, base):
    n3, py, js, c, argv = WORKLOADS[name]
    argv = [a.replace("@json@", str(work / "input.json"))
              .replace("@csv@", str(work / "input.csv"))
              .replace("@base@", base) for a in argv]
    cmds = {}
    if n3:
        cmds["nod3"] = ([str(bins[("nod3", n3)])] + argv, None)
    if py:
        cmds["python"] = ([sys.executable, str(HERE / "py" / f"{py}.py")] + argv, None)
    if js:
        cmds["node"] = (["node", str(HERE / "js" / f"{js}.js")] + argv, None)
    if c == "sqlite_cli":
        # argv size is baked into the generated SQL script (declared).
        cmds["sqlite3cli"] = (["sqlite3", ":memory:"], str(work / "input.sql"))
    elif c:
        cmds["c"] = ([str(bins[("c", c)])] + argv, None)
    return cmds


def bench(cmds, reps):
    """Interleaved reps, rotating order; verify identical stdout."""
    langs = list(cmds)
    times = {l: [] for l in langs}
    rss = {l: [] for l in langs}
    outputs = {}
    load0 = os.getloadavg()
    for rep in range(reps):
        order = langs[rep % len(langs):] + langs[:rep % len(langs)]
        for lang in order:
            cmd, stdin_path = cmds[lang]
            wall, out, peak, rc, err = run_timed(cmd, stdin_path)
            if rc != 0:
                print(f"  !! {lang} rc={rc} err={err!r}")
            times[lang].append(wall)
            rss[lang].append(peak)
            outputs.setdefault(lang, out)
            if outputs[lang] != out:
                print(f"  !! {lang} output unstable across reps")
    load1 = os.getloadavg()
    uniq = {o for o in outputs.values()}
    result = {"load_before": load0, "load_after": load1,
              "output_match": len(uniq) == 1,
              "output": next(iter(uniq)).decode(errors="replace").strip()[:200]
              if len(uniq) == 1 else
              {l: o.decode(errors="replace").strip()[:200]
               for l, o in outputs.items()},
              "langs": {}}
    for lang in langs:
        result["langs"][lang] = {
            "median_s": statistics.median(times[lang]),
            "min_s": min(times[lang]),
            "times_s": times[lang],
            "median_rss_kib": statistics.median(rss[lang]),
        }
    return result


def compile_bench(repo, work, reps=3):
    jobs = {
        "nod3 hello": [sys.executable, str(repo / "tools/nod3.py"), "build",
                       "--no-cache", str(HERE / "nod3/hello.n3"),
                       "-o", str(work / "compile-hello")],
        "nod3 hello_std(idiom+json+csv)":
            [sys.executable, str(repo / "tools/nod3.py"), "build", "--no-cache",
             str(HERE / "nod3/hello_std.n3"), "-o", str(work / "compile-hello-std")],
        "nod3 rows_filter_sort(idiom)":
            [sys.executable, str(repo / "tools/nod3.py"), "build", "--no-cache",
             str(HERE / "nod3/rows_filter_sort.n3"), "-o", str(work / "compile-rows")],
        "gcc -O2 hello.c": ["gcc", "-O2", "-o", str(work / "compile-hello-c"),
                            str(HERE / "c/hello.c")],
        "gcc -O2 upper.c": ["gcc", "-O2", "-o", str(work / "compile-upper-c"),
                            str(HERE / "c/upper.c")],
        "python -m py_compile rows": [sys.executable, "-m", "py_compile",
                                      str(HERE / "py/rows_filter_sort.py")],
        "node --check rows": ["node", "--check", str(HERE / "js/rows_filter_sort.js")],
    }
    times = {k: [] for k in jobs}
    keys = list(jobs)
    for rep in range(reps):
        order = keys[rep % len(keys):] + keys[:rep % len(keys)]
        for k in order:
            wall, _o, _r, rc, err = run_timed(jobs[k], timeout=300)
            if rc != 0:
                print(f"  !! compile {k} rc={rc} {err!r}")
            times[k].append(wall)
    return {k: {"median_s": statistics.median(v), "times_s": v}
            for k, v in times.items()}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", default=str(HERE.parents[1]))
    ap.add_argument("--work", default="/tmp/audit2-build")
    ap.add_argument("--reps", type=int, default=7)
    ap.add_argument("--startup-reps", type=int, default=31)
    ap.add_argument("--only", default="")
    ap.add_argument("--compile", action="store_true")
    ap.add_argument("--out", default="")
    args = ap.parse_args()
    repo, work = Path(args.repo), Path(args.work)
    work.mkdir(parents=True, exist_ok=True)
    only = set(args.only.split(",")) if args.only else None
    print(f"repo={repo} work={work} load={os.getloadavg()} "
          f"python={sys.version.split()[0]}")
    gen_inputs(work)
    global LAUNCHER
    LAUNCHER = str(work / "rss_launch")
    subprocess.run(["gcc", "-O2", "-o", LAUNCHER,
                    str(HERE / "rss_launch.c")], check=True)
    bins = build_all(repo, work, only)

    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    base = f"http://127.0.0.1:{server.server_address[1]}"

    results = {"load_start": os.getloadavg(), "reps": args.reps,
               "workloads": {}, "sizes": {}}
    for (kind, stem), path in sorted(bins.items()):
        results["sizes"][f"{kind}-{stem}"] = path.stat().st_size

    # Startup: hello in every language + NOD3 with std imports.
    startup_cmds = {
        "nod3": ([str(bins[("nod3", "hello")])], None),
        "nod3_std": ([str(bins[("nod3", "hello_std")])], None),
        "python": ([sys.executable, str(HERE / "py/hello.py")], None),
        "node": (["node", str(HERE / "js/hello.js")], None),
        "c": ([str(bins[("c", "hello")])], None),
    }
    print("== startup hello", flush=True)
    results["startup"] = bench(startup_cmds, args.startup_reps)

    for name in WORKLOADS:
        if only and name not in only:
            continue
        print(f"== {name} load={os.getloadavg()}", flush=True)
        results["workloads"][name] = bench(
            commands_for(name, bins, work, base), args.reps)

    if args.compile:
        print("== compile", flush=True)
        results["compile"] = compile_bench(repo, work)
    results["load_end"] = os.getloadavg()
    server.shutdown()

    out_path = Path(args.out) if args.out else work / "results.json"
    out_path.write_text(json.dumps(results, indent=1))

    def fmt(res):
        cells = []
        base_t = res["langs"].get("nod3", {}).get("median_s")
        for lang, d in res["langs"].items():
            ratio = f" ({d['median_s']/base_t:.2f}x)" if base_t else ""
            cells.append(f"{lang} {d['median_s']*1000:.1f}ms{ratio} "
                         f"rss{d['median_rss_kib']/1024:.1f}MiB")
        return " | ".join(cells)

    print(f"\nstartup: {fmt(results['startup'])} match={results['startup']['output_match']}")
    for name, res in results["workloads"].items():
        print(f"{name}: {fmt(res)} match={res['output_match']} out={res['output']!r}")
    if "compile" in results:
        for k, d in results["compile"].items():
            print(f"compile {k}: {d['median_s']*1000:.0f}ms")
    print("sizes:", results["sizes"])
    print(f"load start={results['load_start']} end={results['load_end']}")
    print(f"results -> {out_path}")


if __name__ == "__main__":
    main()
