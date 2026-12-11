#!/usr/bin/env python3
"""NOD3 package tool (M11): offline packages with versions and hashes.

    python tools/nod3pkg.py pack    <srcdir> [-o out.nod3pkg]
    python tools/nod3pkg.py verify  <pkg.nod3pkg|dir> [...]
    python tools/nod3pkg.py verify  --project DIR
    python tools/nod3pkg.py install <pkg.nod3pkg|dir> [...] [--from DIR]
                                    [--project DIR] [--vendor]
    python tools/nod3pkg.py install --from DIR [--project DIR] [--vendor]
                                    # no sources: install the dependencies
                                    # declared by <project>/nod3-package.json
    python tools/nod3pkg.py list    [--project DIR] [--vendor]

Format and rules: PACKAGES.md. In short: a package is a directory (or a
zip archive with the .nod3pkg suffix) containing nod3-package.json
(name, semver version, entry module, dependencies with version
constraints) plus its files; the packed manifest records a SHA-256 per
file. Install verifies every hash before accepting anything, resolves
transitive dependencies from the local sources given on the command
line and/or a local --from directory (there is no network registry),
and writes <project>/.nod3/packages/<name>/ (or <project>/vendor/<name>/
with --vendor) plus a nod3.lock.json lockfile. Programs then write
import "pkg:name"; or import "pkg:name/module.n3";.

Exit codes: 0 ok, 1 defined refusal (bad package, hash mismatch,
conflict, cycle, missing dependency), 2 usage error.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import sys
import tempfile
import zipfile
from pathlib import Path

MANIFEST = "nod3-package.json"
LOCKFILE = "nod3.lock.json"
NAME_RE = re.compile(r"^[a-z0-9][a-z0-9_-]{0,63}$")
VERSION_RE = re.compile(r"^(\d+)\.(\d+)\.(\d+)$")
SHA_RE = re.compile(r"^[0-9a-f]{64}$")
MAX_FILES = 256
MAX_FILE_BYTES = 8 * 1024 * 1024      # compiler per-module source cap
MAX_TOTAL_BYTES = 32 * 1024 * 1024    # compiler total import cap
MAX_MANIFEST_BYTES = 64 * 1024
EXCLUDE_DIRS = {".nod3", "vendor", "__pycache__", ".git"}


class PkgError(Exception):
    """Defined refusal: printed as `nod3pkg: error: ...`, exit 1."""


# ---------------------------------------------------------------- semver

def parse_version(text: object, what: str = "version") -> tuple[int, int, int]:
    if not isinstance(text, str):
        raise PkgError(f"{what} must be a string, got {type(text).__name__}")
    m = VERSION_RE.match(text)
    if not m:
        raise PkgError(
            f"invalid {what} {text!r}: expected MAJOR.MINOR.PATCH "
            "(no prerelease/build metadata in M11)")
    return (int(m.group(1)), int(m.group(2)), int(m.group(3)))


def _constraint_clauses(text: object, what: str) -> list[tuple[str, tuple]]:
    if not isinstance(text, str) or not text.strip():
        raise PkgError(f"invalid constraint for {what}: {text!r}")
    clauses = []
    for raw in text.split(","):
        part = raw.strip()
        if part in ("*", "x", "X"):
            continue
        m = re.match(r"^(>=|<=|>|<|==|=|\^|~)?\s*(\d+\.\d+\.\d+)$", part)
        if not m:
            raise PkgError(
                f"invalid constraint clause {part!r} for {what}: expected "
                ">=,<=,>,<,=,^,~ followed by MAJOR.MINOR.PATCH, comma = AND")
        clauses.append((m.group(1) or "=", parse_version(m.group(2), what)))
    return clauses


def satisfies(version: tuple[int, int, int], constraint: str,
              what: str = "dependency") -> bool:
    for op, want in _constraint_clauses(constraint, what):
        if op == "=" or op == "==":
            ok = version == want
        elif op == ">=":
            ok = version >= want
        elif op == "<=":
            ok = version <= want
        elif op == ">":
            ok = version > want
        elif op == "<":
            ok = version < want
        elif op == "^":  # compatible: same leftmost non-zero component
            if want[0] > 0:
                upper = (want[0] + 1, 0, 0)
            elif want[1] > 0:
                upper = (0, want[1] + 1, 0)
            else:
                upper = (0, 0, want[2] + 1)
            ok = want <= version < upper
        else:  # "~": same major.minor
            ok = want <= version < (want[0], want[1] + 1, 0)
        if not ok:
            return False
    return True


# -------------------------------------------------------------- manifest

def safe_relpath(path: object, what: str = "file path") -> str:
    """Validate a package-internal relative path; reject traversal."""
    if not isinstance(path, str) or not path:
        raise PkgError(f"invalid {what}: {path!r}")
    if "\\" in path or ":" in path or path.startswith("/") or "//" in path:
        raise PkgError(f"unsafe {what}: {path!r}")
    parts = path.split("/")
    if any(p in ("", ".", "..") for p in parts):
        raise PkgError(f"unsafe {what}: {path!r}")
    if len(path) > 200:
        raise PkgError(f"{what} too long: {path!r}")
    return path


def validate_manifest(data: object, origin: str) -> dict:
    if not isinstance(data, dict):
        raise PkgError(f"{origin}: manifest must be a JSON object")
    unknown = set(data) - {"name", "version", "entry", "dependencies",
                           "files", "description"}
    if unknown:
        raise PkgError(f"{origin}: unknown manifest keys: {sorted(unknown)}")
    name = data.get("name")
    if not isinstance(name, str) or not NAME_RE.match(name):
        raise PkgError(f"{origin}: invalid package name {name!r} "
                       "(^[a-z0-9][a-z0-9_-]{0,63}$)")
    version = parse_version(data.get("version"), f"{origin} version")
    entry = data.get("entry", "main.n3")
    safe_relpath(entry, f"{origin} entry")
    if not entry.endswith(".n3"):
        raise PkgError(f"{origin}: entry must be a .n3 module: {entry!r}")
    deps = data.get("dependencies", {})
    if not isinstance(deps, dict):
        raise PkgError(f"{origin}: dependencies must be an object")
    for dep_name, constraint in deps.items():
        if not NAME_RE.match(dep_name):
            raise PkgError(f"{origin}: invalid dependency name {dep_name!r}")
        if dep_name == name:
            raise PkgError(f"{origin}: package {name} depends on itself")
        _constraint_clauses(constraint, f"{origin} dependency {dep_name}")
    files = data.get("files")
    if files is not None:
        if isinstance(files, list):  # source manifest: explicit file list
            seen = set()
            for item in files:
                safe_relpath(item, f"{origin} files entry")
                if item in seen:
                    raise PkgError(f"{origin}: duplicate file {item!r}")
                seen.add(item)
        elif isinstance(files, dict):  # packed manifest: path -> sha256
            for item, digest in files.items():
                safe_relpath(item, f"{origin} files entry")
                if not isinstance(digest, str) or not SHA_RE.match(digest):
                    raise PkgError(f"{origin}: bad sha256 for {item!r}")
        else:
            raise PkgError(f"{origin}: files must be a list or an object")
    if "description" in data and not isinstance(data["description"], str):
        raise PkgError(f"{origin}: description must be a string")
    return {"name": name, "version": ".".join(str(v) for v in version),
            "version_tuple": version, "entry": entry,
            "dependencies": dict(deps), "files": files,
            "description": data.get("description", "")}


def _read_manifest_bytes(raw: bytes, origin: str) -> dict:
    if len(raw) > MAX_MANIFEST_BYTES:
        raise PkgError(f"{origin}: manifest over {MAX_MANIFEST_BYTES} bytes")
    try:
        data = json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        raise PkgError(f"{origin}: malformed manifest JSON: {exc}") from exc
    return validate_manifest(data, origin)


# --------------------------------------------------------- package input

class Package:
    """A package source: directory or .nod3pkg zip, not yet trusted."""

    def __init__(self, source: Path):
        self.source = source
        self.manifest: dict
        self._zip: zipfile.ZipFile | None = None
        if source.is_dir():
            manifest_path = source / MANIFEST
            if manifest_path.is_symlink() or not manifest_path.is_file():
                raise PkgError(f"{source}: no {MANIFEST}")
            self.manifest = _read_manifest_bytes(
                manifest_path.read_bytes(), str(source))
        elif source.is_file():
            try:
                self._zip = zipfile.ZipFile(source)
            except zipfile.BadZipFile as exc:
                raise PkgError(f"{source}: not a zip/.nod3pkg archive") from exc
            names = self._zip.namelist()
            if len(names) != len(set(names)):
                raise PkgError(f"{source}: duplicate entries in archive")
            for info in self._zip.infolist():
                safe_relpath(info.filename.rstrip("/"),
                             f"{source} archive entry")
                mode = info.external_attr >> 16
                if mode and (mode & 0o170000) == 0o120000:
                    raise PkgError(
                        f"{source}: symlink entry refused: {info.filename!r}")
            if MANIFEST not in names:
                raise PkgError(f"{source}: no {MANIFEST} in archive")
            info = self._zip.getinfo(MANIFEST)
            if info.file_size > MAX_MANIFEST_BYTES:
                raise PkgError(f"{source}: manifest too large")
            self.manifest = _read_manifest_bytes(
                self._zip.read(MANIFEST), str(source))
        else:
            raise PkgError(f"package source not found: {source}")

    @property
    def name(self) -> str:
        return self.manifest["name"]

    @property
    def version(self) -> str:
        return self.manifest["version"]

    def file_list(self) -> list[str]:
        """Files the package claims (packed manifest) or contains (source)."""
        files = self.manifest["files"]
        if isinstance(files, dict):
            return sorted(files)
        if isinstance(files, list):
            return sorted(set(files) | {MANIFEST})
        if self._zip is not None:
            return sorted(n for n in self._zip.namelist()
                          if not n.endswith("/"))
        found = []
        for root, dirs, names in os.walk(self.source):
            dirs[:] = sorted(d for d in dirs if d not in EXCLUDE_DIRS)
            for entry in sorted(names):
                rel = (Path(root) / entry).relative_to(self.source)
                if rel.name == LOCKFILE and len(rel.parts) == 1:
                    continue
                if rel.suffix == ".nod3pkg":
                    continue
                found.append(rel.as_posix())
        return sorted(found)

    def read_file(self, rel: str) -> bytes:
        safe_relpath(rel)
        if self._zip is not None:
            try:
                info = self._zip.getinfo(rel)
            except KeyError as exc:
                raise PkgError(f"{self.source}: missing file {rel!r}") from exc
            if info.file_size > MAX_FILE_BYTES:
                raise PkgError(f"{self.source}: file too large: {rel!r}")
            return self._zip.read(rel)
        path = self.source / rel
        if path.is_symlink():
            raise PkgError(f"{self.source}: symlink refused: {rel!r}")
        if not path.is_file():
            raise PkgError(f"{self.source}: missing file {rel!r}")
        if path.stat().st_size > MAX_FILE_BYTES:
            raise PkgError(f"{self.source}: file too large: {rel!r}")
        return path.read_bytes()

    def verified_files(self) -> dict[str, bytes]:
        """All package files, hash-verified when the manifest records
        hashes (packed form). Extra unlisted files in an archive, or
        files missing from the archive, are refused."""
        claimed = self.manifest["files"]
        if self._zip is not None and not isinstance(claimed, dict):
            raise PkgError(
                f"{self.source}: archive manifest has no per-file hashes; "
                "repack with `nod3pkg pack`")
        listing = self.file_list()
        if len(listing) > MAX_FILES:
            raise PkgError(f"{self.source}: over {MAX_FILES} files")
        if self.manifest["entry"] not in listing:
            raise PkgError(
                f"{self.source}: entry {self.manifest['entry']!r} "
                "is not among the package files")
        if self._zip is not None:
            present = {n for n in self._zip.namelist()
                       if not n.endswith("/")}
            extra = present - set(listing) - {MANIFEST}
            if extra:
                raise PkgError(
                    f"{self.source}: unlisted files in archive: "
                    f"{sorted(extra)}")
        out: dict[str, bytes] = {}
        total = 0
        for rel in listing:
            if rel == MANIFEST:
                continue
            data = self.read_file(rel)
            total += len(data)
            if total > MAX_TOTAL_BYTES:
                raise PkgError(f"{self.source}: package over "
                               f"{MAX_TOTAL_BYTES} bytes total")
            if isinstance(claimed, dict):
                digest = hashlib.sha256(data).hexdigest()
                if digest != claimed[rel]:
                    raise PkgError(
                        f"{self.source}: sha256 mismatch for {rel!r} "
                        f"(manifest {claimed[rel][:12]}..., "
                        f"actual {digest[:12]}...); refusing package")
            out[rel] = data
        return out

    def packed_manifest(self, files: dict[str, bytes]) -> dict:
        return {
            "name": self.name,
            "version": self.version,
            "entry": self.manifest["entry"],
            "dependencies": self.manifest["dependencies"],
            "description": self.manifest["description"],
            "files": {rel: hashlib.sha256(data).hexdigest()
                      for rel, data in sorted(files.items())},
        }


# ------------------------------------------------------------------ pack

def cmd_pack(args: argparse.Namespace) -> int:
    source = Path(args.source)
    pkg = Package(source)
    files = pkg.verified_files()  # also validates entry/files/symlinks
    manifest = pkg.packed_manifest(files)
    out = Path(args.output) if args.output else Path(
        f"{pkg.name}-{pkg.version}.nod3pkg")
    if out.resolve() == (source / out.name).resolve() and source.is_dir():
        pass  # packing into the source dir is fine; *.nod3pkg is excluded
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as zf:
        # Fixed timestamps: packing the same tree twice is byte-identical.
        stamp = zipfile.ZipInfo(MANIFEST, date_time=(1980, 1, 1, 0, 0, 0))
        stamp.external_attr = 0o644 << 16
        zf.writestr(stamp, json.dumps(manifest, indent=2, sort_keys=True)
                    + "\n")
        for rel in sorted(files):
            info = zipfile.ZipInfo(rel, date_time=(1980, 1, 1, 0, 0, 0))
            info.external_attr = 0o644 << 16
            zf.writestr(info, files[rel])
    print(f"packed {pkg.name} {pkg.version} "
          f"({len(files)} files) -> {out}")
    return 0


def cmd_verify(args: argparse.Namespace) -> int:
    if args.project:
        return _verify_project(Path(args.project), args.vendor)
    if not args.sources:
        print("nod3pkg: verify needs a package or --project", file=sys.stderr)
        return 2
    for source in args.sources:
        pkg = Package(Path(source))
        files = pkg.verified_files()
        hashed = isinstance(pkg.manifest["files"], dict)
        print(f"ok {pkg.name} {pkg.version} ({len(files)} files, "
              f"{'sha256 verified' if hashed else 'source dir, no hashes yet'})"
              f" {source}")
    return 0


# --------------------------------------------------------------- install

def _packages_dir(project: Path, vendor: bool) -> Path:
    return project / "vendor" if vendor else project / ".nod3" / "packages"


def _scan_pool(from_dir: Path | None) -> list[Package]:
    pool: list[Package] = []
    if from_dir is None:
        return pool
    if not from_dir.is_dir():
        raise PkgError(f"--from directory not found: {from_dir}")
    for entry in sorted(from_dir.iterdir()):
        if entry.is_file() and entry.suffix == ".nod3pkg":
            pool.append(Package(entry))
        elif entry.is_dir() and (entry / MANIFEST).is_file():
            pool.append(Package(entry))
    return pool


def resolve(roots: list[Package], root_deps: dict[str, str],
            pool: list[Package]) -> dict[str, Package]:
    """Pick one version per package satisfying every constraint.

    Explicit root packages are pinned to the exact source given.
    Dependencies are chosen as the highest available version that
    satisfies all accumulated constraints; accumulation repeats until
    stable. Conflicts, missing packages and dependency cycles are
    defined errors. Offline: the pool is only what was given locally.
    """
    available: dict[str, list[Package]] = {}
    for pkg in pool:
        available.setdefault(pkg.name, []).append(pkg)
    for versions in available.values():
        versions.sort(key=lambda p: p.manifest["version_tuple"],
                      reverse=True)
    pinned: dict[str, Package] = {}
    for pkg in roots:
        if pkg.name in pinned and pinned[pkg.name].version != pkg.version:
            raise PkgError(
                f"conflicting explicit packages for {pkg.name}: "
                f"{pinned[pkg.name].version} and {pkg.version}")
        pinned[pkg.name] = pkg
        available.setdefault(pkg.name, [])
        if pkg not in available[pkg.name]:
            available[pkg.name].insert(0, pkg)

    chosen: dict[str, Package] = {}
    for _round in range(64):
        # Recompute constraints from roots + currently chosen packages
        # each round, so a downgraded choice drops its old constraints.
        constraints: dict[str, list[tuple[str, str]]] = {}

        def add(name: str, constraint: str, requirer: str) -> None:
            entry = (constraint, requirer)
            if entry not in constraints.setdefault(name, []):
                constraints[name].append(entry)

        for name, constraint in sorted(root_deps.items()):
            add(name, constraint, "project manifest")
        for pkg in roots:
            add(pkg.name, f"={pkg.version}", "command line")
        for pkg in chosen.values():
            for dep, constraint in sorted(
                    pkg.manifest["dependencies"].items()):
                add(dep, constraint, f"{pkg.name} {pkg.version}")
        next_chosen: dict[str, Package] = {}
        for name in sorted(constraints):
            cons = constraints[name]
            if name in pinned:
                candidate = pinned[name]
                bad = [(c, r) for c, r in cons
                       if not satisfies(candidate.manifest["version_tuple"],
                                        c, name)]
                if bad:
                    raise PkgError(
                        f"version conflict for {name}: pinned "
                        f"{candidate.version} does not satisfy "
                        + ", ".join(f"{c!r} (from {r})" for c, r in bad))
            else:
                options = [p for p in available.get(name, [])
                           if all(satisfies(p.manifest["version_tuple"], c,
                                            name) for c, _ in cons)]
                if not options:
                    if name not in available:
                        raise PkgError(
                            f"missing dependency {name!r} "
                            f"({', '.join(c for c, _ in cons)}): not among "
                            "the given sources or --from directory "
                            "(offline: no registry is consulted)")
                    raise PkgError(
                        f"version conflict for {name}: available "
                        f"{[p.version for p in available[name]]} satisfy "
                        "none of all constraints "
                        + ", ".join(f"{c!r} (from {r})" for c, r in cons))
                candidate = options[0]
            next_chosen[name] = candidate
        if next_chosen == chosen:
            break
        chosen = next_chosen
    else:
        raise PkgError("dependency resolution did not converge")

    # Cycle detection over the chosen graph (compiler import cycles are
    # also rejected, but a package cycle is refused here, up front).
    visiting: list[str] = []

    def visit(name: str) -> None:
        if name in visiting:
            cycle = visiting[visiting.index(name):] + [name]
            raise PkgError("dependency cycle: " + " -> ".join(cycle))
        visiting.append(name)
        for dep in sorted(chosen[name].manifest["dependencies"]):
            visit(dep)
        visiting.pop()

    for name in sorted(chosen):
        visit(name)
    return chosen


def _install_tree(project: Path, vendor: bool,
                  chosen: dict[str, Package]) -> dict:
    dest_root = _packages_dir(project, vendor)
    dest_root.mkdir(parents=True, exist_ok=True)
    # Stage everything first (hash verification included); only when
    # every package staged cleanly do we swap directories in, so a
    # refused package installs nothing.
    staged: dict[str, tuple[Path, dict]] = {}
    with tempfile.TemporaryDirectory(prefix=".staging-",
                                     dir=dest_root) as tmp:
        tmp_path = Path(tmp)
        for name in sorted(chosen):
            pkg = chosen[name]
            files = pkg.verified_files()
            manifest = pkg.packed_manifest(files)
            stage = tmp_path / name
            stage.mkdir()
            for rel, data in files.items():
                target = stage / rel
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(data)
            (stage / MANIFEST).write_text(
                json.dumps(manifest, indent=2, sort_keys=True) + "\n",
                encoding="utf-8")
            staged[name] = (stage, manifest)
        for name in sorted(staged):
            stage, _manifest = staged[name]
            dest = dest_root / name
            if dest.resolve().parent != dest_root.resolve():
                raise PkgError(f"refusing install outside {dest_root}: {name}")
            if dest.is_symlink():
                raise PkgError(f"refusing to replace symlink {dest}")
            if dest.exists():
                shutil.rmtree(dest)
            shutil.move(str(stage), str(dest))
    lock = {"version": 1, "packages": {}}
    lock_path = project / LOCKFILE
    if lock_path.is_file():
        try:
            old = json.loads(lock_path.read_text(encoding="utf-8"))
            if isinstance(old, dict) and isinstance(old.get("packages"), dict):
                lock["packages"] = old["packages"]
        except json.JSONDecodeError:
            raise PkgError(f"{lock_path}: malformed existing lockfile; "
                           "fix or delete it, refusing to overwrite blindly")
    for name in sorted(chosen):
        pkg = chosen[name]
        manifest = pkg.packed_manifest(pkg.verified_files())
        lock["packages"][name] = {
            "version": pkg.version,
            "entry": manifest["entry"],
            "dependencies": manifest["dependencies"],
            "installed_in": "vendor" if vendor else ".nod3/packages",
            "files": manifest["files"],
        }
    lock_path.write_text(json.dumps(lock, indent=2, sort_keys=True) + "\n",
                         encoding="utf-8")
    return lock


def cmd_install(args: argparse.Namespace) -> int:
    project = Path(args.project)
    project.mkdir(parents=True, exist_ok=True)
    roots = [Package(Path(s)) for s in args.sources]
    root_deps: dict[str, str] = {}
    if not roots:
        manifest_path = project / MANIFEST
        if not manifest_path.is_file():
            print("nod3pkg: install needs package sources, or a project "
                  f"{MANIFEST} declaring dependencies", file=sys.stderr)
            return 2
        project_manifest = _read_manifest_bytes(
            manifest_path.read_bytes(), str(project))
        root_deps = project_manifest["dependencies"]
        if not root_deps:
            print("nod3pkg: project manifest declares no dependencies",
                  file=sys.stderr)
            return 2
    pool = _scan_pool(Path(args.from_dir) if args.from_dir else None)
    chosen = resolve(roots, root_deps, pool)
    lock = _install_tree(project, args.vendor, chosen)
    dest = _packages_dir(project, args.vendor)
    for name in sorted(chosen):
        pkg = chosen[name]
        print(f"installed {name} {pkg.version} -> {dest / name}")
    print(f"lockfile {project / LOCKFILE} "
          f"({len(lock['packages'])} packages recorded)")
    return 0


def _load_lock(project: Path) -> dict:
    lock_path = project / LOCKFILE
    if not lock_path.is_file():
        raise PkgError(f"no lockfile {lock_path}: nothing installed here")
    try:
        lock = json.loads(lock_path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        raise PkgError(f"{lock_path}: malformed lockfile: {exc}") from exc
    if not isinstance(lock, dict) or not isinstance(lock.get("packages"), dict):
        raise PkgError(f"{lock_path}: malformed lockfile shape")
    return lock


def cmd_list(args: argparse.Namespace) -> int:
    project = Path(args.project)
    lock = _load_lock(project)
    for name in sorted(lock["packages"]):
        info = lock["packages"][name]
        where = info.get("installed_in", ".nod3/packages")
        present = (project / where / name).is_dir()
        print(f"{name} {info.get('version', '?')} "
              f"entry={info.get('entry', '?')} in {where}/"
              f"{'' if present else '  (MISSING on disk)'}")
    return 0


def _verify_project(project: Path, vendor: bool) -> int:
    lock = _load_lock(project)
    problems = 0
    for name in sorted(lock["packages"]):
        info = lock["packages"][name]
        where = info.get("installed_in",
                         "vendor" if vendor else ".nod3/packages")
        pkg_dir = project / where / name
        if not pkg_dir.is_dir():
            print(f"missing {name} {info.get('version')} at {pkg_dir}")
            problems += 1
            continue
        try:
            pkg = Package(pkg_dir)
            files = pkg.verified_files()
            recorded = info.get("files", {})
            actual = {rel: hashlib.sha256(data).hexdigest()
                      for rel, data in files.items()}
            if actual != recorded or pkg.version != info.get("version"):
                print(f"mismatch {name}: installed tree differs from "
                      f"{LOCKFILE}")
                problems += 1
            else:
                print(f"ok {name} {pkg.version} ({len(files)} files, "
                      "sha256 verified against lockfile)")
        except PkgError as exc:
            print(f"bad {name}: {exc}")
            problems += 1
    if problems:
        raise PkgError(f"{problems} installed package(s) failed verification")
    return 0


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(prog="nod3pkg", description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("pack", help="pack a package directory to .nod3pkg")
    p.add_argument("source")
    p.add_argument("-o", "--output")
    p.set_defaults(fn=cmd_pack)
    p = sub.add_parser("verify", help="verify hashes of packages/project")
    p.add_argument("sources", nargs="*")
    p.add_argument("--project")
    p.add_argument("--vendor", action="store_true")
    p.set_defaults(fn=cmd_verify)
    p = sub.add_parser("install", help="install packages (offline)")
    p.add_argument("sources", nargs="*")
    p.add_argument("--from", dest="from_dir",
                   help="local directory of .nod3pkg/package dirs "
                        "for dependency resolution (no network registry)")
    p.add_argument("--project", default=".")
    p.add_argument("--vendor", action="store_true",
                   help="install into vendor/ instead of .nod3/packages/")
    p.set_defaults(fn=cmd_install)
    p = sub.add_parser("list", help="list installed packages from lockfile")
    p.add_argument("--project", default=".")
    p.add_argument("--vendor", action="store_true")
    p.set_defaults(fn=cmd_list)
    args = parser.parse_args(argv[1:])
    try:
        return args.fn(args)
    except PkgError as exc:
        print(f"nod3pkg: error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
