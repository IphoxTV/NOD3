#!/usr/bin/env python3
"""Build and verify a prebuilt NOD3 bundle for the current platform.

    python3 tools/nod3_release.py build [--out DIR] [--cc CC] [--json]
    python3 tools/nod3_release.py verify <bundle.zip> [--json] [--quick]
    python3 tools/nod3_release.py all [--out DIR] [--cc CC] [--json]

`build` compiles src/nod3c.c with the platform C compiler and packs
the installed layout (INSTALL.md) into
``nod3-<version>-<system>-<machine>.zip`` plus a ``.sha256`` sidecar:

    <top>/bin/nod3[.bat]        launcher -> ../lib/nod3/tools/nod3.py
    <top>/bin/nod3c[.bat]       forwarder -> ../lib/nod3/bin/nod3c
    <top>/lib/nod3/bin/nod3c    the real compiler (exe-relative
                                ../std lookup; tools/nod3.py finds
                                bin/nod3c, std/ and include/ under
                                its own root lib/nod3/)
    <top>/lib/nod3/{std,include,tools,spec,demo,examples,docs,grammar}/
    <top>/README.md INSTALL.md BUILDING.md docs/PACKAGES.md docs/GENERAL_LANGUAGE.md
    <top>/LICENSE NOTICE        Apache-2.0 text + attribution
    <top>/MANIFEST.json         versions, platform, signing status
    <top>/SHA256SUMS            sha256 of every other file in <top>

The same layout is produced by cmake --install, make install and
build.bat install; tests/install_layout.py compares the trees.
Keep the file lists in sync with CMakeLists.txt / Makefile /
build.bat when the layout changes.

Determinism: zip entries are sorted, timestamps are normalised
(SOURCE_DATE_EPOCH if set, else 1980-01-01, the zip epoch) and
permissions are normalised (0755 executables, 0644 the rest), so
two builds from the same sources with the same compiler produce a
byte-identical archive unless the compiler binary itself embeds
varying data (build path/timestamp); MANIFEST.json therefore
carries no wall-clock time unless SOURCE_DATE_EPOCH is set.

Signing: bundles are UNSIGNED. No signature is invented here;
MANIFEST.json records the checksum and the platform signing /
notarisation commands for whoever holds the certificates (a
decision for the project owner; see INSTALL.md). Publishing the
bundle anywhere is out of scope for this script.

`verify` extracts the bundle into a temporary directory whose path
contains spaces, renames the prefix, checks every SHA256SUMS entry,
then smoke-tests the extracted tree alone -- which EXECUTES code
from the bundle, so verify only bundles from a trusted source --
(scrubbed environment,
no NOD3_HOME): bin/nod3c --version, a hello program importing
std/json + std/cli built through the bin/nod3 launcher and through
manual cc -I<lib/nod3/include>, and the demo/logvault scan +
backup + verify walkthrough (--quick skips logvault). A C compiler
and Python 3 must be in PATH, as for any installed prefix.

Exit codes: 0 ok, 1 build/verify failure, 2 usage error.
Standard library only; no network.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EXE = ".exe" if os.name == "nt" else ""
LIB = Path("lib") / "nod3"

# Launcher texts: byte-identical to the ones CMakeLists.txt,
# Makefile and build.bat install (tests/install_layout.py checks).
NOD3_LAUNCHER_UNIX = """#!/usr/bin/env python3
\"\"\"nod3 launcher (installed layout): forwards to
../lib/nod3/tools/nod3.py. Resolves symlinks, so linking this
file onto PATH keeps working. Needs Python 3; bin/nod3c alone
needs none. See INSTALL.md.\"\"\"
import os
import sys
from pathlib import Path

root = Path(__file__).resolve().parent.parent
os.execv(sys.executable,
         [sys.executable,
          str(root / "lib" / "nod3" / "tools" / "nod3.py"),
          *sys.argv[1:]])
"""

NOD3C_FORWARDER_UNIX = """#!/bin/sh
# nod3c forwarder (installed layout): the real compiler lives in
# ../lib/nod3/bin/ so its exe-relative ../std lookup and
# tools/nod3.py root detection work unchanged. Resolves symlinks,
# so linking this file onto PATH keeps working. No Python needed.
self=$0
while [ -L "$self" ]; do
  dir=$(CDPATH= cd -- "$(dirname -- "$self")" && pwd)
  self=$(readlink "$self")
  case $self in /*) ;; *) self=$dir/$self ;; esac
done
dir=$(CDPATH= cd -- "$(dirname -- "$self")" && pwd)
exec "$dir/../lib/nod3/bin/nod3c" "$@"
"""

NOD3_LAUNCHER_WIN = (
    "@echo off\r\n"
    "rem nod3 launcher (installed layout): forwards to "
    "..\\lib\\nod3\\tools\\nod3.py,\r\n"
    "rem resolved relative to this file (%~dp0); no NOD3_HOME needed.\r\n"
    "rem Needs Python 3 in PATH as \"python\" (or the py launcher).\r\n"
    "where python >NUL 2>&1\r\n"
    "if errorlevel 1 goto :try_py\r\n"
    "python \"%~dp0..\\lib\\nod3\\tools\\nod3.py\" %*\r\n"
    "exit /b %ERRORLEVEL%\r\n"
    ":try_py\r\n"
    "where py >NUL 2>&1\r\n"
    "if errorlevel 1 goto :no_python\r\n"
    "py -3 \"%~dp0..\\lib\\nod3\\tools\\nod3.py\" %*\r\n"
    "exit /b %ERRORLEVEL%\r\n"
    ":no_python\r\n"
    "echo [ERROR] Python 3 not found in PATH; bin\\nod3c.bat works "
    "without it. 1>&2\r\n"
    "exit /b 2\r\n"
)

NOD3C_FORWARDER_WIN = (
    "@echo off\r\n"
    "rem nod3c forwarder (installed layout): the real compiler is\r\n"
    "rem ..\\lib\\nod3\\bin\\nod3c.exe, resolved relative to this\r\n"
    "rem file (%~dp0) so std imports resolve exe-relative with no\r\n"
    "rem NOD3_HOME. No Python needed.\r\n"
    "\"%~dp0..\\lib\\nod3\\bin\\nod3c.exe\" %*\r\n"
    "exit /b %ERRORLEVEL%\r\n"
)

# (source glob under ROOT, destination dir under the prefix)
COPY_RULES: list[tuple[str, Path]] = [
    ("std/*.n3", LIB / "std"),
    ("std/README.md", LIB / "std"),
    ("include/*.h", LIB / "include"),
    ("tools/*.py", LIB / "tools"),
    ("tools/*.n3", LIB / "tools"),
    ("docs/spec/*.md", LIB / "spec"),
    ("LLM_SPEC.md", LIB / "spec"),
    ("LLM_SPEC_CORE.md", LIB / "spec"),
    ("docs/*.md", LIB / "docs"),
    ("grammar/*.gbnf", LIB / "grammar"),
]
ROOT_DOCS = ["README.md", "INSTALL.md", "BUILDING.md", "docs/PACKAGES.md",
             "docs/GENERAL_LANGUAGE.md", "LICENSE", "NOTICE"]
COPY_TREES: list[tuple[Path, Path]] = [
    (Path("examples/general"), LIB / "examples" / "general"),
    (Path("demo/logvault"), LIB / "demo" / "logvault"),
]
TREE_EXCLUDES = {"__pycache__", "bench-results.json"}

HELLO = """\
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
"""
HELLO_EXPECTED = '{"greeting":"ciao","name":"nod3","n":42}'

SIGNING = {
    "status": "unsigned",
    "note": ("No signature is produced by tools/nod3_release.py. "
             "Verify SHA256SUMS (inside the bundle) and the .sha256 "
             "sidecar. Platform signing/notarisation needs the "
             "owner's certificates and is a separate decision."),
    "instructions": {
        "windows": ("signtool sign /fd SHA256 /tr <timestamp-url> "
                    "/td SHA256 bin\\nod3c.bat lib\\nod3\\bin\\nod3c.exe "
                    "(then re-zip and regenerate SHA256SUMS)"),
        "macos": ("codesign --options runtime --timestamp -s "
                  "<Developer ID> lib/nod3/bin/nod3c, then "
                  "xcrun notarytool submit <zip> --wait and "
                  "xcrun stapler staple"),
        "linux": ("no platform signature required; optionally a "
                  "detached GPG signature over the .zip "
                  "(gpg --detach-sign --armor)"),
    },
}


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def find_cc(explicit: str | None) -> str | None:
    if explicit:
        return explicit
    env = os.environ.get("CC")
    candidates = ([env] if env else []) + (
        ["cl", "gcc", "clang", "cc"] if os.name == "nt"
        else ["cc", "gcc", "clang"])
    for name in candidates:
        if name and shutil.which(name):
            return name
    return None


def cc_version(cc: str) -> str:
    try:
        proc = subprocess.run([cc, "--version"], capture_output=True,
                              text=True, timeout=30)
        lines = (proc.stdout or proc.stderr).strip().splitlines()
        if lines:
            return lines[0].strip()
    except (OSError, subprocess.SubprocessError):
        pass
    return "unknown"


def compile_compiler(cc: str, dest: Path) -> tuple[bool, str]:
    """Compile src/nod3c.c to dest (the real lib/nod3/bin/nod3c)."""
    dest.parent.mkdir(parents=True, exist_ok=True)
    src = ROOT / "src" / "nod3c.c"
    if Path(cc).name.lower() in ("cl", "cl.exe"):
        cmd = [cc, "/nologo", "/O2", "/std:c11", "/W4",
               f"/I{ROOT / 'include'}", str(src), f"/Fe:{dest}"]
    else:
        cmd = [cc, "-O2", "-std=c11", "-Wall", "-Wextra",
               f"-I{ROOT / 'include'}", str(src), "-lm", "-o", str(dest)]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    return proc.returncode == 0, (proc.stderr or proc.stdout).strip()


def compiler_version(nod3c: Path) -> str | None:
    proc = subprocess.run([str(nod3c), "--version"],
                          capture_output=True, text=True)
    match = re.search(r"NOD3\s+(\S+)", proc.stdout)
    return match.group(1) if match else None


def stage_layout(top: Path, nod3c: Path) -> list[Path]:
    """Copy the installed layout into top/; nod3c already built."""
    written: list[Path] = [nod3c]
    bin_dir = top / "bin"
    bin_dir.mkdir(parents=True, exist_ok=True)
    if os.name == "nt":
        launchers = [("nod3.bat", NOD3_LAUNCHER_WIN),
                     ("nod3c.bat", NOD3C_FORWARDER_WIN)]
    else:
        launchers = [("nod3", NOD3_LAUNCHER_UNIX),
                     ("nod3c", NOD3C_FORWARDER_UNIX)]
    for name, text in launchers:
        path = bin_dir / name
        path.write_bytes(text.encode())
        path.chmod(0o755)
        written.append(path)
    for pattern, dest_rel in COPY_RULES:
        dest = top / dest_rel
        dest.mkdir(parents=True, exist_ok=True)
        for src in sorted(ROOT.glob(pattern)):
            if src.is_file():
                shutil.copyfile(src, dest / src.name)
                written.append(dest / src.name)
    for name in ROOT_DOCS:
        shutil.copyfile(ROOT / name, top / name)
        written.append(top / name)
    for src_rel, dest_rel in COPY_TREES:
        for src in sorted((ROOT / src_rel).rglob("*")):
            if not src.is_file() or TREE_EXCLUDES & set(src.parts):
                continue
            dest = top / dest_rel / src.relative_to(ROOT / src_rel)
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src, dest)
            written.append(dest)
    return written


def zip_datetime() -> tuple[int, int, int, int, int, int]:
    epoch = os.environ.get("SOURCE_DATE_EPOCH")
    if epoch:
        stamp = time.gmtime(int(epoch))
        if stamp.tm_year >= 1980:
            return (stamp.tm_year, stamp.tm_mon, stamp.tm_mday,
                    stamp.tm_hour, stamp.tm_min, stamp.tm_sec)
    return (1980, 1, 1, 0, 0, 0)


def write_zip(stage: Path, top_name: str, archive: Path) -> None:
    files = sorted(p for p in stage.rglob("*") if p.is_file())
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED,
                         compresslevel=9) as zf:
        for path in files:
            rel = f"{top_name}/{path.relative_to(stage).as_posix()}"
            info = zipfile.ZipInfo(rel, date_time=zip_datetime())
            executable = os.access(path, os.X_OK) and path.suffix not in (
                ".py", ".n3", ".md", ".h", ".gbnf", ".json", ".txt")
            info.external_attr = (0o755 if executable else 0o644) << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            zf.writestr(info, path.read_bytes())


def build(out_dir: Path, cc_arg: str | None) -> dict:
    started = time.monotonic()
    result: dict = {"ok": False, "checks": []}
    cc = find_cc(cc_arg)
    if not cc:
        result["error"] = "no C compiler found (set --cc or CC)"
        return result
    out_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="nod3-release-") as tmp:
        stage = Path(tmp) / "stage"
        nod3c = stage / LIB / "bin" / f"nod3c{EXE}"
        t0 = time.monotonic()
        ok, detail = compile_compiler(cc, nod3c)
        result["checks"].append({"name": "compile nod3c", "ok": ok,
                                 "seconds": round(time.monotonic() - t0, 2)})
        if not ok:
            result["error"] = f"compiler build failed: {detail[-500:]}"
            return result
        version = compiler_version(nod3c)
        if not version:
            result["error"] = "nod3c --version did not report a version"
            return result
        system = platform.system().lower()
        machine = platform.machine().lower() or "unknown"
        top_name = f"nod3-{version}-{system}-{machine}"
        written = stage_layout(stage, nod3c)
        manifest = {
            "name": "nod3",
            "version": version,
            "bundle": top_name,
            "platform": {"system": system, "machine": machine,
                         "python": platform.python_version(),
                         "c_compiler": cc,
                         "c_compiler_version": cc_version(cc)},
            "layout": ("bin/{nod3,nod3c} launchers; real compiler and "
                       "std/include/tools/spec/demo under lib/nod3/ "
                       "(INSTALL.md)"),
            "files": len(written) + 2,  # + MANIFEST.json + SHA256SUMS
            "source_date_epoch": os.environ.get("SOURCE_DATE_EPOCH"),
            "signing": SIGNING,
        }
        (stage / "MANIFEST.json").write_text(
            json.dumps(manifest, indent=2, sort_keys=True) + "\n")
        sums = []
        for path in sorted(p for p in stage.rglob("*") if p.is_file()):
            sums.append(f"{sha256_file(path)}  "
                        f"{path.relative_to(stage).as_posix()}")
        (stage / "SHA256SUMS").write_text("\n".join(sums) + "\n")
        archive = out_dir / f"{top_name}.zip"
        write_zip(stage, top_name, archive)
        digest = sha256_file(archive)
        (out_dir / f"{top_name}.zip.sha256").write_text(
            f"{digest}  {archive.name}\n")
        result.update({
            "ok": True, "version": version, "bundle": str(archive),
            "sha256": digest, "size_bytes": archive.stat().st_size,
            "files": manifest["files"],
            "platform": manifest["platform"],
            "signing_status": SIGNING["status"],
            "seconds": round(time.monotonic() - started, 2),
        })
    return result


def scrubbed_env(home: Path) -> dict[str, str]:
    path = os.environ.get("PATH", "") if os.name == "nt" else "/usr/bin:/bin"
    # The launcher needs the running Python findable as python3/python.
    py_dir = str(Path(sys.executable).parent)
    if py_dir not in path.split(os.pathsep):
        path = py_dir + os.pathsep + path
    env = {"PATH": path, "HOME": str(home)}
    if os.name == "nt":
        env.update({k: os.environ[k] for k in
                    ("SystemRoot", "TEMP", "TMP", "LOCALAPPDATA")
                    if k in os.environ})
    assert "NOD3_HOME" not in env
    return env


def verify(bundle: Path, quick: bool = False) -> dict:
    started = time.monotonic()
    result: dict = {"ok": False, "bundle": str(bundle), "checks": []}

    def check(name: str, ok: bool, detail: str = "") -> bool:
        result["checks"].append({"name": name, "ok": bool(ok),
                                 "detail": detail[:300]})
        return bool(ok)

    if not bundle.is_file():
        result["error"] = f"bundle not found: {bundle}"
        return result
    result["sha256"] = sha256_file(bundle)
    result["size_bytes"] = bundle.stat().st_size
    with tempfile.TemporaryDirectory(prefix="nod3-verify-") as tmp:
        tmp_path = Path(tmp)
        # Spaces (and parentheses) in the path, then a rename: the
        # prefix must work relocatable, with quoting intact.
        extract_root = tmp_path / "extract dir (spazi)"
        extract_root.mkdir()
        try:
            with zipfile.ZipFile(bundle) as zf:
                names = zf.namelist()
                bad = [n for n in names
                       if n.startswith("/") or ".." in Path(n).parts
                       or "\\" in n]
                if not check("zip entries stay inside the prefix",
                             not bad, str(bad[:3])):
                    return result
                # Audit fresco: refuse duplicate entries (later one
                # silently overwrites), symlink entries, and zip
                # bombs before extracting anything.
                infos = zf.infolist()
                declared = sum(i.file_size for i in infos)
                sane = (len(names) == len(set(names))
                        and len(names) <= 100000
                        and declared <= 2 * 1024**3
                        and not any(
                            (i.external_attr >> 16) & 0o170000
                            == 0o120000 for i in infos))
                if not check("zip entries sane (no duplicates, "
                             "symlinks, or zip bomb)", sane,
                             f"{len(names)} entries, {declared} "
                             "declared bytes"):
                    return result
                zf.extractall(extract_root)
        except zipfile.BadZipFile as exc:
            check("zip readable", False, str(exc))
            return result
        tops = [p for p in extract_root.iterdir() if p.is_dir()]
        if not check("single top folder", len(tops) == 1,
                     str([p.name for p in tops])):
            return result
        prefix = tmp_path / "renamed prefix (spazi)"
        tops[0].rename(prefix)
        if os.name != "nt":
            for rel in ("bin/nod3", "bin/nod3c", "lib/nod3/bin/nod3c"):
                target = prefix / rel
                if target.is_file():
                    target.chmod(0o755)
        # Checksums + manifest.
        sums_file = prefix / "SHA256SUMS"
        manifest_file = prefix / "MANIFEST.json"
        if not check("MANIFEST.json + SHA256SUMS present",
                     sums_file.is_file() and manifest_file.is_file()):
            return result
        try:
            manifest = json.loads(manifest_file.read_text())
        except (ValueError, UnicodeDecodeError) as exc:
            check("MANIFEST.json parses", False, str(exc))
            return result
        result["version"] = manifest.get("version")
        result["signing_status"] = manifest.get("signing", {}).get("status")
        mismatched = []
        listed = set()
        for line in sums_file.read_text().splitlines():
            digest, _, rel = line.partition("  ")
            if rel.startswith("/") or ".." in Path(rel).parts \
                    or "\\" in rel or rel in listed:
                mismatched.append(rel)
                continue
            listed.add(rel)
            target = prefix / rel
            if not target.is_file() or sha256_file(target) != digest:
                mismatched.append(rel)
        on_disk = {p.relative_to(prefix).as_posix()
                   for p in prefix.rglob("*") if p.is_file()}
        check("SHA256SUMS covers every file and all hashes match",
              not mismatched and listed == on_disk - {"SHA256SUMS"},
              f"mismatched={mismatched[:3]} "
              f"unlisted={sorted(on_disk - listed - {'SHA256SUMS'})[:3]}")
        # Smoke: extracted tree alone, scrubbed env, spaced path.
        home = tmp_path / "home"
        home.mkdir()
        env = scrubbed_env(home)
        work = tmp_path / "work dir"
        work.mkdir()
        (work / "hello.n3").write_text(HELLO)
        nod3 = prefix / "bin" / ("nod3.bat" if os.name == "nt" else "nod3")
        nod3c_fwd = prefix / "bin" / ("nod3c.bat" if os.name == "nt"
                                      else "nod3c")
        nod3c_real = prefix / LIB / "bin" / f"nod3c{EXE}"

        def run(cmd: list[str], cwd: Path = work):
            return subprocess.run(cmd, cwd=cwd, env=env,
                                  capture_output=True, text=True,
                                  timeout=900)

        proc = run([str(nod3c_fwd), "--version"])
        check("bin/nod3c forwarder --version (no NOD3_HOME)",
              proc.returncode == 0 and "NOD3" in proc.stdout,
              (proc.stdout + proc.stderr).strip()[:200])
        proc = run([str(nod3), "run", "--no-cache", "hello.n3", "--",
                    "--greeting", "ciao"])
        check("bin/nod3 run hello (std/json + std/cli import)",
              proc.returncode == 0
              and proc.stdout.strip() == HELLO_EXPECTED,
              (proc.stdout + proc.stderr).strip()[:200])
        # Manual path: real compiler + cc -I<lib/nod3/include>.
        gen = work / "hello.c"
        proc = run([str(nod3c_real), "--general", "hello.n3", str(gen)])
        manual_ok = proc.returncode == 0
        check("lib/nod3/bin/nod3c --general resolves std exe-relative",
              manual_ok, (proc.stderr or proc.stdout).strip()[:200])
        cc = find_cc(None)
        if manual_ok and cc:
            exe = work / f"hello-manual{EXE}"
            include = prefix / LIB / "include"
            if Path(cc).name.lower() in ("cl", "cl.exe"):
                cmd = [cc, "/nologo", "/O2", "/std:c11",
                       f"/I{include}", str(gen), f"/Fe:{exe}"]
            else:
                cmd = [cc, "-O2", "-std=c11", f"-I{include}",
                       str(gen), "-lm", "-o", str(exe)]
            proc = run(cmd)
            ok = proc.returncode == 0
            if ok:
                proc = run([str(exe), "--greeting", "ciao"])
                ok = proc.stdout.strip() == HELLO_EXPECTED
            check("manual cc -I lib/nod3/include builds+runs hello",
                  ok, (proc.stdout + proc.stderr).strip()[:200])
        else:
            check("manual cc -I lib/nod3/include builds+runs hello",
                  False, "no C compiler in PATH" if not cc else "skipped")
        if not quick:
            demo = prefix / LIB / "demo" / "logvault"
            logvault_exe = work / f"logvault{EXE}"
            t0 = time.monotonic()
            proc = run([str(nod3), "build",
                        str(demo / "logvault.n3"), "-o", str(logvault_exe)])
            built = proc.returncode == 0 and logvault_exe.is_file()
            check("logvault demo builds from bundle",
                  built, (proc.stdout + proc.stderr).strip()[:200])
            if built:
                sample = work / "lv-sample"
                shutil.copytree(demo / "sample", sample)
                scan = run([str(logvault_exe), "scan"], cwd=sample)
                backup = run([str(logvault_exe), "backup"], cwd=sample)
                verify_proc = run([str(logvault_exe), "verify"],
                                  cwd=sample)
                check("logvault scan+backup+verify smoke",
                      scan.returncode == 0
                      and "files=2 lines=10 malformed=1" in scan.stdout
                      and backup.returncode == 0
                      and verify_proc.returncode == 0
                      and "ok=2 bad=0" in verify_proc.stdout,
                      (scan.stdout + backup.stdout
                       + verify_proc.stdout).strip()[:300])
            result["logvault_seconds"] = round(time.monotonic() - t0, 2)
    result["ok"] = all(c["ok"] for c in result["checks"])
    result["seconds"] = round(time.monotonic() - started, 2)
    return result


def emit(result: dict, as_json: bool, verb: str) -> int:
    if as_json:
        print(json.dumps(result, indent=2, sort_keys=True))
    else:
        for entry in result.get("checks", []):
            mark = "PASS" if entry["ok"] else "FAIL"
            detail = f" -- {entry['detail']}" if entry.get("detail") else ""
            print(f"[{mark}] {entry['name']}{detail}")
        if result.get("error"):
            print(f"[FAIL] {result['error']}")
        if result.get("bundle"):
            print(f"bundle: {result['bundle']}")
        if result.get("sha256"):
            print(f"sha256: {result['sha256']}")
        if result.get("size_bytes") is not None:
            print(f"size: {result['size_bytes']} bytes, "
                  f"version: {result.get('version')}, "
                  f"signing: {result.get('signing_status')}, "
                  f"{result.get('seconds')}s")
        print(f"[{'PASS' if result['ok'] else 'FAIL'}] {verb}")
    return 0 if result["ok"] else 1


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build/verify a prebuilt NOD3 bundle "
                    "(current platform, unsigned; see INSTALL.md).")
    sub = parser.add_subparsers(dest="command", required=True)
    for name in ("build", "all"):
        cmd = sub.add_parser(name)
        cmd.add_argument("--out", default="dist",
                         help="output directory (default: dist/)")
        cmd.add_argument("--cc", default=None,
                         help="C compiler (default: $CC or platform cc)")
        cmd.add_argument("--json", action="store_true")
        if name == "all":
            cmd.add_argument("--quick", action="store_true",
                             help="skip the logvault smoke in verify")
    cmd = sub.add_parser("verify")
    cmd.add_argument("bundle")
    cmd.add_argument("--quick", action="store_true",
                     help="skip the logvault smoke")
    cmd.add_argument("--json", action="store_true")
    args = parser.parse_args(argv)

    if args.command == "verify":
        return emit(verify(Path(args.bundle), quick=args.quick),
                    args.json, "verify")
    built = build(Path(args.out), args.cc)
    if args.command == "build" or not built["ok"]:
        return emit(built, args.json, "build")
    verified = verify(Path(built["bundle"]), quick=args.quick)
    combined = {"ok": built["ok"] and verified["ok"],
                "build": built, "verify": verified,
                "bundle": built["bundle"], "sha256": built["sha256"],
                "size_bytes": built["size_bytes"],
                "version": built["version"],
                "signing_status": built["signing_status"],
                "checks": built["checks"] + verified["checks"],
                "seconds": round(built["seconds"] + verified["seconds"], 2)}
    return emit(combined, args.json, "build+verify")


if __name__ == "__main__":
    raise SystemExit(main())
