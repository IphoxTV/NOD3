#!/usr/bin/env python3
"""M11 package integration + hostile-package tests.

Creates demo packages, packs them, installs them offline (transitive
dependency from a local --from directory), compiles and runs a program
importing them via pkg: (General backend, plus an ASan/UBSan build
when the C compiler supports it), and checks defined refusals:
tampered hash, path traversal in an archive, unlisted extra file,
malformed manifest, dependency cycle, version conflict, missing
dependency, bad constraints. A refused install must install nothing
and write nothing outside the destination.

Usage: python3 tests/package_integration.py
Exit 0 iff every check passes.
"""
from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PKG = ROOT / "tools" / "nod3pkg.py"
FAILURES: list[str] = []
CHECKS = 0


def check(name: str, ok: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    print(f"{'PASS' if ok else 'FAIL'} {name}" + (f" -- {detail}" if detail and not ok else ""))
    if not ok:
        FAILURES.append(name)


def run(cmd, cwd=None, env=None):
    return subprocess.run([str(c) for c in cmd], cwd=cwd, env=env,
                          text=True, capture_output=True, timeout=120)


def pkg(*args, cwd=None):
    return run([sys.executable, PKG, *args], cwd=cwd)


def write_package(base: Path, name: str, version: str, files: dict,
                  deps: dict | None = None, entry: str = "main.n3",
                  description: str = "") -> Path:
    src = base / f"src-{name}-{version}"
    src.mkdir(parents=True)
    manifest = {"name": name, "version": version, "entry": entry,
                "dependencies": deps or {}, "files": sorted(files)}
    if description:
        manifest["description"] = description
    (src / "nod3-package.json").write_text(json.dumps(manifest, indent=2))
    for rel, content in files.items():
        target = src / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(content)
    return src


def main() -> int:
    # Constraint semantics, unit level (import the tool as a module).
    sys.path.insert(0, str(ROOT / "tools"))
    import nod3pkg  # noqa: E402
    sat = nod3pkg.satisfies
    check("semver ^1.2.3 accepts 1.9.0, rejects 2.0.0",
          sat((1, 9, 0), "^1.2.3") and not sat((2, 0, 0), "^1.2.3"))
    check("semver ^0.2.3 rejects 0.3.0, ^0.0.3 is exact",
          not sat((0, 3, 0), "^0.2.3") and sat((0, 0, 3), "^0.0.3")
          and not sat((0, 0, 4), "^0.0.3"))
    check("semver ~ and AND ranges",
          sat((1, 2, 9), "~1.2.3") and not sat((1, 3, 0), "~1.2.3")
          and sat((1, 5, 0), ">=1.0.0, <2.0.0")
          and not sat((2, 0, 0), ">=1.0.0, <2.0.0")
          and sat((3, 0, 0), "*") and sat((1, 0, 0), "1.0.0"))

    with tempfile.TemporaryDirectory(prefix="nod3_pkg_") as tmp:
        base = Path(tmp)
        pool = base / "pool"
        pool.mkdir()
        shout100 = write_package(pool, "demo-shout", "1.0.0",
                                 {"main.n3": 'fn shout(w: str) -> str '
                                             '{ return w + "!"; }\n'})
        shout110 = write_package(pool, "demo-shout", "1.1.0",
                                 {"main.n3": 'fn shout(w: str) -> str '
                                             '{ return w + "!!"; }\n'})
        greet = write_package(
            pool, "demo-greet", "1.2.0",
            {"main.n3": 'import "pkg:demo-shout";\n'
                        'fn greet(n: str) -> str '
                        '{ return shout("hello " + n); }\n',
             "extra.n3": 'fn greet_twice(n: str) -> str '
                         '{ return "hi " + n + ", hi " + n; }\n'},
            deps={"demo-shout": "^1.0.0"})
        for src in (shout100, shout110, greet):
            p = pkg("pack", src, "-o", pool / f"{src.name}.nod3pkg")
            check(f"pack {src.name}", p.returncode == 0, p.stderr)
        # Deterministic pack: same tree, same bytes.
        again = base / "again.nod3pkg"
        pkg("pack", greet, "-o", again)
        check("pack is byte-deterministic",
              again.read_bytes() == (pool / "src-demo-greet-1.2.0.nod3pkg")
              .read_bytes())
        p = pkg("verify", pool / "src-demo-greet-1.2.0.nod3pkg")
        check("verify packed archive", p.returncode == 0
              and "sha256 verified" in p.stdout, p.stdout + p.stderr)

        # Install with transitive dependency resolved from --from pool:
        # highest satisfying ^1.0.0 is 1.1.0, not the pinned source dir.
        project = base / "project"
        project.mkdir()
        p = pkg("install", pool / "src-demo-greet-1.2.0.nod3pkg",
                "--from", pool, "--project", project)
        check("install with transitive dep", p.returncode == 0,
              p.stdout + p.stderr)
        lock = json.loads((project / "nod3.lock.json").read_text())
        check("lockfile records versions+hashes",
              lock["packages"]["demo-greet"]["version"] == "1.2.0"
              and lock["packages"]["demo-shout"]["version"] == "1.1.0"
              and len(lock["packages"]["demo-greet"]["files"]["main.n3"]) == 64)
        check("installed trees present",
              (project / ".nod3/packages/demo-greet/main.n3").is_file()
              and (project / ".nod3/packages/demo-shout/main.n3").is_file())
        p = pkg("list", "--project", project)
        check("list", p.returncode == 0 and "demo-greet 1.2.0" in p.stdout
              and "demo-shout 1.1.0" in p.stdout, p.stdout + p.stderr)
        p = pkg("verify", "--project", project)
        check("verify --project clean", p.returncode == 0, p.stdout + p.stderr)

        # Program importing the installed packages (entry + module +
        # transitive pkg: import inside the package).
        (project / "main.n3").write_text(
            'import "pkg:demo-greet";\n'
            'import "pkg:demo-greet/extra.n3" as Extra;\n'
            'fn main() -> int {\n'
            '    print(greet("nod3"));\n'
            '    print(Extra.greet_twice("pkg"));\n'
            '    return 0;\n}\n')
        nod3c = ROOT / "build_general" / ("nod3c.exe" if os.name == "nt"
                                          else "nod3c")
        sources = [ROOT / "src/nod3c.c", *sorted((ROOT / "src").glob("*.h")),
                   *sorted((ROOT / "include").glob("*.h"))]
        if not nod3c.exists() or any(
                s.stat().st_mtime > nod3c.stat().st_mtime for s in sources):
            cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
            nod3c.parent.mkdir(exist_ok=True)
            run([cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                 f"-I{ROOT / 'include'}", ROOT / "src/nod3c.c", "-o", nod3c]
                + ([] if os.name == "nt" else ["-lm"]))
        p = run([nod3c, "--check", project / "main.n3"], cwd=project)
        check("nod3c --check pkg imports", p.returncode == 0, p.stderr)
        p = run([nod3c, "--general", project / "main.n3",
                 project / "main.c"], cwd=project)
        check("nod3c --general pkg imports", p.returncode == 0, p.stderr)
        cc = os.environ.get("CC") or shutil.which("gcc") or shutil.which("cc")
        exe = project / "main"
        p = run([cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                 f"-I{ROOT / 'include'}", project / "main.c",
                 "-o", exe] + ([] if os.name == "nt" else ["-lm"]))
        check("cc generated C", p.returncode == 0, p.stderr)
        p = run([exe], cwd=project)
        check("run pkg program (shout 1.1.0 = !!)",
              p.returncode == 0
              and p.stdout == "hello nod3!!\nhi pkg, hi pkg\n",
              repr(p.stdout) + p.stderr)
        # ASan/UBSan build of the same program when supported.
        asan_exe = project / "main_asan"
        p = run([cc, "-O1", "-g", "-std=c11", "-fsanitize=address,undefined",
                 "-fno-sanitize-recover=all", f"-I{ROOT / 'include'}",
                 project / "main.c", "-o", asan_exe, "-lm"])
        if p.returncode == 0:
            p = run([asan_exe], cwd=project)
            check("ASan/UBSan pkg program",
                  p.returncode == 0
                  and p.stdout == "hello nod3!!\nhi pkg, hi pkg\n",
                  repr(p.stdout) + p.stderr)
        else:
            print("SKIP ASan/UBSan pkg program (compiler lacks sanitizers)")

        # CI #25: Windows autocrlf checkout. The same installed tree
        # with CRLF line endings must verify against the LF-recorded
        # manifest/lockfile hashes (canonical file hash), in both
        # nod3pkg and the compiler frontend -- raw-byte hashing made
        # package_import fail "package hash mismatch" only on
        # Windows. A real content change must still be refused.
        check("file_digest canonicalizes CRLF/CR to LF",
              nod3pkg.file_digest(b"a\r\nb\rc\n")
              == nod3pkg.file_digest(b"a\nb\nc\n")
              != nod3pkg.file_digest(b"a\nb\nc tampered\n"))
        for installed in (project / ".nod3/packages").rglob("*.n3"):
            installed.write_bytes(
                installed.read_bytes().replace(b"\r\n", b"\n")
                .replace(b"\n", b"\r\n"))
        p = pkg("verify", "--project", project)
        check("verify --project CRLF installed tree (CI #25)",
              p.returncode == 0, p.stdout + p.stderr)
        p = run([nod3c, "--check", project / "main.n3"], cwd=project)
        check("nod3c --check CRLF installed tree (CI #25)",
              p.returncode == 0, p.stderr)
        # The exact parity fixture, CRLF-converted as a Windows
        # checkout would deliver it, against its recorded hashes.
        crlf_project = base / "crlf-parity"
        shutil.copytree(ROOT / "tests/parity/vendor",
                        crlf_project / "vendor")
        for fixture in (crlf_project / "vendor").rglob("*.n3"):
            fixture.write_bytes(
                fixture.read_bytes().replace(b"\r\n", b"\n")
                .replace(b"\n", b"\r\n"))
        (crlf_project / "main.n3").write_bytes(
            b'import "pkg:demo-greet";\r\n'
            b'import "pkg:demo-greet/extra.n3" as Extra;\r\n'
            b'fn main() -> int { print(greet("nod3")); '
            b'print(Extra.greet_twice("pkg")); return 0; }\r\n')
        p = run([nod3c, "--check", crlf_project / "main.n3"],
                cwd=crlf_project)
        check("parity vendor fixture CRLF verifies (CI #25)",
              p.returncode == 0, p.stderr)
        tampered = crlf_project / "vendor/demo-greet/main.n3"
        tampered.write_bytes(tampered.read_bytes() + b"// tampered\r\n")
        p = run([nod3c, "--check", crlf_project / "main.n3"],
                cwd=crlf_project)
        check("CRLF tree with real tamper still refused",
              p.returncode == 1 and "package hash mismatch" in p.stderr,
              p.stderr)

        # Unknown package: defined compile error, exit 1.
        (project / "bad.n3").write_text(
            'import "pkg:no-such-pkg";\nfn main() -> int { return 0; }\n')
        p = run([nod3c, "--check", project / "bad.n3"], cwd=project)
        check("missing package is a defined compile error",
              p.returncode == 1 and "package not installed" in p.stderr,
              p.stderr)
        (project / "bad2.n3").write_text(
            'import "pkg:../evil";\nfn main() -> int { return 0; }\n')
        p = run([nod3c, "--check", project / "bad2.n3"], cwd=project)
        check("traversal pkg import refused at compile time",
              p.returncode == 1 and "unsafe package import" in p.stderr,
              p.stderr)

        # Vendor mode + project-manifest install.
        project2 = base / "project2"
        project2.mkdir()
        (project2 / "nod3-package.json").write_text(json.dumps({
            "name": "my-app", "version": "0.1.0", "entry": "main.n3",
            "dependencies": {"demo-greet": "^1.0.0"}}))
        p = pkg("install", "--from", pool, "--project", project2, "--vendor")
        check("install from project manifest into vendor/",
              p.returncode == 0
              and (project2 / "vendor/demo-greet/main.n3").is_file()
              and (project2 / "vendor/demo-shout/main.n3").is_file(),
              p.stdout + p.stderr)

        # ---- hostile packages: defined refusals, nothing installed
        def hostile(name: str, archive: Path, expect: str) -> None:
            proj = base / f"hostile-{name}"
            proj.mkdir()
            p = pkg("install", archive, "--from", pool, "--project", proj)
            installed = list((proj / ".nod3/packages").glob("*")) \
                if (proj / ".nod3/packages").exists() else []
            check(f"hostile {name} refused",
                  p.returncode == 1 and expect in p.stderr
                  and not installed
                  and not (base / "evil.n3").exists()
                  and not (proj / "evil.n3").exists(),
                  f"rc={p.returncode} err={p.stderr!r} installed={installed}")

        good = pool / "src-demo-greet-1.2.0.nod3pkg"
        with zipfile.ZipFile(good) as zf:
            entries = {n: zf.read(n) for n in zf.namelist()}

        def rezip(name: str, mutate) -> Path:
            data = dict(entries)
            mutate(data)
            out = base / f"{name}.nod3pkg"
            with zipfile.ZipFile(out, "w") as zf:
                for entry, content in data.items():
                    zf.writestr(entry, content)
            return out

        hostile("tamper", rezip("tamper", lambda d: d.__setitem__(
            "main.n3", d["main.n3"] + b"// tampered\n")),
            "sha256 mismatch")
        hostile("traversal", rezip("traversal", lambda d: d.__setitem__(
            "../evil.n3", b"fn evil() -> int { return 0; }\n")),
            "unsafe")
        hostile("extra", rezip("extra", lambda d: d.__setitem__(
            "sneaky.n3", b"fn sneaky() -> int { return 0; }\n")),
            "unlisted")
        hostile("missing-file", rezip("missing", lambda d: d.pop("extra.n3")),
            "missing file")
        hostile("bad-manifest", rezip("badman", lambda d: d.__setitem__(
            "nod3-package.json", b"{not json")), "malformed manifest")
        def bad_version(d):
            m = json.loads(d["nod3-package.json"])
            m["version"] = "1.2"
            d["nod3-package.json"] = json.dumps(m).encode()
        hostile("bad-version", rezip("badver", bad_version), "invalid")
        def bad_name(d):
            m = json.loads(d["nod3-package.json"])
            m["name"] = "../evil"
            d["nod3-package.json"] = json.dumps(m).encode()
        hostile("bad-name", rezip("badname", bad_name), "invalid package name")
        def no_hashes(d):
            m = json.loads(d["nod3-package.json"])
            m["files"] = sorted(m["files"])
            d["nod3-package.json"] = json.dumps(m).encode()
        hostile("no-hashes", rezip("nohash", no_hashes), "no per-file hashes")

        # Symlink entry in archive.
        link_archive = base / "link.nod3pkg"
        with zipfile.ZipFile(link_archive, "w") as zf:
            for entry, content in entries.items():
                zf.writestr(entry, content)
            info = zipfile.ZipInfo("link.n3")
            info.external_attr = 0o120777 << 16
            zf.writestr(info, "/etc/passwd")
        hostile("symlink", link_archive, "symlink")

        # Dependency cycle, conflict, missing: via source dirs + pool.
        cyc_pool = base / "cycpool"
        cyc_pool.mkdir()
        a = write_package(cyc_pool, "cyc-a", "1.0.0",
                          {"main.n3": "fn a() -> int { return 1; }\n"},
                          deps={"cyc-b": "^1.0.0"})
        b = write_package(cyc_pool, "cyc-b", "1.0.0",
                          {"main.n3": "fn b() -> int { return 2; }\n"},
                          deps={"cyc-a": "^1.0.0"})
        proj = base / "cyc-proj"; proj.mkdir()
        p = pkg("install", a, "--from", cyc_pool, "--project", proj)
        check("dependency cycle refused",
              p.returncode == 1 and "dependency cycle" in p.stderr
              and "cyc-a -> cyc-b -> cyc-a" in p.stderr, p.stderr)

        conf_pool = base / "confpool"
        conf_pool.mkdir()
        write_package(conf_pool, "lib-c", "1.0.0",
                      {"main.n3": "fn c() -> int { return 1; }\n"})
        write_package(conf_pool, "lib-c", "2.0.0",
                      {"main.n3": "fn c() -> int { return 2; }\n"})
        need1 = write_package(conf_pool, "need-one", "1.0.0",
                              {"main.n3": "fn n1() -> int { return 1; }\n"},
                              deps={"lib-c": "^1.0.0"})
        need2 = write_package(conf_pool, "need-two", "1.0.0",
                              {"main.n3": "fn n2() -> int { return 2; }\n"},
                              deps={"lib-c": "^2.0.0"})
        proj = base / "conf-proj"; proj.mkdir()
        p = pkg("install", need1, need2, "--from", conf_pool,
                "--project", proj)
        check("version conflict refused with requirers",
              p.returncode == 1 and "version conflict for lib-c" in p.stderr
              and "need-one" in p.stderr and "need-two" in p.stderr,
              p.stderr)

        proj = base / "missing-proj"; proj.mkdir()
        needy = write_package(base, "needy", "1.0.0",
                              {"main.n3": "fn n() -> int { return 0; }\n"},
                              deps={"ghost-pkg": "^1.0.0"})
        p = pkg("install", needy, "--project", proj)
        check("missing dependency refused (offline declared)",
              p.returncode == 1 and "missing dependency" in p.stderr
              and "no registry" in p.stderr, p.stderr)

        # Tamper after install: verify --project catches it.
        target = project / ".nod3/packages/demo-greet/main.n3"
        target.write_text(target.read_text() + "// tampered\n")
        p = pkg("verify", "--project", project)
        check("post-install tamper detected by verify --project",
              p.returncode == 1 and "demo-greet" in p.stdout and "sha256 mismatch" in p.stdout,
              p.stdout + p.stderr)

        # ================= registry / resolver / hostile (fronte D)
        # Backtracking: highest bt-lib drags bt-core ^2, but bt-app
        # pins bt-core ^1; greedy resolution refuses, backtracking
        # must downgrade bt-lib to 1.1.0.
        bt_pool = base / "btpool"; bt_pool.mkdir()
        write_package(bt_pool, "bt-core", "1.0.0",
                      {"main.n3": "fn core() -> int { return 1; }\n"})
        write_package(bt_pool, "bt-core", "2.0.0",
                      {"main.n3": "fn core() -> int { return 2; }\n"})
        write_package(bt_pool, "bt-lib", "1.2.0",
                      {"main.n3": "fn lib() -> int { return 12; }\n"},
                      deps={"bt-core": "^2.0.0"})
        write_package(bt_pool, "bt-lib", "1.1.0",
                      {"main.n3": "fn lib() -> int { return 11; }\n"},
                      deps={"bt-core": "^1.0.0"})
        bt_app = write_package(
            bt_pool, "bt-app", "1.0.0",
            {"main.n3": "fn app() -> int { return 0; }\n"},
            deps={"bt-lib": "^1.0.0", "bt-core": "^1.0.0"})
        proj = base / "bt-proj"; proj.mkdir()
        p = pkg("install", bt_app, "--from", bt_pool,
                "--project", proj)
        bt_lock = json.loads((proj / "nod3.lock.json").read_text()) \
            if p.returncode == 0 else {"packages": {}}
        check("backtracking downgrades bt-lib to satisfy bt-core ^1",
              p.returncode == 0
              and bt_lock["packages"].get("bt-lib", {})
              .get("version") == "1.1.0"
              and bt_lock["packages"].get("bt-core", {})
              .get("version") == "1.0.0",
              p.stdout + p.stderr)

        # Conflict as machine-readable JSON with repairs.
        proj = base / "conf-json"; proj.mkdir()
        p = pkg("install", need1, need2, "--from", conf_pool,
                "--project", proj, "--json")
        try:
            err = json.loads(p.stdout)["error"]
        except Exception:
            err = {}
        check("conflict --json code+repair+requirers",
              p.returncode == 1
              and err.get("code") == "version_conflict"
              and err.get("detail", {}).get("package") == "lib-c"
              and len(err.get("repair", [])) >= 1
              and {c["from"] for c in
                   err["detail"]["constraints"]} ==
              {"need-one 1.0.0", "need-two 1.0.0"},
              p.stdout + p.stderr)

        # Reserved package name refused at pack time.
        reserved = write_package(base, "std", "1.0.0",
                                 {"main.n3": "fn s() -> int "
                                             "{ return 0; }\n"})
        p = pkg("pack", reserved, "-o", base / "std.nod3pkg")
        check("reserved package name 'std' refused",
              p.returncode == 1 and "reserved" in p.stderr, p.stderr)

        # Zip-bomb: tiny archive declaring a >8MiB file.
        bomb = base / "bomb.nod3pkg"
        with zipfile.ZipFile(bomb, "w",
                             zipfile.ZIP_DEFLATED) as zf:
            zf.writestr("nod3-package.json", json.dumps({
                "name": "bomb", "version": "1.0.0",
                "entry": "main.n3",
                "files": {"main.n3": "0" * 64}}))
            zf.writestr("main.n3", b"\0" * (9 * 1024 * 1024))
        p = pkg("verify", bomb)
        check("zip-bomb declared size refused before decompression",
              p.returncode == 1 and "too large" in p.stderr,
              p.stdout + p.stderr)

        # Install scripts are data, never executed.
        marker = base / "install-script-ran"
        scripted = write_package(
            base, "scripted", "1.0.0",
            {"main.n3": "fn s() -> int { return 0; }\n",
             "install.sh": f"#!/bin/sh\ntouch {marker}\n",
             "postinstall.py": f"open({str(marker)!r},'w')\n"})
        proj = base / "scripted-proj"; proj.mkdir()
        p = pkg("install", scripted, "--project", proj)
        check("install script never executed (installed as data)",
              p.returncode == 0 and not marker.exists()
              and (proj / ".nod3/packages/scripted/install.sh")
              .is_file(), p.stdout + p.stderr)

        # ---- signed offline registry, end to end (HMAC)
        reg = base / "registry"
        reg_key = base / "registry.key"
        p = pkg("registry", "init", reg, "--key", reg_key,
                "--name", "test-reg", "--json")
        init_info = json.loads(p.stdout) if p.returncode == 0 else {}
        check("registry init (signed empty index, key outside)",
              p.returncode == 0 and init_info.get("ok")
              and (reg / "index.json").is_file()
              and not (reg / "registry.key").exists(),
              p.stdout + p.stderr)
        reg_src = base / "reg-src"; reg_src.mkdir()
        reg_lib100 = write_package(
            reg_src, "reg-lib", "1.0.0",
            {"main.n3": "fn reg_answer() -> int { return 40; }\n"},
            description="registry demo library")
        reg_lib110 = write_package(
            reg_src, "reg-lib", "1.1.0",
            {"main.n3": "fn reg_answer() -> int { return 42; }\n"},
            description="registry demo library")
        reg_app = write_package(
            reg_src, "reg-app", "1.0.0",
            {"main.n3": 'import "pkg:reg-lib";\n'
                        "fn reg_run() -> int "
                        "{ return reg_answer(); }\n"},
            deps={"reg-lib": "^1.0.0"},
            description="registry demo app")
        for src in (reg_lib100, reg_lib110, reg_app):
            p = pkg("registry", "add", src, "--registry", reg,
                    "--key", reg_key)
            check(f"registry add {src.name}", p.returncode == 0,
                  p.stdout + p.stderr)
        p = pkg("registry", "search", "demo", "--registry", reg,
                "--key", reg_key, "--json")
        found = json.loads(p.stdout) if p.returncode == 0 else {}
        check("registry search --json verified",
              found.get("verified") is True
              and {r["name"] for r in found.get("results", [])} ==
              {"reg-lib", "reg-app"}
              and [r for r in found["results"]
                   if r["name"] == "reg-lib"][0]["latest"] == "1.1.0",
              p.stdout + p.stderr)
        p = pkg("registry", "search", "demo", "--registry", reg)
        check("registry search without key labelled unverified",
              p.returncode == 0 and "NOT verified" in p.stdout,
              p.stdout + p.stderr)
        p = pkg("registry", "info", "reg-app", "--registry", reg,
                "--key", reg_key)
        check("registry info shows deps + import line",
              p.returncode == 0 and "reg-lib ^1.0.0" in p.stdout
              and 'import "pkg:reg-app";' in p.stdout,
              p.stdout + p.stderr)
        p = pkg("registry", "--help")
        check("registry help lists yank/deprecate/export/import",
              p.returncode == 0 and "yank" in p.stdout
              and "export" in p.stdout and "import" in p.stdout,
              p.stdout)

        reg_proj = base / "reg-proj"; reg_proj.mkdir()
        cache = base / "pkg-cache"
        p = pkg("registry", "install", "reg-app@^1.0.0",
                "--registry", reg, "--key", reg_key,
                "--project", reg_proj, "--cache", cache, "--json")
        installed = json.loads(p.stdout) if p.returncode == 0 else {}
        reg_lock = json.loads(
            (reg_proj / "nod3.lock.json").read_text()) \
            if p.returncode == 0 else {"packages": {}}
        check("registry install spec resolves highest + graph hash",
              p.returncode == 0
              and reg_lock["packages"]["reg-lib"]["version"]
              == "1.1.0"
              and len(reg_lock["packages"]["reg-lib"]
                      ["graph_hash"]) == 64
              # cache holds exactly the chosen closure (blocco D
              # selective install: reg-app + reg-lib 1.1.0, not the
              # unchosen reg-lib 1.0.0 archive)
              and len(list(cache.glob("*.nod3pkg"))) == 2,
              p.stdout + p.stderr)
        # Reproducible lockfile: same install elsewhere, same bytes.
        reg_proj2 = base / "reg-proj2"; reg_proj2.mkdir()
        p = pkg("install", "reg-app@^1.0.0", "--registry", reg,
                "--key", reg_key, "--project", reg_proj2)
        check("lockfile reproducible across projects",
              p.returncode == 0
              and (reg_proj2 / "nod3.lock.json").read_bytes() ==
              (reg_proj / "nod3.lock.json").read_bytes(),
              p.stdout + p.stderr)
        # Missing spec: machine-readable repair.
        p = pkg("registry", "install", "ghost-pkg", "--registry",
                reg, "--key", reg_key, "--project", reg_proj2,
                "--json")
        err = json.loads(p.stdout).get("error", {}) \
            if p.stdout.strip().startswith("{") else {}
        check("registry missing package --json repair",
              p.returncode == 1
              and err.get("code") == "missing_dependency"
              and err["repair"][0]["action"] == "provide_package",
              p.stdout + p.stderr)

        # Yank: new resolutions skip 1.1.0, exact pin + lockfile
        # still install it.
        p = pkg("registry", "yank", "reg-lib", "1.1.0",
                "--registry", reg, "--key", reg_key,
                "--reason", "bad answer")
        check("registry yank", p.returncode == 0, p.stdout + p.stderr)
        yank_proj = base / "yank-proj"; yank_proj.mkdir()
        p = pkg("registry", "install", "reg-app", "--registry", reg,
                "--key", reg_key, "--project", yank_proj)
        yank_lock = json.loads(
            (yank_proj / "nod3.lock.json").read_text()) \
            if p.returncode == 0 else {"packages": {}}
        check("yanked version skipped by new resolution",
              p.returncode == 0
              and yank_lock["packages"]["reg-lib"]["version"]
              == "1.0.0", p.stdout + p.stderr)
        pin_proj = base / "pin-proj"; pin_proj.mkdir()
        p = pkg("registry", "install", "reg-lib@=1.1.0",
                "--registry", reg, "--key", reg_key,
                "--project", pin_proj)
        check("yanked version installs when exactly pinned",
              p.returncode == 0, p.stdout + p.stderr)
        p = pkg("install", "--locked", "--registry", reg,
                "--key", reg_key, "--project", reg_proj)
        check("locked install keeps yanked locked version",
              p.returncode == 0, p.stdout + p.stderr)
        p = pkg("registry", "yank", "reg-lib", "1.1.0", "--undo",
                "--registry", reg, "--key", reg_key)
        check("registry unyank", p.returncode == 0,
              p.stdout + p.stderr)

        # Deprecate: installs, with a warning.
        pkg("registry", "deprecate", "reg-lib", "1.0.0",
            "--registry", reg, "--key", reg_key,
            "--message", "use 1.1.0")
        dep_proj = base / "dep-proj"; dep_proj.mkdir()
        p = pkg("registry", "install", "reg-lib@=1.0.0",
                "--registry", reg, "--key", reg_key,
                "--project", dep_proj)
        check("deprecated version installs with warning",
              p.returncode == 0 and "deprecated" in p.stderr
              and "use 1.1.0" in p.stderr, p.stdout + p.stderr)
        pkg("registry", "deprecate", "reg-lib", "1.0.0", "--undo",
            "--registry", reg, "--key", reg_key)

        # Immutable versions + idempotent re-publish.
        p = pkg("registry", "add", reg_lib100, "--registry", reg,
                "--key", reg_key)
        check("identical re-publish idempotent", p.returncode == 0,
              p.stdout + p.stderr)
        (reg_lib100 / "main.n3").write_text(
            "fn reg_answer() -> int { return 41; }\n")
        p = pkg("registry", "add", reg_lib100, "--registry", reg,
                "--key", reg_key)
        check("re-publish same version, different content refused",
              p.returncode == 1 and "immutable" in p.stderr,
              p.stdout + p.stderr)
        (reg_lib100 / "main.n3").write_text(
            "fn reg_answer() -> int { return 40; }\n")

        # Tamper: index, archive, unindexed archive, wrong key.
        index_bytes = (reg / "index.json").read_bytes()
        tampered = json.loads(index_bytes)
        tampered["packages"]["reg-lib"]["1.0.0"]["description"] = \
            "evil"
        (reg / "index.json").write_text(json.dumps(tampered))
        p = pkg("registry", "verify", "--registry", reg,
                "--key", reg_key)
        check("tampered index signature refused",
              p.returncode == 1 and "signature mismatch" in p.stderr,
              p.stdout + p.stderr)
        (reg / "index.json").write_bytes(index_bytes)
        archive = reg / "reg-lib-1.0.0.nod3pkg"
        archive_bytes = archive.read_bytes()
        archive.write_bytes(archive_bytes + b"x")
        p = pkg("registry", "verify", "--registry", reg,
                "--key", reg_key)
        check("tampered archive refused by registry verify",
              p.returncode == 1 and "archive sha256 mismatch"
              in p.stderr, p.stdout + p.stderr)
        # ...but a digest-pinned cache entry stands in for install.
        cache_proj = base / "cache-proj"; cache_proj.mkdir()
        p = pkg("registry", "install", "reg-lib@=1.1.0",
                "--registry", reg, "--key", reg_key,
                "--project", cache_proj, "--cache", cache)
        check("install from verified cache despite tampered "
              "registry archive", p.returncode == 0,
              p.stdout + p.stderr)
        archive.write_bytes(archive_bytes)
        shutil.copy(archive, reg / "evil-1.0.0.nod3pkg")
        p = pkg("registry", "verify", "--registry", reg,
                "--key", reg_key)
        check("unindexed archive in registry refused",
              p.returncode == 1 and "unindexed" in p.stderr,
              p.stdout + p.stderr)
        (reg / "evil-1.0.0.nod3pkg").unlink()
        wrong_key = base / "wrong.key"
        pkg("registry-keygen", "--key", wrong_key)
        p = pkg("registry", "verify", "--registry", reg,
                "--key", wrong_key)
        check("wrong key refused", p.returncode == 1,
              p.stdout + p.stderr)
        # Corrupt cache entry: evicted, re-verified, install ok.
        victim = next(cache.glob("*.nod3pkg"))
        victim.write_bytes(b"corrupt")
        p = pkg("registry", "install", "reg-app", "--registry", reg,
                "--key", reg_key, "--project", cache_proj,
                "--cache", cache)
        check("corrupt cache evicted and install still verified",
              p.returncode == 0 and "corrupt" in p.stderr,
              p.stdout + p.stderr)

        # Mirror bundle: export, import elsewhere, hostile bundles.
        bundle = base / "mirror.nod3reg"
        p = pkg("registry", "export", "--registry", reg,
                "--key", reg_key, "-o", bundle)
        check("registry export mirror bundle", p.returncode == 0
              and bundle.is_file(), p.stdout + p.stderr)
        reg2 = base / "registry2"
        p = pkg("registry", "import", bundle, "--registry", reg2,
                "--key", reg_key)
        check("registry import mirror bundle",
              p.returncode == 0
              and (reg2 / "index.json").is_file(),
              p.stdout + p.stderr)
        mirror_proj = base / "mirror-proj"; mirror_proj.mkdir()
        p = pkg("registry", "install", "reg-app", "--registry", reg2,
                "--key", reg_key, "--project", mirror_proj)
        check("install from imported mirror", p.returncode == 0,
              p.stdout + p.stderr)
        p = pkg("registry", "import", bundle, "--registry", reg2,
                "--key", reg_key)
        check("import over non-empty registry refused w/o --force",
              p.returncode == 1 and "--force" in p.stderr,
              p.stdout + p.stderr)
        with zipfile.ZipFile(bundle) as zf:
            bundle_entries = {n: zf.read(n) for n in zf.namelist()}

        def hostile_bundle(name, mutate):
            data = dict(bundle_entries)
            mutate(data)
            out = base / f"{name}.nod3reg"
            with zipfile.ZipFile(out, "w",
                                 zipfile.ZIP_DEFLATED) as zf:
                for entry, content in data.items():
                    if entry == "__symlink__":
                        info = zipfile.ZipInfo("link.nod3pkg")
                        info.external_attr = 0o120777 << 16
                        zf.writestr(info, "/etc/passwd")
                    else:
                        zf.writestr(entry, content)
            target = base / f"import-{name}"
            p = pkg("registry", "import", out, "--registry", target,
                    "--key", reg_key)
            check(f"hostile bundle {name} refused, nothing imported",
                  p.returncode == 1 and not target.exists()
                  and not (base / "evil.nod3pkg").exists(),
                  f"rc={p.returncode} {p.stdout} {p.stderr}")

        hostile_bundle("traversal", lambda d: d.__setitem__(
            "../evil.nod3pkg", b"x"))
        hostile_bundle("symlink",
                       lambda d: d.__setitem__("__symlink__", b""))
        hostile_bundle("bomb", lambda d: d.__setitem__(
            "big-1.0.0.nod3pkg", b"\0" * (41 * 1024 * 1024)))
        def tamper_bundle_index(d):
            idx = json.loads(d["index.json"])
            idx["packages"]["reg-lib"]["1.0.0"]["description"] = \
                "evil"
            d["index.json"] = json.dumps(idx).encode()
        hostile_bundle("tampered-index", tamper_bundle_index)

        # Ed25519: public key verifies/installs, cannot sign.
        if shutil.which("openssl"):
            ed_reg = base / "ed-registry"
            ed_key = base / "ed.key"
            p = pkg("registry", "init", ed_reg, "--key", ed_key,
                    "--signing", "ed25519")
            check("ed25519 registry init writes keypair",
                  p.returncode == 0
                  and Path(str(ed_key) + ".pub").is_file(),
                  p.stdout + p.stderr)
            p = pkg("registry", "add", reg_lib110, "--registry",
                    ed_reg, "--key", ed_key)
            check("ed25519 publish with private key",
                  p.returncode == 0, p.stdout + p.stderr)
            ed_proj = base / "ed-proj"; ed_proj.mkdir()
            p = pkg("registry", "install", "reg-lib", "--registry",
                    ed_reg, "--key", str(ed_key) + ".pub",
                    "--project", ed_proj)
            check("ed25519 install with public key only",
                  p.returncode == 0, p.stdout + p.stderr)
            p = pkg("registry", "add", reg_lib100, "--registry",
                    ed_reg, "--key", str(ed_key) + ".pub")
            check("ed25519 public key cannot publish",
                  p.returncode == 1 and "public key" in p.stderr,
                  p.stdout + p.stderr)
            # HMAC -> Ed25519 migration via mirror trust transfer.
            ed_reg2 = base / "ed-registry2"
            p = pkg("registry", "import", bundle, "--registry",
                    ed_reg2, "--key", ed_key, "--from-key", reg_key)
            check("mirror import HMAC->Ed25519 trust transfer",
                  p.returncode == 0, p.stdout + p.stderr)
            p = pkg("registry", "verify", "--registry", ed_reg2,
                    "--key", str(ed_key) + ".pub")
            check("migrated registry verifies with public key",
                  p.returncode == 0, p.stdout + p.stderr)
        else:
            print("SKIP ed25519 registry (no openssl CLI)")

        # Atomic install rollback: fail mid-swap, old tree + lock
        # must survive byte-identical.
        rb_proj = base / "rollback-proj"; rb_proj.mkdir()
        p = pkg("registry", "install", "reg-lib@=1.0.0",
                "--registry", reg, "--key", reg_key,
                "--project", rb_proj)
        old_main = (rb_proj / ".nod3/packages/reg-lib/main.n3") \
            .read_bytes()
        old_lock = (rb_proj / "nod3.lock.json").read_bytes()
        real_move = nod3pkg.shutil.move
        moves = {"n": 0}
        def flaky_move(src, dst):
            moves["n"] += 1
            if moves["n"] == 3:
                raise OSError("injected mid-swap failure")
            return real_move(src, dst)
        nod3pkg.shutil.move = flaky_move
        try:
            nod3pkg._install_tree(
                rb_proj, False,
                {"reg-lib": nod3pkg.Package(reg_lib110),
                 "reg-app": nod3pkg.Package(reg_app)})
            rolled_back = False
        except OSError:
            rolled_back = True
        finally:
            nod3pkg.shutil.move = real_move
        check("failed install rolls back tree + lockfile",
              p.returncode == 0 and rolled_back
              and (rb_proj / ".nod3/packages/reg-lib/main.n3")
              .read_bytes() == old_main
              and (rb_proj / "nod3.lock.json").read_bytes()
              == old_lock
              and not (rb_proj / ".nod3/packages/reg-app").exists(),
              f"moves={moves}")

    print(f"\n{CHECKS - len(FAILURES)}/{CHECKS} package checks PASS")
    if FAILURES:
        print("FAILURES:", ", ".join(FAILURES))
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
