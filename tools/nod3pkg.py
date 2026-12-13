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
    python tools/nod3pkg.py gen     schema.json --out DIR
                                    [--registry DIR --key FILE]
                                    [--project DIR]
    python tools/nod3pkg.py registry-keygen --key FILE
    python tools/nod3pkg.py publish <pkg.nod3pkg|dir> --registry DIR --key FILE
    python tools/nod3pkg.py registry-verify --registry DIR --key FILE
    python tools/nod3pkg.py install --registry DIR --key FILE [--project DIR]

Format and rules: PACKAGES.md. In short: a package is a directory (or a
zip archive with the .nod3pkg suffix) containing nod3-package.json
(name, semver version, entry module, dependencies with version
constraints) plus its files; the packed manifest records a SHA-256 per
file (canonical hash: SHA-256 over the bytes with CRLF/CR line
endings normalized to LF, so a Windows autocrlf checkout of the same
tree verifies identically; CI #25). Install verifies every hash
before accepting anything, resolves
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
import hmac
import json
import os
import re
import secrets
import shutil
import subprocess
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
MAX_ARCHIVE_BYTES = 40 * 1024 * 1024  # zip container over the caps above
MAX_ZIP_ENTRIES = MAX_FILES + 64      # files + directory entries
# Windows device names: a file called CON.n3 (or a CON/ directory)
# cannot be created on Windows at all, and trailing dots/spaces
# are silently stripped there, so two distinct package paths can
# collide on install. Refuse both shapes everywhere (blocco C).
WINDOWS_RESERVED = ({"con", "prn", "aux", "nul"} |
                    {f"com{i}" for i in range(1, 10)} |
                    {f"lpt{i}" for i in range(1, 10)})
EXCLUDE_DIRS = {".nod3", "vendor", "__pycache__", ".git"}


def file_digest(data: bytes) -> str:
    """Canonical per-file package hash: SHA-256 with CRLF and lone
    CR normalized to LF. Package files are text modules; the hash
    names the module text, not one platform's line endings, so
    manifests/lockfiles recorded on Linux verify on a Windows
    autocrlf checkout and vice versa. The compiler frontend
    (gp_sha256_file) implements the identical definition. Archive
    (.nod3pkg zip) hashes are NOT canonicalized: they stay raw-byte
    exact, since the archive is a binary artifact."""
    return hashlib.sha256(
        data.replace(b"\r\n", b"\n").replace(b"\r", b"\n")).hexdigest()


class PkgError(Exception):
    """Defined refusal: printed as `nod3pkg: error: ...`, exit 1."""


# ---------------------------------------------------------------- semver

def parse_version(text: object, what: str = "version") -> tuple[int, int, int]:
    if not isinstance(text, str):
        raise PkgError(f"{what} must be a string, got {type(text).__name__}")
    m = VERSION_RE.match(text)
    if m and any(len(g) > 18 for g in m.groups()):
        # A 5000-digit component crashed int() with a traceback
        # (Python conversion limit) instead of a defined refusal.
        raise PkgError(f"invalid {what} {text[:32]!r}...: "
                       "version component over 18 digits")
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
    for part in parts:
        if part != part.rstrip(". "):
            raise PkgError(
                f"unsafe {what}: {path!r} (trailing dot/space "
                "collides on Windows)")
        if part.split(".")[0].lower() in WINDOWS_RESERVED:
            raise PkgError(
                f"unsafe {what}: {path!r} (Windows reserved name)")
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
                # A.n3 and a.n3 are one file on Windows/macOS:
                # installing both would silently overwrite.
                if item.lower() in {x.lower() for x in seen}:
                    raise PkgError(
                        f"{origin}: case-insensitive file collision "
                        f"{item!r}")
                seen.add(item)
        elif isinstance(files, dict):  # packed manifest: path -> sha256
            lowered = set()
            for item, digest in files.items():
                safe_relpath(item, f"{origin} files entry")
                if item.lower() in lowered:
                    raise PkgError(
                        f"{origin}: case-insensitive file collision "
                        f"{item!r}")
                lowered.add(item.lower())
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
    except (UnicodeDecodeError, json.JSONDecodeError,
            RecursionError) as exc:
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
            if source.stat().st_size > MAX_ARCHIVE_BYTES:
                raise PkgError(
                    f"{source}: archive over {MAX_ARCHIVE_BYTES} bytes")
            try:
                self._zip = zipfile.ZipFile(source)
            except zipfile.BadZipFile as exc:
                raise PkgError(f"{source}: not a zip/.nod3pkg archive") from exc
            names = self._zip.namelist()
            if len(names) > MAX_ZIP_ENTRIES:
                raise PkgError(
                    f"{source}: over {MAX_ZIP_ENTRIES} archive entries")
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
        # Every component, not just the final file: a symlinked
        # subdirectory (link -> /elsewhere) with an explicit
        # files entry "link/secret.n3" packed files from outside
        # the package. The package root itself is the caller's
        # explicit path and may be a symlink.
        cursor = self.source
        for part in rel.split("/"):
            cursor = cursor / part
            if cursor.is_symlink():
                raise PkgError(
                    f"{self.source}: symlink refused: {rel!r}")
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
        lowered = [rel.lower() for rel in listing]
        if len(lowered) != len(set(lowered)):
            raise PkgError(
                f"{self.source}: case-insensitive file collision "
                "in package files")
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
                digest = file_digest(data)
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
            "files": {rel: file_digest(data)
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
    if out.is_symlink():
        raise PkgError(f"refusing to pack over symlink {out}")
    if source.is_dir():
        # Packing into the source dir as *.nod3pkg is fine (excluded
        # from the file list); packing over a listed package file
        # would destroy the source being packed.
        for rel in list(files) + [MANIFEST]:
            if out.resolve() == (source / rel).resolve():
                raise PkgError(
                    f"refusing to pack over package file {rel!r}")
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
        if entry.is_symlink():
            raise PkgError(
                f"--from pool entry is a symlink, refusing: {entry}")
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
    # Iterative DFS: a dependency chain longer than the Python
    # recursion limit crashed with a traceback, not a refusal.
    done: set[str] = set()
    for root_name in sorted(chosen):
        if root_name in done:
            continue
        stack: list[tuple[str, bool]] = [(root_name, False)]
        path: list[str] = []
        while stack:
            name, closing = stack.pop()
            if closing:
                path.pop()
                done.add(name)
                continue
            if name in path:
                cycle = path[path.index(name):] + [name]
                raise PkgError(
                    "dependency cycle: " + " -> ".join(cycle))
            if name in done:
                continue
            path.append(name)
            stack.append((name, True))
            for dep in sorted(
                    chosen[name].manifest["dependencies"],
                    reverse=True):
                stack.append((dep, False))
    return chosen


def _install_tree(project: Path, vendor: bool,
                  chosen: dict[str, Package],
                  graph_hashes: dict[str, str] | None = None) -> dict:
    dest_root = _packages_dir(project, vendor)
    # A symlinked vendor/ (or .nod3/, .nod3/packages/) redirected
    # the whole install outside the project, and a symlinked
    # lockfile was overwritten through the link. Refuse both,
    # like the existing per-package dest symlink refusal.
    cursor = project
    for part in dest_root.relative_to(project).parts:
        cursor = cursor / part
        if cursor.is_symlink():
            raise PkgError(
                f"refusing to install through symlink {cursor}")
    if (project / LOCKFILE).is_symlink():
        raise PkgError(
            f"refusing to overwrite lockfile symlink "
            f"{project / LOCKFILE}")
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
            if dest.is_file():
                raise PkgError(
                    f"refusing to replace non-directory {dest}")
            if dest.exists():
                shutil.rmtree(dest)
            shutil.move(str(stage), str(dest))
    lock = {"version": 1, "packages": {}}
    lock_path = project / LOCKFILE
    if lock_path.is_file():
        # Same validation as list/verify: hostile entries are not
        # carried forward into the new lockfile.
        try:
            lock["packages"] = _load_lock(project)["packages"]
        except PkgError as exc:
            raise PkgError(f"{exc}; fix or delete the lockfile, "
                           "refusing to overwrite blindly")
    for name in sorted(chosen):
        pkg = chosen[name]
        # Reuse the staged manifest: re-running verified_files()
        # here re-read and re-hashed every package (2x install I/O)
        # and, worse, recorded hashes of whatever the source had
        # become after the swap, not of the tree just installed.
        manifest = staged[name][1]
        lock["packages"][name] = {
            "version": pkg.version,
            "entry": manifest["entry"],
            "dependencies": manifest["dependencies"],
            "installed_in": "vendor" if vendor else ".nod3/packages",
            "files": manifest["files"],
        }
        if graph_hashes and name in graph_hashes:
            lock["packages"][name]["graph_hash"] = graph_hashes[name]
    lock_path.write_text(json.dumps(lock, indent=2, sort_keys=True) + "\n",
                         encoding="utf-8")
    return lock


def cmd_install(args: argparse.Namespace) -> int:
    project = Path(args.project)
    project.mkdir(parents=True, exist_ok=True)
    # A signed registry is verified before anything else: a tampered
    # index/archive is a refusal even if the install itself would
    # then be a usage error.
    index = None
    if getattr(args, "registry", None):
        if not args.key:
            print("nod3pkg: install --registry needs --key FILE "
                  "(the registry index is signed)", file=sys.stderr)
            return 2
        index = verify_registry(Path(args.registry), Path(args.key))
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
    graph_hashes = {} if index is not None else None
    if index is not None:
        pool = _scan_pool(Path(args.registry))
    else:
        pool = _scan_pool(Path(args.from_dir) if args.from_dir else None)
    chosen = resolve(roots, root_deps, pool)
    if graph_hashes is not None:
        # Record the exact version's graph hash, not any version's.
        graph_hashes = {
            name: index["packages"][name][pkg.version]["graph_hash"]
            for name, pkg in chosen.items()}
    lock = _install_tree(project, args.vendor, chosen, graph_hashes)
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
    except (json.JSONDecodeError, RecursionError) as exc:
        raise PkgError(f"{lock_path}: malformed lockfile: {exc}") from exc
    if not isinstance(lock, dict) or not isinstance(lock.get("packages"), dict):
        raise PkgError(f"{lock_path}: malformed lockfile shape")
    # Names/locations are joined into paths by list/verify: a
    # hostile lockfile ("../../x", installed_in "/etc") must not
    # turn verification into reading outside the project.
    for name, info in lock["packages"].items():
        if not NAME_RE.match(name) or not isinstance(info, dict):
            raise PkgError(f"{lock_path}: malformed lockfile entry "
                           f"{name!r}")
        if info.get("installed_in", ".nod3/packages") not in (
                "vendor", ".nod3/packages"):
            raise PkgError(f"{lock_path}: bad installed_in for "
                           f"{name!r}")
        parse_version(info.get("version"),
                      f"{lock_path} {name} version")
        files = info.get("files", {})
        if not isinstance(files, dict):
            raise PkgError(f"{lock_path}: bad files for {name!r}")
        for rel, digest in files.items():
            safe_relpath(rel, f"{lock_path} {name} file")
            if not isinstance(digest, str) or not SHA_RE.match(digest):
                raise PkgError(f"{lock_path}: bad sha256 for "
                               f"{name} {rel!r}")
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
            actual = {rel: file_digest(data)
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


# ------------------------------------------- generation + signed registry
# SUPERARE blocco 3: ecosystem without decades. A package is generated
# from a small schema/intent (functions with typed signatures and a
# body/expression, plus example tests), verified by the compiler and
# by running its tests, packed, and published to an offline registry
# directory whose index is HMAC-SHA256 signed and carries a hash
# graph (each entry hashes its files + its dependencies' graph
# hashes). Install --registry verifies signature, archive hashes and
# the graph before installing anything; the compiler then re-verifies
# module hashes against manifest+lockfile at import time. The key is
# a local file: this authenticates the registry to whoever holds the
# key, it is not a public PKI (declared in PACKAGES.md).

IDENT_RE = re.compile(r"^[a-z_][a-z0-9_]{0,62}$")
GEN_TYPES = {"int", "num", "bool", "str", "list", "map", "any", "nil"}
REGISTRY_INDEX = "index.json"


def _canonical(data: object) -> bytes:
    return json.dumps(data, sort_keys=True,
                      separators=(",", ":")).encode("utf-8")


def _graph_hash(name: str, version: str, files: dict,
                dep_graph: dict) -> str:
    return hashlib.sha256(_canonical({
        "name": name, "version": version, "files": files,
        "dependencies": dep_graph})).hexdigest()


def _read_key(key_path: Path) -> bytes:
    try:
        raw = key_path.read_text(encoding="utf-8").strip()
    except OSError as exc:
        raise PkgError(f"cannot read registry key {key_path}: {exc}")
    try:
        key = bytes.fromhex(raw)
    except ValueError:
        raise PkgError(f"registry key {key_path} is not hex "
                       "(create one with registry-keygen)")
    if len(key) < 16:
        raise PkgError(f"registry key {key_path} too short (<16 bytes)")
    return key


def _sign_index(index: dict, key: bytes) -> str:
    body = {k: v for k, v in index.items() if k != "signature"}
    return hmac.new(key, _canonical(body), hashlib.sha256).hexdigest()


def _load_index(registry: Path) -> dict:
    path = registry / REGISTRY_INDEX
    if not path.is_file():
        return {"version": 1, "packages": {}}
    try:
        index = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError, RecursionError) as exc:
        raise PkgError(f"{path}: malformed registry index: {exc}")
    if not isinstance(index, dict) or \
            not isinstance(index.get("packages"), dict):
        raise PkgError(f"{path}: malformed registry index shape")
    return index


def verify_registry(registry: Path, key_path: Path) -> dict:
    """Verify signature, every archive hash, manifest/file hashes and
    the dependency hash graph. Returns the verified index."""
    if not registry.is_dir():
        raise PkgError(f"registry directory not found: {registry}")
    key = _read_key(key_path)
    index = _load_index(registry)
    signature = index.get("signature")
    if not isinstance(signature, str) or \
            not hmac.compare_digest(signature, _sign_index(index, key)):
        raise PkgError(
            f"{registry}: registry index signature mismatch "
            "(tampered index or wrong key); refusing registry")
    # Graph hashes first (dependencies before dependents, cycle-safe).
    computed: dict[tuple[str, str], str] = {}

    def graph_of(name: str, version: str, stack: tuple) -> str:
        if len(stack) > 512:
            raise PkgError("registry dependency chain too deep")
        if (name, version) in computed:
            return computed[(name, version)]
        if (name, version) in stack:
            raise PkgError("registry dependency cycle: " +
                           " -> ".join(n for n, _ in stack + ((name, version),)))
        versions = index["packages"].get(name)
        if not isinstance(versions, dict) or version not in versions:
            raise PkgError(
                f"registry graph: {name} {version} is not in the index")
        info = versions[version]
        dep_graph = {}
        for dep, dep_version in sorted(
                info.get("resolved_dependencies", {}).items()):
            dep_graph[dep] = graph_of(dep, dep_version,
                                      stack + ((name, version),))
        digest = _graph_hash(name, version, info.get("files", {}),
                             dep_graph)
        if digest != info.get("graph_hash"):
            raise PkgError(
                f"registry graph hash mismatch for {name} {version} "
                "(index does not match its own hash graph)")
        computed[(name, version)] = digest
        return digest

    for name in sorted(index["packages"]):
        for version in sorted(index["packages"][name]):
            info = index["packages"][name][version]
            graph_of(name, version, ())
            archive_name = info.get("archive", "")
            if not isinstance(archive_name, str) or \
                    "/" in archive_name or "\\" in archive_name or \
                    archive_name in ("", ".", ".."):
                raise PkgError(
                    f"registry archive name unsafe for "
                    f"{name} {version}: {archive_name!r}")
            archive = registry / archive_name
            if not archive.is_file():
                raise PkgError(f"registry archive missing: {archive}")
            if archive.stat().st_size > MAX_ARCHIVE_BYTES:
                raise PkgError(
                    f"registry archive over {MAX_ARCHIVE_BYTES} "
                    f"bytes: {archive}")
            digest = hashlib.sha256(archive.read_bytes()).hexdigest()
            if digest != info.get("archive_sha256"):
                raise PkgError(
                    f"registry archive sha256 mismatch for "
                    f"{name} {version} (tampered archive); refusing")
            pkg = Package(archive)
            files = pkg.verified_files()  # per-file hashes vs manifest
            actual = {rel: file_digest(data)
                      for rel, data in sorted(files.items())}
            if pkg.name != name or pkg.version != version or \
                    actual != info.get("files"):
                raise PkgError(
                    f"registry entry {name} {version} does not match "
                    "the archive manifest/files; refusing")
    return index


def cmd_registry_keygen(args: argparse.Namespace) -> int:
    key_path = Path(args.key)
    if key_path.exists() or key_path.is_symlink():
        raise PkgError(f"key file already exists: {key_path} "
                       "(refusing to overwrite a signing key)")
    key_path.parent.mkdir(parents=True, exist_ok=True)
    try:
        fd = os.open(key_path, os.O_CREAT | os.O_EXCL | os.O_WRONLY,
                     0o600)
    except FileExistsError:
        raise PkgError(f"key file already exists: {key_path} "
                       "(refusing to overwrite a signing key)")
    with os.fdopen(fd, "w", encoding="utf-8") as fh:
        fh.write(secrets.token_hex(32) + "\n")
    try:
        os.chmod(key_path, 0o600)
    except OSError:
        pass
    print(f"registry key written to {key_path} (keep it private; "
          "whoever holds it can sign the registry)")
    return 0


def _publish(pkg: Package, registry: Path, key_path: Path) -> dict:
    """Pack (deterministically) into the registry and re-sign the
    index with the updated hash graph. Dependencies must already be
    published at a version satisfying the constraint: the graph hash
    names exact dependency versions, never a floating constraint."""
    key = _read_key(key_path)
    registry.mkdir(parents=True, exist_ok=True)
    index = _load_index(registry)
    if index["packages"] and index.get("signature") != \
            _sign_index(index, key):
        raise PkgError(f"{registry}: existing index signature "
                       "mismatch; refusing to publish over it")
    files = pkg.verified_files()
    file_hashes = {rel: file_digest(data)
                   for rel, data in sorted(files.items())}
    resolved = {}
    for dep, constraint in sorted(pkg.manifest["dependencies"].items()):
        versions = index["packages"].get(dep, {})
        candidates = [v for v in versions
                      if satisfies(parse_version(v), constraint, dep)]
        if not candidates:
            raise PkgError(
                f"cannot publish {pkg.name}: dependency {dep} "
                f"{constraint!r} is not in the registry yet "
                "(publish dependencies first; the graph hash pins "
                "exact versions)")
        resolved[dep] = max(candidates, key=parse_version)
    dep_graph = {dep: index["packages"][dep][ver]["graph_hash"]
                 for dep, ver in sorted(resolved.items())}
    archive_name = f"{pkg.name}-{pkg.version}.nod3pkg"
    archive_path = registry / archive_name
    if archive_path.is_symlink() or \
            (registry / (REGISTRY_INDEX + ".tmp")).is_symlink():
        raise PkgError(
            f"refusing to publish through a symlink in {registry}")
    manifest = pkg.packed_manifest(files)
    with zipfile.ZipFile(archive_path, "w", zipfile.ZIP_DEFLATED) as zf:
        stamp = zipfile.ZipInfo(MANIFEST, date_time=(1980, 1, 1, 0, 0, 0))
        stamp.external_attr = 0o644 << 16
        zf.writestr(stamp, json.dumps(manifest, indent=2, sort_keys=True)
                    + "\n")
        for rel in sorted(files):
            info = zipfile.ZipInfo(rel, date_time=(1980, 1, 1, 0, 0, 0))
            info.external_attr = 0o644 << 16
            zf.writestr(info, files[rel])
    entry = {
        "archive": archive_name,
        "archive_sha256": hashlib.sha256(
            archive_path.read_bytes()).hexdigest(),
        "entry": manifest["entry"],
        "dependencies": manifest["dependencies"],
        "resolved_dependencies": resolved,
        "files": file_hashes,
        "graph_hash": _graph_hash(pkg.name, pkg.version, file_hashes,
                                  dep_graph),
    }
    index["packages"].setdefault(pkg.name, {})[pkg.version] = entry
    index["signature"] = _sign_index(index, key)
    tmp = registry / (REGISTRY_INDEX + ".tmp")
    tmp.write_text(json.dumps(index, indent=2, sort_keys=True) + "\n",
                   encoding="utf-8")
    os.replace(tmp, registry / REGISTRY_INDEX)
    return entry


def cmd_publish(args: argparse.Namespace) -> int:
    entry = _publish(Package(Path(args.source)), Path(args.registry),
                     Path(args.key))
    print(f"published {args.source} -> {args.registry}/"
          f"{entry['archive']} graph={entry['graph_hash'][:16]}... "
          "(index re-signed)")
    return 0


def cmd_registry_verify(args: argparse.Namespace) -> int:
    index = verify_registry(Path(args.registry), Path(args.key))
    total = sum(len(v) for v in index["packages"].values())
    print(f"ok registry {args.registry}: {total} package version(s), "
          "signature + archive hashes + hash graph verified")
    return 0


def _gen_literal(value: object) -> str:
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, float) and value != value or \
            isinstance(value, float) and value in (float("inf"),
                                                   float("-inf")):
        raise PkgError("gen: test expect must be finite")
    if isinstance(value, (int, float)):
        return repr(value)
    if isinstance(value, str):
        return json.dumps(value)
    raise PkgError(f"gen: test expect must be a number/bool/string, "
                   f"got {type(value).__name__}")


def cmd_gen(args: argparse.Namespace) -> int:
    """Generate a package from a schema/intent JSON, verify it with
    the compiler + its own tests, optionally publish + install it.
    One command from intent to an installed, hash-verified package."""
    schema_path = Path(args.schema)
    try:
        schema = json.loads(schema_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError, RecursionError) as exc:
        raise PkgError(f"{schema_path}: cannot read schema: {exc}")
    if not isinstance(schema, dict):
        raise PkgError("gen: schema must be a JSON object")
    unknown = set(schema) - {"name", "version", "description", "intent",
                             "dependencies", "functions", "tests"}
    if unknown:
        raise PkgError(f"gen: unknown schema keys: {sorted(unknown)}")
    name = schema.get("name")
    if not isinstance(name, str) or not NAME_RE.match(name):
        raise PkgError(f"gen: invalid package name {name!r}")
    version = ".".join(str(v) for v in parse_version(
        schema.get("version", "0.1.0"), "gen version"))
    intent = schema.get("intent", "")
    description = schema.get("description", intent)
    if not isinstance(intent, str) or not isinstance(description, str):
        raise PkgError("gen: intent/description must be strings")
    deps = schema.get("dependencies", {})
    if not isinstance(deps, dict):
        raise PkgError("gen: dependencies must be an object")
    for dep, constraint in deps.items():
        if not NAME_RE.match(dep) or dep == name:
            raise PkgError(f"gen: invalid dependency {dep!r}")
        _constraint_clauses(constraint, f"gen dependency {dep}")
    functions = schema.get("functions")
    if not isinstance(functions, list) or not functions:
        raise PkgError("gen: functions must be a non-empty list")
    seen = set()
    # Intent/doc are prose placed in #-comments: a newline in them
    # injected arbitrary top-level code into the generated module
    # (past the body import/capabilities refusal). Flatten them.
    def _comment(text: str) -> str:
        return " ".join(text.splitlines())
    intent = _comment(intent)
    module_lines = [f"# {name} {version} - generated by nod3pkg gen "
                    "from a schema/intent.", f"# Intent: {intent}"]
    for dep in sorted(deps):
        module_lines.append(f'import "pkg:{dep}";')
    spec_lines = [f"# {name} {version} (mini-spec)", "",
                  f"Intent: {intent}", "",
                  f'Import: `import "pkg:{name}";`', "", "## Functions"]
    for fn in functions:
        if not isinstance(fn, dict) or set(fn) - {
                "name", "params", "returns", "expr", "body", "doc"}:
            raise PkgError(f"gen: bad function entry: {fn!r}")
        fname = fn.get("name")
        if not isinstance(fname, str) or not IDENT_RE.match(fname) \
                or fname in seen:
            raise PkgError(f"gen: invalid/duplicate function {fname!r}")
        seen.add(fname)
        params = fn.get("params", [])
        if not isinstance(params, list):
            raise PkgError(f"gen: {fname} params must be a list")
        sig_parts = []
        for param in params:
            if not (isinstance(param, list) and len(param) == 2 and
                    isinstance(param[0], str) and
                    IDENT_RE.match(param[0]) and param[1] in GEN_TYPES):
                raise PkgError(f"gen: {fname} bad param {param!r} "
                               f"(types: {sorted(GEN_TYPES)})")
            sig_parts.append(f"{param[0]}: {param[1]}")
        returns = fn.get("returns", "any")
        if returns not in GEN_TYPES:
            raise PkgError(f"gen: {fname} bad returns {returns!r}")
        expr, body = fn.get("expr"), fn.get("body")
        if bool(expr) == bool(body) or \
                not isinstance(expr or body, str):
            raise PkgError(f"gen: {fname} needs exactly one of "
                           "expr/body (NOD3 code)")
        code = expr or body
        # Generated packages are pure: no imports/capabilities/native
        # smuggled through a body; dependencies are declared above.
        if re.search(r"\b(import|capabilities|intent|native)\b", code):
            raise PkgError(f"gen: {fname} body may not declare "
                           "import/capabilities/intent/native")
        doc = fn.get("doc", "")
        if not isinstance(doc, str):
            raise PkgError(f"gen: {fname} doc must be a string")
        if doc:
            module_lines.append(f"# {_comment(doc)}")
        module_lines.append(
            f"fn {fname}({', '.join(sig_parts)}) -> {returns} {{")
        if expr:
            module_lines.append(f"    return {expr};")
        else:
            for line in body.strip().splitlines():
                module_lines.append("    " + line.rstrip())
        module_lines.append("}")
        spec_lines.append(
            f"- `{fname}({', '.join(sig_parts)}) -> {returns}`"
            + (f" - {doc}" if doc else ""))
    tests = schema.get("tests", [])
    if not isinstance(tests, list):
        raise PkgError("gen: tests must be a list")
    test_lines = [f"# {name} tests - generated; run: "
                  "python tools/nod3.py run test.n3",
                  'import "main.n3";', "fn main() -> int {"]
    spec_lines += ["", "## Verified examples"]
    for i, test in enumerate(tests):
        if not isinstance(test, dict) or set(test) != {"call", "expect"} \
                or not isinstance(test["call"], str):
            raise PkgError(f"gen: bad test entry: {test!r}")
        if re.search(r"\b(import|capabilities|intent|native)\b",
                     test["call"]):
            raise PkgError("gen: test call may not declare "
                           "import/capabilities/intent/native")
        test_lines.append(
            f"    assert({test['call']} == "
            f"{_gen_literal(test['expect'])});")
        spec_lines.append(f"- `{test['call']}` == "
                          f"`{json.dumps(test['expect'])}`")
    test_lines.append(f'    print("PASS {name} {len(tests)} tests");')
    test_lines.append("    return 0;")
    test_lines.append("}")
    spec_lines += ["", "Generated + compiler/test-verified by "
                   "`nod3pkg gen`; hashes in the packed manifest, "
                   "the signed registry index and the project "
                   "lockfile; the compiler re-verifies at import."]
    out = Path(args.out)
    if out.exists() and any(out.iterdir()) and not args.force:
        raise PkgError(f"gen: output directory not empty: {out} "
                       "(--force to overwrite generated files)")
    out.mkdir(parents=True, exist_ok=True)
    for generated in ("main.n3", "test.n3", "SPEC.md", MANIFEST):
        if (out / generated).is_symlink():
            raise PkgError(
                f"gen: refusing to write through symlink "
                f"{out / generated}")
    (out / "main.n3").write_text("\n".join(module_lines) + "\n",
                                 encoding="utf-8")
    (out / "test.n3").write_text("\n".join(test_lines) + "\n",
                                 encoding="utf-8")
    (out / "SPEC.md").write_text("\n".join(spec_lines) + "\n",
                                 encoding="utf-8")
    manifest = {"name": name, "version": version, "entry": "main.n3",
                "description": description, "dependencies": deps,
                "files": ["main.n3", "test.n3", "SPEC.md"]}
    (out / MANIFEST).write_text(
        json.dumps(manifest, indent=2, sort_keys=True) + "\n",
        encoding="utf-8")
    if deps:
        if not args.registry or not args.key:
            raise PkgError("gen: schema dependencies need "
                           "--registry/--key so the generated tests "
                           "can resolve pkg: imports")
        index = verify_registry(Path(args.registry), Path(args.key))
        pool = _scan_pool(Path(args.registry))
        chosen = resolve([], deps, pool)
        _install_tree(out, False, chosen, {
            n: index["packages"][n][pkg.version]["graph_hash"]
            for n, pkg in chosen.items()})
    # Verify with the real compiler and by running the tests: a
    # generated package that does not compile/pass is a defined
    # refusal and is never published or installed.
    root = Path(__file__).resolve().parents[1]
    env = {**os.environ, "NOD3_HOME": str(root)}
    for cmd in (["check", str(out / "test.n3")],
                ["run", str(out / "test.n3")]):
        proc = subprocess.run(
            [sys.executable, str(root / "tools" / "nod3.py"), *cmd],
            capture_output=True, text=True, env=env, timeout=120)
        if proc.returncode != 0:
            raise PkgError(
                f"gen: generated package failed compiler/test "
                f"verification ({' '.join(cmd)}):\n"
                f"{proc.stdout}{proc.stderr}".strip())
    print(f"generated {name} {version} -> {out} "
          f"(module+mini-spec+{len(tests)} tests, compiler-verified)")
    if args.registry:
        if not args.key:
            raise PkgError("gen --registry needs --key FILE")
        entry = _publish(Package(out), Path(args.registry),
                         Path(args.key))
        print(f"published -> {args.registry}/{entry['archive']} "
              f"graph={entry['graph_hash'][:16]}... (index re-signed)")
    if args.project:
        if not args.registry:
            raise PkgError("gen --project needs --registry/--key "
                           "(install comes from the signed registry)")
        # Install by name through the registry pool, pinned exact.
        project = Path(args.project)
        project.mkdir(parents=True, exist_ok=True)
        index = verify_registry(Path(args.registry), Path(args.key))
        pool = _scan_pool(Path(args.registry))
        chosen = resolve([], {name: f"={version}"}, pool)
        graph_hashes = {
            n: index["packages"][n][pkg.version]["graph_hash"]
            for n, pkg in chosen.items()}
        _install_tree(project, False, chosen, graph_hashes)
        print(f"installed {name} {version} -> "
              f"{project}/.nod3/packages/{name} "
              f"(lockfile {project}/{LOCKFILE})")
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
    p.add_argument("--registry",
                   help="signed offline registry directory "
                        "(verified before install)")
    p.add_argument("--key", help="registry signing key file")
    p.set_defaults(fn=cmd_install)
    p = sub.add_parser("gen", help="generate+verify a package from "
                                   "a schema/intent JSON")
    p.add_argument("schema")
    p.add_argument("--out", required=True)
    p.add_argument("--force", action="store_true")
    p.add_argument("--registry")
    p.add_argument("--key")
    p.add_argument("--project",
                   help="also install into this project from the registry")
    p.set_defaults(fn=cmd_gen)
    p = sub.add_parser("registry-keygen", help="create a registry key")
    p.add_argument("--key", required=True)
    p.set_defaults(fn=cmd_registry_keygen)
    p = sub.add_parser("publish", help="publish to a signed offline "
                                       "registry")
    p.add_argument("source")
    p.add_argument("--registry", required=True)
    p.add_argument("--key", required=True)
    p.set_defaults(fn=cmd_publish)
    p = sub.add_parser("registry-verify",
                       help="verify a signed offline registry")
    p.add_argument("--registry", required=True)
    p.add_argument("--key", required=True)
    p.set_defaults(fn=cmd_registry_verify)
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
