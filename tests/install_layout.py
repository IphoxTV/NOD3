#!/usr/bin/env python3
"""Installed-layout test: cmake --install, make install, build.bat
install (Windows) and the tools/nod3_release.py prebuilt bundle
must all produce the same self-contained, relocatable prefix
(INSTALL.md): bin/ launchers plus lib/nod3/{bin,std,include,
tools,spec,demo,...}.

Hermetic: copies the tree (no build_general/, no .git) to a temp
dir, builds+installs from the copy into prefixes whose paths
contain spaces, then compiles and runs a program importing
std/json + std/cli from a different cwd with a scrubbed
environment (no NOD3_HOME, minimal PATH), once through bin/nod3c
+ manual cc -I<prefix>/lib/nod3/include and once through the
bin/nod3 launcher, then again after renaming the prefix. Also
checks install idempotence (install twice), DESTDIR staging,
make uninstall, NOD3_INSTALL_EXTRAS=OFF, the per-user cache
override, CPack ZIP contents, bundle build+verify (including the
logvault smoke and SHA256SUMS), bundle determinism (two builds,
byte-identical zip) and that the CMake, Make and bundle trees
match. Prints measured sizes/times; exit 0 only if all pass.

Known limits of this test: it runs as the invoking user, so a
chmod-read-only prefix is not proof when that user is root; the
read-only path is exercised via NOD3_CACHE_HOME instead. Windows:
the Make section is skipped, the manual-cc step uses cl flags
when cl is the compiler found, and the build.bat section runs
(build.bat install into a spaced prefix, twice, then the
installed launchers) when cl is in PATH; on Linux that section
is skipped and Windows proof is left to CI (INSTALL.md).
"""
from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EXE = ".exe" if os.name == "nt" else ""
FAILURES: list[str] = []

PROGRAM = '''\
import "std/json.n3";
import "std/cli.n3";
fn main() -> int {
    let parsed = parse_json("{\\"name\\":\\"nod3\\",\\"n\\":42}");
    if (not parsed["ok"]) { print("json-parse-fail"); return 1; }
    let v = parsed["value"];
    let opts = cli_parse(args(), ["greeting"], ["loud"]);
    if (not opts["ok"]) { print("cli-parse-fail"); return 1; }
    let o = opts["value"]["options"];
    var greeting = "hello";
    if (has(o, "greeting")) { greeting = o["greeting"]; }
    let out = to_json({"greeting": greeting, "name": v["name"], "n": v["n"]});
    if (not out["ok"]) { print("json-write-fail"); return 1; }
    print(out["value"]);
    return 0;
}
'''
EXPECTED = '{"greeting":"ciao","name":"nod3","n":42}'


def check(name: str, ok: bool, detail: str = "") -> None:
    print(f"[{'PASS' if ok else 'FAIL'}] {name}" + (f" -- {detail}" if detail else ""))
    if not ok:
        FAILURES.append(name)


def run(cmd: list[str], cwd: Path, env: dict[str, str],
        timeout: int = 600) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, cwd=cwd, env=env, capture_output=True,
                          text=True, timeout=timeout)


def clean_env(home: Path, extra: dict[str, str] | None = None) -> dict[str, str]:
    """env -i equivalent: minimal PATH, temp HOME, no NOD3_HOME."""
    path = "/usr/bin:/bin" if os.name != "nt" else os.environ.get("PATH", "")
    env = {"PATH": path, "HOME": str(home)}
    if os.name == "nt":
        env.update({k: os.environ[k] for k in
                    ("SystemRoot", "TEMP", "TMP", "LOCALAPPDATA")
                    if k in os.environ})
    if extra:
        env.update(extra)
    assert "NOD3_HOME" not in env
    return env


def tree(prefix: Path) -> set[str]:
    return {str(p.relative_to(prefix)) for p in prefix.rglob("*")
            if p.is_file() and "build_general" not in p.parts
            and "__pycache__" not in p.parts}


def tree_size(prefix: Path) -> int:
    return sum(p.stat().st_size for p in prefix.rglob("*") if p.is_file())


def find_cc(env: dict[str, str]) -> str | None:
    names = ["cl", "gcc", "clang", "cc"] if os.name == "nt" \
        else ["cc", "gcc", "clang"]
    for name in names:
        found = shutil.which(name, path=env["PATH"])
        if found:
            return found
    return None


def manual_build(prefix: Path, work: Path, env: dict[str, str],
                 tag: str) -> None:
    """bin/nod3c alone (no Python, no NOD3_HOME) + manual cc."""
    nod3c = prefix / "bin" / ("nod3c.bat" if os.name == "nt" else "nod3c")
    gen = work / f"hello_{tag}.c"
    proc = run([str(nod3c), "--general", "hello.n3", str(gen)], work, env)
    check(f"{tag}: bin/nod3c forwarder --general resolves "
          "std/json+std/cli exe-relative",
          proc.returncode == 0, (proc.stderr or proc.stdout).strip()[:200])
    real = prefix / "lib" / "nod3" / "bin" / f"nod3c{EXE}"
    proc = run([str(real), "--version"], work, env)
    check(f"{tag}: lib/nod3/bin/nod3c is the real compiler",
          proc.returncode == 0 and "NOD3" in proc.stdout,
          proc.stdout.strip()[:80])
    if proc.returncode != 0:
        return
    cc = find_cc(env)
    check(f"{tag}: C compiler found for manual build", cc is not None)
    if not cc:
        return
    exe = work / f"hello_{tag}{EXE}"
    if Path(cc).name.lower() in ("cl", "cl.exe"):
        cmd = [cc, "/nologo", "/O2", "/std:c11",
               f"/I{prefix / 'lib' / 'nod3' / 'include'}",
               str(gen), f"/Fe:{exe}"]
        bare = [cc, "/nologo", "/O2", "/std:c11", str(gen),
                f"/Fe:{work / 'bare.exe'}"]
    else:
        cmd = [cc, "-O2", "-std=c11",
               f"-I{prefix / 'lib' / 'nod3' / 'include'}",
               str(gen), "-lm", "-o", str(exe)]
        bare = [cc, "-O2", "-std=c11", str(gen), "-lm",
                "-o", str(work / "bare")]
    proc = run(bare, work, env)
    check(f"{tag}: manual cc without -I lib/nod3/include fails "
          "(runtime header is a real install dependency)",
          proc.returncode != 0)
    proc = run(cmd, work, env)
    check(f"{tag}: manual cc -I lib/nod3/include builds standalone exe",
          proc.returncode == 0, (proc.stderr or proc.stdout).strip()[:200])
    if proc.returncode != 0:
        return
    proc = run([str(exe), "--greeting", "ciao"], work, env)
    check(f"{tag}: standalone exe output", proc.stdout.strip() == EXPECTED,
          proc.stdout.strip())


def launcher_checks(prefix: Path, work: Path, env: dict[str, str],
                    tag: str) -> None:
    nod3 = prefix / "bin" / ("nod3.bat" if os.name == "nt" else "nod3")
    check(f"{tag}: bin/nod3 launcher exists", nod3.is_file())
    proc = run([str(nod3), "run", "--no-cache", "hello.n3", "--",
                "--greeting", "ciao"], work, env)
    check(f"{tag}: nod3 run (installed tools/nod3.py, prebuilt nod3c)",
          proc.returncode == 0 and proc.stdout.strip() == EXPECTED,
          (proc.stdout + proc.stderr).strip()[:200])
    proc = run([str(nod3), "--version"], work, env)
    check(f"{tag}: nod3 --version", proc.returncode == 0
          and "NOD3" in proc.stdout, proc.stdout.strip()[:80])


def main() -> int:
    started = time.monotonic()
    tmp = Path(tempfile.mkdtemp(prefix="nod3-install-test-"))
    print(f"install_layout: scratch {tmp}")
    try:
        src = tmp / "src"
        shutil.copytree(
            ROOT, src,
            ignore=shutil.ignore_patterns(
                "build_general", "build", ".git", "__pycache__", "*.pyc"))
        work = tmp / "work"
        work.mkdir()
        (work / "hello.n3").write_text(PROGRAM)
        env = clean_env(tmp / "home")
        (tmp / "home").mkdir()

        # ---- CMake install ----
        cmake = shutil.which("cmake", path=env["PATH"]) or shutil.which("cmake")
        check("cmake available", cmake is not None)
        if not cmake:
            return 1
        build = tmp / "cmake-build"
        prefix = tmp / "cmake prefix (spazi)"
        t0 = time.monotonic()
        proc = run([cmake, "-S", str(src), "-B", str(build),
                    "-DCMAKE_BUILD_TYPE=Release"], tmp, env)
        check("cmake configure", proc.returncode == 0,
              (proc.stderr or proc.stdout).strip()[-200:])
        proc = run([cmake, "--build", str(build), "--config", "Release"],
                   tmp, env)
        check("cmake build nod3c", proc.returncode == 0,
              (proc.stderr or proc.stdout).strip()[-200:])
        proc = run([cmake, "--install", str(build), "--config", "Release",
                    "--prefix", str(prefix)], tmp, env)
        check("cmake --install", proc.returncode == 0,
              (proc.stderr or proc.stdout).strip()[-200:])
        print(f"cmake configure+build+install: {time.monotonic() - t0:.1f}s")
        proc = run([cmake, "--install", str(build), "--config", "Release",
                    "--prefix", str(prefix)], tmp, env)
        check("cmake --install again (idempotent, spaced prefix)",
              proc.returncode == 0,
              (proc.stderr or proc.stdout).strip()[-200:])
        files = tree(prefix)
        for rel in ("bin/nod3" + (".bat" if os.name == "nt" else ""),
                    "bin/nod3c" + (".bat" if os.name == "nt" else ""),
                    f"lib/nod3/bin/nod3c{EXE}",
                    "lib/nod3/std/json.n3", "lib/nod3/std/cli.n3",
                    "lib/nod3/std/README.md",
                    "lib/nod3/include/nod3_general_runtime.h",
                    "lib/nod3/tools/nod3.py", "lib/nod3/tools/nod3fmt.py",
                    "lib/nod3/tools/nod3_release.py",
                    "lib/nod3/spec/LLM_SPEC.md",
                    "lib/nod3/spec/LLM_SPEC_CORE.md",
                    "lib/nod3/spec/INDEX.md",
                    "README.md", "INSTALL.md", "LICENSE", "NOTICE",
                    "lib/nod3/examples/general/mod_main.n3",
                    "lib/nod3/demo/logvault/logvault.n3",
                    "lib/nod3/docs/agent.md",
                    "lib/nod3/grammar/nod3_general.gbnf"):
            check(f"cmake tree has {rel}", rel in files)
        for rel in ("src/nod3c.c", "tests/general_regression.py",
                    "lib/nod3/tools/playground/index.html",
                    "std/json.n3", "include/nod3_general_runtime.h",
                    "LLM_SPEC.md"):
            check(f"cmake tree lacks {rel} (declared exclusion / "
                  "old layout gone)", rel not in files)
        print(f"cmake prefix: {len(files)} files, "
              f"{tree_size(prefix) / 1e6:.2f} MB")

        manual_build(prefix, work, env, "cmake")
        launcher_checks(prefix, work, env, "cmake")

        # Default build output lands in cwd when installed.
        proc = run([str(prefix / "bin" / ("nod3.bat" if os.name == "nt"
                                          else "nod3")),
                    "build", "hello.n3"], work, env)
        built = work / f"hello{EXE}"
        check("installed nod3 build defaults to ./<stem>",
              proc.returncode == 0 and built.is_file(),
              (proc.stdout + proc.stderr).strip()[:200])
        if built.is_file():
            proc = run([str(built), "--greeting", "ciao"], work, env)
            check("installed nod3 build output runs",
                  proc.stdout.strip() == EXPECTED, proc.stdout.strip())

        # Per-user cache override (read-only prefix path).
        cache_env = clean_env(tmp / "home",
                              {"NOD3_CACHE_HOME": str(tmp / "user-cache")})
        proc = run([str(prefix / "bin" / ("nod3.bat" if os.name == "nt"
                                          else "nod3")),
                    "run", "hello.n3", "--", "--greeting", "ciao"],
                   work, cache_env)
        check("NOD3_CACHE_HOME cache used and created",
              proc.returncode == 0 and (tmp / "user-cache").is_dir()
              and proc.stdout.strip() == EXPECTED,
              (proc.stdout + proc.stderr).strip()[:200])

        # Symlinked launcher (Unix) still finds the prefix.
        if os.name != "nt":
            linkbin = tmp / "linkbin"
            linkbin.mkdir()
            (linkbin / "nod3").symlink_to(prefix / "bin" / "nod3")
            (linkbin / "nod3c").symlink_to(prefix / "bin" / "nod3c")
            proc = run([str(linkbin / "nod3"), "run", "--no-cache",
                        "hello.n3", "--", "--greeting", "ciao"], work, env)
            check("symlinked bin/nod3 resolves prefix",
                  proc.returncode == 0 and proc.stdout.strip() == EXPECTED,
                  (proc.stdout + proc.stderr).strip()[:200])
            proc = run([str(linkbin / "nod3c"), "--version"], work, env)
            check("symlinked bin/nod3c resolves prefix",
                  proc.returncode == 0 and "NOD3" in proc.stdout,
                  (proc.stdout + proc.stderr).strip()[:200])

        # Relocatable: rename the whole prefix, no env help.
        moved = tmp / "moved prefix (spazi)"
        prefix.rename(moved)
        manual_build(moved, work, env, "moved")
        launcher_checks(moved, work, env, "moved")

        # Minimal install: extras off.
        proc = run([cmake, "-S", str(src), "-B", str(build),
                    "-DNOD3_INSTALL_EXTRAS=OFF"], tmp, env)
        min_prefix = tmp / "min-prefix"
        proc2 = run([cmake, "--install", str(build), "--config", "Release",
                     "--prefix", str(min_prefix)], tmp, env)
        min_files = tree(min_prefix)
        check("NOD3_INSTALL_EXTRAS=OFF: core present, extras absent",
              proc.returncode == 0 and proc2.returncode == 0
              and "lib/nod3/std/json.n3" in min_files
              and not any(f.startswith(("lib/nod3/examples/",
                                        "lib/nod3/demo/",
                                        "lib/nod3/docs/",
                                        "lib/nod3/grammar/"))
                          for f in min_files),
              f"{len(min_files)} files, {tree_size(min_prefix) / 1e6:.2f} MB")
        manual_build(min_prefix, work, env, "minimal")

        # ---- Make install (Unix) ----
        make = shutil.which("make", path=env["PATH"]) if os.name != "nt" else None
        if make:
            make_prefix = tmp / "make prefix (spazi)"
            t0 = time.monotonic()
            proc = run([make, "install", f"PREFIX={make_prefix}"], src, env)
            check("make install (spaced PREFIX)", proc.returncode == 0,
                  (proc.stderr or proc.stdout).strip()[-200:])
            proc = run([make, "install", f"PREFIX={make_prefix}"], src, env)
            check("make install again (idempotent)",
                  proc.returncode == 0,
                  (proc.stderr or proc.stdout).strip()[-200:])
            print(f"make build+install: {time.monotonic() - t0:.1f}s")
            make_files = tree(make_prefix)
            check("make tree == cmake tree (same layout both ways)",
                  make_files == files,
                  f"only-make={sorted(make_files - files)[:5]} "
                  f"only-cmake={sorted(files - make_files)[:5]}")
            for name in ("nod3", "nod3c"):
                check(f"make bin/{name} == cmake bin/{name} (byte-equal)",
                      (make_prefix / "bin" / name).read_bytes()
                      == (moved / "bin" / name).read_bytes())
            manual_build(make_prefix, work, env, "make")
            launcher_checks(make_prefix, work, env, "make")

            stage = tmp / "stage"
            proc = run([make, "install", "PREFIX=/usr/local",
                        f"DESTDIR={stage}"], src, env)
            check("make install DESTDIR staging",
                  proc.returncode == 0
                  and (stage / "usr/local/bin/nod3c").is_file()
                  and (stage / "usr/local/lib/nod3/bin/nod3c").is_file()
                  and (stage / "usr/local/lib/nod3/std/json.n3").is_file(),
                  (proc.stderr or proc.stdout).strip()[-200:])

            proc = run([make, "uninstall", f"PREFIX={make_prefix}"], src, env)
            check("make uninstall removes layout",
                  proc.returncode == 0
                  and not (make_prefix / "bin/nod3c").exists()
                  and not (make_prefix / "lib/nod3").exists(),
                  (proc.stderr or proc.stdout).strip()[-200:])
        else:
            print("[SKIP] make section (no make / Windows)")

        # ---- CPack ZIP (same layout, unsigned convenience archive) ----
        cpack = shutil.which("cpack", path=env["PATH"]) or shutil.which("cpack")
        if cpack:
            # The minimal-install check flipped EXTRAS off; restore.
            run([cmake, "-S", str(src), "-B", str(build),
                 "-DNOD3_INSTALL_EXTRAS=ON"], tmp, env)
            proc = run([cpack, "--config", str(build / "CPackConfig.cmake"),
                        "-G", "ZIP", "-B", str(tmp / "cpack-out")], tmp, env)
            archives = list((tmp / "cpack-out").glob("*.zip"))
            names = []
            if archives:
                with zipfile.ZipFile(archives[0]) as zf:
                    names = zf.namelist()
            check("cpack ZIP contains lib/nod3 layout",
                  proc.returncode == 0 and len(archives) == 1
                  and any(n.endswith("lib/nod3/std/json.n3") for n in names)
                  and any(n.endswith("lib/nod3/spec/LLM_SPEC.md")
                          for n in names),
                  f"{[a.name for a in archives]} "
                  f"{(proc.stderr or proc.stdout).strip()[-150:]}")
            if archives:
                print(f"cpack zip: {archives[0].name} "
                      f"{archives[0].stat().st_size} bytes")
        else:
            print("[SKIP] cpack section (no cpack)")

        # ---- Prebuilt bundle: build + verify + determinism ----
        dist = tmp / "dist"
        t0 = time.monotonic()
        proc = run([sys.executable, str(src / "tools" / "nod3_release.py"),
                    "build", "--out", str(dist), "--json"], tmp, env)
        bundle_info = {}
        try:
            bundle_info = json.loads(proc.stdout)
        except json.JSONDecodeError:
            pass
        check("nod3_release build --json",
              proc.returncode == 0 and bundle_info.get("ok") is True,
              (proc.stdout + proc.stderr).strip()[-300:])
        print(f"bundle build: {time.monotonic() - t0:.1f}s, "
              f"{bundle_info.get('size_bytes')} bytes, "
              f"sha256={str(bundle_info.get('sha256'))[:16]}...")
        if bundle_info.get("bundle"):
            bundle = Path(bundle_info["bundle"])
            with zipfile.ZipFile(bundle) as zf:
                bundle_files = {n.split("/", 1)[1] for n in zf.namelist()
                                if "/" in n}
            check("bundle tree == cmake tree + MANIFEST/SHA256SUMS",
                  bundle_files == files | {"MANIFEST.json", "SHA256SUMS"},
                  f"only-bundle={sorted(bundle_files - files)[:5]} "
                  f"only-cmake={sorted(files - bundle_files)[:5]}")
            t0 = time.monotonic()
            proc = run([sys.executable,
                        str(src / "tools" / "nod3_release.py"),
                        "verify", str(bundle), "--json"], tmp, env)
            verify_info = {}
            try:
                verify_info = json.loads(proc.stdout)
            except json.JSONDecodeError:
                pass
            check("nod3_release verify (spaced+renamed prefix, "
                  "SHA256SUMS, hello+std import, logvault smoke)",
                  proc.returncode == 0 and verify_info.get("ok") is True
                  and any(c["name"].startswith("logvault scan")
                          and c["ok"]
                          for c in verify_info.get("checks", [])),
                  (proc.stdout + proc.stderr).strip()[-300:])
            print(f"bundle verify: {time.monotonic() - t0:.1f}s")
            dist2 = tmp / "dist2"
            proc = run([sys.executable,
                        str(src / "tools" / "nod3_release.py"),
                        "build", "--out", str(dist2), "--json"], tmp, env)
            second = {}
            try:
                second = json.loads(proc.stdout)
            except json.JSONDecodeError:
                pass
            check("bundle determinism (second build byte-identical)",
                  proc.returncode == 0
                  and second.get("sha256") == bundle_info.get("sha256"),
                  f"{str(bundle_info.get('sha256'))[:16]} vs "
                  f"{str(second.get('sha256'))[:16]}")

        # ---- Windows: build.bat install (CI proof; skipped elsewhere) ----
        if os.name == "nt" and shutil.which("cl", path=env["PATH"]):
            bat_prefix = tmp / "bat prefix (spazi)"
            for attempt in (1, 2):
                proc = run([str(src / "build.bat"), "install",
                            str(bat_prefix)], src, env)
                check(f"build.bat install (spaced prefix, run {attempt})",
                      proc.returncode == 0,
                      (proc.stdout + proc.stderr).strip()[-300:])
            check("build.bat tree == cmake tree",
                  tree(bat_prefix) == files,
                  f"only-bat={sorted(tree(bat_prefix) - files)[:5]} "
                  f"only-cmake={sorted(files - tree(bat_prefix))[:5]}")
            for name in ("nod3.bat", "nod3c.bat"):
                check(f"build.bat bin/{name} == cmake bin/{name}",
                      (bat_prefix / "bin" / name).read_bytes()
                      == (moved / "bin" / name).read_bytes())
            manual_build(bat_prefix, work, env, "build.bat")
            launcher_checks(bat_prefix, work, env, "build.bat")
            proc = run([str(src / "build.bat"), "install"], src, env)
            check("build.bat install without prefix is usage error 2",
                  proc.returncode == 2, str(proc.returncode))
            proc = run([str(src / "build.bat"), "bogus"], src, env)
            check("build.bat unknown argument is usage error 2",
                  proc.returncode == 2, str(proc.returncode))
        else:
            print("[SKIP] build.bat section (not Windows/MSVC; CI proves it)")

        print(f"install_layout total: {time.monotonic() - started:.1f}s, "
              f"{len(FAILURES)} failure(s)")
        return 1 if FAILURES else 0
    finally:
        if FAILURES:
            print(f"scratch kept for inspection: {tmp}")
        else:
            shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
