#!/usr/bin/env python3
"""M14 Blocco C integration tests (General C11, local only).

Covers the three Blocco C closures end to end:
  1. ML/data science: dense f64 array pack (ops, stats, defined
     dimension/handle errors, bounds), std/ml.n3 (linreg, k-means,
     MLP training + inference), no capability needed, the
     examples/general/ml_demo.n3 example;
  2. mobile: cross-toolchain evidence -- clang AArch64 backend
     object (ELF e_machine) vs the hosted runtime's sysroot
     requirement. Either a real AArch64 object of generated NOD3 C
     (sysroot present) or the exact missing-header error is
     accepted and printed; a fake PASS is not possible;
  3. embedded/realtime boundary evidence: hello startup/exe size,
     minimum heap budget that still runs, GC pause on a churn
     program. These measure the boundary; they do not claim
     embedded support (docs/embedded.md).

No network, no downloads, nothing installed.
Usage: python3 tests/m14_blocco_c_integration.py
Exit 0 = all checks passed (skips allowed, printed).
"""
from __future__ import annotations

import os
import pathlib
import shutil
import statistics
import struct
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3 as runner  # noqa: E402

FAILURES: list[str] = []
SKIPS: list[str] = []
CHECKS = 0


def check(name: str, condition: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    if condition:
        print(f"  ok   {name}")
    else:
        FAILURES.append(name)
        print(f"  FAIL {name} {detail}")


def skip(name: str, why: str) -> None:
    SKIPS.append(name)
    print(f"  SKIP {name}: {why}")


def build(tmp: pathlib.Path, name: str, source: str,
          extra_cc: list[str] | None = None) -> pathlib.Path:
    src = tmp / f"{name}.n3"
    src.write_text(source, encoding="utf-8")
    generated = tmp / f"{name}.c"
    proc = subprocess.run(
        [str(runner.NOD3C), "--general", str(src), str(generated)],
        capture_output=True, text=True, env=runner.ENV)
    if proc.returncode != 0:
        raise RuntimeError(f"{name}: nod3c failed:\n{proc.stderr}")
    program = tmp / (name + runner.EXE)
    cc = runner.find_cc()
    assert cc
    cmd = cc + ["-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-I{ROOT / 'include'}"] + (extra_cc or []) + \
        [str(generated), "-o", str(program)]
    if os.name != "nt":
        cmd.append("-lm")
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(f"{name}: cc failed:\n{proc.stderr}")
    return program


def run(tmp: pathlib.Path, name: str, source: str,
        extra_cc: list[str] | None = None) -> tuple[int, str, str]:
    program = build(tmp, name, source, extra_cc)
    proc = subprocess.run([str(program)], capture_output=True,
                          text=True, timeout=120)
    return proc.returncode, proc.stdout, proc.stderr


ML_PROGRAM = """
import "std/ml.n3";
capabilities;
fn main() -> int {
    let a: int = ml_from(list(list(1,2),list(3,4)))["value"];
    let b: int = ml_from(list(list(5,6),list(7,8)))["value"];
    let c: int = ml_matmul(a, b)["value"];
    let rows: list = ml_get(c)["value"];
    print("matmul", rows[0][0], rows[0][1], rows[1][0], rows[1][1]);
    let added: int = ml_add(a, b)["value"];
    print("add", ml_get(added)["value"][1][1]);
    let scaled: int = ml_scale(a, 10)["value"];
    print("scale", ml_get(scaled)["value"][0][1]);
    let t: int = ml_transpose(a)["value"];
    print("transpose", ml_get(t)["value"][0][1],
          ml_get(t)["value"][1][0]);
    print("stats", ml_mean(a)["value"], ml_sum(a)["value"],
          ml_min(a)["value"], ml_max(a)["value"]);
    print("std", floor(ml_std(a)["value"] * 1000000));
    let v1: int = ml_from(list(list(1),list(2),list(3)))["value"];
    let v2: int = ml_from(list(list(4,5,6)))["value"];
    print("dot", ml_dot(v1, v2)["value"]);
    print("shape", ml_shape(a)["value"]["rows"],
          ml_shape(a)["value"]["cols"],
          ml_shape(a)["value"]["elems"]);
    let z: int = ml_zscore(ml_from(list(list(1,10),list(3,10),
                                        list(5,10)))["value"])["value"];
    let zr: list = ml_get(z)["value"];
    print("zscore", floor(zr[0][0] * 1000), zr[1][1]);
    let sm: int = ml_softmax_rows(
        ml_from(list(list(1000,1000)))["value"])["value"];
    print("softmax", ml_get(sm)["value"][0][0]);
    let nm: int = ml_normalize_rows(
        ml_from(list(list(3,4),list(0,0)))["value"])["value"];
    let nr: list = ml_get(nm)["value"];
    print("normalize", nr[0][0], nr[0][1], nr[1][0]);
    print("dimerr", ml_matmul(a, ml_ones(3,1)["value"])["error"]);
    print("adder", ml_add(a, ml_ones(2,3)["value"])["error"]);
    print("shapeerr", ml_from(list(list(1,2),list(3)))["error"]);
    print("dataerr", try_arr_create(2, 2, list(1,2,3))["error"]);
    print("bigerr", try_arr_create(3000, 3000, 0)["error"]);
    print("operr", try_arr_op("nope", a, nil, 0)["error"]);
    print("close", ml_close(c)["ok"], ml_close(c)["error"],
          ml_mean(c)["error"]);
    print("forged", ml_mean(999999)["error"]);
    let fit: map = ml_linreg(list(1,2,3,4), list(3,5,7,9))["value"];
    print("linreg", fit["slope"], fit["intercept"], fit["r2"]);
    print("linregdeg", ml_linreg(list(2,2), list(1,2))["error"]);
    let km: map = ml_kmeans(
        ml_from(list(list(0,0),list(0.1,0),list(10,10),
                     list(10.1,10)))["value"], 2, 10)["value"];
    print("kmeans", km["labels"][0], km["labels"][1],
          km["labels"][2], km["labels"][3],
          floor(km["inertia"] * 1000));
    let x: int = ml_from(list(list(0,0),list(0,1),list(1,0),
                              list(1,1)))["value"];
    let y: int = ml_from(list(list(0),list(1),list(1),
                              list(0)))["value"];
    let model: map = ml_mlp_train(x, y, 8, 2000, 2, 42)["value"];
    print("mlp_loss_down", model["loss_last"] < 0.01,
          model["loss_first"] > model["loss_last"]);
    let pred: int = ml_mlp_predict(model, x)["value"];
    let pr: list = ml_get(pred)["value"];
    print("mlp_xor", pr[0][0] < 0.1, pr[1][0] > 0.9,
          pr[2][0] > 0.9, pr[3][0] < 0.1);
    return 0;
}
"""


def test_ml(tmp: pathlib.Path) -> None:
    print("ml arrays + std/ml.n3 (capabilities; = none needed):")
    rc, out, err = run(tmp, "ml_check", ML_PROGRAM)
    lines = dict()
    for line in out.splitlines():
        parts = line.split()
        if parts:
            lines[parts[0]] = parts[1:]
    check("program exits 0", rc == 0, err)
    check("matmul values", lines.get("matmul") ==
          ["19", "22", "43", "50"], out)
    check("add/scale/transpose",
          lines.get("add") == ["12"] and
          lines.get("scale") == ["20"] and
          lines.get("transpose") == ["3", "2"], out)
    check("stats", lines.get("stats") == ["2.5", "10", "1", "4"],
          out)
    check("std population", lines.get("std") == ["1118033"], out)
    check("dot mixed orientation", lines.get("dot") == ["32"], out)
    check("shape", lines.get("shape") == ["2", "2", "4"], out)
    check("zscore + constant column",
          lines.get("zscore") == ["-1225", "0"], out)
    check("softmax stable at 1000",
          lines.get("softmax") == ["0.5"], out)
    check("normalize_rows + zero row",
          lines.get("normalize") == ["0.6", "0.8", "0"], out)
    check("dimension_mismatch defined",
          lines.get("dimerr") == ["dimension_mismatch"] and
          lines.get("adder") == ["dimension_mismatch"], out)
    check("invalid_shape/invalid_data defined",
          lines.get("shapeerr") == ["invalid_shape"] and
          lines.get("dataerr") == ["invalid_data"], out)
    check("array_too_large defined",
          lines.get("bigerr") == ["array_too_large"], out)
    check("invalid_op defined",
          lines.get("operr") == ["invalid_op"], out)
    check("double close / use after close invalid_handle",
          lines.get("close") == ["true", "invalid_handle",
                                 "invalid_handle"], out)
    check("forged handle invalid_handle",
          lines.get("forged") == ["invalid_handle"], out)
    check("linreg exact", lines.get("linreg") == ["2", "1", "1"],
          out)
    check("linreg degenerate defined",
          lines.get("linregdeg") == ["degenerate_input"], out)
    check("kmeans labels + inertia",
          lines.get("kmeans") == ["0", "0", "1", "1", "9"], out)
    check("mlp training converges (XOR)",
          lines.get("mlp_loss_down") == ["true", "true"], out)
    check("mlp inference XOR",
          lines.get("mlp_xor") == ["true"] * 4, out)

    print("ml example:")
    src = ROOT / "examples" / "general" / "ml_demo.n3"
    generated = tmp / "ml_demo.c"
    proc = subprocess.run(
        [str(runner.NOD3C), "--general", str(src), str(generated)],
        capture_output=True, text=True, env=runner.ENV)
    check("ml_demo compiles (nod3c)", proc.returncode == 0,
          proc.stderr)
    program = tmp / ("ml_demo" + runner.EXE)
    cc = runner.find_cc()
    assert cc and runner.cc_compile(cc, generated, program) == 0
    proc = subprocess.run([str(program)], capture_output=True,
                          text=True, timeout=120)
    check("ml_demo accuracy 233/240 deterministic",
          "mlp accuracy 233 / 240" in proc.stdout, proc.stdout)
    check("ml_demo kmeans centroids near blobs",
          "kmeans centroid2 20.47" in proc.stdout, proc.stdout)


def test_mobile(tmp: pathlib.Path) -> None:
    print("mobile cross-toolchain evidence:")
    clang = shutil.which("clang")
    cross_gcc = shutil.which("aarch64-linux-gnu-gcc")
    print(f"  clang={clang} aarch64-linux-gnu-gcc={cross_gcc} "
          f"ANDROID_NDK_HOME={os.environ.get('ANDROID_NDK_HOME')}")
    if not clang:
        skip("clang AArch64 backend", "clang absent")
        return
    probe = tmp / "probe.c"
    probe.write_text("int nod3_probe_add(int a,int b){return a+b;}\n")
    obj = tmp / "probe_aarch64.o"
    proc = subprocess.run(
        [clang, "--target=aarch64-linux-gnu", "-O2", "-std=c11",
         "-c", str(probe), "-o", str(obj)],
        capture_output=True, text=True)
    machine = None
    if obj.exists():
        data = obj.read_bytes()
        if len(data) >= 20 and data[:4] == b"\x7fELF":
            machine = struct.unpack("<H", data[18:20])[0]
    check("clang emits AArch64 ELF object (e_machine=183)",
          proc.returncode == 0 and machine == 183,
          proc.stderr)
    # Generated NOD3 C is hosted C11: it needs a target sysroot.
    hello = tmp / "hello.n3"
    hello.write_text('fn main() -> int { print("hi"); return 0; }\n')
    generated = tmp / "hello.c"
    subprocess.run([str(runner.NOD3C), "--general", str(hello),
                    str(generated)], capture_output=True,
                   text=True, env=runner.ENV, check=True)
    for target in ("aarch64-linux-android21", "arm64-apple-ios"):
        out_obj = tmp / f"hello_{target}.o"
        proc = subprocess.run(
            [clang, f"--target={target}", "-O2", "-std=c11",
             f"-I{ROOT / 'include'}", "-c", str(generated),
             "-o", str(out_obj)],
            capture_output=True, text=True)
        if proc.returncode == 0 and out_obj.exists():
            print(f"  {target}: generated C compiled to object "
                  f"({out_obj.stat().st_size} bytes) -- sysroot "
                  f"present on this machine")
            check(f"{target} object or exact sysroot error", True)
        else:
            first = proc.stderr.strip().splitlines()[-1] \
                if proc.stderr.strip() else ""
            print(f"  {target}: cannot compile generated C: "
                  f"{first}")
            check(f"{target} object or exact sysroot error",
                  "file not found" in proc.stderr, proc.stderr)


GC_PROGRAM = """
fn main() -> int {
    var keep: list = list();
    var i: int = 0;
    while (i < 20000) {
        push(keep, list(i, "x" + str(i)));
        i = i + 1;
    }
    print("memory_used", memory_used());
    let t0: num = monotonic();
    let freed: num = gc();
    let t1: num = monotonic();
    print("gc_ms", (t1 - t0) * 1000, "freed", freed);
    print("keep", len(keep));
    return 0;
}
"""


def test_embedded(tmp: pathlib.Path) -> None:
    print("embedded/realtime boundary evidence:")
    hello = build(tmp, "hello_emb",
                  'fn main() -> int { print("hi"); return 0; }\n')
    size = hello.stat().st_size
    times = []
    for _ in range(30):
        t0 = time.perf_counter()
        subprocess.run([str(hello)], capture_output=True)
        times.append((time.perf_counter() - t0) * 1000)
    median = statistics.median(times)
    print(f"  hello exe {size} bytes, startup median "
          f"{median:.2f} ms (spawn included)")
    check("hello startup < 50 ms", median < 50, f"{median} ms")
    check("hello exe < 1 MiB", size < 1024 * 1024, f"{size}")
    rc, out, err = run(tmp, "hello_heap16k",
                       'fn main() -> int { print("hi"); '
                       'return 0; }\n',
                       extra_cc=["-DN3G_MAX_ALLOC=16384"])
    check("hello runs with 16 KiB heap budget",
          rc == 0 and out.strip() == "hi", err)
    rc, out, err = run(tmp, "gc_probe", GC_PROGRAM)
    print("  " + out.replace("\n", "\n  "))
    check("gc probe completes, keep intact",
          rc == 0 and "keep 20000" in out, err)


def main() -> int:
    runner.ensure_compiler()
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        test_ml(tmp)
        test_mobile(tmp)
        test_embedded(tmp)
    print(f"\n{CHECKS} checks, {len(FAILURES)} failures, "
          f"{len(SKIPS)} skips")
    if FAILURES:
        print("FAIL: " + ", ".join(FAILURES))
        return 1
    print("[PASS] m14 blocco C integration")
    return 0


if __name__ == "__main__":
    sys.exit(main())
