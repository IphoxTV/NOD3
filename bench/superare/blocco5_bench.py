#!/usr/bin/env python3
"""SUPERARE2 blocco 5 bench: mobile (NDK/APK) + embedded freestanding.

Reproduce (toolchain outside repo, docs/mobile.md):
  export ANDROID_NDK_HOME=~/.local/share/nod3/toolchain/android-ndk-r27c
  export ANDROID_SDK_ROOT=~/.local/share/nod3/toolchain/sdk
  export JAVA_HOME=~/.local/share/nod3/toolchain/jdk
  python3 bench/superare/blocco5_bench.py --write

Writes bench/superare/blocco5_results.json with --write. Medians of
15 runs for wall/startup unless noted; qemu timings are emulation,
not device timings (declared)."""
from __future__ import annotations

import json
import os
import resource
import statistics
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build_general"
QEMU = Path(os.environ.get("NOD3_QEMU", "qemu-aarch64-static"))
AARCH64_GCC = (Path(os.environ.get(
    "NOD3_TOOLCHAIN_HOME",
    str(Path.home() / ".local/share/nod3/toolchain")))
    / "apt-root/usr/bin/aarch64-linux-gnu-gcc-13")


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def median_wall(cmd, runs=15):
    times = []
    out = ""
    for _ in range(runs):
        t0 = time.perf_counter()
        r = run(cmd)
        times.append((time.perf_counter() - t0) * 1000)
        out = r.stdout
        assert r.returncode == 0, (cmd, r.returncode, r.stderr)
    return round(statistics.median(times), 3), out


def rss_kb(cmd):
    # ru_maxrss of waited-for children (KiB on Linux); run the
    # command in a fresh interpreter so the max is this child only.
    code = ("import resource,subprocess,sys;"
            "subprocess.run(sys.argv[1:],capture_output=True);"
            "print(resource.getrusage(resource.RUSAGE_CHILDREN)"
            ".ru_maxrss)")
    r = run([sys.executable, "-c", code] + cmd)
    return int(r.stdout.strip())


def strip(path):
    out = Path(str(path) + ".stripped")
    run(["strip", "-o", str(out), str(path)])
    return out.stat().st_size


def fields(line):
    toks = line.split()
    return {toks[i]: toks[i + 1] for i in range(len(toks) - 1)}


def main():
    results = {}
    env = {**os.environ, "NOD3_HOME": str(ROOT)}

    # ---------- mobile ----------
    hosted = BUILD / "mobile_sensor_hosted"
    run(["cc", "-O2", "-std=c11", f"-I{ROOT / 'include'}",
         str(BUILD / "mobile_sensor.c"), "-o", str(hosted), "-lm"])
    # regenerate to be sure the C matches the .n3
    run([str(BUILD / "nod3c"), "--general",
         str(ROOT / "examples/mobile/sensor_app.n3"),
         str(BUILD / "mobile_sensor.c")], env=env)
    run(["cc", "-O2", "-std=c11", f"-I{ROOT / 'include'}",
         str(BUILD / "mobile_sensor.c"), "-o", str(hosted), "-lm"])
    ms, hosted_out = median_wall([str(hosted), "95", "200000"])
    start_ms, _ = median_wall([str(hosted), "95", "1"])
    results["mobile_hosted"] = {
        "exe_bytes_stripped": strip(hosted),
        "wall_ms_200k_steps_median15": ms,
        "startup_ms_median15": start_ms,
        "output": hosted_out.strip().splitlines(),
    }
    glue = BUILD / "glue_host_test"
    r = run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
             "-DNOD3_GLUE_HOST_TEST",
             str(ROOT / "examples/mobile/native_glue.c"),
             "-o", str(glue)])
    assert r.returncode == 0, r.stderr
    r = run([str(glue)])
    results["mobile_glue_host_test"] = r.stdout.strip()
    assert r.returncode == 0

    if os.environ.get("ANDROID_NDK_HOME"):
        r = run([sys.executable, str(ROOT / "tools/nod3_mobile.py"),
                 "build-exe"])
        assert r.returncode == 0, r.stderr
        exe = BUILD / "mobile_sensor_android_arm64"
        qms, qout = median_wall([str(QEMU), str(exe), "95", "200000"],
                                runs=5)
        qstart, _ = median_wall([str(QEMU), str(exe), "95", "1"],
                                runs=5)
        results["mobile_android_exe"] = {
            "exe_bytes_stripped": exe.stat().st_size,
            "target": "aarch64-linux-android30 static bionic",
            "qemu_wall_ms_200k_steps_median5": qms,
            "qemu_startup_ms_median5": qstart,
            "output_identical_to_hosted": qout == hosted_out,
        }
        assert qout == hosted_out
    if os.environ.get("ANDROID_SDK_ROOT") and os.environ.get("JAVA_HOME"):
        r = run([sys.executable, str(ROOT / "tools/nod3_mobile.py"),
                 "build-apk"])
        assert r.returncode == 0, r.stderr
        apk = BUILD / "nod3sensor-debug.apk"
        bt = sorted((Path(os.environ["ANDROID_SDK_ROOT"]) /
                     "build-tools").glob("*"))[-1]
        badging = run([str(bt / "aapt2"), "dump", "badging",
                       str(apk)]).stdout
        verify = run([str(bt / "apksigner"), "verify", "--verbose",
                      str(apk)],
                     env={**os.environ,
                          "PATH": os.environ["JAVA_HOME"] + "/bin:" +
                          os.environ["PATH"]})
        results["mobile_apk"] = {
            "apk_bytes": apk.stat().st_size,
            "libmain_so_bytes": (BUILD / "libmain.so").stat().st_size,
            "package_line": badging.splitlines()[0],
            "native_code": [l for l in badging.splitlines()
                            if "native-code" in l],
            "apksigner_verify_rc": verify.returncode,
            "v2": "v2 scheme (APK Signature Scheme v2): true"
                  in verify.stdout,
            "v3": "v3 scheme (APK Signature Scheme v3): true"
                  in verify.stdout,
        }
        assert verify.returncode == 0

    # ---------- embedded freestanding ----------
    sensor = ROOT / "examples/general/embedded_sensor.n3"
    r = run([sys.executable, str(ROOT / "tools/nod3_embedded.py"),
             "build-freestanding", str(sensor), "--arena", "16384"])
    assert r.returncode == 0, r.stderr
    fs = BUILD / "embedded_sensor_freestanding"
    ms, fs_out = median_wall([str(fs), "1000000", "95"], runs=5)
    start_ms, _ = median_wall([str(fs), "1", "95"])
    # hosted arena + hosted GC builds of the same program
    run([sys.executable, str(ROOT / "tools/nod3_embedded.py"),
         "build", str(sensor), "--arena", "16384"])
    arena = BUILD / "embedded_sensor_embedded"
    _, arena_out = median_wall([str(arena), "1000000", "95"], runs=3)
    gen = BUILD / "embedded_sensor_embedded.c"
    gc_exe = BUILD / "embedded_sensor_gc"
    run(["cc", "-O2", "-std=c11", f"-I{ROOT / 'include'}",
         str(gen), "-o", str(gc_exe), "-lm"])
    _, gc_out = median_wall([str(gc_exe), "1000000", "95"], runs=3)
    det = ("mean", "ring_mean", "alarms", "checksum")
    f_fs, f_arena, f_gc = fields(fs_out), fields(arena_out), fields(gc_out)
    results["embedded_sensor"] = {
        "freestanding_exe_bytes": fs.stat().st_size,
        "freestanding_exe_bytes_stripped": strip(fs),
        "arena_hosted_exe_bytes_stripped": strip(arena),
        "freestanding_wall_ms_1m_steps_median5": ms,
        "freestanding_startup_ms_median15": start_ms,
        "freestanding_rss_kb": rss_kb([str(fs), "1000000", "95"]),
        "arena_hosted_rss_kb": rss_kb([str(arena), "1000000", "95"]),
        "deterministic_fields": {k: f_fs[k] for k in det},
        "deterministic_identical_arena": all(
            f_fs[k] == f_arena[k] for k in det),
        "deterministic_identical_gc": all(
            f_fs[k] == f_gc[k] for k in det),
        "freestanding_memory_used": f_fs["memory_used"],
        "arena_memory_used": f_arena["memory_used"],
        "gc_freestanding": f_fs["gc"],
        "gc_arena": f_arena["gc"],
        "gc_hosted_gc_build": f_gc["gc"],
        "latency_buckets_freestanding": {
            k: f_fs[k] for k in
            ("over_10us", "over_100us", "over_1ms", "worst_ms")},
    }
    assert results["embedded_sensor"]["deterministic_identical_arena"]
    assert results["embedded_sensor"]["deterministic_identical_gc"]

    # aarch64 freestanding under qemu (existing cross gcc, blocco 8)
    if AARCH64_GCC.exists() and QEMU.exists():
        tc = Path(os.environ.get("NOD3_TOOLCHAIN_HOME",
        str(Path.home() / ".local/share/nod3/toolchain")))
        os.environ["LD_LIBRARY_PATH"] = str(
            tc / "apt-root/usr/lib/x86_64-linux-gnu")
        os.environ["PATH"] = (str(tc / "apt-root/usr/bin") + ":" +
                              os.environ["PATH"])
        out = BUILD / "embedded_sensor_freestanding_arm64"
        r = run([sys.executable,
                 str(ROOT / "tools/nod3_embedded.py"),
                 "build-freestanding", str(sensor), "--arena", "16384",
                 "--cc", str(AARCH64_GCC), "--out", str(out),
                 "--extra-cflags", "-static"])
        assert r.returncode == 0, r.stderr
        qms, qout = median_wall(
            [str(QEMU), str(out), "1000000", "95"], runs=3)
        f_q = fields(qout)
        results["embedded_arm64"] = {
            "exe_bytes": out.stat().st_size,
            "qemu_wall_ms_1m_steps_median3": qms,
            "deterministic_identical": all(
                f_q[k] == f_fs[k] for k in det),
            "gc": f_q["gc"],
        }
        assert results["embedded_arm64"]["deterministic_identical"]

    # bare-metal compile proof: clang aarch64-unknown-none object,
    # custom board hooks declared, no hosted headers in the TU.
    fs_c = BUILD / "embedded_sensor_freestanding.c"
    r = run(["clang", "--target=aarch64-unknown-none", "-O2",
             "-std=c11", "-ffreestanding",
             "-DN3F_CUSTOM_BOARD", "-DN3F_ARENA_BYTES=16384",
             f"-I{ROOT / 'include'}", "-c", str(fs_c),
             "-o", str(BUILD / "embedded_sensor_baremetal.o")])
    results["embedded_baremetal_object"] = {
        "clang_aarch64_unknown_none_rc": r.returncode,
        "stderr": r.stderr.strip()[:200],
        "object_bytes": (BUILD / "embedded_sensor_baremetal.o")
        .stat().st_size if r.returncode == 0 else None,
        "undefined_symbols": sorted(
            line.split()[-1] for line in run(
                ["nm", str(BUILD / "embedded_sensor_baremetal.o")]
            ).stdout.splitlines() if " U " in line)
        if r.returncode == 0 else None,
    }

    # arena exhaustion + subset refusals
    churn = BUILD / "blocco5_churn.n3"
    churn.write_text(
        "capabilities;\nfn main() -> int {\n"
        "    var i: int = 0;\n"
        "    while (i < 200000) { let xs: list = [i, i + 1];\n"
        "        i = i + 1; }\n"
        "    print(\"done\", memory_used(), gc());\n"
        "    return 0;\n}\n")
    run([sys.executable, str(ROOT / "tools/nod3_embedded.py"),
         "build-freestanding", str(churn), "--arena", "16384",
         "--out", str(BUILD / "blocco5_churn_fs")])
    r = run([str(BUILD / "blocco5_churn_fs")])
    results["embedded_arena_exhaustion"] = {
        "exit": r.returncode, "stderr_first_line":
        r.stderr.strip().splitlines()[0] if r.stderr.strip() else ""}
    assert r.returncode == 2
    for name, src in (("sin", "print(sin(1.0));"),
                      ("read_text", "print(read_text(\"x\"));")):
        bad = BUILD / f"blocco5_bad_{name}.n3"
        bad.write_text(f"capabilities;\nfn main() -> int {{\n"
                       f"    {src}\n    return 0;\n}}\n")
        r = run([sys.executable, str(ROOT / "tools/nod3_embedded.py"),
                 "check", str(bad), "--freestanding"])
        results[f"embedded_refuses_{name}"] = {
            "exit": r.returncode,
            "message": r.stderr.strip().splitlines()[0]
            if r.stderr.strip() else ""}
        assert r.returncode == 1

    print(json.dumps(results, indent=2))
    if "--write" in sys.argv:
        (ROOT / "bench/superare/blocco5_results.json").write_text(
            json.dumps(results, indent=2) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
