#!/usr/bin/env python3
"""Installed-layout test: cmake --install and make install must
produce a self-contained, relocatable prefix (INSTALL.md).

Hermetic: copies the tree (no build_general/, no .git) to a temp
dir, builds+installs from the copy, then compiles and runs a
program importing std/json + std/cli from a different cwd with a
scrubbed environment (no NOD3_HOME, minimal PATH), once through
bin/nod3c + manual cc -I<prefix>/include and once through the
bin/nod3 launcher, then again after renaming the prefix. Also
checks DESTDIR staging, make uninstall, NOD3_INSTALL_EXTRAS=OFF,
the per-user cache override, and that the CMake and Make trees
match. Prints measured sizes/times; exit 0 only if all pass.

Known limits of this test: it runs as the invoking user, so a
chmod-read-only prefix is not proof when that user is root; the
read-only path is exercised via NOD3_CACHE_HOME instead. Windows:
the Make section is skipped and the manual-cc step uses cl flags
when cl is the compiler found; build.bat install is not exercised
here (no MSVC in the Linux run that produced INSTALL.md numbers).
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import time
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
    nod3c = prefix / "bin" / f"nod3c{EXE}"
    gen = work / f"hello_{tag}.c"
    proc = run([str(nod3c), "--general", "hello.n3", str(gen)], work, env)
    check(f"{tag}: nod3c --general resolves std/json+std/cli exe-relative",
          proc.returncode == 0, (proc.stderr or proc.stdout).strip()[:200])
    if proc.returncode != 0:
        return
    cc = find_cc(env)
    check(f"{tag}: C compiler found for manual build", cc is not None)
    if not cc:
        return
    exe = work / f"hello_{tag}{EXE}"
    if Path(cc).name.lower() in ("cl", "cl.exe"):
        cmd = [cc, "/nologo", "/O2", "/std:c11",
               f"/I{prefix / 'include'}", str(gen), f"/Fe:{exe}"]
        bare = [cc, "/nologo", "/O2", "/std:c11", str(gen),
                f"/Fe:{work / 'bare.exe'}"]
    else:
        cmd = [cc, "-O2", "-std=c11", f"-I{prefix / 'include'}",
               str(gen), "-lm", "-o", str(exe)]
        bare = [cc, "-O2", "-std=c11", str(gen), "-lm",
                "-o", str(work / "bare")]
    proc = run(bare, work, env)
    check(f"{tag}: manual cc without -I<prefix>/include fails "
          "(runtime header is a real install dependency)",
          proc.returncode != 0)
    proc = run(cmd, work, env)
    check(f"{tag}: manual cc -I<prefix>/include builds standalone exe",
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
        prefix = tmp / "cmake-prefix"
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
        files = tree(prefix)
        for rel in (f"bin/nod3c{EXE}", "std/json.n3", "std/cli.n3",
                    "std/README.md", "include/nod3_general_runtime.h",
                    "tools/nod3.py", "tools/nod3fmt.py", "LLM_SPEC.md",
                    "LLM_SPEC_CORE.md", "README.md", "INSTALL.md",
                    "examples/general/mod_main.n3",
                    "demo/logvault/logvault.n3", "docs/agent.md",
                    "grammar/nod3_general.gbnf"):
            check(f"cmake tree has {rel}", rel in files)
        for rel in ("src/nod3c.c", "tests/general_regression.py",
                    "tools/playground/index.html"):
            check(f"cmake tree lacks {rel} (declared exclusion)",
                  rel not in files)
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
            proc = run([str(linkbin / "nod3"), "run", "--no-cache",
                        "hello.n3", "--", "--greeting", "ciao"], work, env)
            check("symlinked bin/nod3 resolves prefix",
                  proc.returncode == 0 and proc.stdout.strip() == EXPECTED,
                  (proc.stdout + proc.stderr).strip()[:200])

        # Relocatable: rename the whole prefix, no env help.
        moved = tmp / "moved-prefix"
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
              and "std/json.n3" in min_files
              and not any(f.startswith(("examples/", "demo/", "docs/",
                                        "grammar/")) for f in min_files),
              f"{len(min_files)} files, {tree_size(min_prefix) / 1e6:.2f} MB")
        manual_build(min_prefix, work, env, "minimal")

        # ---- Make install (Unix) ----
        make = shutil.which("make", path=env["PATH"]) if os.name != "nt" else None
        if make:
            make_prefix = tmp / "make-prefix"
            t0 = time.monotonic()
            proc = run([make, "install", f"PREFIX={make_prefix}"], src, env)
            check("make install", proc.returncode == 0,
                  (proc.stderr or proc.stdout).strip()[-200:])
            print(f"make build+install: {time.monotonic() - t0:.1f}s")
            make_files = tree(make_prefix)
            check("make tree == cmake tree (same layout both ways)",
                  make_files == files,
                  f"only-make={sorted(make_files - files)[:5]} "
                  f"only-cmake={sorted(files - make_files)[:5]}")
            launcher_text = (make_prefix / "bin" / "nod3").read_text()
            check("make launcher == cmake launcher",
                  launcher_text == (moved / "bin" / "nod3").read_text())
            manual_build(make_prefix, work, env, "make")
            launcher_checks(make_prefix, work, env, "make")

            stage = tmp / "stage"
            proc = run([make, "install", "PREFIX=/usr/local",
                        f"DESTDIR={stage}"], src, env)
            check("make install DESTDIR staging",
                  proc.returncode == 0
                  and (stage / "usr/local/bin/nod3c").is_file(),
                  (proc.stderr or proc.stdout).strip()[-200:])

            proc = run([make, "uninstall", f"PREFIX={make_prefix}"], src, env)
            check("make uninstall removes layout",
                  proc.returncode == 0
                  and not (make_prefix / "bin/nod3c").exists()
                  and not (make_prefix / "std").exists()
                  and not (make_prefix / "tools").exists(),
                  (proc.stderr or proc.stdout).strip()[-200:])
        else:
            print("[SKIP] make section (no make / Windows)")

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
