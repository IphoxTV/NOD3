#!/usr/bin/env python3
"""Mobile build tool (SUPERARE2 blocco 5 + Blocco D + E,
docs/mobile.md).

Builds examples/mobile/sensor_app.n3 (one real NOD3 program) for
Android with a toolchain that lives OUTSIDE the repo:

  python3 tools/nod3_mobile.py build-exe [--ndk DIR] [--out PATH]
      Static aarch64-linux-android executable (bionic). Runs under
      qemu-aarch64 user mode and on device via adb shell.
  python3 tools/nod3_mobile.py build-apk [--ndk DIR] [--sdk DIR]
      [--jdk DIR] [--bundletool JAR] [--out PATH]
      Debug NativeActivity APK only (legacy entry point).
  python3 tools/nod3_mobile.py build-all [--ndk DIR] [--sdk DIR]
      [--jdk DIR] [--bundletool JAR] [--out-dir DIR]
      Complete packaging, four artifacts in build_general/android/:
        nod3sensor-debug.apk             debug-signed, debuggable
        nod3sensor-debug.aab             debug-signed, debuggable
        nod3sensor-release-unsigned.apk  unsigned, not debuggable
        nod3sensor-release-unsigned.aab  unsigned, not debuggable
      Every artifact carries libmain.so for arm64-v8a,
      armeabi-v7a and x86_64 (emulator), generated NOD3 C
      (-Dmain=nod3_app_main) + examples/mobile/native_glue.c
      (Blocco E: OpenSL ES audio, accelerometer, AConfiguration,
      AAssetManager, external-storage export; AAudio probed via
      dlopen, never linked, so minSdk 24 still loads), compiled
      resources (icon/strings), the bundled asset
      assets/nod3sensor.txt, minSdk 24 / targetSdk 35, native
      libs with 16 KB ELF segment alignment. APKs: aapt2 link
      + zipalign. AABs: aapt2
      --proto-format module + bundletool build-bundle, checked
      with bundletool validate. Release artifacts are UNSIGNED
      on purpose: no publication key exists in this repo and no
      store upload is performed; signing them is the owner's
      step with their own keystore. The tool verifies that the
      release APK really does not verify and the release AAB
      carries no signature entries.
  python3 tools/nod3_mobile.py store-check [--sdk DIR] [--jdk DIR]
      Read-only store-preparability audit of the built artifacts
      + listing drafts (docs/android-store.md): prints PASS/FAIL
      per machine-checkable item and the owner-only steps that
      remain (account, upload key, signing, upload). It never
      signs with a release key and never uploads anything.
  python3 tools/nod3_mobile.py screenshot [--out PATH]
      Renders the store screenshot (1080x1920 PNG) from the same
      glue draw code host-tested in the integration gate, using
      the deterministic sample frame; no device needed, and the
      image is declared as a render, not a device capture.

Toolchain discovery: --ndk/$ANDROID_NDK_HOME, --sdk/$ANDROID_SDK_ROOT
(build-tools + platforms/android-34), --jdk/$JAVA_HOME (keytool,
apksigner and bundletool runtime), --bundletool/
$NOD3_BUNDLETOOL_JAR or $NOD3_TOOLCHAIN_HOME/bundletool/
bundletool-all-*.jar (default ~/.local/share/nod3/toolchain) when present. Nothing is installed by this
tool; when a piece is missing it prints the exact download/unlock
command (all outside the repo) and exits 2.
"""
from __future__ import annotations

import hashlib
import os
import struct
import zlib
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "examples" / "mobile" / "sensor_app.n3"
GLUE = ROOT / "examples" / "mobile" / "native_glue.c"
MANIFEST = ROOT / "examples" / "mobile" / "AndroidManifest.xml"
RES = ROOT / "examples" / "mobile" / "res"
ASSETS = ROOT / "examples" / "mobile" / "assets"
STORE = ROOT / "examples" / "mobile" / "store"
API = 24
TARGET_API = 35  # Blocco E store level; compileSdk (android.jar) stays 34, see docs/android-store.md
ABIS = {
    "arm64-v8a": "aarch64-linux-android",
    "armeabi-v7a": "armv7a-linux-androideabi",
    "x86_64": "x86_64-linux-android",
}
VARIANTS = ("debug", "release")


def run(cmd: list[str], env: dict | None = None,
        quiet: bool = False) -> int:
    if not quiet:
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


def ndk_bin(ndk: Path) -> Path:
    return (ndk / "toolchains" / "llvm" / "prebuilt" /
            "linux-x86_64" / "bin")


def find_ndk(args: dict) -> Path | None:
    cand = args.get("ndk") or os.environ.get("ANDROID_NDK_HOME")
    if cand and (ndk_bin(Path(cand)) / "clang").exists():
        return Path(cand)
    print("mobile: Android NDK not found. Unlock (outside repo):\n"
          "  curl -L -o /tmp/ndk.zip https://dl.google.com/android/"
          "repository/android-ndk-r27c-linux.zip\n"
          "  unzip /tmp/ndk.zip -d ~/.local/share/nod3/toolchain/\n"
          "  export ANDROID_NDK_HOME=~/.local/share/nod3/toolchain/"
          "android-ndk-r27c", file=sys.stderr)
    return None


def find_sdk(args: dict) -> tuple[Path, Path] | None:
    """Returns (build_tools_dir, android_jar)."""
    sdk = Path(args.get("sdk") or
               os.environ.get("ANDROID_SDK_ROOT") or "")
    build_tools = sorted((sdk / "build-tools").glob("*")) \
        if (sdk / "build-tools").exists() else []
    android_jar = sdk / "platforms" / "android-34" / "android.jar"
    if not build_tools or not android_jar.exists():
        print("mobile: Android SDK build-tools/platform not found. "
              "Unlock (outside repo, needs a JDK):\n"
              "  sdkmanager --sdk_root=~/.local/share/nod3/toolchain/sdk "
              "'build-tools;34.0.0' 'platforms;android-34'\n"
              "  export ANDROID_SDK_ROOT=~/.local/share/nod3/toolchain/sdk",
              file=sys.stderr)
        return None
    return build_tools[-1], android_jar


def find_jdk(args: dict) -> Path | None:
    jdk = Path(args.get("jdk") or os.environ.get("JAVA_HOME") or "")
    if not (jdk / "bin" / "keytool").exists():
        print("mobile: JDK/keytool not found (set JAVA_HOME).",
              file=sys.stderr)
        return None
    return jdk


def find_bundletool(args: dict) -> Path | None:
    cand = args.get("bundletool") or \
        os.environ.get("NOD3_BUNDLETOOL_JAR")
    if cand and Path(cand).exists():
        return Path(cand)
    toolchain = Path(os.environ.get(
        "NOD3_TOOLCHAIN_HOME",
        str(Path.home() / ".local/share/nod3/toolchain")))
    default = sorted((toolchain / "bundletool")
                     .glob("bundletool-all-*.jar"))
    if default:
        return default[-1]
    print("mobile: bundletool jar not found (needed for AAB). "
          "Unlock (outside repo, ~32 MB):\n"
          "  mkdir -p ~/.local/share/nod3/toolchain/bundletool\n"
          "  curl -L -o ~/.local/share/nod3/toolchain/bundletool/"
          "bundletool-all-1.17.2.jar https://github.com/google/"
          "bundletool/releases/download/1.17.2/"
          "bundletool-all-1.17.2.jar", file=sys.stderr)
    return None


def java_env(jdk: Path) -> dict:
    return {**os.environ, "JAVA_HOME": str(jdk),
            "PATH": f"{jdk / 'bin'}:{os.environ.get('PATH', '')}"}


def debug_keystore(build: Path, jdk: Path) -> Path | None:
    keystore = build / "debug.keystore"
    if not keystore.exists():
        if run([str(jdk / "bin" / "keytool"), "-genkeypair",
                "-keystore", str(keystore), "-storepass", "android",
                "-keypass", "android", "-alias", "androiddebugkey",
                "-keyalg", "RSA", "-keysize", "2048",
                "-validity", "10000", "-dname",
                "CN=Android Debug,O=Android,C=US"],
               env=java_env(jdk)):
            return None
    return keystore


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
    cmd = [str(ndk_bin(ndk) / "clang"),
           f"--target=aarch64-linux-android{exe_api}",
           "-O2", "-std=c11", "-Wall", "-Wextra",
           f"-I{ROOT / 'include'}", str(src),
           "-static", "-o", str(out), "-lm"]
    rc = run(cmd)
    if rc == 0:
        rc = run([str(ndk_bin(ndk) / "llvm-strip"), str(out)])
    if rc == 0:
        print(f"mobile: built {out} ({out.stat().st_size} bytes, "
              f"aarch64-linux-android{exe_api} static, stripped)")
    return rc


def variant_manifest(out_dir: Path, variant: str) -> Path:
    text = MANIFEST.read_text()
    if variant == "debug":
        text = text.replace('android:debuggable="false"',
                            'android:debuggable="true"')
    path = out_dir / f"AndroidManifest-{variant}.xml"
    path.write_text(text)
    return path


def compile_libs(ndk: Path, src: Path, out_dir: Path,
                 variant: str) -> dict[str, Path] | None:
    """libmain.so per ABI for one variant."""
    libs: dict[str, Path] = {}
    for abi, triple in ABIS.items():
        lib = out_dir / f"lib-{variant}" / abi / "libmain.so"
        lib.parent.mkdir(parents=True, exist_ok=True)
        opt = ["-O0", "-g"] if variant == "debug" else \
            ["-O2", "-DNDEBUG"]
        cmd = [str(ndk_bin(ndk) / "clang"),
               f"--target={triple}{API}",
               *opt, "-std=c11", "-Wall", "-Wextra", "-fPIC",
               "-shared", "-Dmain=nod3_app_main",
               # 16 KB page-size devices (Android 15+)
               "-Wl,-z,max-page-size=16384",
               f"-I{ROOT / 'include'}", str(src), str(GLUE),
               "-o", str(lib), "-landroid", "-llog", "-lOpenSLES",
               "-ldl", "-lm"]
        if run(cmd):
            return None
        if variant == "release":
            if run([str(ndk_bin(ndk) / "llvm-strip"), str(lib)]):
                return None
        libs[abi] = lib
        print(f"mobile: {variant} {abi} libmain.so "
              f"{lib.stat().st_size} bytes")
    return libs


def compile_resources(bt: Path, out_dir: Path) -> list[Path] | None:
    flat_dir = out_dir / "res-flat"
    if flat_dir.exists():
        shutil.rmtree(flat_dir)
    flat_dir.mkdir(parents=True)
    if run([str(bt / "aapt2"), "compile", "--dir", str(RES),
            "-o", str(flat_dir)]):
        return None
    return sorted(flat_dir.glob("*.flat"))


def aapt2_link(bt: Path, android_jar: Path, manifest: Path,
               flats: list[Path], out: Path,
               proto: bool = False) -> int:
    cmd = [str(bt / "aapt2"), "link", "-o", str(out),
           "-I", str(android_jar), "--manifest", str(manifest),
           "--min-sdk-version", str(API),
           "--target-sdk-version", str(TARGET_API)]
    if proto:
        cmd.append("--proto-format")
    cmd += [str(f) for f in flats]
    return run(cmd)


def build_apk_variant(bt: Path, android_jar: Path, jdk: Path,
                      keystore: Path, manifest: Path,
                      flats: list[Path], libs: dict[str, Path],
                      out_dir: Path, variant: str) -> Path | None:
    unsigned = out_dir / f"nod3sensor-{variant}-unsigned.apk"
    if aapt2_link(bt, android_jar, manifest, flats, unsigned):
        return None
    with zipfile.ZipFile(unsigned, "a",
                         zipfile.ZIP_DEFLATED) as apk:
        for abi, lib in libs.items():
            apk.write(lib, f"lib/{abi}/libmain.so")
        for asset in sorted(ASSETS.iterdir()):
            if asset.is_file():
                apk.write(asset, f"assets/{asset.name}")
    aligned = out_dir / f"nod3sensor-{variant}-aligned.apk"
    # build-tools 34 zipalign has no -P (16 KB zip alignment);
    # the .so ELF LOAD segments are 16 KB aligned at link time
    # (-Wl,-z,max-page-size=16384) and libs are extracted on
    # install (extractNativeLibs default), so 4-byte zipalign
    # is the correct remaining step here.
    if run([str(bt / "zipalign"), "-f", "4",
            str(unsigned), str(aligned)]):
        return None
    env = java_env(jdk)
    if variant == "release":
        out = out_dir / "nod3sensor-release-unsigned.apk"
        shutil.copyfile(aligned, out)
        # Proof it is really unsigned: apksigner must refuse it.
        rc = run([str(bt / "apksigner"), "verify", str(out)],
                 env=env, quiet=True)
        if rc == 0:
            print("mobile: release APK unexpectedly verifies as "
                  "signed", file=sys.stderr)
            return None
        print("mobile: release APK unsigned (apksigner verify "
              "refuses it, as expected)")
        return out
    out = out_dir / "nod3sensor-debug.apk"
    if run([str(bt / "apksigner"), "sign", "--ks", str(keystore),
            "--ks-pass", "pass:android", "--key-pass",
            "pass:android", "--out", str(out), str(aligned)],
           env=env):
        return None
    if run([str(bt / "apksigner"), "verify", "--verbose", str(out)],
           env=env):
        return None
    return out


def build_aab_variant(bt: Path, android_jar: Path, jdk: Path,
                      keystore: Path, bundletool: Path,
                      manifest: Path, flats: list[Path],
                      libs: dict[str, Path], out_dir: Path,
                      variant: str) -> Path | None:
    # Proto-format link, then rearrange into a bundletool module:
    # manifest/AndroidManifest.xml + resources.pb + res/... +
    # lib/<abi>/libmain.so (no dex: hasCode=false).
    proto_apk = out_dir / f"nod3sensor-{variant}-proto.apk"
    if aapt2_link(bt, android_jar, manifest, flats, proto_apk,
                  proto=True):
        return None
    module = out_dir / f"base-{variant}.zip"
    with zipfile.ZipFile(proto_apk) as zin, \
            zipfile.ZipFile(module, "w",
                            zipfile.ZIP_DEFLATED) as zout:
        for name in zin.namelist():
            if name == "AndroidManifest.xml":
                zout.writestr("manifest/AndroidManifest.xml",
                              zin.read(name))
            elif name == "resources.pb" or \
                    name.startswith("res/"):
                zout.writestr(name, zin.read(name))
            else:
                print(f"mobile: unexpected proto entry {name}",
                      file=sys.stderr)
                return None
        for abi, lib in libs.items():
            zout.write(lib, f"lib/{abi}/libmain.so")
        for asset in sorted(ASSETS.iterdir()):
            if asset.is_file():
                zout.write(asset, f"assets/{asset.name}")
    out = out_dir / (f"nod3sensor-{variant}.aab" if variant == "debug"
                     else "nod3sensor-release-unsigned.aab")
    if out.exists():
        out.unlink()
    # bundletool build-bundle does not sign; AAB signing is JAR
    # signing, applied with jarsigner for the debug variant only.
    if run([str(jdk / "bin" / "java"), "-jar", str(bundletool),
            "build-bundle", f"--modules={module}",
            f"--output={out}"], env=java_env(jdk)):
        return None
    if variant == "debug":
        if run([str(jdk / "bin" / "jarsigner"),
                "-keystore", str(keystore),
                "-storepass", "android", "-keypass", "android",
                str(out), "androiddebugkey"], env=java_env(jdk)):
            return None
    if run([str(jdk / "bin" / "java"), "-jar", str(bundletool),
            "validate", f"--bundle={out}"], env=java_env(jdk)):
        return None
    with zipfile.ZipFile(out) as aab:
        signed = any(n.startswith("META-INF/") and
                     n.endswith((".RSA", ".DSA", ".EC", ".SF"))
                     for n in aab.namelist())
    if variant == "debug" and not signed:
        print("mobile: debug AAB carries no signature",
              file=sys.stderr)
        return None
    if variant == "release" and signed:
        print("mobile: release AAB unexpectedly signed",
              file=sys.stderr)
        return None
    print(f"mobile: {variant} AAB bundletool validate PASS "
          f"({'debug-signed' if signed else 'unsigned'})")
    return out


def report(path: Path) -> None:
    data = path.read_bytes()
    print(f"mobile: artifact {path} {len(data)} bytes "
          f"sha256 {hashlib.sha256(data).hexdigest()[:16]}...")


def build_all(args: dict, apk_only: bool = False) -> int:
    ndk = find_ndk(args)
    sdk = find_sdk(args)
    jdk = find_jdk(args)
    bundletool = None if apk_only else find_bundletool(args)
    if ndk is None or sdk is None or jdk is None or \
            (not apk_only and bundletool is None):
        return 2
    bt, android_jar = sdk
    src = generated_c()
    if src is None:
        return 1
    build = ROOT / "build_general"
    out_dir = Path(args.get("out_dir") or build / "android")
    out_dir.mkdir(parents=True, exist_ok=True)
    keystore = debug_keystore(build, jdk)
    if keystore is None:
        return 1
    flats = compile_resources(bt, out_dir)
    if flats is None:
        return 1
    artifacts: list[Path] = []
    variants = ("debug",) if apk_only else VARIANTS
    for variant in variants:
        libs = compile_libs(ndk, src, out_dir, variant)
        if libs is None:
            return 1
        manifest = variant_manifest(out_dir, variant)
        apk = build_apk_variant(bt, android_jar, jdk, keystore,
                                manifest, flats, libs, out_dir,
                                variant)
        if apk is None:
            return 1
        artifacts.append(apk)
        if run([str(bt / "aapt2"), "dump", "badging", str(apk)]):
            return 1
        if not apk_only:
            aab = build_aab_variant(bt, android_jar, jdk, keystore,
                                    bundletool, manifest, flats,
                                    libs, out_dir, variant)
            if aab is None:
                return 1
            artifacts.append(aab)
    # Legacy location for the blocco 5 integration test.
    shutil.copyfile(out_dir / "nod3sensor-debug.apk",
                    build / "nod3sensor-debug.apk")
    if args.get("out") and apk_only:
        shutil.copyfile(out_dir / "nod3sensor-debug.apk",
                        Path(args["out"]))
    for artifact in artifacts:
        report(artifact)
    return 0


def store_check(args: dict) -> int:
    """Machine-checkable store preparability; owner steps listed,
    never performed. Exit 1 on any FAIL."""
    sdk = find_sdk(args)
    if sdk is None:
        return 2
    bt, _android_jar = sdk
    out_dir = Path(args.get("out_dir") or
                   ROOT / "build_general" / "android")
    failures = []

    def check(name: str, ok: bool, detail: str = "") -> None:
        print(f"store-check {'PASS' if ok else 'FAIL'} {name}"
              + (f" ({detail})" if detail else ""))
        if not ok:
            failures.append(name)

    release_aab = out_dir / "nod3sensor-release-unsigned.aab"
    release_apk = out_dir / "nod3sensor-release-unsigned.apk"
    check("release AAB exists (run build-all first)",
          release_aab.exists(), str(release_aab))
    check("release APK exists", release_apk.exists())
    if release_aab.exists():
        with zipfile.ZipFile(release_aab) as z:
            names = z.namelist()
        check("AAB 64-bit native code (arm64-v8a)",
              "base/lib/arm64-v8a/libmain.so" in names)
        check("AAB bundled asset",
              "base/assets/nod3sensor.txt" in names)
        signed = any(n.startswith("META-INF/") and
                     n.endswith((".RSA", ".DSA", ".EC", ".SF"))
                     for n in names)
        check("release AAB unsigned (owner signs, not this tool)",
              not signed)
    if release_apk.exists():
        r = subprocess.run([str(bt / "aapt2"), "dump", "badging",
                            str(release_apk)],
                           capture_output=True, text=True)
        badging = r.stdout
        check("targetSdkVersion 35",
              "targetSdkVersion:'35'" in badging)
        check("minSdkVersion 24", "sdkVersion:'24'" in badging)
        check("release not debuggable",
              "application-debuggable" not in badging)
        check("only INTERNET + ACCESS_NETWORK_STATE permissions",
              badging.count("uses-permission:") == 2 and
              "android.permission.INTERNET" in badging)
        check("launcher icon present",
              "application-icon" in badging)
    for listing in ("listing-it.md", "listing-en.md"):
        path = STORE / listing
        check(f"store listing draft {listing}", path.exists())
    shot = STORE / "screenshot-1080x1920.png"
    if not shot.exists():
        # Deterministic render, not source: regenerate on a
        # fresh clone that does not carry the binary.
        print("store-check: screenshot missing, regenerating "
              "with the declared render command")
        screenshot({})
    check("store screenshot 1080x1920 PNG (render, declared)",
          shot.exists() and
          shot.read_bytes()[:8] == b"\x89PNG\r\n\x1a\n")
    check("privacy policy draft present (owner hosts it)",
          (STORE / "privacy-policy-draft.md").exists())
    print("store-check owner-only steps (NOT done here): Play "
          "Console account + identity verification, upload-key "
          "keystore generation/backup, signing the release AAB, "
          "hosting the privacy policy, data-safety/content-rating "
          "forms, closed testing, upload. Exact steps: "
          "docs/android-store.md")
    if failures:
        print(f"store-check: {len(failures)} FAIL")
        return 1
    print("store-check: all machine-checkable items PASS")
    return 0


def screenshot(args: dict) -> int:
    """1080x1920 PNG from the host glue draw code (sample frame)."""
    build = ROOT / "build_general"
    build.mkdir(exist_ok=True)
    host = build / "blocco_e_glue_host"
    if run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-DNOD3_GLUE_HOST_TEST", str(GLUE), "-o", str(host)]):
        return 1
    ppm = build / "store_screenshot.ppm"
    if run([str(host), str(ppm)]):
        return 1
    data = ppm.read_bytes()
    header, _, pixels = data.partition(b"255\n")
    dims = header.split()
    width, height = int(dims[1]), int(dims[2])
    assert len(pixels) == width * height * 3, len(pixels)
    raw = b"".join(b"\x00" + pixels[y * width * 3:
                                    (y + 1) * width * 3]
                   for y in range(height))

    def chunk(kind: bytes, body: bytes) -> bytes:
        return (struct.pack(">I", len(body)) + kind + body +
                struct.pack(">I", zlib.crc32(kind + body)))

    png = (b"\x89PNG\r\n\x1a\n" +
           chunk(b"IHDR", struct.pack(">IIBBBBB", width, height,
                                      8, 2, 0, 0, 0)) +
           chunk(b"IDAT", zlib.compress(raw, 9)) +
           chunk(b"IEND", b""))
    out = Path(args.get("out") or
               STORE / "screenshot-1080x1920.png")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(png)
    print(f"mobile: screenshot {out} {width}x{height} "
          f"{len(png)} bytes (host render of the sample frame, "
          f"not a device capture)")
    return 0


def main() -> int:
    if len(sys.argv) < 2 or sys.argv[1] not in (
            "build-exe", "build-apk", "build-all", "store-check",
            "screenshot"):
        print(__doc__)
        return 2
    args: dict = {}
    rest = sys.argv[2:]
    i = 0
    while i < len(rest):
        if rest[i] in ("--ndk", "--sdk", "--jdk", "--out",
                       "--out-dir", "--bundletool"):
            args[rest[i][2:].replace("-", "_")] = rest[i + 1]
            i += 2
        else:
            print(f"mobile: unknown arg {rest[i]}", file=sys.stderr)
            return 2
    if sys.argv[1] == "build-exe":
        return build_exe(args)
    if sys.argv[1] == "store-check":
        return store_check(args)
    if sys.argv[1] == "screenshot":
        return screenshot(args)
    return build_all(args, apk_only=sys.argv[1] == "build-apk")


if __name__ == "__main__":
    sys.exit(main())
