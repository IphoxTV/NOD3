#!/usr/bin/env python3
"""Blocco D Android integration gate (docs/mobile.md).

Always (no toolchain): glue host test (parse/draw/font/state),
hosted sensor_app storage round-trip in a temp dir (runs counter
increments, prev_threshold) and network probe against a loopback
TCP server (real connect/send/recv, defined error on refused
port), deterministic first lines unchanged.

With ANDROID_NDK_HOME + ANDROID_SDK_ROOT + JAVA_HOME (+ bundletool
jar, see tools/nod3_mobile.py): build-all produces debug APK/AAB
(debug-signed, debuggable) and release APK/AAB (unsigned, not
debuggable), each with arm64-v8a/armeabi-v7a/x86_64 libmain.so;
APK badging/permissions/native-code, apksigner verify (debug
PASS, release refused), bundletool validate, AAB signature
entries present only in debug, bundletool build-apks universal
from the release AAB (signed with the debug key in a temp file
only, to prove the bundle converts to an installable APK; the
shipped release artifacts stay unsigned), ELF machine + 16 KB
LOAD alignment per .so, and the static Android ARM64 exe under
qemu-aarch64 (when present) with storage + loopback net probe
byte-identical to hosted. Without the toolchain those cases
print SKIP with the unlock, never a fake PASS.

No store upload, no publication signing anywhere in this gate.
"""
from __future__ import annotations

import os
import socket
import subprocess
import sys
import tempfile
import threading
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build_general"
ANDROID_OUT = BUILD / "android"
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


def skip(name, why):
    global SKIP
    SKIP += 1
    print(f"SKIP {name} ({why})")


def run(cmd, env=None, cwd=None):
    return subprocess.run(cmd, capture_output=True, text=True,
                          env=env, cwd=cwd)


class LoopbackServer:
    """One-shot HTTP-ish responder; counts accepted probes."""

    def __init__(self):
        self.sock = socket.socket()
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(8)
        self.port = self.sock.getsockname()[1]
        self.requests = []
        self.thread = threading.Thread(target=self._serve,
                                       daemon=True)

    def _serve(self):
        while True:
            try:
                conn, _ = self.sock.accept()
            except OSError:
                return
            with conn:
                data = conn.recv(4096)
                self.requests.append(data)
                conn.sendall(b"HTTP/1.0 200 OK\r\n"
                             b"Content-Length: 2\r\n\r\nok")

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *exc):
        self.sock.close()


def hosted_sensor() -> Path:
    if not (BUILD / "nod3c").exists():
        r = run(["cc", "-O2", "-std=c11", f"-I{ROOT / 'include'}",
                 str(ROOT / "src/nod3c.c"), "-o",
                 str(BUILD / "nod3c"), "-lm"])
        assert r.returncode == 0, r.stderr
    c = BUILD / "blocco_d_sensor.c"
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    r = run([str(BUILD / "nod3c"), "--general",
             str(ROOT / "examples/mobile/sensor_app.n3"), str(c)],
            env=env)
    assert r.returncode == 0, r.stderr
    exe = BUILD / "blocco_d_sensor_hosted"
    r = run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra",
             f"-I{ROOT / 'include'}", str(c), "-o", str(exe), "-lm"])
    assert r.returncode == 0, r.stderr
    return exe


def main():
    BUILD.mkdir(exist_ok=True)

    # 1. glue host test: parse (incl. storage/net lines), draw
    #    bars+text pixels, state serialize round-trip.
    glue = BUILD / "blocco_d_glue_test"
    r = run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
             "-DNOD3_GLUE_HOST_TEST",
             str(ROOT / "examples/mobile/native_glue.c"),
             "-o", str(glue)])
    check("glue compiles host", r.returncode == 0, r.stderr)
    r = run([str(glue)])
    check("glue parse/draw/state PASS",
          r.returncode == 0 and "PASS" in r.stdout, r.stdout)

    # 2. hosted app: storage increments, net probe loopback,
    #    refused port defined error, deterministic first lines.
    exe = hosted_sensor()
    with tempfile.TemporaryDirectory() as tmp, \
            LoopbackServer() as server:
        args = ["95", "200000", "nod3_state.txt",
                "127.0.0.1", str(server.port)]
        r1 = run([str(exe), *args], cwd=tmp)
        r2 = run([str(exe), "80", "200000", "nod3_state.txt",
                  "127.0.0.1", str(server.port)], cwd=tmp)
        state = Path(tmp, "nod3_state.txt").read_text()
        check("hosted storage runs 1 then 2",
              "storage ok runs 1 prev_threshold -1" in r1.stdout
              and "storage ok runs 2 prev_threshold 95" in r2.stdout,
              r1.stdout + r2.stdout)
        check("hosted state file content",
              state.startswith("runs 2 threshold 80 checksum "),
              state)
        check("hosted net probe ok",
              "net ok bytes" in r1.stdout
              and "status HTTP/1.0 200 OK" in r1.stdout
              and len(server.requests) == 2
              and server.requests[0].startswith(b"HEAD / HTTP/1.0"),
              r1.stdout)
        lines1 = r1.stdout.splitlines()
        check("hosted deterministic sensor line",
              lines1[0].startswith("nod3sensor threshold 95 ")
              and "checksum 1672473056" in lines1[0]
              and lines1[1].startswith("bar0 "), r1.stdout)
        refused = run([str(exe), "95", "1000", "nod3_state.txt",
                       "127.0.0.1", "1"], cwd=tmp)
        check("hosted net refused defined error",
              "net error" in refused.stdout, refused.stdout)

    # 3. full packaging when the toolchain is declared.
    ndk = os.environ.get("ANDROID_NDK_HOME")
    sdk = os.environ.get("ANDROID_SDK_ROOT")
    jdk = os.environ.get("JAVA_HOME")
    if not (ndk and sdk and jdk):
        skip("android build-all",
             "set ANDROID_NDK_HOME/ANDROID_SDK_ROOT/JAVA_HOME; "
             "unlock in docs/mobile.md")
        print(f"android blocco D: {PASS} PASS, {SKIP} SKIP")
        return
    env = {**os.environ}
    r = run([sys.executable, str(ROOT / "tools/nod3_mobile.py"),
             "build-all"], env=env)
    check("build-all rc", r.returncode == 0,
          r.stdout[-2000:] + r.stderr[-2000:])
    artifacts = {
        "debug apk": ANDROID_OUT / "nod3sensor-debug.apk",
        "debug aab": ANDROID_OUT / "nod3sensor-debug.aab",
        "release apk": ANDROID_OUT /
        "nod3sensor-release-unsigned.apk",
        "release aab": ANDROID_OUT /
        "nod3sensor-release-unsigned.aab",
    }
    for name, path in artifacts.items():
        check(f"{name} exists", path.exists() and
              path.stat().st_size > 0, str(path))
        print(f"  {name}: {path.stat().st_size} bytes")
    abis = ("arm64-v8a", "armeabi-v7a", "x86_64")
    for name in ("debug apk", "release apk"):
        with zipfile.ZipFile(artifacts[name]) as z:
            names = z.namelist()
        check(f"{name} libs+manifest+res",
              all(f"lib/{a}/libmain.so" in names for a in abis)
              and "AndroidManifest.xml" in names
              and "res/drawable/ic_launcher.xml" in names
              and not any(n.endswith(".dex") for n in names),
              str(names))
    for name in ("debug aab", "release aab"):
        with zipfile.ZipFile(artifacts[name]) as z:
            names = z.namelist()
        check(f"{name} module layout",
              all(f"base/lib/{a}/libmain.so" in names for a in abis)
              and "base/manifest/AndroidManifest.xml" in names
              and "base/resources.pb" in names
              and "BundleConfig.pb" in names, str(names))
    with zipfile.ZipFile(artifacts["debug aab"]) as z:
        debug_signed = any(n.startswith("META-INF/") and
                           n.endswith((".RSA", ".SF"))
                           for n in z.namelist())
    with zipfile.ZipFile(artifacts["release aab"]) as z:
        release_signed = any(n.startswith("META-INF/") and
                             n.endswith((".RSA", ".SF"))
                             for n in z.namelist())
    check("debug aab signed, release aab unsigned",
          debug_signed and not release_signed)

    bt = sorted((Path(sdk) / "build-tools").glob("*"))[-1]
    java_env = {**os.environ, "JAVA_HOME": jdk,
                "PATH": f"{jdk}/bin:{os.environ.get('PATH', '')}"}
    for name, debuggable in (("debug apk", True),
                             ("release apk", False)):
        r = run([str(bt / "aapt2"), "dump", "badging",
                 str(artifacts[name])])
        check(f"{name} badging",
              "package: name='tv.iphox.nod3sensor'" in r.stdout
              and "versionCode='3'" in r.stdout
              and "sdkVersion:'24'" in r.stdout
              and "targetSdkVersion:'35'" in r.stdout
              and "android.permission.INTERNET" in r.stdout
              and "launchable-activity: "
                  "name='android.app.NativeActivity'" in r.stdout
              and all(f"'{a}'" in r.stdout for a in abis)
              and (("application-debuggable" in r.stdout)
                   == debuggable), r.stdout)
    r = run([str(bt / "apksigner"), "verify", "--verbose",
             str(artifacts["debug apk"])], env=java_env)
    check("debug apk apksigner v2+v3",
          r.returncode == 0
          and "Verified using v2 scheme (APK Signature Scheme "
              "v2): true" in r.stdout
          and "Verified using v3 scheme (APK Signature Scheme "
              "v3): true" in r.stdout, r.stdout + r.stderr)
    r = run([str(bt / "apksigner"), "verify",
             str(artifacts["release apk"])], env=java_env)
    check("release apk unsigned (verify refuses)",
          r.returncode != 0, r.stdout + r.stderr)

    # ELF machine + 16 KB LOAD alignment per shipped .so.
    readelf = (Path(ndk) / "toolchains/llvm/prebuilt/linux-x86_64"
               / "bin/llvm-readelf")
    machines = {"arm64-v8a": "AArch64", "armeabi-v7a": "ARM",
                "x86_64": "X86-64"}
    for variant in ("debug", "release"):
        for abi, machine in machines.items():
            lib = ANDROID_OUT / f"lib-{variant}" / abi / "libmain.so"
            r = run([str(readelf), "-h", "-l", str(lib)])
            loads = [ln.split()[-1] for ln in r.stdout.splitlines()
                     if ln.strip().startswith("LOAD")]
            check(f"{variant} {abi} ELF {machine} 16K LOAD",
                  f"Machine:" in r.stdout and machine in r.stdout
                  and loads
                  and all(int(a, 16) >= 0x4000 for a in loads),
                  r.stdout)

    # Release AAB converts to a universal APK (temp debug signing
    # only for this proof; shipped artifacts stay unsigned).
    bundletool = os.environ.get("NOD3_BUNDLETOOL_JAR") or str(
        sorted((Path(os.environ.get("NOD3_TOOLCHAIN_HOME",
        str(Path.home() / ".local/share/nod3/toolchain")))
        / "bundletool")
               .glob("bundletool-all-*.jar"))[-1])
    with tempfile.TemporaryDirectory() as tmp:
        apks = Path(tmp) / "universal.apks"
        r = run([f"{jdk}/bin/java", "-jar", bundletool,
                 "build-apks",
                 f"--bundle={artifacts['release aab']}",
                 f"--output={apks}", "--mode=universal",
                 f"--ks={BUILD / 'debug.keystore'}",
                 "--ks-pass=pass:android",
                 "--ks-key-alias=androiddebugkey",
                 "--key-pass=pass:android"], env=java_env)
        ok = r.returncode == 0 and apks.exists()
        universal_ok = False
        if ok:
            with zipfile.ZipFile(apks) as z:
                universal_ok = "universal.apk" in z.namelist()
        check("release aab -> universal apk via bundletool",
              ok and universal_ok, r.stdout[-1000:] + r.stderr[-1000:])

    # 4. static Android ARM64 exe under qemu: storage + net.
    if QEMU.exists():
        r = run([sys.executable,
                 str(ROOT / "tools/nod3_mobile.py"), "build-exe"],
                env=env)
        check("android exe builds", r.returncode == 0, r.stderr)
        android_exe = BUILD / "mobile_sensor_android_arm64"
        print(f"  android exe: {android_exe.stat().st_size} bytes")
        with tempfile.TemporaryDirectory() as tmp, \
                LoopbackServer() as server:
            args = ["95", "200000", "nod3_state.txt",
                    "127.0.0.1", str(server.port)]
            q = run([str(QEMU), str(android_exe), *args], cwd=tmp)
            h_dir = Path(tmp) / "hosted"
            h_dir.mkdir()
            h = run([str(exe), *args], cwd=h_dir)
            check("qemu android exe storage+net identical",
                  q.returncode == 0 and q.stdout == h.stdout,
                  f"{q.stdout} vs {h.stdout} {q.stderr}")
    else:
        skip("qemu android exe", "qemu-aarch64-static not found")

    print(f"android blocco D: {PASS} PASS, {SKIP} SKIP")


if __name__ == "__main__":
    main()
