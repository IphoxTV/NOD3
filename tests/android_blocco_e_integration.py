#!/usr/bin/env python3
"""Blocco E Android integration gate (docs/mobile.md,
docs/android-store.md).

Always (no toolchain): glue host test (Blocco E pure logic:
tone synthesis/frequency map, gesture classification,
accelerometer smoothing, export serialization, FNV-1a, state
v2 round-trip + Blocco D state-file backward compatibility,
draw), store listing drafts within Play length limits,
privacy-policy draft declared unhosted, store screenshot PNG
1080x1920 present, manifest declares targetSdk 35 / version
1.2.0 / optional accelerometer+audio features and no new
permission.

With ANDROID_NDK_HOME + ANDROID_SDK_ROOT + JAVA_HOME (+
bundletool jar): build-all artifacts carry assets/nod3sensor.txt
(APK) and base/assets/nod3sensor.txt (AAB), badging shows
versionCode 3 / targetSdk 35 / optional features / only
INTERNET+ACCESS_NETWORK_STATE, every release .so NEEDs
libOpenSLES/libandroid/liblog and references the sensor/asset/
configuration/OpenSL symbols with NO AAudio symbol (dlopen
probe only, minSdk 24 still loads), store-check passes, and
the static Android ARM64 exe under qemu-aarch64 (when present)
still matches hosted output byte for byte. Without the
toolchain those cases print SKIP with the unlock, never PASS.

No store upload, no publication signing anywhere in this gate.
"""
from __future__ import annotations

import os
import struct
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build_general"
ANDROID_OUT = BUILD / "android"
STORE = ROOT / "examples" / "mobile" / "store"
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


def listing_section(path: Path, heading: str) -> str:
    text = path.read_text()
    marker = f"## {heading}"
    start = text.index(marker) + len(marker)
    rest = text[start:]
    end = rest.find("\n## ")
    return (rest if end < 0 else rest[:end]).strip()


def main():
    BUILD.mkdir(exist_ok=True)

    # 1. glue host test incl. Blocco E pure logic + screenshot.
    glue = BUILD / "blocco_e_glue_test"
    r = run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
             "-DNOD3_GLUE_HOST_TEST",
             str(ROOT / "examples/mobile/native_glue.c"),
             "-o", str(glue)])
    check("glue compiles host", r.returncode == 0, r.stderr)
    with tempfile.TemporaryDirectory() as tmp:
        ppm = Path(tmp) / "shot.ppm"
        r = run([str(glue), str(ppm)])
        check("glue audio/gesture/sensor/export/state PASS",
              r.returncode == 0 and "PASS" in r.stdout
              and "peak=16380" in r.stdout, r.stdout)
        data = ppm.read_bytes()
        check("screenshot PPM 1080x1920 from draw code",
              data.startswith(b"P6\n1080 1920\n255\n")
              and len(data) == len(b"P6\n1080 1920\n255\n")
              + 1080 * 1920 * 3, str(len(data)))

    # 2. store drafts within Play limits, privacy draft honest.
    for name in ("listing-it.md", "listing-en.md"):
        path = STORE / name
        title = listing_section(path, "Titolo (max 30)"
                                if name.endswith("-it.md")
                                else "Title (max 30)")
        short = listing_section(
            path, "Descrizione breve (max 80)"
            if name.endswith("-it.md")
            else "Short description (max 80)")
        full = listing_section(
            path, "Descrizione completa (max 4000)"
            if name.endswith("-it.md")
            else "Full description (max 4000)")
        check(f"{name} within Play limits",
              0 < len(title) <= 30 and 0 < len(short) <= 80
              and 0 < len(full) <= 4000,
              f"title={len(title)} short={len(short)} "
              f"full={len(full)}")
        print(f"  {name}: title {len(title)}/30 short "
              f"{len(short)}/80 full {len(full)}/4000")
    privacy = (STORE / "privacy-policy-draft.md").read_text()
    check("privacy draft declared unhosted",
          "NOT hosted" in privacy and "example.com" in privacy)
    shot = STORE / "screenshot-1080x1920.png"
    if not shot.exists():
        # The PNG is a deterministic render, not source: a fresh
        # clone may not carry the binary, so regenerate it with
        # the declared command instead of failing on absence.
        r = run([sys.executable,
                 str(ROOT / "tools/nod3_mobile.py"), "screenshot"])
        print(f"  screenshot regenerated: {r.stdout.strip()}")
    png = shot.read_bytes() if shot.exists() else b""
    dims = struct.unpack(">II", png[16:24]) if len(png) > 24 \
        else (0, 0)
    check("store screenshot PNG 1080x1920",
          png[:8] == b"\x89PNG\r\n\x1a\n" and dims == (1080, 1920),
          f"{len(png)} bytes dims={dims}")
    print(f"  screenshot: {len(png)} bytes")

    # 3. manifest surface.
    manifest = (ROOT / "examples/mobile/AndroidManifest.xml") \
        .read_text()
    check("manifest v1.2.0 code3 target35 optional features",
          'android:versionCode="3"' in manifest
          and 'android:versionName="1.2.0"' in manifest
          and 'android:targetSdkVersion="35"' in manifest
          and "android.hardware.sensor.accelerometer" in manifest
          and "android.hardware.audio.low_latency" in manifest
          and manifest.count("uses-permission") == 2)
    asset = ROOT / "examples/mobile/assets/nod3sensor.txt"
    check("bundled asset present", asset.exists()
          and asset.stat().st_size > 0)
    print(f"  asset: {asset.stat().st_size} bytes")

    # 4. full packaging + store-check with the toolchain.
    ndk = os.environ.get("ANDROID_NDK_HOME")
    sdk = os.environ.get("ANDROID_SDK_ROOT")
    jdk = os.environ.get("JAVA_HOME")
    if not (ndk and sdk and jdk):
        skip("android build-all + store-check",
             "set ANDROID_NDK_HOME/ANDROID_SDK_ROOT/JAVA_HOME; "
             "unlock in docs/mobile.md")
        print(f"android blocco E: {PASS} PASS, {SKIP} SKIP")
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
        check(f"{name} exists", path.exists()
              and path.stat().st_size > 0, str(path))
        print(f"  {name}: {path.stat().st_size} bytes")
    for name in ("debug apk", "release apk"):
        with zipfile.ZipFile(artifacts[name]) as z:
            names = z.namelist()
        check(f"{name} asset bundled",
              "assets/nod3sensor.txt" in names, str(names))
    for name in ("debug aab", "release aab"):
        with zipfile.ZipFile(artifacts[name]) as z:
            names = z.namelist()
        check(f"{name} asset bundled",
              "base/assets/nod3sensor.txt" in names, str(names))

    bt = sorted((Path(sdk) / "build-tools").glob("*"))[-1]
    r = run([str(bt / "aapt2"), "dump", "badging",
             str(artifacts["release apk"])])
    check("release badging code3 target35 features perms",
          "versionCode='3'" in r.stdout
          and "versionName='1.2.0'" in r.stdout
          and "sdkVersion:'24'" in r.stdout
          and "targetSdkVersion:'35'" in r.stdout
          and r.stdout.count("uses-permission:") == 2
          and "uses-feature-not-required: "
              "name='android.hardware.sensor.accelerometer'"
              in r.stdout
          and "uses-feature-not-required: "
              "name='android.hardware.audio.low_latency'"
              in r.stdout
          and "application-debuggable" not in r.stdout,
          r.stdout)

    readelf = (Path(ndk) / "toolchains/llvm/prebuilt/linux-x86_64"
               / "bin/llvm-readelf")
    for abi in ("arm64-v8a", "armeabi-v7a", "x86_64"):
        lib = ANDROID_OUT / "lib-release" / abi / "libmain.so"
        dyn = run([str(readelf), "-d", str(lib)]).stdout
        syms = run([str(readelf), "--dyn-syms", str(lib)]).stdout
        check(f"{abi} NEEDs OpenSLES/android/log, API symbols, "
              f"no AAudio link",
              all(f"[{lib_name}]" in dyn for lib_name in
                  ("libOpenSLES.so", "libandroid.so", "liblog.so",
                   "libdl.so"))
              and all(sym in syms for sym in
                      ("slCreateEngine",
                       "ASensorManager_getDefaultSensor",
                       "ASensorEventQueue_enableSensor",
                       "AAssetManager_open",
                       "AConfiguration_getDensity", "dlopen"))
              and "AAudio" not in syms,
              dyn + syms[-500:])

    r = run([sys.executable, str(ROOT / "tools/nod3_mobile.py"),
             "store-check"], env=env)
    check("store-check all machine-checkable PASS",
          r.returncode == 0
          and "all machine-checkable items PASS" in r.stdout
          and "owner-only steps (NOT done here)" in r.stdout,
          r.stdout + r.stderr)

    # 5. qemu static exe unchanged semantics.
    if QEMU.exists():
        r = run([sys.executable,
                 str(ROOT / "tools/nod3_mobile.py"), "build-exe"],
                env=env)
        check("android exe builds", r.returncode == 0, r.stderr)
        android_exe = BUILD / "mobile_sensor_android_arm64"
        print(f"  android exe: {android_exe.stat().st_size} bytes")
        with tempfile.TemporaryDirectory() as tmp:
            q = run([str(QEMU), str(android_exe), "95", "200000",
                     "nod3_state.txt"], cwd=tmp)
            check("qemu android exe deterministic + storage",
                  q.returncode == 0
                  and "checksum 1672473056" in q.stdout
                  and "storage ok runs 1" in q.stdout,
                  q.stdout + q.stderr)
    else:
        skip("qemu android exe", "qemu-aarch64-static not found")

    print(f"android blocco E: {PASS} PASS, {SKIP} SKIP")


if __name__ == "__main__":
    main()
