#!/usr/bin/env python3
"""SUPERARE2 blocco 5 integration: mobile + embedded freestanding.

No NDK required: freestanding runtime, checker refusals, dtoa and
semantic parity vs the hosted runtime, glue parse/draw host test,
repeated nod3_app_main calls (the APK touch re-run path). When
ANDROID_NDK_HOME / ANDROID_SDK_ROOT+JAVA_HOME are set, the Android
exe (qemu output identity) and signed APK are also verified;
otherwise those cases print SKIP with the unlock command, never a
fake PASS."""
from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build_general"
QEMU = (Path(os.environ.get("NOD3_TOOLCHAIN_HOME",
        str(Path.home() / ".local/share/nod3/toolchain")))
        / "qemu-extract"
        / "usr/bin/qemu-aarch64-static")
PASS = 0
SKIP = 0


def check(name, cond, detail=""):
    global PASS
    if not cond:
        print(f"FAIL {name} {detail}")
        sys.exit(1)
    PASS += 1
    print(f"PASS {name}")


def run(cmd, env=None):
    return subprocess.run(cmd, capture_output=True, text=True,
                          env=env)


def nod3c(src: Path, out: Path):
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    r = run([str(BUILD / "nod3c"), "--general", str(src), str(out)],
            env=env)
    assert r.returncode == 0, r.stderr
    return out


def hosted(src: Path, name: str) -> Path:
    c = nod3c(src, BUILD / f"{name}.c")
    exe = BUILD / name
    r = run(["cc", "-O2", "-std=c11", f"-I{ROOT / 'include'}",
             str(c), "-o", str(exe), "-lm"])
    assert r.returncode == 0, r.stderr
    return exe


def freestanding(src: Path, name: str, arena=65536) -> Path:
    exe = BUILD / name
    r = run([sys.executable, str(ROOT / "tools/nod3_embedded.py"),
             "build-freestanding", str(src), "--arena", str(arena),
             "--out", str(exe)])
    assert r.returncode == 0, r.stderr
    return exe


def main():
    BUILD.mkdir(exist_ok=True)
    if not (BUILD / "nod3c").exists():
        run(["cc", "-O2", "-std=c11", f"-I{ROOT / 'include'}",
             str(ROOT / "src/nod3c.c"), "-o", str(BUILD / "nod3c"),
             "-lm"])

    # 1. sensor: deterministic fields identical hosted/freestanding
    sensor = ROOT / "examples/general/embedded_sensor.n3"
    h = run([str(hosted(sensor, "b5_sensor_hosted")), "200000", "95"])
    f = run([str(freestanding(sensor, "b5_sensor_fs", 16384)),
             "200000", "95"])
    check("sensor exit codes", h.returncode == 0 and f.returncode == 0)
    def det(out):
        t = out.split()
        d = {t[i]: t[i + 1] for i in range(len(t) - 1)}
        return [d[k] for k in ("mean", "ring_mean", "alarms",
                               "checksum")]
    check("sensor deterministic identical", det(h.stdout) == det(f.stdout),
          f"{h.stdout} vs {f.stdout}")
    check("sensor gc zero freestanding", "gc 0" in f.stdout)

    # 2. semantic parity program: collections/strings/records/closures
    prog = BUILD / "b5_parity.n3"
    prog.write_text(
        "capabilities;\n"
        "type Point { x: num; y: num; }\n"
        "fn make_adder(n: int) -> fn { return fn(x: int) -> int "
        "{ return x + n; }; }\n"
        "fn fib(n: int) -> int { if (n < 2) { return n; } "
        "return fib(n - 1) + fib(n - 2); }\n"
        "fn main() -> int {\n"
        "    var m: map = {\"a\": 1, \"b\": 2};\n"
        "    set(m, \"c\", 3);\n"
        "    let p: Point = Point(3.5, 4.5);\n"
        "    let add5: fn = make_adder(5);\n"
        "    print(fib(20), add5(37), p.x + p.y, m[\"c\"], has(m, \"a\"),"
        " len(keys(m)));\n"
        "    print(lower(\"AbC\"), slice(\"hello\", 1, 4),"
        " join(split(\"a,b,c\", \",\"), \"-\"), range(0, 4));\n"
        "    print(sqrt(2.0), pow(2, 10), pow(2, -2), floor(-1.5),"
        " ceil(-1.5), abs(-7));\n"
        "    print(9007199254740991 + 2 - 2, 0.1 + 0.2, 1.0 / 3.0);\n"
        "    return 0;\n}\n")
    h = run([str(hosted(prog, "b5_parity_hosted"))])
    f = run([str(freestanding(prog, "b5_parity_fs"))])
    check("parity program identical", h.stdout == f.stdout
          and h.returncode == f.returncode == 0,
          f"{h.stdout!r} vs {f.stdout!r} {f.stderr}")

    # 3. dtoa %.15g parity over generated doubles
    dtoa = BUILD / "b5_dtoa.n3"
    dtoa.write_text(
        "capabilities;\nfn main() -> int {\n"
        "    var state: int = 123456789;\n"
        "    var i: int = 0;\n"
        "    while (i < 500) {\n"
        "        state = (state * 1103515245 + 12345) % 2147483648;\n"
        "        print(state / 7.0, (state % 100000 + 1) / 3.0,"
        " (state % 1000) / 10000000.0, state * 1234567.0,"
        " 1.0 / (i + 1));\n"
        "        i = i + 1;\n    }\n"
        "    print(0.1, 1e15, 1e16, 0.0001, 0.00001, -0.0);\n"
        "    return 0;\n}\n")
    h = run([str(hosted(dtoa, "b5_dtoa_hosted"))])
    f = run([str(freestanding(dtoa, "b5_dtoa_fs"))])
    check("dtoa %.15g identical 501 lines", h.stdout == f.stdout
          and len(f.stdout.splitlines()) == 501)

    # 4. refusals by name
    for name, body in (("sin", "print(sin(1.0));"),
                       ("exp", "print(exp(1.0));"),
                       ("read_text", "print(read_text(\"x\"));"),
                       ("env", "print(env(\"HOME\"));"),
                       ("try_tcp_connect",
                        "print(try_tcp_connect(\"h\", 80, 1));")):
        bad = BUILD / f"b5_bad_{name}.n3"
        bad.write_text("capabilities;\nfn main() -> int {\n    "
                       + body + "\n    return 0;\n}\n")
        r = run([sys.executable, str(ROOT / "tools/nod3_embedded.py"),
                 "check", str(bad), "--freestanding"])
        check(f"refuses {name}", r.returncode == 1 and name in r.stderr)
    # hosted arena profile still allows sin (subset is freestanding-only)
    r = run([sys.executable, str(ROOT / "tools/nod3_embedded.py"),
             "check", str(BUILD / "b5_bad_sin.n3")])
    check("arena profile allows sin", r.returncode == 0)

    # 5. arena exhaustion is the defined error, exit 2
    churn = BUILD / "b5_churn.n3"
    churn.write_text(
        "capabilities;\nfn main() -> int {\n"
        "    var i: int = 0;\n"
        "    while (i < 200000) { let xs: list = [i, i + 1];"
        " i = i + 1; }\n"
        "    print(\"done\");\n    return 0;\n}\n")
    r = run([str(freestanding(churn, "b5_churn_fs", 16384))])
    check("arena exhaustion defined error",
          r.returncode == 2
          and "memory budget exceeded" in r.stderr)

    # 6. runtime error trace + exit 2, pow non-integer declared error
    err = BUILD / "b5_err.n3"
    err.write_text(
        "capabilities;\nfn boom() -> int { return 1 / 0; }\n"
        "fn main() -> int { print(boom()); return 0; }\n")
    # 1/0 with int literals may be compile-time; use argv-free num div
    err.write_text(
        "capabilities;\nfn boom(x: num) -> num { return 1.0 / x; }\n"
        "fn main() -> int { print(boom(0.0)); return 0; }\n")
    r = run([str(freestanding(err, "b5_err_fs"))])
    check("error trace exit 2", r.returncode == 2
          and "division by zero" in r.stderr and "at boom()" in r.stderr,
          r.stderr)
    pw = BUILD / "b5_pow.n3"
    pw.write_text("capabilities;\nfn main() -> int {\n"
                  "    print(pow(2.0, 0.5));\n    return 0;\n}\n")
    r = run([str(freestanding(pw, "b5_pow_fs"))])
    check("pow non-integer declared error", r.returncode == 2
          and "integer exponent" in r.stderr)

    # 7. bare-metal object: only board hooks undefined
    fs_c = BUILD / "embedded_sensor_freestanding.c"
    run([sys.executable, str(ROOT / "tools/nod3_embedded.py"),
         "build-freestanding", str(sensor), "--arena", "16384"])
    obj = BUILD / "b5_baremetal.o"
    r = run(["clang", "--target=aarch64-unknown-none", "-O2",
             "-std=c11", "-ffreestanding", "-DN3F_CUSTOM_BOARD",
             "-DN3F_ARENA_BYTES=16384", f"-I{ROOT / 'include'}",
             "-c", str(fs_c), "-o", str(obj)])
    check("baremetal object compiles", r.returncode == 0, r.stderr)
    undef = sorted(line.split()[-1] for line in
                   run(["nm", str(obj)]).stdout.splitlines()
                   if " U " in line)
    check("baremetal undefined = board hooks only",
          undef == ["n3f_exit", "n3f_now_ns", "n3f_sleep_ms",
                    "n3f_write"], str(undef))

    # 8. glue parse/draw host test + repeated app main (touch re-run)
    glue = BUILD / "b5_glue_test"
    r = run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
             "-DNOD3_GLUE_HOST_TEST",
             str(ROOT / "examples/mobile/native_glue.c"),
             "-o", str(glue)])
    check("glue compiles host", r.returncode == 0, r.stderr)
    r = run([str(glue)])
    check("glue parse/draw PASS", r.returncode == 0
          and "PASS" in r.stdout)
    app_c = nod3c(ROOT / "examples/mobile/sensor_app.n3",
                  BUILD / "b5_mobile_sensor.c")
    harness = BUILD / "b5_repeat.c"
    harness.write_text(
        "#include <stdio.h>\n"
        "int nod3_app_main(int argc, char** argv);\n"
        "int main(void) {\n"
        "    char* a[] = {\"sensor_app\", \"95\", \"200000\", 0};\n"
        "    char* b[] = {\"sensor_app\", \"80\", \"200000\", 0};\n"
        "    int r1 = nod3_app_main(3, a);\n"
        "    int r2 = nod3_app_main(3, b);\n"
        "    int r3 = nod3_app_main(3, a);\n"
        "    printf(\"rc %d %d %d\\n\", r1, r2, r3);\n"
        "    return 0;\n}\n")
    exe = BUILD / "b5_repeat"
    app_o = BUILD / "b5_mobile_sensor.o"
    r = run(["cc", "-O2", "-std=c11", "-Dmain=nod3_app_main",
             f"-I{ROOT / 'include'}", "-c", str(app_c),
             "-o", str(app_o)])
    assert r.returncode == 0, r.stderr
    r = run(["cc", "-O2", "-std=c11", str(app_o), str(harness),
             "-o", str(exe), "-lm"])
    check("repeat harness compiles", r.returncode == 0, r.stderr)
    r = run([str(exe)])
    lines = r.stdout.strip().splitlines()
    check("repeated main deterministic",
          len(lines) == 7 and lines[0] == lines[4]
          and lines[1] == lines[5] and "threshold 80" in lines[2]
          and lines[6] == "rc 0 0 0", r.stdout)

    # 9. Android exe + APK when toolchain declared
    global SKIP
    if os.environ.get("ANDROID_NDK_HOME") and QEMU.exists():
        r = run([sys.executable, str(ROOT / "tools/nod3_mobile.py"),
                 "build-exe"])
        check("android exe builds", r.returncode == 0, r.stderr)
        q = run([str(QEMU),
                 str(BUILD / "mobile_sensor_android_arm64"),
                 "95", "200000"])
        h = run([str(hosted(ROOT / "examples/mobile/sensor_app.n3",
                            "b5_mobile_hosted")), "95", "200000"])
        check("android exe qemu output identical",
              q.returncode == 0 and q.stdout == h.stdout)
    else:
        SKIP += 1
        print("SKIP android exe (set ANDROID_NDK_HOME; unlock in "
              "docs/mobile.md)")
    if os.environ.get("ANDROID_SDK_ROOT") and os.environ.get("JAVA_HOME"):
        r = run([sys.executable, str(ROOT / "tools/nod3_mobile.py"),
                 "build-apk"])
        check("apk builds+signed+verified", r.returncode == 0,
              r.stderr)
        apk = BUILD / "nod3sensor-debug.apk"
        check("apk size sane", 10000 < apk.stat().st_size < 200000)
    else:
        SKIP += 1
        print("SKIP apk (set ANDROID_SDK_ROOT+JAVA_HOME)")

    print(f"superare2 mobile/embedded integration: {PASS} PASS, "
          f"{SKIP} SKIP")
    return 0


if __name__ == "__main__":
    sys.exit(main())
