#!/usr/bin/env python3
"""Four measurable NOD3 advantages, probed against Julia's home turf
(numeric computing) -- without Julia: it is not installed in this
environment, so this bench measures NOD3 (and python/numpy/C
references) and makes NO claim with a Julia number in it.

    python3 bench/julia/run.py [--rounds 21]

Writes bench/julia/results.json and bench/julia/REPORT.md.

1. Bit-identical determinism: bench/julia/determinism.n3 (matmul +
   elementwise + reductions on pattern data) prints an exact
   sign/exponent/mantissa encoding of every output element (print
   itself is %.15g, which can hide last ulps); stdout is sha256'd
   here across NOD3_THREADS=1/2/4 x NOD3_SIMD=off/avx2/on(detected)
   x NOD3_MATMUL=simple/packed.
2. Startup/distribution: interleaved wall-clock rounds (rotating
   order, warmup rounds discarded) for the NOD3 hello and numeric
   executables vs `python3 -c` hello, python+numpy import+same-shape
   matmul, and a gcc -O2 C hello. Executable sizes and per-child
   peak RSS (os.wait4 ru_maxrss, Linux) included.
3. Budget/permission/audit for numeric work:
   examples/general/numeric_agent.n3 under tools/nod3_agent.py
   (snapshot + replay), hostile outside-root probes, ops/time
   budget_exceeded, and an honest memory-boundary probe: pack
   buffers live outside the GC heap, so memory_kb does not count
   them (the pack's own 64 MiB live cap does bound them).
4. Lean generation spec: byte size of LLM_SPEC_CORE.md +
   docs/ml.md (tokens estimated as bytes/4, declared estimate) and
   three numeric programs written from core+mini-spec only
   (bench/julia/spec_programs/), checked and run against exact
   expected output. First-shot check outcome of the authoring
   session is recorded in SPEC_FIRST_SHOT below; the author is the
   same Muse session that wrote this bench, not an independent
   fresh-context model, so this is not a blind generation trial.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
ENV = dict(os.environ, NOD3_HOME=str(ROOT))

# Historical record of the authoring session (2026-12-14): the first
# `nod3.py check --no-cache` of each spec program, before any fix.
SPEC_FIRST_SHOT = {
    "spec1_matmul_stats.n3": {"first_check": "pass", "attempts": 1},
    "spec2_linreg_dot.n3": {"first_check": "pass", "attempts": 1},
    "spec3_elementwise_reduce.n3": {
        "first_check": "fail",
        "attempts": 2,
        "first_error": "static type mismatch: expected int, got map "
                       "(nested ml_shift(ml_scale(a, 3), -1) forgot "
                       "the inner [\"value\"] unwrap)",
        "fix": "one-token edit: ml_scale(a, 3)[\"value\"]",
    },
}
SPEC_EXPECTED = {
    "spec1_matmul_stats.n3": "19 22 43 50\n134 33.5 50\n",
    "spec2_linreg_dot.n3": "2 1 1\n32\n",
    "spec3_elementwise_reduce.n3":
        "10 10 10\n15 15\n30 12.2474487139159\n",
}

PY_HELLO = "print('hello')"
PY_NUMERIC = (
    "import numpy as np;"
    "a=((np.arange(256*256)%97)/97).reshape(256,256)*2-1;"
    "b=((np.arange(256*128)%97)/97).reshape(256,128)*3-1;"
    "print((a@b).sum())"
)
C_HELLO = '#include <stdio.h>\nint main(void){puts("hello");return 0;}\n'


def sh(cmd, cwd=ROOT, env=ENV, timeout=300):
    return subprocess.run(cmd, cwd=cwd, env=env, capture_output=True,
                          text=True, timeout=timeout)


def build(prog: Path, out: Path) -> Path:
    proc = sh([sys.executable, str(ROOT / "tools/nod3.py"), "build",
               str(prog), "-o", str(out)])
    assert proc.returncode == 0, (prog, proc.stdout, proc.stderr)
    return out


def cpu_model():
    try:
        for line in Path("/proc/cpuinfo").read_text().splitlines():
            if line.startswith("model name"):
                return line.split(":", 1)[1].strip()
    except OSError:
        pass
    return platform.processor() or "unknown"


def machine():
    julia = shutil.which("julia")
    info = {
        "platform": platform.platform(),
        "cpu": cpu_model(),
        "cpus": os.cpu_count(),
        "loadavg_start": list(os.getloadavg()),
        "julia": julia,  # None = absent; no Julia figure is claimed
        "python": sys.version.split()[0],
        "gcc": subprocess.run(["gcc", "--version"], capture_output=True,
                              text=True).stdout.splitlines()[0],
    }
    try:
        import numpy
        info["numpy"] = numpy.__version__
        info["numpy_dir"] = str(Path(numpy.__file__).resolve().parent)
    except ImportError:
        info["numpy"] = None
    return info


# ---------------------------------------------------------------- 1
def determinism(tmp: Path):
    exe = build(HERE / "determinism.n3", tmp / "determinism")
    configs = []
    for threads in (1, 2, 4):
        for simd in ("off", "avx2", "on"):
            for matmul in ("simple", "packed"):
                env = dict(ENV, NOD3_THREADS=str(threads),
                           NOD3_MATMUL=matmul)
                if simd != "on":
                    env["NOD3_SIMD"] = simd
                else:
                    env.pop("NOD3_SIMD", None)  # on = CPU-detected
                proc = subprocess.run([str(exe)], env=env,
                                      capture_output=True, timeout=120)
                digest = hashlib.sha256(proc.stdout).hexdigest()
                summary = [l for l in proc.stdout.decode().splitlines()
                           if l.startswith("summary_sha256")]
                configs.append({
                    "threads": threads, "simd": simd, "matmul": matmul,
                    "exit": proc.returncode,
                    "stdout_bytes": len(proc.stdout),
                    "stdout_sha256": digest,
                    "summary_sha256_line": summary[0] if summary else None,
                })
                print(f"det t={threads} simd={simd} matmul={matmul} "
                      f"{digest[:16]} exit={proc.returncode}")
    hashes = {c["stdout_sha256"] for c in configs}
    return {
        "program": "bench/julia/determinism.n3",
        "shapes": "matmul 160x160@160x128 (all 20480 outputs bit-"
                  "encoded), tanh(add(mul(d,d),d)) elementwise (all "
                  "outputs), 512x256 elementwise + colsum/rowsum + "
                  "sum/mean/std/norm, dot over 131072",
        "configs": configs,
        "distinct_stdout_hashes": len(hashes),
        "all_identical": len(hashes) == 1
        and all(c["exit"] == 0 for c in configs),
        "note_packed_simd_off": "NOD3_SIMD=off + NOD3_MATMUL=packed "
        "falls back to the simple kernel (packed microkernel "
        "requires SIMD+FMA, include/nod3_pack_array.h), so that "
        "cell does not exercise the packed path; packed is "
        "exercised in the avx2/on cells.",
    }


# ---------------------------------------------------------------- 2
RSS_HELPER_C = r"""
#include <stdio.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
int main(int argc, char** argv) {
    pid_t pid = fork();
    if (pid == 0) {
        if (!freopen("/dev/null", "w", stdout)) _exit(127);
        if (!freopen("/dev/null", "w", stderr)) _exit(127);
        execvp(argv[1], &argv[1]);
        _exit(127);
    }
    int st; struct rusage ru; wait4(pid, &st, 0, &ru);
    printf("%ld %d\n", ru.ru_maxrss, WEXITSTATUS(st));
    return 0;
}
"""


def rss_kib(helper: Path, argv, runs=5):
    """Median per-child peak RSS (KiB) via a tiny C helper that
    fork/exec/wait4s the contender. Doing it from this Python
    process would be wrong: ru_maxrss is inherited across
    fork+exec, so the child would report this process's own peak
    (verified: a 20 MiB parent makes /bin/true report ~21 MiB).
    The helper's own peak (~1.2 MiB, measured on /bin/true) is a
    floor: reported values are max(helper peak, child peak), i.e.
    an upper bound for very small executables."""
    vals = []
    for _ in range(runs):
        p = subprocess.run([str(helper), *argv], capture_output=True,
                           text=True, timeout=120)
        kib, status = p.stdout.split()
        assert int(status) == 0, (argv, p.stdout, p.stderr)
        vals.append(int(kib))
    return {"median_kib": statistics.median(vals), "runs_kib": vals}


def startup(tmp: Path, rounds: int):
    hello = build(HERE / "hello.n3", tmp / "hello")
    numeric = build(HERE / "numeric_start.n3", tmp / "numeric_start")
    c_src = tmp / "hello.c"
    c_src.write_text(C_HELLO)
    c_hello = tmp / "c_hello"
    proc = sh(["gcc", "-O2", str(c_src), "-o", str(c_hello)])
    assert proc.returncode == 0, proc.stderr
    rss_src = tmp / "rss_helper.c"
    rss_src.write_text(RSS_HELPER_C)
    rss_helper = tmp / "rss_helper"
    proc = sh(["gcc", "-O2", str(rss_src), "-o", str(rss_helper)])
    assert proc.returncode == 0, proc.stderr
    rss_floor = rss_kib(rss_helper, ["/bin/true"])

    contenders = {
        "nod3_hello": [str(hello)],
        "nod3_numeric": [str(numeric)],
        "c_hello_gcc_o2": [str(c_hello)],
        "python3_c_hello": [sys.executable, "-c", PY_HELLO],
        "python3_c_pass": [sys.executable, "-c", "pass"],
        "python_numpy_numeric": [sys.executable, "-c", PY_NUMERIC],
    }
    # Outputs once (sanity + the numeric sums, last ulps may differ
    # between FMA k-ascending and BLAS accumulation: not identity).
    outputs = {}
    for name, argv in contenders.items():
        p = subprocess.run(argv, capture_output=True, text=True,
                           timeout=120)
        assert p.returncode == 0, (name, p.stderr)
        outputs[name] = p.stdout.strip()

    names = list(contenders)
    times = {n: [] for n in names}
    warmup = 2
    for rnd in range(warmup + rounds):
        order = names[rnd % len(names):] + names[:rnd % len(names)]
        for name in order:
            t0 = time.perf_counter()
            p = subprocess.run(contenders[name], capture_output=True,
                               timeout=120)
            dt = time.perf_counter() - t0
            assert p.returncode == 0, (name, p.stderr)
            if rnd >= warmup:
                times[name].append(dt * 1000.0)
    stats = {}
    for name in names:
        ts = sorted(times[name])
        stats[name] = {
            "argv": contenders[name],
            "output": outputs[name],
            "min_ms": ts[0],
            "median_ms": statistics.median(ts),
            "p90_ms": ts[min(len(ts) - 1, int(len(ts) * 0.9))],
            "rounds": len(ts),
            "rss": rss_kib(rss_helper, contenders[name]),
        }
        print(f"start {name}: min {ts[0]:.2f} ms "
              f"median {statistics.median(ts):.2f} ms")

    def dir_bytes(path: Path):
        total = files = 0
        for p in path.rglob("*"):
            if p.is_file() and not p.is_symlink():
                total += p.stat().st_size
                files += 1
        return {"bytes": total, "files": files}

    sizes = {
        "nod3_hello_exe": hello.stat().st_size,
        "nod3_numeric_exe": numeric.stat().st_size,
        "c_hello_exe": c_hello.stat().st_size,
        "python_binary_realpath": Path(sys.executable).resolve()
        .stat().st_size,
    }
    try:
        import numpy
        sizes["numpy_package"] = dir_bytes(
            Path(numpy.__file__).resolve().parent)
    except ImportError:
        sizes["numpy_package"] = None
    ldd = {}
    for label, exe in (("nod3_numeric", numeric), ("c_hello", c_hello)):
        p = subprocess.run(["ldd", str(exe)], capture_output=True,
                           text=True)
        ldd[label] = [l.strip() for l in p.stdout.splitlines()]
    return {"rounds": rounds, "warmup_rounds": warmup,
            "rss_helper_floor_true": rss_floor,
            "interleaved_rotating_order": True,
            "contenders": stats, "sizes_bytes": sizes, "ldd": ldd,
            "numeric_work": "256x256 @ 256x128 pattern matmul + sum "
                            "(8,388,608 MACs), same shape both sides"}


# ---------------------------------------------------------------- 3
def run_variant(tmp: Path, name: str, src: str, args=(), cwd=None):
    prog = tmp / name
    prog.write_text(src)
    return sh([sys.executable, str(ROOT / "tools/nod3.py"), "run",
               str(prog), *args], cwd=cwd or tmp, timeout=180)


def agent(tmp: Path):
    out = {}
    wd = tmp / "agent_wd"
    wd.mkdir()
    snap = tmp / "snap.json"
    prog = ROOT / "examples/general/numeric_agent.n3"
    proc = sh([sys.executable, str(ROOT / "tools/nod3_agent.py"),
               "run", "--workdir", str(wd), "--snapshot", str(snap),
               str(prog)], timeout=300)
    out["run_exit"] = proc.returncode
    out["run_stdout"] = proc.stdout
    out["run_stderr_tail"] = proc.stderr.strip().splitlines()[-1:] 
    snap_data = json.loads(snap.read_text())
    out["audit"] = snap_data["audit"]
    out["quotas"] = snap_data["quotas"]
    out["final_files"] = snap_data["final"]
    report = wd / "out/report.txt"
    out["report_txt"] = report.read_text() if report.exists() else None
    proc = sh([sys.executable, str(ROOT / "tools/nod3_agent.py"),
               "replay", str(snap)], timeout=300)
    out["replay_exit"] = proc.returncode
    out["replay_stdout"] = proc.stdout.strip()
    out["replay_stderr"] = proc.stderr.strip()
    print(f"agent run exit={out['run_exit']} "
          f"replay exit={out['replay_exit']} {out['replay_stdout']}")

    # Hostile: literal path outside the declared write root is a
    # compile-time intent violation; a dynamic path is refused at
    # runtime with capability_denied and creates nothing.
    hostile_literal = (
        'intent agent, seed 42;\ncapabilities file_write "out";\n'
        'fn main() -> int { let r: map = '
        'try_write_text_atomic("../escape.txt", "x"); '
        'print(r["ok"], r["error"]); return 0; }\n')
    p = tmp / "hostile_literal.n3"
    p.write_text(hostile_literal)
    proc = sh([sys.executable, str(ROOT / "tools/nod3.py"), "check",
               "--no-cache", str(p)])
    out["hostile_literal"] = {
        "check_exit": proc.returncode,
        "error": (proc.stderr + proc.stdout).strip().splitlines()[-1:],
    }
    hostile_dyn = (
        'intent agent, seed 42;\ncapabilities file_write "out";\n'
        'fn main() -> int { let a: list = args(); let r: map = '
        'try_write_text_atomic(a[0], "x"); '
        'print(r["ok"], r["error"]); return 0; }\n')
    wd2 = tmp / "hostile_wd"
    (wd2 / "out").mkdir(parents=True)
    proc = run_variant(tmp, "hostile_dyn.n3", hostile_dyn,
                       args=("../escape.txt",), cwd=wd2)
    out["hostile_dynamic"] = {
        "exit": proc.returncode,
        "stdout": proc.stdout.strip().splitlines()[-1:],
        "escape_created": (tmp / "escape.txt").exists()
        or (wd2 / "escape.txt").exists(),
    }

    # Budgets: ops variant of the example itself (same source, ops
    # 2000000 -> 1000) and a time variant (sleep past deadline is
    # refused before sleeping). Both must be exit 2 budget_exceeded.
    src = prog.read_text()
    assert "ops 2000000" in src
    proc = run_variant(tmp, "ops_variant.n3",
                       src.replace("ops 2000000", "ops 1000"), cwd=wd2)
    out["budget_ops"] = {
        "exit": proc.returncode,
        "error": [l for l in (proc.stderr + proc.stdout).splitlines()
                  if "budget_exceeded" in l],
    }
    proc = run_variant(
        tmp, "time_variant.n3",
        'intent agent, time_ms 50;\ncapabilities;\n'
        'fn main() -> int { sleep_ms(5000); return 0; }\n')
    out["budget_time"] = {
        "exit": proc.returncode,
        "error": [l for l in (proc.stderr + proc.stdout).splitlines()
                  if "budget_exceeded" in l],
    }

    # Memory boundary, measured not assumed: memory_kb 256 is the
    # minimum managed-heap budget. A 1024x1024 pack array is 8 MiB
    # of f64 outside that heap. If this succeeds, memory_kb does
    # NOT cover pack buffers. The pack's own caps are then probed:
    # >4M elements in one array, and >8M live elements in total.
    proc = run_variant(
        tmp, "memory_probe.n3",
        'import "std/ml.n3";\n'
        'intent agent, memory_kb 256, ops 1000000, time_ms 10000;\n'
        'capabilities;\n'
        'fn main() -> int {\n'
        '    let a: int = ml_pattern(1024, 1024)["value"];\n'
        '    print("pack_sum", ml_sum(a)["value"]);\n'
        '    print("memory_used", memory_used());\n'
        '    return 0;\n}\n')
    out["memory_pack_probe"] = {
        "exit": proc.returncode,
        "stdout": proc.stdout.strip().splitlines(),
        "stderr_tail": proc.stderr.strip().splitlines()[-2:],
        "pack_bytes": 1024 * 1024 * 8,
        "memory_kb_budget": 256,
    }
    proc = run_variant(
        tmp, "pack_cap_probe.n3",
        'import "std/ml.n3";\n'
        'intent agent, memory_kb 256, ops 1000000, time_ms 10000;\n'
        'capabilities;\n'
        'fn main() -> int {\n'
        '    let big = ml_pattern(4096, 4096);\n'
        '    print("too_large", big["ok"], big["error"]);\n'
        '    let a: int = ml_pattern(2048, 2048)["value"];\n'
        '    let b: int = ml_pattern(2048, 2048)["value"];\n'
        '    let c = ml_pattern(2048, 2048);\n'
        '    print("live_total", c["ok"], c["error"]);\n'
        '    print("sums", ml_sum(a)["value"], ml_sum(b)["value"]);\n'
        '    return 0;\n}\n')
    out["pack_cap_probe"] = {
        "exit": proc.returncode,
        "stdout": proc.stdout.strip().splitlines(),
        "stderr_tail": proc.stderr.strip().splitlines()[-2:],
    }
    print(f"agent hostile lit={out['hostile_literal']['check_exit']} "
          f"dyn={out['hostile_dynamic']} ops={out['budget_ops']['exit']} "
          f"time={out['budget_time']['exit']} "
          f"memprobe={out['memory_pack_probe']['stdout']}")
    return out


# ---------------------------------------------------------------- 4
def spec(tmp: Path):
    files = {}
    for rel in ("LLM_SPEC_CORE.md", "docs/ml.md", "docs/numeric.md",
                "LLM_SPEC.md"):
        p = ROOT / rel
        files[rel] = p.stat().st_size if p.exists() else None
    core_ml = files["LLM_SPEC_CORE.md"] + files["docs/ml.md"]
    programs = {}
    for name, expected in SPEC_EXPECTED.items():
        prog = HERE / "spec_programs" / name
        proc = sh([sys.executable, str(ROOT / "tools/nod3.py"),
                   "check", "--no-cache", str(prog)])
        check_exit = proc.returncode
        proc = sh([sys.executable, str(ROOT / "tools/nod3.py"),
                   "run", str(prog)], timeout=180)
        stdout = "".join(
            l for l in proc.stdout.splitlines(keepends=True)
            if not l.startswith("[NOD3"))
        programs[name] = {
            "source_bytes": prog.stat().st_size,
            "check_exit": check_exit,
            "run_exit": proc.returncode,
            "stdout": stdout,
            "expected": expected,
            "output_correct": stdout == expected,
            "first_shot": SPEC_FIRST_SHOT[name],
        }
        print(f"spec {name}: check={check_exit} run={proc.returncode} "
              f"correct={stdout == expected}")
    return {
        "files_bytes": files,
        "core_plus_ml_bytes": core_ml,
        "core_plus_ml_tokens_est_bytes_div_4": core_ml / 4,
        "token_estimate_note": "bytes/4 is a rough estimate, not a "
                               "tokenizer count",
        "programs": programs,
        "author_note": "written by the same Muse session as this "
                       "bench, restricting the API used to "
                       "LLM_SPEC_CORE.md + docs/ml.md; not an "
                       "independent fresh-context generation trial",
    }


def fmt_ms(x):
    return f"{x:.2f}"


def report(r: dict) -> str:
    m, d, s, a, sp = (r["machine"], r["determinism"], r["startup"],
                      r["agent"], r["spec"])
    L = []
    L.append("# NOD3 vs Julia's home turf: four measurable advantages "
             "(bench/julia)\n")
    L.append(f"Machine: {m['cpu']}, {m['cpus']} CPUs, "
             f"{m['platform']}; loadavg at start "
             f"{[round(x, 2) for x in m['loadavg_start']]}, at end "
             f"{[round(x, 2) for x in r['loadavg_end']]} (shared VM: "
             "other work was running; startup uses interleaved "
             "rounds; contention only adds time, so the min is "
             "the comparable number and medians can invert "
             "between near-equal contenders). Python "
             f"{m['python']}, numpy {m['numpy']}, {m['gcc']}.\n")
    L.append("**Julia is not installed in this environment "
             f"(`shutil.which('julia')` = {m['julia']}), so this "
             "report contains no Julia timing or size figure and "
             "claims none.** The comparisons measured here are "
             "against python3 / python+numpy / C references and "
             "against the structural properties (declared intent, "
             "budgets, audit, fixed reduction order) that are the "
             "actual claimed advantages. Reproduce: "
             "`python3 bench/julia/run.py`.\n")

    L.append("## 1. Bit-identical determinism across threads/SIMD/"
             "matmul path\n")
    L.append("`determinism.n3`: " + d["shapes"] + ". `print`/`str` "
             "are `%.15g` (LLM_SPEC_CORE.md), which can hide "
             "last-ulp differences, so the program prints an exact "
             "sign/exponent/52-bit-mantissa encoding (two 26-bit "
             "halves, exact power-of-two scaling) of every output "
             "element; the harness sha256's the whole stdout. "
             "Knobs are the real ones from "
             "`include/nod3_pack_array.h`: `NOD3_THREADS`, "
             "`NOD3_SIMD=off|avx2` (unset = CPU-detected, here "
             "AVX-512+FMA), `NOD3_MATMUL=simple|packed`.\n")
    L.append("| threads | SIMD | matmul | stdout bytes | sha256 |")
    L.append("|---|---|---|---|---|")
    for c in d["configs"]:
        L.append(f"| {c['threads']} | {c['simd']} | {c['matmul']} | "
                 f"{c['stdout_bytes']} | `{c['stdout_sha256'][:16]}…` |")
    L.append(f"\nDistinct stdout hashes over "
             f"{len(d['configs'])} configurations: "
             f"**{d['distinct_stdout_hashes']}** "
             f"(all identical: {d['all_identical']}). In-program "
             f"summary hash line: "
             f"`{d['configs'][0]['summary_sha256_line']}`.\n")
    L.append("Attribution: disjoint output tiles per thread, "
             "matmul accumulation `fma(a[i][k], b[k][j], acc)` with "
             "k ascending on every path, and a fixed 16384-element "
             "block / 8-lane reduction decomposition "
             "(`include/nod3_pack_array.h`, `docs/ml.md`) — threads "
             "decide who computes a block, never the arithmetic. "
             "Boundaries: measured on this one x86-64 machine; "
             "the bit encoding maps -0.0 and +0.0 to the same code "
             "(no -0.0 arises from these inputs); "
             + d["note_packed_simd_off"] + "\n")

    L.append("## 2. Startup and distribution\n")
    L.append(f"Interleaved rotating-order rounds: "
             f"{s['warmup_rounds']} warmup + {s['rounds']} measured "
             f"per contender, wall clock of the whole process. "
             f"Numeric work: {s['numeric_work']}. Peak RSS is the "
             "median of 5 `wait4` `ru_maxrss` values measured via "
             "a tiny C helper (from Python it would inherit this "
             "process's own peak across fork+exec); the helper "
             f"floor on `/bin/true` is "
             f"{s['rss_helper_floor_true']['median_kib']} KiB, so "
             "small-executable RSS values are upper bounds.\n")
    L.append("| contender | min ms | median ms | p90 ms | "
             "peak RSS KiB | output |")
    L.append("|---|---|---|---|---|---|")
    for name, c in s["contenders"].items():
        rss = c["rss"]["median_kib"] if c["rss"] else "n/a"
        L.append(f"| {name} | {fmt_ms(c['min_ms'])} | "
                 f"{fmt_ms(c['median_ms'])} | {fmt_ms(c['p90_ms'])} | "
                 f"{rss} | `{c['output']}` |")
    sz = s["sizes_bytes"]
    L.append(f"\nSizes: nod3 hello exe {sz['nod3_hello_exe']} B, "
             f"nod3 numeric exe {sz['nod3_numeric_exe']} B, C hello "
             f"{sz['c_hello_exe']} B, python binary (realpath) "
             f"{sz['python_binary_realpath']} B, numpy package "
             f"{sz['numpy_package']['bytes']} B in "
             f"{sz['numpy_package']['files']} files. The python "
             "figure understates a python+numpy distribution: it "
             "excludes the standard library and shared libraries. "
             f"`ldd` nod3 numeric: `{'; '.join(s['ldd']['nod3_numeric'])}`.\n")
    L.append("Attribution: a NOD3 program is a native executable; "
             "there is no interpreter or package import between "
             "exec and the computation, and the array pack is "
             "included only when a `try_arr_*` builtin is used "
             "(hello vs numeric exe size above). Boundary: the "
             "numeric sums can differ in the last ulps between "
             "NOD3's declared FMA accumulation and numpy/BLAS "
             "accumulation — this section measures time to first "
             "result at equal shape/work, not bit identity; and "
             "numpy here links the system BLAS named `blas` "
             "(see `numpy.show_config()`), not a tuned BLAS claim "
             "either way.\n")

    L.append("## 3. Budget / permission / audit around numeric work\n")
    L.append("`examples/general/numeric_agent.n3` declares "
             "`intent agent, time_ms 5000, ops 2000000, "
             "memory_kb 16384, output_bytes 4096, seed 42` and "
             "`capabilities file_write \"out\"` — nothing else — "
             "then runs a 256x256@256x128 matmul pipeline, tanh, "
             "reductions, OLS and k-means, and writes "
             "`out/report.txt`.\n")
    L.append(f"- Supervised run (`tools/nod3_agent.py run`): exit "
             f"{a['run_exit']}, quotas {a['quotas']}, audit events "
             f"`{json.dumps(a['audit'])}`, final files "
             f"`{json.dumps(a['final_files'])}`.")
    L.append(f"- Replay: exit {a['replay_exit']}, "
             f"`{a['replay_stdout']}`.")
    L.append("- Report written:\n\n```\n" + (a["report_txt"] or "")
             + "```")
    L.append(f"- Hostile literal `../escape.txt` under "
             f"`file_write \"out\"`: check exit "
             f"{a['hostile_literal']['check_exit']} "
             f"({a['hostile_literal']['error']}).")
    L.append(f"- Hostile dynamic path `../escape.txt` (argv): "
             f"{a['hostile_dynamic']}.")
    L.append(f"- Ops budget (example source with ops 2000000 -> "
             f"1000): exit {a['budget_ops']['exit']}, "
             f"`{a['budget_ops']['error']}`.")
    L.append(f"- Time budget (`time_ms 50`, `sleep_ms(5000)`): exit "
             f"{a['budget_time']['exit']}, "
             f"`{a['budget_time']['error']}`.")
    mp = a["memory_pack_probe"]
    L.append(f"- **Memory boundary (measured):** with the minimum "
             f"`memory_kb {mp['memory_kb_budget']}` budget, a "
             f"1024x1024 pack array ({mp['pack_bytes']} B of f64) "
             f"was created and summed successfully: exit "
             f"{mp['exit']}, stdout `{mp['stdout']}`. So "
             "`memory_kb` / `memory_used()` do **not** count pack "
             "buffers — they live outside the GC heap "
             "(`docs/ml.md` declares this). What bounds them is "
             "the pack's own cap, probed next: "
             f"`{a['pack_cap_probe']['stdout']}` (per-array "
             "4,194,304 elements, 8,388,608 live elements = "
             "64 MiB). The supervising runner's OS quota is also "
             "not tight here: `memory_mb = memory_kb/1024 + 128` "
             "MiB of address space (`tools/nod3_agent.py`), so a "
             "small `memory_kb` must not be read as a small "
             "process-memory bound for pack programs.")
    L.append("- Ops boundary: ops ticks are statement boundaries, "
             "so one `ml_matmul` statement (8,388,608 MACs in the "
             "example) is not ops-ticked internally; it is bounded "
             "by the pack caps and by the time-budget check at the "
             "next tick (`docs/agent.md`).\n")

    L.append("## 4. Lean generation spec\n")
    f = sp["files_bytes"]
    L.append(f"`LLM_SPEC_CORE.md` {f['LLM_SPEC_CORE.md']} B + "
             f"`docs/ml.md` {f['docs/ml.md']} B = "
             f"**{sp['core_plus_ml_bytes']} B**, i.e. about "
             f"**{sp['core_plus_ml_tokens_est_bytes_div_4']:.0f} "
             "tokens estimated as bytes/4** (declared estimate, "
             "not a tokenizer count). `docs/numeric.md` does not "
             f"exist ({f['docs/numeric.md']}); the full "
             f"`LLM_SPEC.md` is {f['LLM_SPEC.md']} B for scale. "
             "Three numeric programs written restricting the API "
             "to core+mini-spec (`bench/julia/spec_programs/`):\n")
    L.append("| program | bytes | first check (authoring session) | "
             "check now | output correct |")
    L.append("|---|---|---|---|---|")
    for name, p in sp["programs"].items():
        L.append(f"| {name} | {p['source_bytes']} | "
                 f"{p['first_shot']['first_check']} "
                 f"(attempts {p['first_shot']['attempts']}) | "
                 f"exit {p['check_exit']} | {p['output_correct']} |")
    for name, p in sp["programs"].items():
        if p["first_shot"]["first_check"] == "fail":
            L.append(f"\n{name} first-shot failure, honestly: "
                     f"{p['first_shot']['first_error']}; fix: "
                     f"{p['first_shot']['fix']}.")
    L.append("\nBoundary: " + sp["author_note"] + ". The 2/3 "
             "first-shot figure is an authoring-session record, "
             "not a measured generation benchmark.\n")
    return "\n".join(L) + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rounds", type=int, default=21)
    ns = ap.parse_args()
    results = {"machine": machine()}
    with tempfile.TemporaryDirectory(prefix="nod3-julia-bench-") as td:
        tmp = Path(td)
        results["determinism"] = determinism(tmp)
        results["startup"] = startup(tmp, ns.rounds)
        results["agent"] = agent(tmp)
        results["spec"] = spec(tmp)
    results["loadavg_end"] = list(os.getloadavg())
    (HERE / "results.json").write_text(json.dumps(results, indent=1))
    (HERE / "REPORT.md").write_text(report(results))
    ok = (results["determinism"]["all_identical"]
          and results["agent"]["run_exit"] == 0
          and results["agent"]["replay_exit"] == 0
          and all(p["output_correct"] and p["check_exit"] == 0
                  for p in results["spec"]["programs"].values()))
    print(f"bench/julia: {'PASS' if ok else 'FAIL'} "
          f"(results.json + REPORT.md written)")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
