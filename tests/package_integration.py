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
                  deps: dict | None = None, entry: str = "main.n3") -> Path:
    src = base / f"src-{name}-{version}"
    src.mkdir(parents=True)
    manifest = {"name": name, "version": version, "entry": entry,
                "dependencies": deps or {}, "files": sorted(files)}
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

    print(f"\n{CHECKS - len(FAILURES)}/{CHECKS} package checks PASS")
    if FAILURES:
        print("FAILURES:", ", ".join(FAILURES))
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
