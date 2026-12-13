# Mobile (M14 Blocco C): honest boundary, measured

Status: **complete Android app packaging proven, store-
preparable** — debug APK/AAB (debug-signed) + release APK/AAB
(unsigned), multi-ABI, native input/lifecycle/storage/network
base (Blocco D) plus audio/sensors/platform API and store
preparation (Blocco E, bottom of this file; SUPERARE2 blocco 5
evidence below). On-device/emulator run still unverified (no
/dev/kvm here), iOS not covered, no store upload or
publication signing (excluded by the owner;
docs/android-store.md). The blocco 8
ARM64/qemu evidence follows. This document is
the evidence for exactly where the boundary is, what already
works, and what would unlock the rest. Nothing here was
installed to make the numbers look better.

## What was verified locally (Linux x86_64, 2026-12-12)

Toolchain present: `clang` 23.1.8 with AArch64/ARM backends
(`clang --print-targets` lists `aarch64`, `arm64`, `arm`, …).
Absent: `aarch64-linux-gnu-gcc`, `arm-linux-gnueabihf-gcc`,
Android NDK (`ANDROID_NDK_HOME` unset, no SDK found), Xcode/
iOS SDK (this is Linux), `qemu-aarch64`/`qemu-arm`, zig, musl
cross. No downloads were made.

1. The clang AArch64 backend works: a freestanding C11 snippet
   compiles to a real ELF object —
   `ELF 64-bit LSB relocatable, ARM aarch64` (e_machine 183),
   for both `--target=aarch64-linux-gnu` and
   `--target=aarch64-unknown-none`. Reproducible in
   `tests/m14_blocco_c_integration.py`.
2. A generated NOD3 program does **not** cross-compile here.
   General output is hosted C11: `nod3_general_runtime.h`
   includes `<stdio.h>`, `<stdlib.h>`, sockets, `dirent.h`,
   etc. Compiling `build_general/ml_demo.c` with
   `--target=aarch64-linux-android21` or
   `--target=arm64-apple-ios` fails immediately:
   `fatal error: 'bits/libc-header-start.h' file not found`
   (clang falls back to the host `/usr/include`, whose glibc
   headers do not match the target), and with `-nostdinc`:
   `fatal error: 'stdio.h' file not found`. The missing piece
   is exactly a **target sysroot** (Android NDK / iOS SDK /
   aarch64 glibc-or-musl sysroot), not a NOD3 code problem:
   the generated C is the same C11 that builds on Linux/macOS/
   Windows, and the runtime already isolates platform surface
   (POSIX vs Win32 vs WASI branches).

So: with an NDK or SDK installed, the expected path is
`nod3c --general app.n3 app.c` then the platform clang with its
sysroot — a native library/executable for the device CPU. That
sentence is a plan, not evidence: it has not been run here
because the sysroot does not exist here, and installing one was
out of scope for this block.

## The WASM bridge (already proven, M13)

The mobile-browser path does not need a sysroot per device:
General C11 → WebAssembly/WASI was run for real in M13 blocco 3
with wasi-sdk 25.0 downloaded outside the repo: parity corpus
**60 PASS / 0 FAIL / 8 SKIPPED** (declared exclusions: sockets/
processes do not exist in WASI preview 1) under Node WASI.
In Blocco C the same outside-repo wasi-sdk was reused (no new
download) and the corpus re-run on the 69-case manifest:
**60 PASS / 0 FAIL / 9 SKIPPED** (the new skip is
`std_sqlite_pack`: WASI has no dlopen, `sqlite_unavailable` by
design; the new `std_ml_pack` array case PASSes). The ML demo
also runs under Node WASI with byte-identical output to native
(525,626-byte `.wasm`). Without the SDK, `tools/nod3.py wasm`
still reports the defined error with probe evidence, never a
fake `.wasm`. A WASI program in a phone browser
still needs a JS host shim (WASI preview 1 in the browser is
not native), which is packaging work, not language work.

## What is missing for real mobile apps

- **Packaging**: no `.apk`/`.aab`/`.ipa` generation, no app
  manifest, no signing, no store submission path. Those are
  platform-toolchain artefacts (Gradle/Xcode), and generating
  them from NOD3 would be a build-system project of its own.
- **Native GUI**: the graphics pack (`docs/graphics.md`) is a
  software framebuffer with an X11 window backend on POSIX and
  declared headless fallback elsewhere. There is no
  UIKit/Android-View backend, no touch input, no lifecycle
  (pause/resume) model. A mobile GUI would be a new backend
  behind the same `try_gfx_*` surface, not a language change.
- **Platform APIs**: sensors, notifications, storage sandboxes,
  permissions — none. The typed `native fn` FFI (`docs/native.md`)
  is the intended escape hatch once a sysroot exists: declare
  the platform C function, keep the capability explicit.
- **Evidence**: no device or emulator run exists. The first
  honest milestone is: install NDK, cross-compile
  `examples/general/ml_demo.n3` (pure computation, no GUI) to
  `aarch64-linux-android`, run it under an emulator/device, and
  record output + timing. Until then mobile stays
  **not covered** in `COVERAGE.md`, with this file as the map.

## Blocco 8 update (2026-12-12): ARM64 runs

Toolchain downloaded **outside the repo**
(`~/workspace/nod3/toolchains/`, ~290 MB: Ubuntu
`gcc-aarch64-linux-gnu` 13.3 debs extracted with `dpkg-deb -x`,
no system install, plus `qemu-user-static` 8.2.2; the musl.cc
cross gcc was tried first and dies with `Bad system call` under
this VM's seccomp — recorded, not hidden). Generated C11
cross-compiles to static ARM64 ELF and runs under
`qemu-aarch64-static` (`bench/superare/blocco68_bench.py mobile`):

- `embedded_control` 100k steps: output identical to x86_64
  (pos/vel/memory), exe 1,081,352 B static, qemu wall 0.24 s.
- `ml_demo` (dense arrays + MLP): identical k-means centroids,
  exe 1,082,856 B static, qemu wall 1.50 s (emulation, not device
  timing).
- Arena profile on ARM64: static stripped exe 925,752 B,
  `gc 0`, same output.

What this unlocks: the same generated C11 is a native ARM64
binary today — the sysroot gap above is closed for Linux/ARM64.
What remains for real mobile apps is unchanged: Android NDK/iOS
SDK packaging (apk/ipa, signing, store), a UIKit/Android-View
backend behind `try_gfx_*`, touch/lifecycle, platform APIs.
Unlock command for Android specifically: install the NDK, then
`nod3c --general app.n3 app.c` + NDK clang
`--target=aarch64-linux-android21` with its sysroot; not run here
(NDK is ~1 GB and no device/emulator evidence would follow from
the download alone).

## SUPERARE2 blocco 5 update (2026-12-12): NDK, Android exe, signed APK

Toolchain downloaded **outside the repo** into
`~/workspace/nod3/toolchain/` (disk had 136 GB free; no system
install): Android NDK r27c (2.0 GB extracted), Temurin JDK 17
(319 MB), SDK build-tools 34.0.0 + platform android-34 (424 MB
total SDK). `sdkmanager` cannot traverse this VM's authenticated
proxy (Java `NoSuchElementException` in proxy tunneling), so the
SDK zips were fetched directly from dl.google.com and laid out in
the standard `build-tools/34.0.0` + `platforms/android-34` shape;
that is the only deviation from the canonical install.

One real NOD3 program, `examples/mobile/sensor_app.n3` (deterministic
simulated sensor, threshold/steps from argv, UI-data output: mean,
peak, alarms, 8 bucket bars, checksum), three hosts via
`tools/nod3_mobile.py`:

- **Android ARM64 executable**: NDK clang
  `--target=aarch64-linux-android30 -static` (bionic), stripped
  **498,072 B**, runs under `qemu-aarch64-static` with output
  **byte-identical** to x86_64 hosted (mean 53.7215049500005,
  alarms 31964, checksum 1672473056), qemu wall median 665 ms for
  200k steps, qemu startup median 33 ms (emulation, not device
  timing). API 30 is required for the static exe: at API <=26 the
  NDK crt leaves the TLS segment 8-aligned and bionic aborts with
  "executable's TLS segment is underaligned" (measured with a
  hello-world control; API 30/34 align 64 and run). The APK `.so`
  is dynamic and keeps minSdk 24.
- **Signed debug APK**: `build_general/nod3sensor-debug.apk`,
  **29,088 B**, NativeActivity (`android.app.NativeActivity`,
  `hasCode=false`, no dex/Java), `lib/arm64-v8a/libmain.so`
  43,144 B stripped = generated NOD3 C (`-Dmain=nod3_app_main`) +
  `examples/mobile/native_glue.c`. `apksigner verify`: v2 and v3
  schemes true, 1 signer (debug key). `aapt2 dump badging`:
  package `tv.iphox.nod3sensor`, sdkVersion 24, target 34,
  launchable NativeActivity, native-code arm64-v8a.
- **Glue behaviour**: on window creation and on every touch the
  glue re-runs the NOD3 program (touch x maps to threshold
  50..99), captures its output line through a pipe, parses the
  UI-data fields and draws 8 bucket bars + threshold line + alarm
  share into the `ANativeWindow` software buffer; the line is also
  logged to logcat (`nod3sensor`). Parse/draw are pure functions,
  host-tested on x86_64 (`glue host test PASS`, pixel checks);
  repeated `nod3_app_main` calls with different thresholds are
  deterministic (integration test). The Android lifecycle/input
  code is compile-checked against the NDK and packaged, but has
  **not run on a device/emulator**: this VM has no `/dev/kvm`, so
  the emulator would be pure TCG emulation of ARM64 Android.
  Unlock, exact: on a machine with KVM or a real device,
  `adb install build_general/nod3sensor-debug.apk` then launch
  "NOD3 Sensor" and touch to change the threshold; or
  `emulator -avd <arm64-avd>` with KVM enabled. Until that run
  exists, on-device behaviour is **unverified**, declared.
- Hosted reference: same program x86_64 exe 71,928 B stripped,
  200k steps median 18.3 ms, startup median 1.7 ms.

Bench: `bench/superare/blocco5_bench.py --write`
(`blocco5_results.json`). Integration:
`tests/superare2_mobile_embedded_integration.py` 24 PASS with the
toolchain declared, SKIP (with unlock) without it.

Still missing after blocco 5 (closed by Blocco D below except
iOS/store/device): iOS (no Xcode on Linux), store submission/
release signing, sensors/notifications, text rendering in the
glue (bars only), lifecycle pause/resume beyond window destroy.

## Blocco D update (2026-12-13): complete app, APK/AAB debug+release

Toolchain reused outside the repo (NDK r27c, SDK build-tools
34.0.0/platform 34, Temurin JDK 17, all from blocco 5) plus one
declared download outside the repo: bundletool 1.17.2 jar
(32,519,278 B, sha256 2d4ad908...ae) in
`~/workspace/nod3/toolchain/bundletool/` — the AAB builder/
validator; no system install, nothing added to the repo.

`python3 tools/nod3_mobile.py build-all` (with
ANDROID_NDK_HOME/ANDROID_SDK_ROOT/JAVA_HOME set) builds
`examples/mobile/sensor_app.n3` v1.1.0 (versionCode 2) into four
artifacts in `build_general/android/`, each carrying
`libmain.so` for arm64-v8a + armeabi-v7a + x86_64 (emulator),
compiled resources (vector launcher icon, app name), no dex,
minSdk 24 / targetSdk 34, ELF LOAD segments 16 KB aligned
(`-Wl,-z,max-page-size=16384`, readelf-checked per .so):

- `nod3sensor-debug.apk` 352,885 B — debuggable, debug-signed,
  apksigner verify v2+v3 true, 1 signer; aapt2 badging:
  package tv.iphox.nod3sensor, INTERNET +
  ACCESS_NETWORK_STATE, launchable NativeActivity,
  native-code arm64-v8a/armeabi-v7a/x86_64. Debug .so keep
  symbols (-O0 -g): 268,752 / 297,748 / 275,640 B.
- `nod3sensor-debug.aab` 349,124 B (signing timestamp moves it by a few bytes) — debuggable, JAR-signed
  with the debug key (jarsigner), bundletool validate PASS.
- `nod3sensor-release-unsigned.apk` 147,726 B — not debuggable,
  stripped -O2 .so (106,632 / 112,388 / 122,480 B), UNSIGNED:
  apksigner verify refuses it (checked by the tool, not just
  claimed).
- `nod3sensor-release-unsigned.aab` 147,701 B — not debuggable,
  unsigned (no META-INF signature entries, checked),
  bundletool validate PASS; the gate also converts it with
  bundletool build-apks --mode=universal (temp debug signing
  for that proof only) into an installable universal APK.
  Release signing with a real keystore and any store upload
  remain the owner's step, excluded here by instruction.

Native API base (`examples/mobile/native_glue.c`, still no
Java/Kotlin): touch down/move x -> threshold 50..99 with re-run,
double tap or Enter/DPAD-center -> one network probe, DPAD
left/right -> threshold -/+1, Back unhandled (system finishes);
full lifecycle callbacks (start/resume/pause/stop/destroy,
save-instance-state restore, window focus/resize, configuration
change, low memory) counted, logged to logcat and persisted,
pause stops re-runs/drawing; storage in the app-internal
sandbox only — the glue chdirs into internalDataPath, the NOD3
program reads/increments/atomically rewrites its run counter
(`nod3_state.txt`, declared capabilities file_read/file_write
".", network), the glue persists lifecycle/input counters
(tmp+rename); network only on the explicit gesture above: one
TCP connect + HTTP HEAD probe from the NOD3 program
(example.com:80 on device; INTERNET permission in the
manifest), never on startup. Drawing adds text labels (built-in
5x7 bitmap font): title, threshold/mean/peak, alarms, runs/
touch/net status, hint, paused banner, over the blocco 5 bars.

Evidence (`tests/android_blocco_d_integration.py`, gate of this
block): glue host test (parse incl. storage/net lines, draw
pixel counts, state round-trip), hosted app storage round-trip
(runs 1 -> 2, prev_threshold, state file content) and loopback
TCP probe (real HEAD request received by the test server,
refused port = defined `net error`), deterministic sensor line
unchanged (checksum 1672473056); with the toolchain declared,
build-all + artifact layout/badging/signature/ELF checks above
and the static Android ARM64 exe under qemu-aarch64 with
storage + loopback probe byte-identical to hosted
(static exe now 705,144 B stripped with the storage/network
surface). Without the
toolchain the Android cases SKIP with the unlock, never PASS.

Boundary, unchanged and declared: **no on-device or emulator
run** — this VM has no /dev/kvm and no emulator/system image in
the SDK, and downloading one (~GB) for pure TCG emulation of
ARM64 Android was not done; the x86_64 .so is packaged for
emulators but not executed. Unlock, exact: on a KVM machine or
real device, `adb install
build_general/android/nod3sensor-debug.apk`, launch "NOD3
Sensor", drag (threshold), double-tap (net probe), background/
foreground (pause/resume + persisted counters), kill and
relaunch (runs counter + restored threshold). iOS still not
covered (no Xcode on Linux). Sensors/notifications/camera and
runtime-permission flows beyond INTERNET are not implemented;
the network probe is plain TCP/HTTP HEAD, not HTTPS.

## Blocco E update (2026-12-13): audio/sensors/platform API, store-preparable

Same app, v1.2.0 (versionCode 3), same toolchain outside the
repo, no new downloads. `build-all` artifacts (measured):
debug APK 398,008 B + AAB 392,260 B (debug-signed, debuggable),
release unsigned APK 162,085 B + AAB 162,232 B (not debuggable,
apksigner refuses the APK, bundletool validate PASS), each
arm64-v8a/armeabi-v7a/x86_64, bundled
`assets/nod3sensor.txt` (248 B), minSdk 24 / **targetSdk 35**
(compileSdk stays 34, the platform present here), only
INTERNET + ACCESS_NETWORK_STATE, optional
touchscreen/accelerometer/low-latency-audio features. Release
`.so` stripped: 116,152 / 122,204 / 133,360 B; debug `.so` with
symbols: 301,784 / 331,592 / 308,808 B. Every `.so` NEEDs
libandroid/liblog/libOpenSLES/libdl/libm/libc and references
the OpenSL/sensor/asset/configuration symbols; **no AAudio
symbol is linked** (readelf-checked), so the library still
loads at minSdk 24.

Native API additions (`native_glue.c`, still no Java/Kotlin):

- **Audio**: long press, key A or MEDIA_PLAY_PAUSE plays one
  synthesized 0.6 s mono tone (44.1 kHz, envelope, no click)
  whose pitch maps the alarm share 440..880 Hz, through
  OpenSL ES (engine/output-mix/buffer-queue player, created
  lazily, stopped on pause, torn down on destroy). Volume keys
  adjust gain. AAudio presence is probed with
  `dlopen("libaaudio.so")` + `dlsym` (API 26+) and only
  reported on screen/logcat. The PCM synthesis, pitch map and
  gesture classifier are pure and host-tested (peak 16,380 at
  gain 0.5, first/last samples ~0).
- **Sensors**: `ASensorManager` accelerometer (no permission),
  event queue on the app looper (ident 2), 5 Hz, enabled on
  resume / disabled on pause, key S toggles; smoothed values
  drawn, absent sensor declared as `ACC -`. Sensor/audio/
  export updates redraw without re-running the NOD3 program,
  so they never increment its run counter.
- **Platform**: `AConfiguration` snapshot (density,
  orientation, locale, SDK) at create and on configuration
  change; `AAssetManager` reads the bundled asset (length +
  FNV-1a checksum drawn/logged); key E exports a text report
  to app-specific external storage (`externalDataPath`, no
  permission, tmp+rename). Input adds long-press, DPAD up/down
  (+/-5 threshold) and keys A/E/S/volume. Glue state v2 adds
  audio_plays/exports/sensor_events counters; Blocco D state
  files still parse (new fields default 0, host-tested).
- **Store preparation** (`docs/android-store.md`):
  `tools/nod3_mobile.py store-check` audits artifacts + drafts
  read-only (14 checks PASS measured) and lists the owner-only
  steps it never performs; listing drafts IT/EN within Play
  length limits, privacy-policy draft (unhosted, declared),
  and a 1080x1920 screenshot PNG (18,928 B) rendered by the
  same draw code from the deterministic sample frame
  (`tools/nod3_mobile.py screenshot`) — a render, not a device
  capture, declared as such. No upload, no publication
  signing, no upload key in the repo.

Evidence: `tests/android_blocco_e_integration.py` (host logic,
listing limits, screenshot/manifest/asset checks always; with
the toolchain declared also build-all layout/badging/DT_NEEDED/
symbol checks, store-check, qemu static exe deterministic +
storage) and the Blocco D gate re-run at versionCode 3 /
targetSdk 35.

Boundary, unchanged and declared: **still no on-device or
emulator run** — no `/dev/kvm`, no emulator/system image in
the SDK here, and none was downloaded for pure TCG emulation;
the x86_64 `.so` is packaged for emulators but not executed,
and targetSdk 35 behaviour, OpenSL ES playback, the real
accelerometer and the external-storage export are
compile/packaging/host-logic verified only. Unlock, exact, on
a KVM machine or real device:

```sh
adb install build_general/android/nod3sensor-debug.apk
# launch "NOD3 Sensor", then verify in order:
#  drag (threshold + bars), double-tap (net probe line),
#  long-press (tone, pitch follows alarm share; AUDIO PLAY),
#  tilt the device (ACC values move), key E via keyboard or
#  adb shell input keyevent 33 (export; check
#  Android/data/tv.iphox.nod3sensor/files/nod3sensor_export.txt),
#  background/foreground (pause stops tone+sensor, counters
#  persist), kill and relaunch (runs + threshold restored),
#  logcat tag "nod3sensor" for lifecycle/platform/audio lines.
```

iOS still not covered (no Xcode on Linux). Notifications,
camera, runtime-permission flows and HTTPS remain not
implemented; the network probe is plain TCP/HTTP HEAD.
