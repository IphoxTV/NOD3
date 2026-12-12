#!/usr/bin/env python3
"""Mobile build tool (SUPERARE2 blocco 5, docs/mobile.md).

Builds examples/mobile/sensor_app.n3 (one real NOD3 program) for
Android ARM64 with an NDK that lives OUTSIDE the repo:

  python3 tools/nod3_mobile.py build-exe [--ndk DIR] [--out PATH]
      Static aarch64-linux-android executable (bionic). Runs under
      qemu-aarch64 user mode and on device via adb shell.
  python3 tools/nod3_mobile.py build-apk [--ndk DIR] [--sdk DIR]
      [--jdk DIR] [--out PATH]
      NativeActivity APK (no dex): lib/arm64-v8a/libmain.so =
      generated NOD3 C (-Dmain=nod3_app_main) + native_glue.c,
      aapt2 link, zipalign, apksigner debug signing + verify.

Toolchain discovery: --ndk/$ANDROID_NDK_HOME, --sdk/$ANDROID_SDK_ROOT
(build-tools + platforms/android-34), --jdk/$JAVA_HOME (keytool +
apksigner runtime). Nothing is installed by this tool; when a piece
is missing it prints the exact download/unlock command and exits 2.
"""
from __future__ import annotations

import os
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "examples" / "mobile" / "sensor_app.n3"
GLUE = ROOT / "examples" / "mobile" / "native_glue.c"
MANIFEST = ROOT / "examples" / "mobile" / "AndroidManifest.xml"
API = 24


def run(cmd: list[str], env: dict | None = None) -> int:
    print("mobile: " + " ".join(cmd))
    return subprocess.run(cmd, env=env).returncode


def generated_c() -> Path | None:
    build = ROOT / "build_general"
    build.mkdir(exist_ok=True)
    nod3c = build / "nod3c"
    if not nod3c.exists():
        if run(["cc", "-O2", "-std=c11", f"-I{ROOT / 'include'}",
                str(ROOT / "src" / "nod3c.c"), "-o", str(nod3c),
                "-lm"]):
            return None
    out = build / "mobile_sensor.c"
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    if run([str(nod3c), "--general", str(APP), str(out)], env=env):
        return None
    return out


def ndk_clang(ndk: Path) -> Path:
    return (ndk / "toolchains" / "llvm" / "prebuilt" /
            "linux-x86_64" / "bin" / "clang")


def find_ndk(args: dict) -> Path | None:
    cand = args.get("ndk") or os.environ.get("ANDROID_NDK_HOME")
    if cand and ndk_clang(Path(cand)).exists():
        return Path(cand)
    print("mobile: Android NDK not found. Unlock (outside repo):\n"
          "  curl -L -o /tmp/ndk.zip https://dl.google.com/android/"
          "repository/android-ndk-r27c-linux.zip\n"
          "  unzip /tmp/ndk.zip -d ~/workspace/nod3/toolchain/\n"
          "  export ANDROID_NDK_HOME=~/workspace/nod3/toolchain/"
          "android-ndk-r27c", file=sys.stderr)
    return None


def build_exe(args: dict) -> int:
    ndk = find_ndk(args)
    if ndk is None:
        return 2
    src = generated_c()
    if src is None:
        return 1
    out = Path(args.get("out") or
               ROOT / "build_general" / "mobile_sensor_android_arm64")
    # Static bionic executables need API 30+: at API <=26 the NDK
    # crt leaves the TLS segment 8-aligned and bionic aborts with
    # "executable's TLS segment is underaligned" (measured with a
    # hello-world control; API 30/34 align 64 and run). The APK
    # .so is dynamic and keeps minSdk 24.
    exe_api = 30
    cmd = [str(ndk_clang(ndk)),
           f"--target=aarch64-linux-android{exe_api}",
           "-O2", "-std=c11", "-Wall", "-Wextra",
           f"-I{ROOT / 'include'}", str(src),
           "-static", "-o", str(out), "-lm"]
    rc = run(cmd)
    if rc == 0:
        strip = (ndk / "toolchains" / "llvm" / "prebuilt" /
                 "linux-x86_64" / "bin" / "llvm-strip")
        rc = run([str(strip), str(out)])
    if rc == 0:
        print(f"mobile: built {out} ({out.stat().st_size} bytes, "
              f"aarch64-linux-android{exe_api} static, stripped)")
    return rc


def build_apk(args: dict) -> int:
    ndk = find_ndk(args)
    if ndk is None:
        return 2
    sdk = Path(args.get("sdk") or
               os.environ.get("ANDROID_SDK_ROOT") or "")
    build_tools = sorted((sdk / "build-tools").glob("*")) \
        if (sdk / "build-tools").exists() else []
    android_jar = sdk / "platforms" / "android-34" / "android.jar"
    if not build_tools or not android_jar.exists():
        print("mobile: Android SDK build-tools/platform not found. "
              "Unlock (outside repo, needs a JDK):\n"
              "  sdkmanager --sdk_root=~/workspace/nod3/toolchain/sdk "
              "'build-tools;34.0.0' 'platforms;android-34'\n"
              "  export ANDROID_SDK_ROOT=~/workspace/nod3/toolchain/sdk",
              file=sys.stderr)
        return 2
    bt = build_tools[-1]
    jdk = Path(args.get("jdk") or os.environ.get("JAVA_HOME") or "")
    keytool = jdk / "bin" / "keytool"
    if not keytool.exists():
        print("mobile: JDK/keytool not found (set JAVA_HOME).",
              file=sys.stderr)
        return 2
    src = generated_c()
    if src is None:
        return 1
    build = ROOT / "build_general"
    lib = build / "libmain.so"
    cmd = [str(ndk_clang(ndk)),
           f"--target=aarch64-linux-android{API}",
           "-O2", "-std=c11", "-Wall", "-Wextra", "-fPIC", "-shared",
           "-Dmain=nod3_app_main",
           f"-I{ROOT / 'include'}", str(src), str(GLUE),
           "-o", str(lib), "-landroid", "-llog", "-lm"]
    if run(cmd):
        return 1
    # strip the shipped .so (debug symbols stay out of the APK)
    strip = (ndk / "toolchains" / "llvm" / "prebuilt" /
             "linux-x86_64" / "bin" / "llvm-strip")
    if run([str(strip), str(lib)]):
        return 1
    unsigned = build / "nod3sensor-unsigned.apk"
    if run([str(bt / "aapt2"), "link", "-o", str(unsigned),
            "-I", str(android_jar), "--manifest", str(MANIFEST),
            "--min-sdk-version", str(API),
            "--target-sdk-version", "34"]):
        return 1
    with zipfile.ZipFile(unsigned, "a",
                         zipfile.ZIP_DEFLATED) as apk:
        apk.write(lib, "lib/arm64-v8a/libmain.so")
    aligned = build / "nod3sensor-aligned.apk"
    if run([str(bt / "zipalign"), "-f", "4",
            str(unsigned), str(aligned)]):
        return 1
    keystore = build / "debug.keystore"
    env = {**os.environ, "JAVA_HOME": str(jdk),
           "PATH": f"{jdk / 'bin'}:{os.environ.get('PATH', '')}"}
    if not keystore.exists():
        if run([str(keytool), "-genkeypair", "-keystore",
                str(keystore), "-storepass", "android",
                "-keypass", "android", "-alias", "androiddebugkey",
                "-keyalg", "RSA", "-keysize", "2048",
                "-validity", "10000", "-dname",
                "CN=Android Debug,O=Android,C=US"], env=env):
            return 1
    out = Path(args.get("out") or build / "nod3sensor-debug.apk")
    if run([str(bt / "apksigner"), "sign", "--ks", str(keystore),
            "--ks-pass", "pass:android", "--key-pass", "pass:android",
            "--out", str(out), str(aligned)], env=env):
        return 1
    if run([str(bt / "apksigner"), "verify", "--verbose",
            str(out)], env=env):
        return 1
    print(f"mobile: built {out} ({out.stat().st_size} bytes, "
          f"libmain.so {lib.stat().st_size} bytes, debug-signed)")
    return 0


def main() -> int:
    if len(sys.argv) < 2 or sys.argv[1] not in ("build-exe",
                                                "build-apk"):
        print(__doc__)
        return 2
    args: dict = {}
    rest = sys.argv[2:]
    i = 0
    while i < len(rest):
        if rest[i] in ("--ndk", "--sdk", "--jdk", "--out"):
            args[rest[i][2:]] = rest[i + 1]
            i += 2
        else:
            print(f"mobile: unknown arg {rest[i]}", file=sys.stderr)
            return 2
    return build_exe(args) if sys.argv[1] == "build-exe" \
        else build_apk(args)


if __name__ == "__main__":
    sys.exit(main())
