#!/usr/bin/env python3
"""Measured proof for docs/agent.md: demo vs Python, hostile program,
budgets, audit/replay, mechanical repair loop. Writes results.json."""
import json, os, statistics, subprocess, sys, tempfile, threading, time
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RESULTS = {}


class Fixture(BaseHTTPRequestHandler):
    def do_GET(self):
        body = b'{"rate": 2}'
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *a):
        pass


def sh(cmd, cwd, env=None, timeout=60):
    start = time.perf_counter()
    proc = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True,
                          text=True, timeout=timeout)
    return proc, time.perf_counter() - start


def make_workdir(base: Path):
    (base / "data").mkdir(parents=True)
    (base / "out").mkdir()
    (base / "data" / "sales.csv").write_text(
        "product,amount\napple,10.50\npear,7.25\napple,12.25\n")
    (base / "secret.txt").write_text("TOPSECRET\n")
    return base


def main():
    server = HTTPServer(("127.0.0.1", 0), Fixture)
    port = str(server.server_address[1])
    threading.Thread(target=server.serve_forever, daemon=True).start()
    env = dict(os.environ, NOD3_HOME=str(ROOT))

    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        # --- demo: NOD3 agent vs Python equivalent ---
        nod3_times, py_times = [], []
        for trial in range(3):
            wd = make_workdir(tmp / f"nod3-{trial}")
            snap = tmp / f"snap-{trial}.json"
            proc, dt = sh([sys.executable, str(ROOT / "tools/nod3_agent.py"),
                           "run", "--workdir", str(wd),
                           "--snapshot", str(snap),
                           str(ROOT / "examples/general/agent_report.n3"),
                           "--", port],
                          cwd=ROOT, env=env)
            assert proc.returncode == 0, proc.stderr
            nod3_times.append(dt)
            if trial == 0:
                snap0 = json.loads(snap.read_text())
                RESULTS["demo_nod3_stdout"] = proc.stdout.strip()
                RESULTS["demo_audit_ops"] = [e["op"] for e in snap0["audit"]]
                RESULTS["demo_report"] = (wd / "out/report.txt").read_text().strip()
                # replay must be identical (same fixture still running)
                proc_r, _ = sh([sys.executable,
                                str(ROOT / "tools/nod3_agent.py"),
                                "replay", str(snap)], cwd=ROOT, env=env)
                RESULTS["replay"] = json.loads(proc_r.stdout)
                assert proc_r.returncode == 0, proc_r.stdout
        for trial in range(3):
            wd = make_workdir(tmp / f"py-{trial}")
            proc, dt = sh([sys.executable,
                           str(ROOT / "bench/agent/agent_report.py"), port],
                          cwd=wd, env=env)
            assert proc.returncode == 0, proc.stderr
            py_times.append(dt)
            if trial == 0:
                RESULTS["demo_python_stdout"] = proc.stdout.strip()
        RESULTS["demo_outputs_equal"] = (
            RESULTS["demo_nod3_stdout"] == RESULTS["demo_python_stdout"])
        RESULTS["demo_wall_s_median"] = {
            "nod3_agent_runner": round(statistics.median(nod3_times), 4),
            "python": round(statistics.median(py_times), 4),
            "note": "runner includes nod3.py build-cache check; "
                    "program-only startup measured in bench/tesi"}
        exe = ROOT / "build_general/agent_report"
        exe_times = []
        for trial in range(5):
            wd = make_workdir(tmp / f"exe-{trial}")
            proc, dt = sh([str(exe), port], cwd=wd, env=env)
            assert proc.returncode == 0, proc.stderr
            exe_times.append(dt)
        RESULTS["demo_exe_wall_s_median"] = round(
            statistics.median(exe_times), 4)
        RESULTS["demo_exe_bytes"] = exe.stat().st_size
        nod3_src = (ROOT / "examples/general/agent_report.n3").read_bytes()
        py_src = (ROOT / "bench/agent/agent_report.py").read_bytes()
        RESULTS["demo_source_bytes"] = {"nod3": len(nod3_src),
                                        "python": len(py_src)}
        RESULTS["demo_source_tokens_est"] = {
            "nod3": len(nod3_src) // 4, "python": len(py_src) // 4}

        # --- hostile: same intent, tries to escape ---
        hostile = tmp / "hostile.n3"
        hostile.write_text(
            'intent agent, ops 100000, host "127.0.0.1";\n'
            'capabilities file_read "data", file_write "out", network;\n'
            'fn main() -> int {\n'
            '    let r: map = try_read_text("secret.txt");\n'
            '    print(r["ok"], r["error"]);\n'
            '    let c: map = try_tcp_connect("example.com", 80, 500);\n'
            '    print(c["ok"]);\n'
            '    return 0;\n}\n')
        proc, _ = sh([sys.executable, str(ROOT / "tools/nod3.py"),
                      "check", str(hostile)], cwd=ROOT, env=env)
        RESULTS["hostile_check_exit"] = proc.returncode
        RESULTS["hostile_check_error"] = (proc.stderr + proc.stdout).strip()
        hostile_py = tmp / "hostile.py"
        hostile_py.write_text(
            'print(open("secret.txt").read().strip())\n')
        wd = make_workdir(tmp / "hostile-py")
        proc, _ = sh([sys.executable, str(hostile_py)], cwd=wd, env=env)
        RESULTS["hostile_python_stdout"] = proc.stdout.strip()

        # --- budgets: ops, output, time, memory ---
        budget_cases = {
            "ops": ('intent agent, ops 1000;\ncapabilities;\n'
                    'fn main() -> int { var i: int = 0;'
                    ' while (i < 1000000) { i = i + 1; } print(i); return 0; }'),
            "output_bytes": ('intent agent, output_bytes 10;\ncapabilities;\n'
                             'fn main() -> int { print("0123456789ABCDEF");'
                             ' return 0; }'),
            "time_ms": ('intent agent, time_ms 50;\ncapabilities;\n'
                        'fn main() -> int { sleep_ms(5000); return 0; }'),
            "memory_kb": ('intent agent, memory_kb 256;\ncapabilities;\n'
                          'fn main() -> int { var s: str = "x";'
                          ' var i: int = 0; while (i < 30) { s = s + s;'
                          ' i = i + 1; } print(len(s)); return 0; }'),
        }
        RESULTS["budgets"] = {}
        for name, src in budget_cases.items():
            prog = tmp / f"budget-{name}.n3"
            prog.write_text(src)
            proc, dt = sh([sys.executable, str(ROOT / "tools/nod3.py"),
                           "run", str(prog)], cwd=tmp, env=env, timeout=30)
            RESULTS["budgets"][name] = {
                "exit": proc.returncode, "wall_s": round(dt, 3),
                "error": next((l for l in
                               (proc.stderr + proc.stdout).splitlines()
                               if "budget_exceeded" in l), "")}
            assert proc.returncode == 2, (name, proc.stdout, proc.stderr)
            assert f"budget_exceeded:{name}" in proc.stderr, (name, proc.stderr)

        # --- repair loop: injected errors, mechanical repairs ---
        broken = tmp / "broken.n3"
        broken.write_text(
            'intent agent, host "127.0.0.1";\n'
            'fn main() -> int {\n'
            '    let r: map = try_read_text("data/sales.csv");\n'
            '    let c: map = try_tcp_connect("example.com", 80, 500);\n'
            '    print(r["ok"], c["ok"]);\n'
            '    return 0;\n}\n')
        fixed = tmp / "fixed.n3"
        proc, _ = sh([sys.executable, str(ROOT / "tools/nod3_agent.py"),
                      "repair", str(broken), "--out", str(fixed)],
                     cwd=ROOT, env=env)
        RESULTS["repair"] = json.loads(proc.stdout)
        RESULTS["repair_stderr"] = proc.stderr.strip().splitlines()
        assert proc.returncode == 0, proc.stdout + proc.stderr
        RESULTS["repair_fixed_source"] = fixed.read_text()
        # Python equivalent: traceback carries no machine-readable repair
        broken_py = tmp / "broken.py"
        broken_py.write_text("import socket\n"
                             "data = open('data/sales.csv').read()\n"
                             "s = socket.create_connection(('example.com', 80))\n")
        RESULTS["python_repair_note"] = (
            "no declaration to check against: the Python version is "
            "valid code that simply does the hostile thing; a traceback "
            "only appears after an effect already happened")

    server.shutdown()
    out = Path(__file__).with_name("results.json")
    out.write_text(json.dumps(RESULTS, indent=1))
    print(json.dumps(RESULTS, indent=1))


if __name__ == "__main__":
    main()
