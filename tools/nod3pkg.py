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
    python tools/nod3pkg.py registry-keygen --key FILE [--signing ed25519]
    python tools/nod3pkg.py publish <pkg.nod3pkg|dir> --registry DIR --key FILE
    python tools/nod3pkg.py registry-verify --registry DIR --key FILE
    python tools/nod3pkg.py install --registry DIR --key FILE [--project DIR]
    python tools/nod3pkg.py registry init DIR [--key FILE]
                                    [--signing hmac|ed25519] [--name NAME]
    python tools/nod3pkg.py registry add|publish <pkg> --registry DIR --key FILE
    python tools/nod3pkg.py registry search [QUERY] --registry DIR [--key FILE]
    python tools/nod3pkg.py registry list|info NAME --registry DIR [--key FILE]
    python tools/nod3pkg.py registry install NAME[@CONSTRAINT] [...]
                                    --registry DIR --key FILE [--project DIR]
    python tools/nod3pkg.py registry yank|deprecate NAME [VERSION]
                                    --registry DIR --key FILE [--reason TEXT]
    python tools/nod3pkg.py registry export --registry DIR --key FILE -o BUNDLE
    python tools/nod3pkg.py registry import BUNDLE --registry DIR --key FILE
    python tools/nod3pkg.py install --locked --registry DIR --key FILE
    python tools/nod3pkg.py registry serve --registry DIR --key FILE.pub
                                    [--host 0.0.0.0 --port 8765 --token T]
                                    # self-hosted read-only HTTP registry
    python tools/nod3pkg.py registry use http://host:8765 --key FILE.pub
                                    # record it for this project once;
                                    # then search/install/verify need no
                                    # --registry/--key flags (credential
                                    # stays in $NOD3PKG_TOKEN)
    python tools/nod3pkg.py registry fingerprint --key FILE.pub

Every command accepts --json (machine-readable result on stdout;
errors as {"ok": false, "error": {code, message, repair, detail}}).
Install scripts are never executed: package files are data, the only
code that runs is NOD3 modules the program imports.

Format and rules: docs/PACKAGES.md. In short: a package is a directory (or a
zip archive with the .nod3pkg suffix) containing nod3-package.json
(name, semver version, entry module, dependencies with version
constraints) plus its files; the packed manifest records a SHA-256 per
file (canonical hash: SHA-256 over the bytes with CRLF/CR line
endings normalized to LF, so a Windows autocrlf checkout of the same
tree verifies identically; CI #25). Install verifies every hash
before accepting anything, resolves
transitive dependencies from the local sources given on the command
line, a local --from directory, a signed local registry, or the same
registry served read-only over HTTP on a LAN (registry serve; the
signed index is verified before any archive is downloaded, so the
server is transport, never a trust root),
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
import unicodedata
import urllib.parse
import zipfile
# http.server / urllib.request are imported lazily by serve / HTTP
# fetch (blocco D): they drag in email.parser/ssl/html and cost
# ~half the CLI startup, which every local command used to pay.
from pathlib import Path

MANIFEST = "nod3-package.json"
LOCKFILE = "nod3.lock.json"
NAME_RE = re.compile(r"^[a-z0-9][a-z0-9_-]{0,63}\Z")
VERSION_RE = re.compile(r"^([0-9]+)\.([0-9]+)\.([0-9]+)\Z")
SHA_RE = re.compile(r"^[0-9a-f]{64}\Z")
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
# Package names that would collide with the language/tool itself or
# with Windows devices (the install dir is the package name).
RESERVED_NAMES = ({"std", "nod3", "nod3pkg", "pkg", "core", "vendor",
                   "registry", "index"} | WINDOWS_RESERVED)
MAX_INDEX_BYTES = 16 * 1024 * 1024
MAX_REGISTRY_VERSIONS = 10000
MAX_BUNDLE_BYTES = 1024 * 1024 * 1024        # mirror bundle container
MAX_BUNDLE_ENTRIES = MAX_REGISTRY_VERSIONS + 8
MAX_BUNDLE_UNCOMPRESSED = 1024 * 1024 * 1024
RESOLVE_NODE_BUDGET = 10000
JSON_MODE = False
LAST_WARNINGS: list[str] = []


def _clean_text(text: object) -> str:
    return "".join(ch if ch == "\t" or ord(ch) >= 32 and ord(ch) != 127
                   else "?" for ch in str(text))


def warn(message: str) -> None:
    LAST_WARNINGS.append(message)
    if not JSON_MODE:
        print(f"nod3pkg: warning: {message}", file=sys.stderr)


def emit(result: dict, human: list[str]) -> int:
    """One result, two renderings: --json object or human lines."""
    if LAST_WARNINGS:
        result = {**result, "warnings": list(LAST_WARNINGS)}
    if JSON_MODE:
        print(json.dumps({"ok": True, **result}, indent=2,
                         sort_keys=True))
    else:
        for line in human:
            print(line)
    return 0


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
    """Defined refusal: printed as `nod3pkg: error: ...`, exit 1.

    Carries a stable machine-readable `code`, a `repair` list of
    concrete next actions (strings for humans, dicts when an agent
    can act on them) and structured `detail`. With --json the whole
    refusal is one JSON object; without, message + `repair:` lines.
    """

    def __init__(self, message: str, code: str = "refused",
                 repair: list | None = None,
                 detail: dict | None = None):
        super().__init__(message)
        self.code = code
        self.repair = repair or []
        self.detail = detail or {}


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
        m = re.match(r"^(>=|<=|>|<|==|=|\^|~)?\s*([0-9]+\.[0-9]+\.[0-9]+)\Z", part)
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
    if any(ord(ch) < 32 or ord(ch) == 127 for ch in path):
        raise PkgError(f"unsafe {what}: {path!r} (control character)")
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
    if name in RESERVED_NAMES:
        raise PkgError(
            f"{origin}: package name {name!r} is reserved "
            "(collides with the language/tool or a Windows device)",
            code="reserved_name",
            repair=[{"action": "rename_package", "package": name}])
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
        if dep_name in RESERVED_NAMES:
            raise PkgError(
                f"{origin}: dependency name {dep_name!r} is reserved",
                code="reserved_name")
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
            # Zip-bomb caps on the *declared* sizes, before any entry
            # is decompressed: a tiny archive may not declare (and
            # then expand to) more than the package caps.
            declared_total = 0
            for info in self._zip.infolist():
                safe_relpath(info.filename.rstrip("/"),
                             f"{source} archive entry")
                if info.flag_bits & 0x1:
                    raise PkgError(
                        f"{source}: encrypted entry refused: "
                        f"{info.filename!r}")
                declared_total += info.file_size
                if info.filename != MANIFEST and \
                        info.file_size > MAX_FILE_BYTES:
                    raise PkgError(
                        f"{source}: file too large: {info.filename!r} "
                        f"(declared {info.file_size} bytes)")
                mode = info.external_attr >> 16
                if mode and (mode & 0o170000) == 0o120000:
                    raise PkgError(
                        f"{source}: symlink entry refused: {info.filename!r}")
            if declared_total > MAX_TOTAL_BYTES + MAX_MANIFEST_BYTES:
                raise PkgError(
                    f"{source}: archive declares {declared_total} "
                    f"uncompressed bytes, over the "
                    f"{MAX_TOTAL_BYTES}-byte package cap (zip-bomb "
                    "refusal, nothing decompressed)",
                    code="archive_too_large")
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
        lowered = [unicodedata.normalize("NFC", rel).lower()
                   for rel in listing]
        if len(lowered) != len(set(lowered)):
            raise PkgError(
                f"{self.source}: case/normalisation-insensitive "
                "file collision in package files")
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
    return emit(
        {"packed": {"name": pkg.name, "version": pkg.version,
                    "files": len(files), "archive": str(out),
                    "sha256": hashlib.sha256(
                        out.read_bytes()).hexdigest()}},
        [f"packed {pkg.name} {pkg.version} "
         f"({len(files)} files) -> {out}"])


def cmd_verify(args: argparse.Namespace) -> int:
    if args.project:
        return _verify_project(Path(args.project), args.vendor)
    if not args.sources:
        print("nod3pkg: verify needs a package or --project", file=sys.stderr)
        return 2
    results, human = [], []
    for source in args.sources:
        pkg = Package(Path(source))
        files = pkg.verified_files()
        hashed = isinstance(pkg.manifest["files"], dict)
        results.append({"name": pkg.name, "version": pkg.version,
                        "files": len(files),
                        "sha256_verified": hashed,
                        "source": source})
        human.append(
            f"ok {pkg.name} {pkg.version} ({len(files)} files, "
            f"{'sha256 verified' if hashed else 'source dir, no hashes yet'})"
            f" {source}")
    return emit({"verified": results}, human)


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
            pool: list[Package],
            excluded: frozenset = frozenset(),
            source_label: str = "the given sources or --from directory "
                                "(offline: no registry is consulted)"
            ) -> dict[str, Package]:
    """Pick one version per package satisfying every constraint.

    Backtracking search (highest versions first, most-constrained
    package first): if the highest version of a dependency drags in
    an unsatisfiable constraint, lower versions are tried before
    giving up - the old greedy accumulation could refuse a solvable
    graph. Explicit root packages are pinned to the exact source
    given. `excluded` holds (name, version) pairs that must not be
    newly selected (yanked registry versions); an exact `=version`
    constraint still selects them, which is how an existing lockfile
    keeps installing. Conflicts/missing/cycles are defined errors
    carrying the constraints, their requirers, the available versions
    and machine-readable repairs. Offline: the pool is only what was
    given locally. Search is node-budgeted so a hostile graph cannot
    make resolution exponential.
    """
    available: dict[str, list[Package]] = {}
    for pkg in pool:
        available.setdefault(pkg.name, []).append(pkg)
    pinned: dict[str, Package] = {}
    for pkg in roots:
        if pkg.name in pinned and pinned[pkg.name].version != pkg.version:
            raise PkgError(
                f"conflicting explicit packages for {pkg.name}: "
                f"{pinned[pkg.name].version} and {pkg.version}",
                code="version_conflict",
                repair=[{"action": "drop_one_explicit_package",
                         "package": pkg.name}])
        pinned[pkg.name] = pkg
        available.setdefault(pkg.name, [])
        if pkg not in available[pkg.name]:
            available[pkg.name].insert(0, pkg)
    for name, versions in available.items():
        # Same name+version from two sources with different content
        # is a collision, not a choice: refuse instead of picking
        # whichever came first.
        by_version: dict[str, Package] = {}
        deduped = []
        for pkg in versions:
            other = by_version.get(pkg.version)
            if other is not None:
                mine, theirs = pkg.manifest["files"], \
                    other.manifest["files"]
                if isinstance(mine, dict) and isinstance(theirs, dict) \
                        and mine != theirs:
                    raise PkgError(
                        f"package collision: {name} {pkg.version} "
                        f"exists with different content at "
                        f"{other.source} and {pkg.source}",
                        code="package_collision",
                        repair=[{"action": "remove_one_source",
                                 "package": name,
                                 "version": pkg.version}])
                continue
            by_version[pkg.version] = pkg
            deduped.append(pkg)
        deduped.sort(key=lambda p: p.manifest["version_tuple"],
                     reverse=True)
        available[name] = deduped

    def exact_pin(cons: list[tuple[str, str]], version: str) -> bool:
        return any(c.strip() in (f"={version}", f"=={version}",
                                 version) for c, _ in cons)

    failures: list[tuple[int, PkgError]] = []
    nodes = [0]

    def conflict(name: str, cons: list[tuple[str, str]],
                 depth: int) -> None:
        versions = [p.version for p in available.get(name, [])]
        cons_text = ", ".join(f"{c!r} (from {r})" for c, r in cons)
        detail = {"package": name,
                  "constraints": [{"constraint": c, "from": r}
                                  for c, r in cons],
                  "available": versions}
        if name not in available:
            failures.append((depth, PkgError(
                f"missing dependency {name!r} "
                f"({', '.join(c for c, _ in cons)}): not among "
                f"{source_label}",
                code="missing_dependency",
                repair=[{"action": "provide_package", "package": name,
                         "constraints": [c for c, _ in cons]},
                        "publish it to the registry or add its "
                        ".nod3pkg to the local sources, then retry"],
                detail=detail)))
        elif all((name, v) in excluded and not exact_pin(cons, v)
                 for v in versions):
            failures.append((depth, PkgError(
                f"version conflict for {name}: every available "
                f"version {versions} is yanked and none is pinned "
                f"exactly; constraints {cons_text}",
                code="yanked",
                repair=[{"action": "pin_exact_version",
                         "package": name, "versions": versions},
                        {"action": "unyank", "package": name}],
                detail=detail)))
        else:
            failures.append((depth, PkgError(
                f"version conflict for {name}: available {versions} "
                f"satisfy none of all constraints {cons_text}",
                code="version_conflict",
                repair=[{"action": "relax_constraint",
                         "package": name,
                         "constraints": detail["constraints"]},
                        {"action": "provide_version",
                         "package": name,
                         "constraints": [c for c, _ in cons]}],
                detail=detail)))

    def search(chosen: dict[str, Package],
               constraints: dict[str, list[tuple[str, str]]]
               ) -> dict[str, Package] | None:
        nodes[0] += 1
        if len(chosen) > 512:
            raise PkgError(
                "dependency graph over 512 packages; refusing "
                "(split the project or pin a smaller graph)",
                code="resolution_budget",
                repair=[{"action": "pin_exact_versions"}])
        if nodes[0] > RESOLVE_NODE_BUDGET:
            raise PkgError(
                "dependency resolution exceeded its search budget "
                f"({RESOLVE_NODE_BUDGET} nodes); pin exact versions "
                "in the project manifest to shrink the graph",
                code="resolution_budget",
                repair=[{"action": "pin_exact_versions"}])
        # A constraint added after a package was chosen can
        # invalidate the choice: that is a dead branch, backtrack.
        for name, pkg in chosen.items():
            bad = [(c, r) for c, r in constraints.get(name, [])
                   if not satisfies(pkg.manifest["version_tuple"],
                                    c, name)]
            if bad:
                conflict(name, constraints[name], len(chosen))
                return None
        pending = [n for n in constraints if n not in chosen]
        if not pending:
            # Cycle check on the complete graph; a cycle kills this
            # branch (another version may break it), not the search.
            cycle = _find_cycle(chosen)
            if cycle:
                failures.append((len(chosen), PkgError(
                    "dependency cycle: " + " -> ".join(cycle),
                    code="dependency_cycle",
                    repair=[{"action": "break_cycle",
                             "cycle": cycle}],
                    detail={"cycle": cycle})))
                return None
            return chosen
        # Most-constrained first (fewest candidates), name tie-break:
        # deterministic, and conflicts surface before deep choices.
        def candidates(name: str) -> list[Package]:
            cons = constraints[name]
            if name in pinned:
                pkg = pinned[name]
                return [pkg] if all(
                    satisfies(pkg.manifest["version_tuple"], c, name)
                    for c, _ in cons) else []
            return [p for p in available.get(name, [])
                    if all(satisfies(p.manifest["version_tuple"], c,
                                     name) for c, _ in cons)
                    and ((name, p.version) not in excluded
                         or exact_pin(cons, p.version))]
        name = min(pending, key=lambda n: (len(candidates(n)), n))
        options = candidates(name)
        if not options:
            if name in pinned:
                cons = constraints[name]
                bad = [(c, r) for c, r in cons
                       if not satisfies(
                           pinned[name].manifest["version_tuple"],
                           c, name)]
                failures.append((len(chosen), PkgError(
                    f"version conflict for {name}: pinned "
                    f"{pinned[name].version} does not satisfy "
                    + ", ".join(f"{c!r} (from {r})" for c, r in bad),
                    code="version_conflict",
                    repair=[{"action": "change_pinned_package",
                             "package": name,
                             "pinned": pinned[name].version}],
                    detail={"package": name,
                            "pinned": pinned[name].version,
                            "constraints": [
                                {"constraint": c, "from": r}
                                for c, r in cons]})))
            else:
                conflict(name, constraints[name], len(chosen))
            return None
        for pkg in options:
            next_constraints = {n: list(cs)
                                for n, cs in constraints.items()}
            for dep, constraint in sorted(
                    pkg.manifest["dependencies"].items()):
                entry = (constraint, f"{pkg.name} {pkg.version}")
                if entry not in next_constraints.setdefault(dep, []):
                    next_constraints[dep].append(entry)
            result = search({**chosen, name: pkg}, next_constraints)
            if result is not None:
                return result
        return None

    initial: dict[str, list[tuple[str, str]]] = {}
    for name, constraint in sorted(root_deps.items()):
        initial.setdefault(name, []).append(
            (constraint, "project manifest"))
    for pkg in roots:
        entry = (f"={pkg.version}", "command line")
        if entry not in initial.setdefault(pkg.name, []):
            initial[pkg.name].append(entry)
    chosen = search({}, initial)
    if chosen is None:
        # Deepest failure is the most specific explanation.
        failures.sort(key=lambda item: item[0])
        raise failures[-1][1]
    return chosen


def _find_cycle(chosen: dict[str, Package]) -> list[str] | None:
    """Iterative DFS cycle finder (a long chain must not hit the
    Python recursion limit)."""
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
                return path[path.index(name):] + [name]
            if name in done or name not in chosen:
                continue
            path.append(name)
            stack.append((name, True))
            for dep in sorted(
                    chosen[name].manifest["dependencies"],
                    reverse=True):
                stack.append((dep, False))
    return None


def _install_tree(project: Path, vendor: bool,
                  chosen: dict[str, Package],
                  graph_hashes: dict[str, str] | None = None) -> dict:
    """Stage, verify, then swap in atomically with rollback.

    Every package is hash-verified in a staging directory first.
    The swap moves replaced trees aside (not deleted) and writes
    the lockfile by tmp+rename last; any failure mid-swap removes
    the new trees, restores the old ones and the old lockfile
    bytes, so a failed install leaves the project exactly as it
    was. Package files are only ever copied as data: no install
    script, hook or executable in a package is ever run.
    """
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
    lock_path = project / LOCKFILE
    if lock_path.is_symlink():
        raise PkgError(
            f"refusing to overwrite lockfile symlink {lock_path}")
    old_lock_bytes = lock_path.read_bytes() if lock_path.is_file() \
        else None
    lock = {"version": 1, "packages": {}}
    if old_lock_bytes is not None:
        # Same validation as list/verify: hostile entries are not
        # carried forward into the new lockfile.
        try:
            lock["packages"] = _load_lock(project)["packages"]
        except PkgError as exc:
            raise PkgError(f"{exc}; fix or delete the lockfile, "
                           "refusing to overwrite blindly")
    dest_root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".staging-",
                                     dir=dest_root) as tmp:
        tmp_path = Path(tmp)
        staged: dict[str, tuple[Path, dict]] = {}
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
        for name in sorted(chosen):
            # Reuse the staged manifest: re-running verified_files()
            # here re-read and re-hashed every package (2x install
            # I/O) and, worse, recorded hashes of whatever the
            # source had become after the swap, not of the tree
            # just installed.
            manifest = staged[name][1]
            lock["packages"][name] = {
                "version": chosen[name].version,
                "entry": manifest["entry"],
                "dependencies": manifest["dependencies"],
                "installed_in": "vendor" if vendor
                else ".nod3/packages",
                "files": manifest["files"],
            }
            if graph_hashes and name in graph_hashes:
                lock["packages"][name]["graph_hash"] = \
                    graph_hashes[name]
        # Reproducible lockfile: sorted keys, no timestamps, no
        # absolute paths - same resolution, same bytes anywhere.
        lock_bytes = (json.dumps(lock, indent=2, sort_keys=True)
                      + "\n").encode("utf-8")
        backup_root = tmp_path / ".backup"
        backup_root.mkdir()
        placed: list[str] = []
        backed_up: list[str] = []
        try:
            for name in sorted(staged):
                stage, _manifest = staged[name]
                dest = dest_root / name
                if dest.resolve().parent != dest_root.resolve():
                    raise PkgError(
                        f"refusing install outside {dest_root}: {name}")
                if dest.is_symlink():
                    raise PkgError(f"refusing to replace symlink {dest}")
                if dest.is_file():
                    raise PkgError(
                        f"refusing to replace non-directory {dest}")
                if dest.exists():
                    shutil.move(str(dest), str(backup_root / name))
                    backed_up.append(name)
                shutil.move(str(stage), str(dest))
                placed.append(name)
            lock_tmp = project / (LOCKFILE + ".tmp")
            if lock_tmp.is_symlink():
                raise PkgError(
                    f"refusing to write lockfile through symlink "
                    f"{lock_tmp}")
            with open(lock_tmp, "wb") as fh:
                fh.write(lock_bytes)
                fh.flush()
                os.fsync(fh.fileno())
            os.replace(lock_tmp, lock_path)
        except BaseException:
            # Rollback: drop what was placed, restore what was
            # replaced and the previous lockfile, then re-raise.
            for name in placed:
                dest = dest_root / name
                if dest.is_dir() and not dest.is_symlink():
                    shutil.rmtree(dest, ignore_errors=True)
            for name in backed_up:
                saved = backup_root / name
                if saved.exists() and not (dest_root / name).exists():
                    shutil.move(str(saved), str(dest_root / name))
            try:
                if old_lock_bytes is None:
                    lock_path.unlink(missing_ok=True)
                else:
                    lock_path.write_bytes(old_lock_bytes)
            except OSError:
                pass
            raise
    return lock


def cmd_install(args: argparse.Namespace) -> int:
    project = Path(args.project)
    project.mkdir(parents=True, exist_ok=True)
    locked = getattr(args, "locked", False)
    # A signed registry is verified before anything else: a tampered
    # index/archive is a refusal even if the install itself would
    # then be a usage error.
    if getattr(args, "registry", None):
        if not args.key:
            print("nod3pkg: install --registry needs --key FILE "
                  "(the registry index is signed)", file=sys.stderr)
            return 2
        # Verify the signed index first, before any usage error: a
        # tampered index is a refusal even if the install itself
        # would then be malformed. Chosen archives are verified
        # during resolution (blocco D selective install).
        _verify_registry_index(Path(args.registry), Path(args.key))
        specs = [s for s in args.sources if not Path(s).exists()]
        pinned_sources = [s for s in args.sources if Path(s).exists()]
        if locked and args.sources:
            print("nod3pkg: install --locked takes no sources",
                  file=sys.stderr)
            return 2
        if not pinned_sources:
            if not specs and not locked:
                manifest_path = project / MANIFEST
                if manifest_path.is_file():
                    deps = _read_manifest_bytes(
                        manifest_path.read_bytes(),
                        str(project))["dependencies"]
                    specs = [f"{n}@{c}" for n, c in
                             sorted(deps.items())]
                if not specs:
                    print("nod3pkg: install needs package sources, "
                          "NAME[@CONSTRAINT] specs, --locked, or a "
                          f"project {MANIFEST} declaring "
                          "dependencies", file=sys.stderr)
                    return 2
            result = _install_from_registry(
                Path(args.registry), Path(args.key), project,
                args.vendor, specs, locked, _cache_dir(args))
            dest = _packages_dir(project, args.vendor)
            human = [f"installed {i['name']} {i['version']} -> "
                     f"{dest / i['name']}"
                     for i in result["installed"]]
            human.append(f"lockfile {result['lockfile']} "
                         f"({result['recorded']} packages recorded)")
            return emit(result, human)
        # Pinned local sources + registry for their dependencies:
        # _resolve_from_registry requires the pinned packages to be
        # in the signed index at that exact version with matching
        # files, or the lockfile graph hash would be a lie.
        roots = [Package(Path(s)) for s in pinned_sources]
        root_deps = {}
        for spec in specs:
            name, constraint = _parse_spec(spec)
            root_deps[name] = constraint
        index, chosen = _resolve_from_registry(
            Path(args.registry), Path(args.key), root_deps,
            roots=roots, cache=_cache_dir(args),
            source_label=f"registry {args.registry} (offline "
                         "mirror; publish or import it first)")
        graph_hashes = {
            name: index["packages"][name][pkg.version]["graph_hash"]
            for name, pkg in chosen.items()}
        lock = _install_tree(project, args.vendor, chosen,
                             graph_hashes)
    else:
        if locked and args.sources:
            print("nod3pkg: install --locked takes no sources",
                  file=sys.stderr)
            return 2
        roots = [Package(Path(s)) for s in args.sources]
        root_deps = {}
        lock_recorded = None
        if locked:
            lock_recorded = _load_lock(project)
            root_deps = {name: f"={info['version']}"
                         for name, info in
                         lock_recorded["packages"].items()}
        elif not roots:
            manifest_path = project / MANIFEST
            if not manifest_path.is_file():
                print("nod3pkg: install needs package sources, or "
                      f"a project {MANIFEST} declaring "
                      "dependencies", file=sys.stderr)
                return 2
            project_manifest = _read_manifest_bytes(
                manifest_path.read_bytes(), str(project))
            root_deps = project_manifest["dependencies"]
            if not root_deps:
                print("nod3pkg: project manifest declares no "
                      "dependencies", file=sys.stderr)
                return 2
        pool = _scan_pool(Path(args.from_dir)
                          if args.from_dir else None)
        chosen = resolve(roots, root_deps, pool)
        if locked and lock_recorded is not None:
            for name, pkg in chosen.items():
                recorded = lock_recorded["packages"].get(name)
                files = pkg.manifest["files"]
                if recorded is not None and isinstance(files, dict) \
                        and files != recorded.get("files", {}):
                    raise PkgError(
                        f"locked install refused: {name} files "
                        "differ from the lockfile",
                        code="registry_tampered")
        lock = _install_tree(project, args.vendor, chosen)
    dest = _packages_dir(project, args.vendor)
    result = {"installed": [
                  {"name": name, "version": chosen[name].version}
                  for name in sorted(chosen)],
              "lockfile": str(project / LOCKFILE),
              "recorded": len(lock["packages"])}
    human = [f"installed {name} {chosen[name].version} -> "
             f"{dest / name}" for name in sorted(chosen)]
    human.append(f"lockfile {project / LOCKFILE} "
                 f"({len(lock['packages'])} packages recorded)")
    return emit(result, human)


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
    results, human = [], []
    for name in sorted(lock["packages"]):
        info = lock["packages"][name]
        where = info.get("installed_in", ".nod3/packages")
        present = (project / where / name).is_dir()
        results.append({"name": name,
                        "version": info.get("version"),
                        "entry": info.get("entry"),
                        "installed_in": where, "present": present,
                        "graph_hash": info.get("graph_hash")})
        human.append(f"{name} {info.get('version', '?')} "
                     f"entry={info.get('entry', '?')} in {where}/"
                     f"{'' if present else '  (MISSING on disk)'}")
    return emit({"packages": results}, human)


def _verify_project(project: Path, vendor: bool) -> int:
    lock = _load_lock(project)
    problems = []
    results, human = [], []
    for name in sorted(lock["packages"]):
        info = lock["packages"][name]
        where = info.get("installed_in",
                         "vendor" if vendor else ".nod3/packages")
        pkg_dir = project / where / name
        if not pkg_dir.is_dir():
            line = f"missing {name} {info.get('version')} at {pkg_dir}"
            human.append(line)
            problems.append({"name": name, "problem": line})
            continue
        try:
            pkg = Package(pkg_dir)
            files = pkg.verified_files()
            recorded = info.get("files", {})
            actual = {rel: file_digest(data)
                      for rel, data in files.items()}
            if actual != recorded or pkg.version != info.get("version"):
                line = (f"mismatch {name}: installed tree differs "
                        f"from {LOCKFILE}")
                human.append(line)
                problems.append({"name": name, "problem": line})
            else:
                results.append({"name": name,
                                "version": pkg.version,
                                "files": len(files)})
                human.append(
                    f"ok {name} {pkg.version} ({len(files)} files, "
                    "sha256 verified against lockfile)")
        except PkgError as exc:
            line = f"bad {name}: {exc}"
            human.append(line)
            problems.append({"name": name, "problem": line})
    if problems:
        if not JSON_MODE:
            for line in human:
                print(line)
        raise PkgError(
            f"{len(problems)} installed package(s) failed "
            "verification", code="verify_failed",
            repair=["reinstall from the registry/sources to restore "
                    "the locked trees (install --locked)"],
            detail={"problems": problems, "ok": results})
    return emit({"project": str(project), "verified": results},
                human)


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
# key, it is not a public PKI (declared in docs/PACKAGES.md).

IDENT_RE = re.compile(r"^[a-z_][a-z0-9_]{0,62}\Z")
GEN_RESERVED = {"fn", "let", "var", "if", "else", "while", "return",
                "true", "false", "nil", "and", "or", "not", "break",
                "continue", "for", "type", "capabilities", "native",
                "intent", "port", "prove", "seek", "clock", "in",
                "app", "void", "import", "graph", "as", "main"}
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
    """Legacy HMAC key: hex in a file, >=16 bytes."""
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


# Trust model (declared, docs/PACKAGES.md): the index is canonical JSON;
# its signature covers every entry incl. yank/deprecate flags, and
# each entry pins archive SHA-256 + per-file hashes + a graph hash
# over exact dependency versions. Two signature algorithms:
#  - hmac-sha256 (default, zero dependencies): symmetric - whoever
#    can verify can also forge, so the key file itself is the trust
#    root and must stay private on every machine that installs.
#  - ed25519 (opt-in): asymmetric via the system `openssl` CLI at
#    runtime (no new mandatory dependency; absent openssl is a
#    defined refusal). The publisher keeps the private key; anyone
#    may hold the public key file, obtained out of band, and can
#    verify but not forge. This is the mode for a registry that
#    travels (mirror bundle, shared drive, USB stick).
# No home-grown cryptography anywhere: SHA-256/HMAC from hashlib,
# Ed25519 from OpenSSL. There is no revocation list in either mode;
# yank/deprecate are signed index state, key custody is the root.

def _key_material(key_path: Path) -> dict:
    try:
        raw = key_path.read_text(encoding="utf-8")
    except OSError as exc:
        raise PkgError(f"cannot read registry key {key_path}: {exc}",
                       code="key_unreadable",
                       repair=["pass --key FILE with the registry "
                               "key (registry-keygen creates one)"])
    if "BEGIN" in raw and "PRIVATE KEY" in raw:
        return {"alg": "ed25519", "path": key_path, "private": True}
    if "BEGIN" in raw and "PUBLIC KEY" in raw:
        return {"alg": "ed25519", "path": key_path, "private": False}
    return {"alg": "hmac-sha256", "secret": _read_key(key_path)}


def _openssl() -> str:
    exe = shutil.which("openssl")
    if not exe:
        raise PkgError(
            "ed25519 registry keys need the `openssl` CLI, which is "
            "not on PATH; nothing was signed or verified",
            code="openssl_missing",
            repair=["install OpenSSL, or use an HMAC key "
                    "(registry-keygen without --signing ed25519)"])
    return exe


def _ed25519_sign(body: bytes, key_path: Path) -> str:
    # -rawin is a one-shot operation: OpenSSL needs a seekable
    # input file, stdin is refused ("0 bytes for oneshot buffer").
    with tempfile.TemporaryDirectory(prefix="nod3pkg-sig-") as tmp:
        msg_path = Path(tmp) / "index.bin"
        msg_path.write_bytes(body)
        proc = subprocess.run(
            [_openssl(), "pkeyutl", "-sign", "-inkey",
             str(key_path), "-rawin", "-in", str(msg_path)],
            capture_output=True, timeout=30)
    if proc.returncode != 0 or len(proc.stdout) != 64:
        raise PkgError(
            f"openssl could not sign with {key_path} (is it an "
            "Ed25519 private key?)", code="sign_failed",
            repair=["create one with: registry-keygen --key FILE "
                    "--signing ed25519"])
    return proc.stdout.hex()


def _ed25519_verify(body: bytes, signature_hex: str,
                    material: dict) -> bool:
    try:
        signature = bytes.fromhex(signature_hex)
    except ValueError:
        return False
    if len(signature) != 64:
        return False
    with tempfile.TemporaryDirectory(prefix="nod3pkg-sig-") as tmp:
        sig_path = Path(tmp) / "sig.bin"
        sig_path.write_bytes(signature)
        pub_path = material["path"]
        if material["private"]:
            pub_path = Path(tmp) / "pub.pem"
            proc = subprocess.run(
                [_openssl(), "pkey", "-in", str(material["path"]),
                 "-pubout", "-out", str(pub_path)],
                capture_output=True, timeout=30)
            if proc.returncode != 0:
                return False
        msg_path = Path(tmp) / "index.bin"
        msg_path.write_bytes(body)
        proc = subprocess.run(
            [_openssl(), "pkeyutl", "-verify", "-pubin", "-inkey",
             str(pub_path), "-rawin", "-sigfile", str(sig_path),
             "-in", str(msg_path)],
            capture_output=True, timeout=30)
        return proc.returncode == 0


def _index_body(index: dict) -> bytes:
    return _canonical({k: v for k, v in index.items()
                       if k != "signature"})


def _sign_with(index: dict, material: dict) -> str:
    if material["alg"] == "hmac-sha256":
        return _sign_index(index, material["secret"])
    if not material["private"]:
        raise PkgError(
            "this is an Ed25519 public key: it can verify the "
            "registry but not sign it",
            code="public_key_cannot_sign",
            repair=["pass the publisher private key file to "
                    "publish/yank/deprecate/export"])
    return _ed25519_sign(_index_body(index), material["path"])


def _signature_ok(index: dict, material: dict) -> bool:
    signature = index.get("signature")
    if not isinstance(signature, str):
        return False
    declared = index.get("signature_alg", "hmac-sha256")
    if declared != material["alg"]:
        return False
    if material["alg"] == "hmac-sha256":
        return hmac.compare_digest(
            signature, _sign_index(index, material["secret"]))
    return _ed25519_verify(_index_body(index), signature, material)


def _load_index(registry: Path) -> dict:
    path = registry / REGISTRY_INDEX
    if not path.is_file():
        return {"version": 1, "packages": {}}
    if path.is_symlink():
        raise PkgError(f"{path}: registry index is a symlink, "
                       "refusing", code="registry_tampered")
    if path.stat().st_size > MAX_INDEX_BYTES:
        raise PkgError(f"{path}: registry index over "
                       f"{MAX_INDEX_BYTES} bytes", code="registry_tampered")
    try:
        index = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError, RecursionError) as exc:
        raise PkgError(f"{path}: malformed registry index: {exc}",
                       code="registry_tampered",
                       repair=["restore the index from a mirror "
                               "bundle (registry import) or "
                               "re-publish; do not hand-edit it"])
    if not isinstance(index, dict) or \
            not isinstance(index.get("packages"), dict):
        raise PkgError(f"{path}: malformed registry index shape",
                       code="registry_tampered")
    _validate_index_shape(index, path)
    return index


def _validate_index_shape(index: dict, path: Path) -> None:
    """Strict shape check so a hostile (even validly signed by a
    wrong/compromised key) index fails as a defined refusal, never
    a crash or a path escape."""
    total = 0
    for name, versions in index["packages"].items():
        if not NAME_RE.match(name) or name in RESERVED_NAMES or \
                not isinstance(versions, dict):
            raise PkgError(f"{path}: bad package entry {name!r}",
                           code="registry_tampered")
        for version, info in versions.items():
            total += 1
            parse_version(version, f"{path} {name} version")
            if not isinstance(info, dict):
                raise PkgError(
                    f"{path}: bad entry {name} {version}",
                    code="registry_tampered")
            for field in ("archive", "archive_sha256", "graph_hash",
                          "entry"):
                if not isinstance(info.get(field), str):
                    raise PkgError(
                        f"{path}: {name} {version} missing {field}",
                        code="registry_tampered")
            if not SHA_RE.match(info["archive_sha256"]) or \
                    not SHA_RE.match(info["graph_hash"]):
                raise PkgError(
                    f"{path}: {name} {version} bad hash field",
                    code="registry_tampered")
            safe_relpath(info["entry"], f"{path} {name} entry")
            for field in ("dependencies", "resolved_dependencies",
                          "files"):
                if not isinstance(info.get(field, {}), dict):
                    raise PkgError(
                        f"{path}: {name} {version} bad {field}",
                        code="registry_tampered")
            for dep, constraint in info.get("dependencies",
                                            {}).items():
                if not NAME_RE.match(dep):
                    raise PkgError(
                        f"{path}: {name} bad dependency {dep!r}",
                        code="registry_tampered")
                _constraint_clauses(constraint,
                                    f"{path} {name} dependency {dep}")
            for dep, dep_version in info.get(
                    "resolved_dependencies", {}).items():
                if not NAME_RE.match(dep):
                    raise PkgError(
                        f"{path}: {name} bad resolved dep {dep!r}",
                        code="registry_tampered")
                parse_version(dep_version,
                              f"{path} {name} resolved {dep}")
            for rel, digest in info.get("files", {}).items():
                safe_relpath(rel, f"{path} {name} file")
                if not isinstance(digest, str) or \
                        not SHA_RE.match(digest):
                    raise PkgError(
                        f"{path}: {name} bad file hash {rel!r}",
                        code="registry_tampered")
            for flag in ("yanked", "deprecated"):
                if flag in info and not isinstance(info[flag], bool):
                    raise PkgError(
                        f"{path}: {name} {version} bad {flag} flag",
                        code="registry_tampered")
            for text in ("description", "yank_reason",
                         "deprecation_message"):
                if text in info and \
                        not isinstance(info[text], str):
                    raise PkgError(
                        f"{path}: {name} {version} bad {text}",
                        code="registry_tampered")
    if total > MAX_REGISTRY_VERSIONS:
        raise PkgError(
            f"{path}: registry over {MAX_REGISTRY_VERSIONS} "
            "package versions", code="registry_tampered")


def _cache_path(cache: Path, digest: str) -> Path:
    return cache / f"{digest}.nod3pkg"


def _cache_store(cache: Path, digest: str, data: bytes) -> None:
    """Content-addressed verified-archive cache. Only bytes whose
    SHA-256 equals the signed index entry are ever stored or
    trusted; a corrupt entry is evicted, never used."""
    if hashlib.sha256(data).hexdigest() != digest:
        return
    cache.mkdir(parents=True, exist_ok=True)
    target = _cache_path(cache, digest)
    if target.is_file() and not target.is_symlink():
        return
    fd, tmp_name = tempfile.mkstemp(prefix=".cache-", dir=cache)
    try:
        with os.fdopen(fd, "wb") as fh:
            fh.write(data)
        os.replace(tmp_name, target)
    except BaseException:
        Path(tmp_name).unlink(missing_ok=True)
        raise


def _verify_registry_index(registry: Path, key_path: Path) -> dict:
    """Verify the signed index only: signature + dependency hash
    graph over every entry. No archive is read. This is the trust
    root for resolution and for search/list/info: the signed index
    pins every archive/file hash, so resolving from it and then
    verifying exactly the chosen archives (below) installs nothing
    the index does not pin - without downloading or hashing the
    whole registry to install one package (blocco D). Auditing
    every archive remains `registry verify` (verify_registry with
    only=None)."""
    if not registry.is_dir():
        raise PkgError(f"registry directory not found: {registry}",
                       code="registry_missing",
                       repair=[{"action": "registry_init",
                                "registry": str(registry)},
                               "or point --registry at an existing "
                               "registry / import a mirror bundle"])
    material = _key_material(key_path)
    index = _load_index(registry)
    if not _signature_ok(index, material):
        raise PkgError(
            f"{registry}: registry index signature mismatch "
            "(tampered index or wrong key); refusing registry",
            code="registry_tampered",
            repair=["check --key is the key this registry was "
                    "signed with",
                    "restore index+archives from a trusted mirror "
                    "bundle (registry import); never hand-edit "
                    "index.json"],
            detail={"registry": str(registry),
                    "signature_alg": index.get("signature_alg",
                                               "hmac-sha256")})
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
                f"registry graph: {name} {version} is not in the index",
                code="registry_tampered")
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
                "(index does not match its own hash graph)",
                code="registry_tampered")
        computed[(name, version)] = digest
        return digest

    for name in sorted(index["packages"]):
        for version in sorted(index["packages"][name]):
            graph_of(name, version, ())
    return index


def _verify_registry_archives(registry: Path, index: dict,
                              cache: Path | None = None,
                              trust_cache: bool = False,
                              allow_unindexed: frozenset =
                              frozenset(),
                              only: frozenset | None = None) -> None:
    """Verify archive bytes against the (already signature-verified)
    index: archive SHA-256, manifest identity, per-file hashes.
    only=None audits every archive plus unindexed-archive refusal
    (`registry verify`, publish, export, serve --key). only={(name,
    version), ...} verifies exactly that closure - the install
    path: an unrelated tampered archive neither blocks nor is
    blessed by an install that does not use it, and over HTTP it
    is never downloaded. Cache semantics as in verify_registry."""
    indexed_archives = set()
    for name in sorted(index["packages"]):
        for version in sorted(index["packages"][name]):
            info = index["packages"][name][version]
            archive_name = info.get("archive", "")
            if not isinstance(archive_name, str) or \
                    "/" in archive_name or "\\" in archive_name or \
                    archive_name in ("", ".", "..") or \
                    archive_name != f"{name}-{version}.nod3pkg":
                raise PkgError(
                    f"registry archive name unsafe for "
                    f"{name} {version}: {archive_name!r}",
                    code="registry_tampered")
            indexed_archives.add(archive_name)
            if only is not None and (name, version) not in only:
                continue
            archive = registry / archive_name
            if cache is not None and trust_cache:
                cached = _cache_path(
                    cache, info["archive_sha256"])
                if cached.is_file() and not cached.is_symlink() and \
                        hashlib.sha256(cached.read_bytes()
                                       ).hexdigest() == \
                        info["archive_sha256"]:
                    continue  # bytes used come from cache, pinned
                if cached.is_file():
                    warn(f"cache entry for {name} {version} is "
                         "corrupt; evicted and re-verified from "
                         "the registry")
                    cached.unlink(missing_ok=True)
            if archive.is_symlink() or not archive.is_file():
                raise PkgError(f"registry archive missing: {archive}",
                               code="registry_tampered",
                               repair=["restore the archive from a "
                                       "mirror bundle or re-publish"])
            if archive.stat().st_size > MAX_ARCHIVE_BYTES:
                raise PkgError(
                    f"registry archive over {MAX_ARCHIVE_BYTES} "
                    f"bytes: {archive}", code="registry_tampered")
            data = archive.read_bytes()
            digest = hashlib.sha256(data).hexdigest()
            if digest != info.get("archive_sha256"):
                raise PkgError(
                    f"registry archive sha256 mismatch for "
                    f"{name} {version} (tampered archive); refusing",
                    code="registry_tampered",
                    repair=["restore the archive from a trusted "
                            "mirror bundle or re-publish the "
                            "package; do not edit archives in place"])
            if cache is not None:
                cached = _cache_path(cache, digest)
                if cached.is_file() and not cached.is_symlink():
                    if hashlib.sha256(
                            cached.read_bytes()).hexdigest() == digest:
                        continue  # digest pinned by signed index
                    warn(f"cache entry for {name} {version} is "
                         "corrupt; evicted and re-verified from "
                         "the registry")
                    cached.unlink(missing_ok=True)
            pkg = Package(archive)
            files = pkg.verified_files()  # per-file hashes vs manifest
            actual = {rel: file_digest(data)
                      for rel, data in sorted(files.items())}
            if pkg.name != name or pkg.version != version or \
                    actual != info.get("files") or \
                    pkg.manifest["dependencies"] != \
                    info.get("dependencies", {}):
                raise PkgError(
                    f"registry entry {name} {version} does not match "
                    "the archive manifest/files; refusing",
                    code="registry_tampered")
            if cache is not None:
                _cache_store(cache, digest, data)
    if only is not None:
        return
    # An archive sitting in the registry but absent from the signed
    # index must never become installable by proximity.
    for entry in sorted(registry.iterdir()):
        if entry.suffix == ".nod3pkg" and \
                entry.name not in indexed_archives and \
                entry.name not in allow_unindexed:
            raise PkgError(
                f"registry contains unindexed archive {entry.name} "
                "(not in the signed index); refusing registry",
                code="registry_tampered",
                repair=[{"action": "publish_or_remove",
                         "archive": entry.name},
                        "publish it properly (registry add) or "
                        "remove it from the registry directory"])


def verify_registry(registry: Path, key_path: Path,
                    cache: Path | None = None,
                    trust_cache: bool = False,
                    allow_unindexed: frozenset = frozenset(),
                    only: frozenset | None = None) -> dict:
    """Verify signature + hash graph, then archives (all of them, or
    exactly `only`). Returns the verified index.

    With a cache, an archive whose cached bytes hash to exactly the
    signed index digest skips the zip/manifest re-parse (the digest
    is the proof); a corrupt cache entry is evicted and the registry
    archive is verified in full instead. `trust_cache` (install
    path only) additionally lets a digest-matching cache entry stand
    in for the registry archive bytes themselves - the pool then
    installs from the cache, so a tampered/missing registry archive
    cannot affect the install. `registry verify` never trusts the
    cache: it verifies the registry as it stands.
    """
    index = _verify_registry_index(registry, key_path)
    _verify_registry_archives(registry, index, cache=cache,
                              trust_cache=trust_cache,
                              allow_unindexed=allow_unindexed,
                              only=only)
    return index


def _registry_pool(registry: Path, index: dict,
                   cache: Path | None = None) -> list[Package]:
    """Installable pool = exactly the signed index entries, never a
    directory scan. A digest-matching cache entry is preferred as
    the byte source (see verify_registry trust_cache)."""
    pool = []
    for name in sorted(index["packages"]):
        for version in sorted(index["packages"][name]):
            info = index["packages"][name][version]
            source = registry / info["archive"]
            if cache is not None:
                cached = _cache_path(cache, info["archive_sha256"])
                if cached.is_file() and not cached.is_symlink() and \
                        hashlib.sha256(cached.read_bytes()
                                       ).hexdigest() == \
                        info["archive_sha256"]:
                    source = cached
            pool.append(Package(source))
    return pool


def _index_pool(index: dict) -> list[Package]:
    """Resolution pool built from signed-index metadata alone (no
    archive read): name/version/dependencies/files are exactly what
    the signature pins, so resolving against this pool and then
    verifying the chosen archives is as strong as resolving against
    the archives themselves - the manifest-vs-index equality of the
    chosen set is checked in _verify_registry_archives."""
    pool = []
    for name in sorted(index["packages"]):
        for version in sorted(index["packages"][name]):
            info = index["packages"][name][version]
            pkg = Package.__new__(Package)
            pkg.source = Path(info["archive"])
            pkg._zip = None
            pkg.manifest = {
                "name": name, "version": version,
                "version_tuple": parse_version(version),
                "entry": info.get("entry", "main.n3"),
                "dependencies": dict(info.get("dependencies", {})),
                "files": dict(info.get("files", {})),
                "description": info.get("description", "")}
            pool.append(pkg)
    return pool


def _resolve_from_registry(registry: Path, key_path: Path,
                           root_deps: dict[str, str],
                           roots: list[Package] | None = None,
                           cache: Path | None = None,
                           source_label: str | None = None,
                           ) -> tuple[dict, dict[str, Package]]:
    """Resolve + verify exactly the chosen closure (blocco D).

    Index signature/graph first, resolution from index metadata,
    then archive+manifest+file verification of the chosen set only
    (cache-trusting, as installs always were). Pinned local roots
    must be in the signed index at that exact version AND match its
    pinned files/deps/entry, or the lockfile graph hash would be a
    lie. Returns (verified index, chosen real packages)."""
    roots = roots or []
    index = _verify_registry_index(registry, key_path)
    for pkg in roots:
        info = index["packages"].get(pkg.name, {}).get(pkg.version)
        if info is None:
            raise PkgError(
                f"{pkg.name} {pkg.version} is not in registry "
                f"{registry}; refusing to mix an unsigned "
                "pinned source into a registry install",
                code="missing_dependency",
                repair=[{"action": "publish_first",
                         "package": pkg.name,
                         "version": pkg.version},
                        "or install it without --registry"])
        actual = {rel: file_digest(data) for rel, data in
                  sorted(pkg.verified_files().items())}
        if actual != info.get("files") or \
                pkg.manifest["dependencies"] != \
                info.get("dependencies", {}) or \
                pkg.manifest["entry"] != info.get("entry"):
            raise PkgError(
                f"pinned source {pkg.name} {pkg.version} does not "
                "match the signed registry entry (files/deps/"
                "entry differ); refusing to mix it into a "
                "registry install", code="registry_tampered",
                repair=[{"action": "publish_first",
                         "package": pkg.name,
                         "version": pkg.version},
                        "or install it without --registry"])
    chosen_meta = resolve(
        roots, root_deps, _index_pool(index),
        excluded=_yanked_set(index),
        source_label=source_label or
        f"registry {registry} (offline mirror; publish or "
        "import it first)")
    only = frozenset((name, pkg.version)
                     for name, pkg in chosen_meta.items())
    _verify_registry_archives(registry, index, cache=cache,
                              trust_cache=cache is not None,
                              only=only)
    root_by_name = {pkg.name: pkg for pkg in roots}
    chosen: dict[str, Package] = {}
    for name, pkg in chosen_meta.items():
        root = root_by_name.get(name)
        if root is not None and root.version == pkg.version:
            chosen[name] = root
            continue
        info = index["packages"][name][pkg.version]
        source = registry / info["archive"]
        if cache is not None:
            cached = _cache_path(cache, info["archive_sha256"])
            if cached.is_file() and not cached.is_symlink() and \
                    hashlib.sha256(cached.read_bytes()).hexdigest() \
                    == info["archive_sha256"]:
                source = cached
        chosen[name] = Package(source)
    _deprecated_warnings(index, chosen)
    return index, chosen


# -------------------------------------- self-hosted HTTP registry
#
# The same signed registry directory, served read-only over HTTP for
# a LAN / self-hosted setup (`registry serve`), and consumed by
# passing --registry http://host:port[/prefix] to the read/install
# commands. The transport adds NO trust: the client downloads
# index.json, verifies its signature BEFORE fetching any archive,
# stages index+archives in a temp directory, and then runs the exact
# same verify_registry/install path as a local directory (archive
# hashes, per-file hashes, hash graph). A hostile or compromised
# server can withhold or corrupt bytes - it cannot make the client
# install anything the signed index does not pin. Publishing stays
# local (registry add on the server's directory, e.g. over ssh):
# the HTTP surface is GET/HEAD only, serves only index.json and the
# archives named by the index (never the key, never other files),
# and writes nothing. Plain http is for trusted LANs; put it behind
# a TLS reverse proxy (https URL) for anything else. An optional
# bearer token (--token / $NOD3PKG_TOKEN) gates reads; binding a
# non-loopback address without a token requires --allow-anonymous.

MAX_REMOTE_TOTAL_BYTES = MAX_BUNDLE_UNCOMPRESSED
REMOTE_TIMEOUT_SECONDS = 30


def _is_registry_url(value: object) -> bool:
    return isinstance(value, str) and \
        value.lower().startswith(("http://", "https://"))


def _registry_label(args: argparse.Namespace) -> str:
    """What to call the registry in output: the URL the user named,
    not the staging directory it was downloaded into."""
    return getattr(args, "registry_url", None) or args.registry


def _registry_token(args: argparse.Namespace) -> str | None:
    return getattr(args, "token", None) or \
        os.environ.get("NOD3PKG_TOKEN") or None


def _validate_registry_url(url: str) -> str:
    parts = urllib.parse.urlsplit(url)
    if parts.scheme not in ("http", "https") or not parts.netloc:
        raise PkgError(f"bad registry URL {url!r}", code="usage")
    if parts.username or parts.password:
        raise PkgError(
            "registry URL must not embed credentials; use --token / "
            "$NOD3PKG_TOKEN for the bearer token", code="usage")
    if parts.query or parts.fragment:
        raise PkgError(
            f"registry URL {url!r} must not carry a query/fragment",
            code="usage")
    return url.rstrip("/")


def _http_fetch(url: str, cap: int, token: str | None) -> bytes:
    import urllib.error
    import urllib.request

    class _NoRedirect(urllib.request.HTTPRedirectHandler):
        """Refuse redirects: the registry URL must serve directly,
        so a redirect can never bounce the client (or its
        credential) to a different origin than the one named."""
        def redirect_request(self, req, fp, code, msg, headers,
                             newurl):
            raise PkgError(
                f"registry server redirected ({code} -> {newurl}); "
                "refusing - point --registry at the final URL",
                code="registry_unavailable",
                repair=["use the canonical registry URL "
                        "(no redirect)"])

    request = urllib.request.Request(
        url, headers={"Accept": "application/json, "
                                "application/octet-stream",
                      "User-Agent": "nod3pkg"})
    if token:
        request.add_header("Authorization", f"Bearer {token}")
    opener = urllib.request.build_opener(_NoRedirect)
    try:
        with opener.open(request,
                         timeout=REMOTE_TIMEOUT_SECONDS) as resp:
            chunks = []
            total = 0
            while True:
                chunk = resp.read(256 * 1024)
                if not chunk:
                    break
                total += len(chunk)
                if total > cap:
                    raise PkgError(
                        f"{url}: response over {cap} bytes; refusing",
                        code="registry_tampered")
                chunks.append(chunk)
            return b"".join(chunks)
    except PkgError:
        raise
    except urllib.error.HTTPError as exc:
        code = "registry_unauthorized" if exc.code in (401, 403) \
            else "registry_unavailable"
        raise PkgError(
            f"registry server answered HTTP {exc.code} for {url}",
            code=code,
            repair=["check the bearer token (--token / "
                    "$NOD3PKG_TOKEN) matches the server's"
                    if code == "registry_unauthorized" else
                    "check the registry URL and that "
                    "`registry serve` is running there"],
            detail={"url": url, "status": exc.code}) from exc
    except (urllib.error.URLError, TimeoutError, OSError) as exc:
        raise PkgError(
            f"cannot reach registry at {url}: {exc}",
            code="registry_unavailable",
            repair=["start it with: nod3pkg registry serve "
                    "--registry DIR --key KEY.pub --host 0.0.0.0 "
                    "--token TOKEN",
                    "or use a local registry directory / mirror "
                    "bundle offline"],
            detail={"url": url}) from exc


def _materialize_remote_registry(url: str, token: str | None,
                                 key_path: Path | None,
                                 select=None,
                                 cache: Path | None = None):
    """Download a remote registry into a staging directory.

    Returns (TemporaryDirectory, Path); the caller keeps the temp
    object alive for the command and cleans it up after. Signature
    is checked before any archive is fetched, archive names must be
    the canonical <name>-<version>.nod3pkg (no path tricks), every
    response is size-capped while streaming, and a digest-matching
    cache entry skips its download (the signed index pins the
    digest; the install path then uses the cache bytes).

    `select` (blocco D): None downloads every archive (`registry
    verify`, the full audit); a callable index -> {(name, version)}
    downloads exactly that closure (install: resolution runs on
    the signed index metadata, so unrelated archives are never
    fetched); an empty set downloads none (search/list/info answer
    from the verified index). Verification of what was downloaded
    still happens afterwards, unchanged."""
    base = _validate_registry_url(url)
    raw_index = _http_fetch(f"{base}/{REGISTRY_INDEX}",
                            MAX_INDEX_BYTES, token)
    try:
        index = json.loads(raw_index.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError,
            RecursionError) as exc:
        raise PkgError(f"{base}: malformed registry index: {exc}",
                       code="registry_tampered") from exc
    if not isinstance(index, dict) or \
            not isinstance(index.get("packages"), dict):
        raise PkgError(f"{base}: malformed registry index shape",
                       code="registry_tampered")
    _validate_index_shape(index, Path(base))
    if key_path is not None and \
            not _signature_ok(index, _key_material(key_path)):
        raise PkgError(
            f"{base}: registry index signature mismatch (tampered "
            "index or wrong key); refusing before downloading any "
            "archive", code="registry_tampered",
            repair=["check --key is the key this registry was "
                    "signed with (public key file for Ed25519)"],
            detail={"registry": base})
    staging = tempfile.TemporaryDirectory(prefix="nod3pkg-remote-")
    root = Path(staging.name)
    (root / REGISTRY_INDEX).write_bytes(raw_index)
    try:
        wanted = None if select is None else select(index)
    except BaseException:
        staging.cleanup()
        raise
    if wanted is None or wanted:
        total = 0
        for name in sorted(index["packages"]):
            for version in sorted(index["packages"][name]):
                if wanted is not None and \
                        (name, version) not in wanted:
                    continue
                info = index["packages"][name][version]
                archive_name = info["archive"]
                if archive_name != f"{name}-{version}.nod3pkg":
                    staging.cleanup()
                    raise PkgError(
                        f"registry archive name unsafe for {name} "
                        f"{version}: {archive_name!r}",
                        code="registry_tampered")
                if cache is not None:
                    cached = _cache_path(cache,
                                         info["archive_sha256"])
                    if cached.is_file() and \
                            not cached.is_symlink() and \
                            hashlib.sha256(cached.read_bytes()
                                           ).hexdigest() == \
                            info["archive_sha256"]:
                        continue  # pinned bytes already local
                data = _http_fetch(f"{base}/{archive_name}",
                                   MAX_ARCHIVE_BYTES, token)
                total += len(data)
                if total > MAX_REMOTE_TOTAL_BYTES:
                    staging.cleanup()
                    raise PkgError(
                        f"{base}: registry archives over "
                        f"{MAX_REMOTE_TOTAL_BYTES} bytes total; "
                        "refusing", code="registry_tampered")
                (root / archive_name).write_bytes(data)
    return staging, root


def _key_fingerprint(key_path: Path) -> str | None:
    """SHA256 fingerprint of an Ed25519 public key, for out-of-band
    comparison (`registry fingerprint`, serve banner, registry use).
    None for HMAC: the key is a symmetric secret, there is no
    public half to fingerprint - distributing it distributes the
    trust root itself. Hash is over the PEM body lines, so line
    wrapping differences do not change it."""
    material = _key_material(key_path)
    if material["alg"] != "ed25519":
        return None
    if material["private"]:
        proc = subprocess.run(
            [_openssl(), "pkey", "-in", str(key_path), "-pubout"],
            capture_output=True, text=True, timeout=30)
        if proc.returncode != 0:
            raise PkgError(
                f"openssl could not read public half of {key_path}",
                code="key_unreadable")
        pem = proc.stdout
    else:
        pem = key_path.read_text(encoding="utf-8")
    body = "".join(line.strip() for line in pem.splitlines()
                   if line.strip() and "-----" not in line)
    if not body:
        raise PkgError(f"{key_path}: no public key body found",
                       code="key_unreadable")
    return "SHA256:" + hashlib.sha256(body.encode()).hexdigest()


def cmd_registry_fingerprint(args: argparse.Namespace) -> int:
    fingerprint = _key_fingerprint(Path(args.key))
    if fingerprint is None:
        raise PkgError(
            "HMAC registry keys have no public fingerprint: the key "
            "file is a symmetric secret and whoever holds it can "
            "sign. For a self-hosted registry clients verify, use "
            "Ed25519 (registry init --signing ed25519) and "
            "distribute the .pub file",
            code="usage")
    return emit({"key": args.key, "fingerprint": fingerprint},
                [fingerprint])


REGISTRY_CONFIG = ".nod3/registry.json"


def _find_registry_config(start: Path):
    """Walk up from `start` looking for .nod3/registry.json (the
    client config written by `registry use`). Returns (project_dir,
    config dict) or None. A malformed config is a defined refusal,
    never silently ignored - it names a trust root."""
    cursor = start.resolve()
    for directory in (cursor, *cursor.parents):
        path = directory / ".nod3" / "registry.json"
        if path.is_symlink():
            raise PkgError(f"{path}: registry config is a symlink, "
                           "refusing", code="usage")
        if not path.is_file():
            continue
        try:
            config = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError,
                RecursionError) as exc:
            raise PkgError(f"{path}: malformed registry config: "
                           f"{exc}", code="usage")
        if not isinstance(config, dict) or \
                not isinstance(config.get("registry"), str) or \
                not config["registry"]:
            raise PkgError(f"{path}: registry config needs a "
                           '"registry" string', code="usage")
        if "token" in config:
            raise PkgError(
                f"{path}: registry config must not store a bearer "
                "token (secrets do not belong in project files); "
                "use $NOD3PKG_TOKEN", code="usage")
        unknown = set(config) - {"version", "registry", "key"}
        if unknown:
            raise PkgError(f"{path}: unknown registry config keys "
                           f"{sorted(unknown)}", code="usage")
        if "key" in config and not isinstance(config["key"], str):
            raise PkgError(f"{path}: registry config key must be a "
                           "path string", code="usage")
        return directory, config
    return None


def cmd_registry_use(args: argparse.Namespace) -> int:
    """Record the default registry for a project: writes
    <project>/.nod3/registry.json {registry, key}. Afterwards
    search/list/info/install/verify in that tree need no
    --registry/--key flags (explicit flags and $NOD3PKG_REGISTRY /
    $NOD3PKG_KEY still win). The bearer token is never stored:
    $NOD3PKG_TOKEN only. Relative key/registry paths in the config
    resolve against the project directory, so a committed config +
    committed .pub key works for a whole team on a LAN registry."""
    project = Path(args.project)
    project.mkdir(parents=True, exist_ok=True)
    registry = args.registry_value
    if _is_registry_url(registry):
        registry = _validate_registry_url(registry)
    elif not Path(registry).is_dir():
        raise PkgError(
            f"registry directory not found: {registry} (or pass an "
            "http(s):// URL of a self-hosted registry)",
            code="registry_missing")
    key_path = Path(args.key)
    fingerprint = _key_fingerprint(key_path)  # also validates key
    config = {"version": 1, "registry": registry, "key": args.key}
    dest = project / ".nod3" / "registry.json"
    if dest.is_symlink():
        raise PkgError(f"refusing to write through symlink {dest}",
                       code="usage")
    if dest.is_file() and not args.force:
        try:
            existing = json.loads(dest.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError):
            existing = None
        if existing != config:
            raise PkgError(
                f"{dest} already records a different registry "
                f"({existing!r}); refusing to silently retarget "
                "the trust root - pass --force to replace it",
                code="usage")
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_suffix(".json.tmp")
    if tmp.is_symlink():
        raise PkgError(f"refusing to write through symlink {tmp}",
                       code="usage")
    tmp.write_text(json.dumps(config, indent=2, sort_keys=True)
                   + "\n", encoding="utf-8")
    os.replace(tmp, dest)
    human = [f"registry for {project}: {registry}",
             f"key: {args.key}"
             + (f" ({fingerprint})" if fingerprint else
                " (HMAC secret key - keep it private)"),
             f"recorded in {dest}; search/install/verify here now "
             "need no --registry/--key flags",
             "bearer token (if the server requires one) stays in "
             "$NOD3PKG_TOKEN, never in the config"]
    return emit({"project": str(project), "registry": registry,
                 "key": args.key, "fingerprint": fingerprint,
                 "config": str(dest)}, human)


def cmd_registry_serve(args: argparse.Namespace) -> int:
    """Serve a local signed registry read-only over HTTP.

    Only GET/HEAD, only / (status JSON), /healthz, /index.json and
    the archives the index names. The index is re-read per request,
    so `registry add` on the directory is visible without a restart.
    With --key the registry is fully verified before serving (a
    tampered registry is refused, not served); clients verify again
    regardless, so the key here is defence in depth, and a public
    key suffices."""
    import http.server  # lazy: see imports note at module top
    registry = Path(args.registry)
    if not registry.is_dir():
        raise PkgError(f"registry directory not found: {registry}",
                       code="registry_missing",
                       repair=[{"action": "registry_init",
                                "registry": str(registry)}])
    if args.key:
        verify_registry(registry, Path(args.key))
    token = _registry_token(args)
    host = args.host or "127.0.0.1"
    loopback = host in ("127.0.0.1", "::1", "localhost") or \
        host.startswith("127.")
    if not loopback and not token and not args.allow_anonymous:
        raise PkgError(
            f"refusing to serve on {host} without a bearer token: "
            "anyone on the network could read the registry",
            code="usage",
            repair=["pass --token TOKEN (clients use --token / "
                    "$NOD3PKG_TOKEN)",
                    "or --allow-anonymous if the network is trusted "
                    "and the packages are not sensitive",
                    "or bind --host 127.0.0.1 (default) and tunnel"])
    quiet = bool(getattr(args, "quiet", False))

    class Handler(http.server.BaseHTTPRequestHandler):
        server_version = "nod3pkg-registry"
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt, *fmt_args):  # noqa: A002
            if not quiet:
                sys.stderr.write(
                    f"nod3pkg serve: {self.address_string()} "
                    f"{fmt % fmt_args}\n")

        def _send(self, status: int, body: bytes,
                  content_type: str, head_only: bool = False):
            etag = '"' + hashlib.sha256(body).hexdigest() + '"'
            if self.headers.get("If-None-Match") == etag:
                self.send_response(304)
                self.send_header("ETag", etag)
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            self.send_response(status)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("ETag", etag)
            self.send_header("Cache-Control", "no-cache")
            self.end_headers()
            if not head_only:
                self.wfile.write(body)

        def _send_json(self, status: int, payload: dict,
                       head_only: bool = False):
            self._send(status,
                       (json.dumps(payload, sort_keys=True) + "\n")
                       .encode("utf-8"),
                       "application/json", head_only)

        def _handle(self, head_only: bool):
            if token and not hmac.compare_digest(
                    self.headers.get("Authorization", ""),
                    f"Bearer {token}"):
                self._send_json(401, {"ok": False,
                                      "error": "unauthorized"},
                                head_only)
                return
            path = urllib.parse.urlsplit(self.path).path
            name = urllib.parse.unquote(path).lstrip("/")
            if name in ("", "healthz"):
                try:
                    index = _load_index(registry)
                    versions = sum(len(v) for v in
                                   index["packages"].values())
                    payload = {"ok": True, "read_only": True,
                               "registry": index.get("name"),
                               "packages": len(index["packages"]),
                               "versions": versions,
                               "index": REGISTRY_INDEX}
                except PkgError as exc:
                    self._send_json(500, {"ok": False,
                                          "error": str(exc)},
                                    head_only)
                    return
                self._send_json(200, payload, head_only)
                return
            # Allowlist: the index itself + archives it names. Every
            # other file in (or above) the directory is a 404,
            # including any key file someone left next to it.
            try:
                index = _load_index(registry)
            except PkgError as exc:
                self._send_json(500, {"ok": False,
                                      "error": str(exc)}, head_only)
                return
            allowed = {REGISTRY_INDEX}
            for pkg_name, versions in index["packages"].items():
                for version, info in versions.items():
                    if info.get("archive") == \
                            f"{pkg_name}-{version}.nod3pkg":
                        allowed.add(info["archive"])
            if name not in allowed:
                self._send_json(404, {"ok": False,
                                      "error": "not found"},
                                head_only)
                return
            target = registry / name
            if target.is_symlink() or not target.is_file():
                self._send_json(404, {"ok": False,
                                      "error": "not found"},
                                head_only)
                return
            cap = MAX_INDEX_BYTES if name == REGISTRY_INDEX \
                else MAX_ARCHIVE_BYTES
            if target.stat().st_size > cap:
                self._send_json(500, {"ok": False,
                                      "error": "oversized file"},
                                head_only)
                return
            body = target.read_bytes()
            self._send(200, body,
                       "application/json"
                       if name == REGISTRY_INDEX
                       else "application/octet-stream", head_only)

        def do_GET(self):
            self._handle(False)

        def do_HEAD(self):
            self._handle(True)

        def _method_not_allowed(self):
            self._send_json(405, {"ok": False,
                                  "error": "read-only registry: "
                                           "publish locally with "
                                           "registry add"})

        do_POST = _method_not_allowed
        do_PUT = _method_not_allowed
        do_DELETE = _method_not_allowed
        do_PATCH = _method_not_allowed

    server = http.server.ThreadingHTTPServer((host, args.port),
                                             Handler)
    server.daemon_threads = True
    bound_host, bound_port = server.server_address[:2]
    url = f"http://{bound_host}:{bound_port}"
    fingerprint = _key_fingerprint(Path(args.key)) \
        if args.key else None
    if JSON_MODE:
        print(json.dumps({"ok": True, "serving": url,
                          "registry": str(registry),
                          "read_only": True,
                          "fingerprint": fingerprint,
                          "authenticated": bool(token)},
                         sort_keys=True), flush=True)
    else:
        print(f"serving registry {registry} read-only at {url} "
              f"({'bearer token required' if token else 'no token'}"
              f"{', verified before serving' if args.key else ''})",
              flush=True)
        if fingerprint:
            print(f"public key fingerprint: {fingerprint} "
                  "(clients compare with `registry fingerprint "
                  "--key KEY.pub`)", flush=True)
        print(f"clients once: nod3pkg registry use {url} "
              "--key KEY.pub"
              + ("  (token via $NOD3PKG_TOKEN)" if token else ""),
              flush=True)
        print("then, in that project: nod3pkg registry search / "
              "registry install NAME", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
    return 0


def _yanked_set(index: dict) -> frozenset:
    return frozenset(
        (name, version)
        for name, versions in index["packages"].items()
        for version, info in versions.items() if info.get("yanked"))


def _deprecated_warnings(index: dict,
                         chosen: dict[str, Package]) -> None:
    for name in sorted(chosen):
        info = index["packages"].get(name, {}).get(
            chosen[name].version, {})
        if info.get("deprecated"):
            message = _clean_text(info.get("deprecation_message", ""))
            warn(f"{name} {chosen[name].version} is deprecated"
                 + (f": {message}" if message else ""))


def _write_key_file(key_path: Path, signing: str) -> dict:
    """Create a signing key; returns {key, public_key|None, alg}.
    Refuses to overwrite anything. Ed25519 private key is 0600, the
    public half lands in `<key>.pub` for out-of-band distribution."""
    if key_path.exists() or key_path.is_symlink():
        raise PkgError(f"key file already exists: {key_path} "
                       "(refusing to overwrite a signing key)",
                       code="key_exists",
                       repair=["use the existing key, or choose a "
                               "new --key path for a new registry"])
    key_path.parent.mkdir(parents=True, exist_ok=True)
    if signing == "ed25519":
        pub_path = Path(str(key_path) + ".pub")
        if pub_path.exists() or pub_path.is_symlink():
            raise PkgError(f"public key file already exists: "
                           f"{pub_path}", code="key_exists")
        fd = os.open(key_path, os.O_CREAT | os.O_EXCL | os.O_WRONLY,
                     0o600)
        os.close(fd)
        try:
            proc = subprocess.run(
                [_openssl(), "genpkey", "-algorithm", "ED25519",
                 "-out", str(key_path)],
                capture_output=True, text=True, timeout=30)
            if proc.returncode != 0:
                raise PkgError(
                    f"openssl genpkey failed: {proc.stderr.strip()}",
                    code="keygen_failed")
            os.chmod(key_path, 0o600)
            proc = subprocess.run(
                [_openssl(), "pkey", "-in", str(key_path),
                 "-pubout", "-out", str(pub_path)],
                capture_output=True, text=True, timeout=30)
            if proc.returncode != 0:
                raise PkgError(
                    f"openssl pubout failed: {proc.stderr.strip()}",
                    code="keygen_failed")
        except BaseException:
            key_path.unlink(missing_ok=True)
            pub_path.unlink(missing_ok=True)
            raise
        return {"key": str(key_path), "public_key": str(pub_path),
                "signature_alg": "ed25519"}
    try:
        fd = os.open(key_path, os.O_CREAT | os.O_EXCL | os.O_WRONLY,
                     0o600)
    except FileExistsError:
        raise PkgError(f"key file already exists: {key_path} "
                       "(refusing to overwrite a signing key)",
                       code="key_exists")
    with os.fdopen(fd, "w", encoding="utf-8") as fh:
        fh.write(secrets.token_hex(32) + "\n")
    try:
        os.chmod(key_path, 0o600)
    except OSError:
        pass
    return {"key": str(key_path), "public_key": None,
            "signature_alg": "hmac-sha256"}


def cmd_registry_keygen(args: argparse.Namespace) -> int:
    info = _write_key_file(Path(args.key),
                           getattr(args, "signing", None) or "hmac")
    if info["signature_alg"] == "ed25519":
        human = [f"ed25519 private key written to {info['key']} "
                 "(keep it private; it signs the registry)",
                 f"public key written to {info['public_key']} "
                 "(distribute this file out of band; verifiers "
                 "need only it)"]
    else:
        human = [f"registry key written to {info['key']} (keep it "
                 "private; whoever holds it can sign the registry)"]
    return emit(info, human)


def _write_index(registry: Path, index: dict, material: dict) -> None:
    index["signature_alg"] = material["alg"]
    index["signature"] = _sign_with(index, material)
    tmp = registry / (REGISTRY_INDEX + ".tmp")
    if tmp.is_symlink():
        raise PkgError(f"refusing to write index through symlink "
                       f"{tmp}", code="registry_tampered")
    with open(tmp, "w", encoding="utf-8") as fh:
        fh.write(json.dumps(index, indent=2, sort_keys=True) + "\n")
        fh.flush()
        os.fsync(fh.fileno())
    os.replace(tmp, registry / REGISTRY_INDEX)


def _publish(pkg: Package, registry: Path, key_path: Path) -> dict:
    """Pack (deterministically) into the registry and re-sign the
    index with the updated hash graph. Dependencies must already be
    published at a version satisfying the constraint: the graph hash
    names exact dependency versions, never a floating constraint.
    Published versions are immutable: re-publishing the same
    name+version with different content is refused (bump the
    version); identical re-publish is idempotent and keeps
    yank/deprecate flags."""
    material = _key_material(key_path)
    registry.mkdir(parents=True, exist_ok=True)
    archive_name = f"{pkg.name}-{pkg.version}.nod3pkg"
    index = _load_index(registry)
    if index["packages"] or "signature" in index:
        # Never bless a tampered registry by signing over it. The
        # one allowed orphan is this very archive (crash between
        # archive write and index write on a previous publish).
        index = verify_registry(
            registry, key_path,
            allow_unindexed=frozenset({archive_name}))
    files = pkg.verified_files()
    file_hashes = {rel: file_digest(data)
                   for rel, data in sorted(files.items())}
    resolved = {}
    for dep, constraint in sorted(pkg.manifest["dependencies"].items()):
        versions = index["packages"].get(dep, {})
        candidates = [v for v, info in versions.items()
                      if not info.get("yanked")
                      and satisfies(parse_version(v), constraint, dep)]
        if not candidates:
            yanked_only = [v for v in versions
                           if satisfies(parse_version(v), constraint,
                                        dep)]
            raise PkgError(
                f"cannot publish {pkg.name}: dependency {dep} "
                f"{constraint!r} is not in the registry"
                + (" (only yanked versions match)" if yanked_only
                   else " yet")
                + " (publish dependencies first; the graph hash "
                  "pins exact versions)",
                code="missing_dependency",
                repair=[{"action": "publish_dependency",
                         "package": dep, "constraint": constraint}]
                + ([{"action": "unyank", "package": dep,
                     "versions": yanked_only}] if yanked_only
                   else []))
        resolved[dep] = max(candidates, key=parse_version)
    dep_graph = {dep: index["packages"][dep][ver]["graph_hash"]
                 for dep, ver in sorted(resolved.items())}
    graph_hash = _graph_hash(pkg.name, pkg.version, file_hashes,
                             dep_graph)
    existing = index["packages"].get(pkg.name, {}).get(pkg.version)
    if existing is not None and existing["graph_hash"] != graph_hash:
        raise PkgError(
            f"{pkg.name} {pkg.version} is already published with "
            "different content; published versions are immutable",
            code="version_immutable",
            repair=[{"action": "bump_version", "package": pkg.name,
                     "version": pkg.version},
                    "yank the bad version and publish a fixed one "
                    "under a new version number"])
    archive_path = registry / archive_name
    if archive_path.is_symlink():
        raise PkgError(
            f"refusing to publish through a symlink in {registry}",
            code="registry_tampered")
    manifest = pkg.packed_manifest(files)
    fd, tmp_name = tempfile.mkstemp(prefix=".publish-",
                                    dir=registry)
    os.close(fd)
    try:
        with zipfile.ZipFile(tmp_name, "w",
                             zipfile.ZIP_DEFLATED) as zf:
            stamp = zipfile.ZipInfo(
                MANIFEST, date_time=(1980, 1, 1, 0, 0, 0))
            stamp.external_attr = 0o644 << 16
            zf.writestr(stamp, json.dumps(manifest, indent=2,
                                          sort_keys=True) + "\n")
            for rel in sorted(files):
                info = zipfile.ZipInfo(
                    rel, date_time=(1980, 1, 1, 0, 0, 0))
                info.external_attr = 0o644 << 16
                zf.writestr(info, files[rel])
        os.replace(tmp_name, archive_path)
    except BaseException:
        Path(tmp_name).unlink(missing_ok=True)
        raise
    entry = {
        "archive": archive_name,
        "archive_sha256": hashlib.sha256(
            archive_path.read_bytes()).hexdigest(),
        "entry": manifest["entry"],
        "description": manifest["description"],
        "dependencies": manifest["dependencies"],
        "resolved_dependencies": resolved,
        "files": file_hashes,
        "graph_hash": graph_hash,
    }
    if existing is not None:  # idempotent re-publish keeps flags
        for flag in ("yanked", "yank_reason", "deprecated",
                     "deprecation_message"):
            if flag in existing:
                entry[flag] = existing[flag]
    index["packages"].setdefault(pkg.name, {})[pkg.version] = entry
    _write_index(registry, index, material)
    return entry


def cmd_publish(args: argparse.Namespace) -> int:
    pkg = Package(Path(args.source))
    entry = _publish(pkg, Path(args.registry), Path(args.key))
    return emit(
        {"published": {"name": pkg.name, "version": pkg.version,
                       "archive": entry["archive"],
                       "graph_hash": entry["graph_hash"],
                       "registry": args.registry}},
        [f"published {pkg.name} {pkg.version} -> "
         f"{args.registry}/{entry['archive']} "
         f"graph={entry['graph_hash'][:16]}... (index re-signed)"])


def cmd_registry_verify(args: argparse.Namespace) -> int:
    index = verify_registry(Path(args.registry), Path(args.key))
    total = sum(len(v) for v in index["packages"].values())
    return emit(
        {"registry": _registry_label(args), "verified": True,
         "signature_alg": index.get("signature_alg", "hmac-sha256"),
         "packages": len(index["packages"]), "versions": total},
        [f"ok registry {_registry_label(args)}: {total} package "
         "version(s), signature + archive hashes + hash graph "
         "verified"])


# ------------------------------------------------- registry commands

def _registry_index_for_read(registry: Path,
                             key: str | None) -> tuple[dict, bool]:
    """Signature+graph-verified index when a key is given (archives
    are not read: search answers from the signed index, blocco D);
    otherwise the raw index, clearly labelled unverified
    (search/list/info only - install always verifies the chosen
    archives too, `registry verify` audits every archive)."""
    if not registry.is_dir():
        raise PkgError(f"registry directory not found: {registry}",
                       code="registry_missing",
                       repair=[{"action": "registry_init",
                                "registry": str(registry)}])
    if key:
        return _verify_registry_index(registry, Path(key)), True
    return _load_index(registry), False


def _version_summaries(index: dict, name: str) -> list[dict]:
    out = []
    for version in sorted(index["packages"].get(name, {}),
                          key=parse_version):
        info = index["packages"][name][version]
        out.append({
            "version": version,
            "description": info.get("description", ""),
            "dependencies": info.get("dependencies", {}),
            "yanked": bool(info.get("yanked")),
            "deprecated": bool(info.get("deprecated")),
            "graph_hash": info.get("graph_hash"),
            "files": len(info.get("files", {})),
        })
    return out


def cmd_registry_init(args: argparse.Namespace) -> int:
    registry = Path(args.registry_dir)
    signing = getattr(args, "signing", None) or "hmac"
    if (registry / REGISTRY_INDEX).exists():
        raise PkgError(
            f"{registry} already has a registry index; refusing "
            "to re-initialize over it", code="registry_exists",
            repair=["use the existing registry, or init a new "
                    "directory and mirror into it (registry import)"])
    if registry.exists() and any(registry.iterdir()):
        raise PkgError(
            f"{registry} exists and is not empty; refusing to "
            "init a registry over other files",
            code="registry_exists",
            repair=["choose an empty or new directory"])
    key_path = Path(args.key) if args.key else Path(
        str(registry) + ".key")
    key_info = None
    if key_path.exists():
        material = _key_material(key_path)
        want = "ed25519" if signing == "ed25519" else "hmac-sha256"
        if getattr(args, "signing", None) and \
                material["alg"] != want:
            raise PkgError(
                f"existing key {key_path} is {material['alg']}, "
                f"not {want}", code="key_mismatch")
        if material["alg"] == "ed25519" and not material["private"]:
            raise PkgError(
                "registry init needs a signing (private) key, not "
                "a public key", code="public_key_cannot_sign")
    else:
        key_info = _write_key_file(key_path, signing)
        material = _key_material(key_path)
    registry.mkdir(parents=True, exist_ok=True)
    index: dict = {"version": 1, "packages": {}}
    if getattr(args, "name", None):
        index["name"] = args.name
    _write_index(registry, index, material)
    result = {"registry": str(registry),
              "signature_alg": material["alg"],
              "key": str(key_path),
              "public_key": key_info["public_key"] if key_info
              else None}
    human = [f"initialized empty signed registry at {registry} "
             f"({material['alg']})",
             f"signing key: {key_path} (keep private; it is NOT "
             "inside the registry directory)"]
    if result["public_key"]:
        human.append(f"public key: {result['public_key']} "
                     "(distribute out of band to verifiers)")
    human.append("next: registry add <package> --registry "
                 f"{registry} --key {key_path}")
    return emit(result, human)


def cmd_registry_search(args: argparse.Namespace) -> int:
    registry = Path(args.registry)
    index, verified = _registry_index_for_read(registry, args.key)
    query = (args.query or "").lower()
    results = []
    for name in sorted(index["packages"]):
        versions = _version_summaries(index, name)
        live = [v for v in versions if not v["yanked"]]
        latest = (live or versions)[-1] if versions else None
        description = latest["description"] if latest else ""
        if query and query not in name.lower() and \
                query not in description.lower():
            continue
        results.append({
            "name": name, "description": description,
            "latest": latest["version"] if latest else None,
            "versions": [v["version"] for v in versions],
            "yanked": [v["version"] for v in versions if v["yanked"]],
            "deprecated": bool(latest and latest["deprecated"]),
        })
    human = []
    if not verified:
        human.append("warning: no --key given, index NOT verified")
    for item in results:
        flags = ""
        if item["yanked"]:
            flags += f" yanked={','.join(item['yanked'])}"
        if item["deprecated"]:
            flags += " deprecated"
        human.append(f"{item['name']} {item['latest']} - "
                     f"{_clean_text(item['description']) or '(no description)'}"
                     f"{flags}")
    if not results:
        human.append(f"no packages match {args.query!r}")
    return emit({"registry": _registry_label(args), "verified": verified,
                 "results": results}, human)


def cmd_registry_list(args: argparse.Namespace) -> int:
    args.query = ""
    return cmd_registry_search(args)


def cmd_registry_info(args: argparse.Namespace) -> int:
    registry = Path(args.registry)
    index, verified = _registry_index_for_read(registry, args.key)
    if args.name not in index["packages"]:
        raise PkgError(
            f"package {args.name!r} is not in registry {registry}",
            code="missing_dependency",
            repair=[{"action": "registry_search",
                     "query": args.name}])
    versions = _version_summaries(index, args.name)
    if getattr(args, "version", None):
        versions = [v for v in versions
                    if v["version"] == args.version]
        if not versions:
            raise PkgError(
                f"{args.name} {args.version} is not in the registry",
                code="missing_dependency",
                repair=[{"action": "registry_info",
                         "package": args.name}])
    human = []
    if not verified:
        human.append("warning: no --key given, index NOT verified")
    for v in versions:
        flags = (" yanked" if v["yanked"] else "") + \
                (" deprecated" if v["deprecated"] else "")
        deps = ", ".join(f"{d} {c}" for d, c in
                         sorted(v["dependencies"].items())) or "-"
        human.append(f"{args.name} {v['version']}{flags} "
                     f"files={v['files']} deps: {deps}")
        if v["description"]:
            human.append(f"  {_clean_text(v['description'])}")
        human.append(f"  graph={str(v['graph_hash'])[:16]}... "
                     f'import "pkg:{args.name}";')
    return emit({"registry": _registry_label(args), "verified": verified,
                 "name": args.name, "versions": versions}, human)


def _mutate_registry_entry(args, mutate, verb: str) -> int:
    registry = Path(args.registry)
    material = _key_material(Path(args.key))
    index = verify_registry(registry, Path(args.key))
    versions = index["packages"].get(args.name)
    if not versions:
        raise PkgError(
            f"package {args.name!r} is not in registry {registry}",
            code="missing_dependency",
            repair=[{"action": "registry_search",
                     "query": args.name}])
    if getattr(args, "all", False):
        targets = sorted(versions, key=parse_version)
    elif getattr(args, "version", None):
        if args.version not in versions:
            raise PkgError(
                f"{args.name} {args.version} is not in the registry",
                code="missing_dependency",
                repair=[{"action": "registry_info",
                         "package": args.name}])
        targets = [args.version]
    else:
        raise PkgError(
            f"registry {verb} needs a VERSION or --all",
            code="usage")
    for version in targets:
        mutate(versions[version])
    _write_index(registry, index, material)
    return emit(
        {"registry": args.registry, "package": args.name,
         verb: targets},
        [f"{verb} {args.name} {', '.join(targets)} "
         "(index re-signed)"])


def cmd_registry_yank(args: argparse.Namespace) -> int:
    def mutate(info: dict) -> None:
        if args.undo:
            info.pop("yanked", None)
            info.pop("yank_reason", None)
        else:
            info["yanked"] = True
            if args.reason:
                info["yank_reason"] = args.reason
    return _mutate_registry_entry(
        args, mutate, "unyanked" if args.undo else "yanked")


def cmd_registry_deprecate(args: argparse.Namespace) -> int:
    def mutate(info: dict) -> None:
        if args.undo:
            info.pop("deprecated", None)
            info.pop("deprecation_message", None)
        else:
            info["deprecated"] = True
            if args.reason:
                info["deprecation_message"] = args.reason
    return _mutate_registry_entry(
        args, mutate,
        "undeprecated" if args.undo else "deprecated")


BUNDLE_FORMAT = "nod3-registry-bundle/1"


def cmd_registry_export(args: argparse.Namespace) -> int:
    """Mirror export: the whole verified registry as one file."""
    registry = Path(args.registry)
    index = verify_registry(registry, Path(args.key))
    out = Path(args.output)
    if out.is_symlink():
        raise PkgError(f"refusing to export over symlink {out}")
    try:
        if out.resolve().parent == registry.resolve():
            raise PkgError(
                "refusing to export the bundle inside the registry "
                "directory itself", code="usage",
                repair=["choose an output path outside --registry"])
    except OSError:
        pass
    names = [REGISTRY_INDEX] + sorted(
        info["archive"]
        for versions in index["packages"].values()
        for info in versions.values())
    hashes = {}
    total = 0
    for name in names:
        data = (registry / name).read_bytes()
        total += len(data)
        if total > MAX_BUNDLE_UNCOMPRESSED:
            raise PkgError(
                f"registry over {MAX_BUNDLE_UNCOMPRESSED} bytes; "
                "too large for one mirror bundle",
                code="archive_too_large")
        hashes[name] = hashlib.sha256(data).hexdigest()
    bundle_meta = {"format": BUNDLE_FORMAT,
                   "registry_name": index.get("name"),
                   "signature_alg": index.get("signature_alg",
                                              "hmac-sha256"),
                   "versions": sum(len(v) for v in
                                   index["packages"].values()),
                   "files": hashes}
    fd, tmp_name = tempfile.mkstemp(prefix=".bundle-",
                                    dir=str(out.parent)
                                    if str(out.parent) else ".")
    os.close(fd)
    try:
        with zipfile.ZipFile(tmp_name, "w",
                             zipfile.ZIP_DEFLATED) as zf:
            def write(name: str, data: bytes) -> None:
                info = zipfile.ZipInfo(
                    name, date_time=(1980, 1, 1, 0, 0, 0))
                info.external_attr = 0o644 << 16
                zf.writestr(info, data)
            write("bundle.json", (json.dumps(
                bundle_meta, indent=2, sort_keys=True) + "\n"
            ).encode("utf-8"))
            for name in names:
                write(name, (registry / name).read_bytes())
        os.replace(tmp_name, out)
    except BaseException:
        Path(tmp_name).unlink(missing_ok=True)
        raise
    return emit(
        {"bundle": str(out), "versions": bundle_meta["versions"],
         "bytes": out.stat().st_size,
         "sha256": hashlib.sha256(out.read_bytes()).hexdigest()},
        [f"exported registry mirror -> {out} "
         f"({bundle_meta['versions']} version(s), "
         f"{out.stat().st_size} bytes; import verifies the signed "
         "index before trusting anything)"])


def cmd_registry_import(args: argparse.Namespace) -> int:
    """Mirror import: verify the bundle completely in staging, then
    swap it in atomically. Nothing in a bundle is ever executed."""
    bundle = Path(args.bundle)
    registry = Path(args.registry)
    if bundle.is_symlink() or not bundle.is_file():
        raise PkgError(f"bundle not found: {bundle}",
                       code="registry_missing")
    if bundle.stat().st_size > MAX_BUNDLE_BYTES:
        raise PkgError(
            f"bundle over {MAX_BUNDLE_BYTES} bytes (zip-bomb "
            "refusal)", code="archive_too_large")
    try:
        zf = zipfile.ZipFile(bundle)
    except zipfile.BadZipFile as exc:
        raise PkgError(f"{bundle}: not a registry bundle (zip)",
                       code="registry_tampered") from exc
    infos = zf.infolist()
    if len(infos) > MAX_BUNDLE_ENTRIES:
        raise PkgError(
            f"bundle over {MAX_BUNDLE_ENTRIES} entries",
            code="archive_too_large")
    names = [i.filename for i in infos]
    if len(names) != len(set(names)):
        raise PkgError("bundle has duplicate entries",
                       code="registry_tampered")
    declared = 0
    for info in infos:
        name = info.filename
        if "/" in name or "\\" in name or name in ("", ".", "..") \
                or not (name in ("bundle.json", REGISTRY_INDEX)
                        or name.endswith(".nod3pkg")):
            raise PkgError(
                f"bundle entry refused: {name!r} (flat "
                "index/archives only, no traversal)",
                code="registry_tampered")
        if info.flag_bits & 0x1:
            raise PkgError(f"bundle entry encrypted: {name!r}",
                           code="registry_tampered")
        mode = info.external_attr >> 16
        if mode and (mode & 0o170000) == 0o120000:
            raise PkgError(
                f"bundle symlink entry refused: {name!r}",
                code="registry_tampered")
        declared += info.file_size
        cap = MAX_INDEX_BYTES if name == REGISTRY_INDEX else \
            MAX_ARCHIVE_BYTES if name.endswith(".nod3pkg") else \
            1024 * 1024
        if info.file_size > cap:
            raise PkgError(
                f"bundle entry {name!r} declares {info.file_size} "
                f"bytes, over its {cap}-byte cap",
                code="archive_too_large")
    if declared > MAX_BUNDLE_UNCOMPRESSED:
        raise PkgError(
            f"bundle declares {declared} uncompressed bytes, over "
            f"the {MAX_BUNDLE_UNCOMPRESSED}-byte cap (zip-bomb "
            "refusal, nothing extracted)",
            code="archive_too_large")
    if "bundle.json" not in names or REGISTRY_INDEX not in names:
        raise PkgError("bundle missing bundle.json/index.json",
                       code="registry_tampered")
    registry.parent.mkdir(parents=True, exist_ok=True)
    staging = Path(tempfile.mkdtemp(
        prefix=".registry-import-", dir=registry.parent))
    try:
        for info in infos:
            if info.filename == "bundle.json":
                continue
            # Stream out with a hard cap, never trust declared size.
            cap = MAX_INDEX_BYTES if info.filename == REGISTRY_INDEX \
                else MAX_ARCHIVE_BYTES
            written = 0
            with zf.open(info) as src, \
                    open(staging / info.filename, "wb") as dst:
                while True:
                    chunk = src.read(1024 * 1024)
                    if not chunk:
                        break
                    written += len(chunk)
                    if written > cap:
                        raise PkgError(
                            f"bundle entry {info.filename!r} "
                            "expanded past its cap; refusing",
                            code="archive_too_large")
                    dst.write(chunk)
        try:
            meta = json.loads(zf.read("bundle.json").decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            raise PkgError(f"bundle.json malformed: {exc}",
                           code="registry_tampered")
        if not isinstance(meta, dict) or \
                meta.get("format") != BUNDLE_FORMAT or \
                not isinstance(meta.get("files"), dict):
            raise PkgError("bundle.json has an unknown format",
                           code="registry_tampered")
        for name, digest in meta["files"].items():
            staged_file = staging / name
            if name not in names or not staged_file.is_file() or \
                    hashlib.sha256(staged_file.read_bytes()
                                   ).hexdigest() != digest:
                raise PkgError(
                    f"bundle file {name!r} does not match "
                    "bundle.json hashes; refusing bundle",
                    code="registry_tampered")
        verify_key = Path(args.from_key or args.key)
        index = verify_registry(staging, verify_key)
        if args.from_key:
            # Explicit trust transfer: both keys present, index
            # re-signed under the target key (e.g. HMAC -> Ed25519
            # migration), then verified again under it.
            material = _key_material(Path(args.key))
            _write_index(staging, index, material)
            index = verify_registry(staging, Path(args.key))
        total = sum(len(v) for v in index["packages"].values())
        if registry.exists() and any(registry.iterdir()) and \
                not args.force:
            raise PkgError(
                f"{registry} is not empty; refusing to import over "
                "it without --force", code="registry_exists",
                repair=["import into a new directory, or pass "
                        "--force to replace it atomically"])
        backup = None
        try:
            if registry.exists() and any(registry.iterdir()):
                backup = Path(tempfile.mkdtemp(
                    prefix=".registry-old-", dir=registry.parent))
                backup.rmdir()
                os.replace(registry, backup)
            elif registry.exists():
                registry.rmdir()
            os.replace(staging, registry)
        except BaseException:
            if backup is not None and backup.exists() and \
                    not registry.exists():
                os.replace(backup, registry)
            raise
        if backup is not None:
            shutil.rmtree(backup, ignore_errors=True)
        staging = None  # swapped in; do not clean up
    finally:
        zf.close()
        if staging is not None:
            shutil.rmtree(staging, ignore_errors=True)
    return emit(
        {"registry": str(registry), "versions": total,
         "bundle": str(bundle)},
        [f"imported registry mirror {bundle} -> {registry} "
         f"({total} version(s), signed index verified)"])


def _parse_spec(spec: str) -> tuple[str, str]:
    """NAME, NAME@CONSTRAINT or NAME@VERSION (exact)."""
    name, sep, constraint = spec.partition("@")
    if not NAME_RE.match(name) or name in RESERVED_NAMES:
        raise PkgError(f"invalid package spec {spec!r}",
                       code="usage",
                       repair=["use NAME or NAME@CONSTRAINT, e.g. "
                               "demo-greet@^1.0.0"])
    if not sep or not constraint:
        return name, "*"
    _constraint_clauses(constraint, f"spec {spec}")
    return name, constraint


def _cache_dir(args) -> Path | None:
    if getattr(args, "no_cache", False):
        return None
    chosen = getattr(args, "cache", None) or \
        os.environ.get("NOD3PKG_CACHE")
    return Path(chosen) if chosen else None


def _install_from_registry(registry: Path, key_path: Path,
                           project: Path, vendor: bool,
                           specs: list[str], locked: bool,
                           cache: Path | None) -> dict:
    lock = None
    if locked:
        lock = _load_lock(project)
        root_deps = {name: f"={info['version']}"
                     for name, info in lock["packages"].items()}
        if not root_deps:
            raise PkgError("lockfile records no packages",
                           code="usage")
    else:
        root_deps = {}
        for spec in specs:
            name, constraint = _parse_spec(spec)
            if name in root_deps:
                raise PkgError(
                    f"duplicate install spec for {name}",
                    code="usage")
            root_deps[name] = constraint
    index, chosen = _resolve_from_registry(
        registry, key_path, root_deps, cache=cache)
    graph_hashes = {
        name: index["packages"][name][pkg.version]["graph_hash"]
        for name, pkg in chosen.items()}
    if locked and lock is not None:
        for name, pkg in chosen.items():
            recorded = lock["packages"].get(name)
            if recorded is None:
                continue  # transitive of a locked package
            if recorded.get("graph_hash") not in (None,
                                                  graph_hashes[name]):
                raise PkgError(
                    f"locked install refused: {name} "
                    f"{pkg.version} graph hash differs from the "
                    "lockfile (registry content changed under the "
                    "same version)", code="registry_tampered",
                    repair=["investigate the registry, or update "
                            "the lockfile with a normal install"])
            files = pkg.manifest["files"]
            if isinstance(files, dict) and \
                    files != recorded.get("files", {}):
                raise PkgError(
                    f"locked install refused: {name} files differ "
                    "from the lockfile", code="registry_tampered")
    new_lock = _install_tree(project, vendor, chosen, graph_hashes)
    return {"installed": [
                {"name": name, "version": chosen[name].version,
                 "graph_hash": graph_hashes[name]}
                for name in sorted(chosen)],
            "lockfile": str(project / LOCKFILE),
            "recorded": len(new_lock["packages"])}


def cmd_registry_install(args: argparse.Namespace) -> int:
    project = Path(args.project)
    project.mkdir(parents=True, exist_ok=True)
    # Tampered index refused before any usage error (as install);
    # archives are verified for the chosen closure at install.
    _verify_registry_index(Path(args.registry), Path(args.key))
    if not args.specs and not args.locked:
        manifest_path = project / MANIFEST
        if manifest_path.is_file():
            specs = []
            deps = _read_manifest_bytes(
                manifest_path.read_bytes(),
                str(project))["dependencies"]
            specs = [f"{n}@{c}" for n, c in sorted(deps.items())]
            if not specs:
                raise PkgError(
                    "project manifest declares no dependencies",
                    code="usage")
            args.specs = specs
        else:
            raise PkgError(
                "registry install needs NAME[@CONSTRAINT] specs, "
                "--locked, or a project manifest",
                code="usage",
                repair=["registry search --registry DIR --key FILE "
                        "to see what is available"])
    result = _install_from_registry(
        Path(args.registry), Path(args.key), project, args.vendor,
        args.specs, args.locked, _cache_dir(args))
    dest = _packages_dir(project, args.vendor)
    human = [f"installed {i['name']} {i['version']} -> "
             f"{dest / i['name']}" for i in result["installed"]]
    human.append(f"lockfile {result['lockfile']} "
                 f"({result['recorded']} packages recorded)")
    return emit(result, human)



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
        # NOD3 strings are UTF-8 bytes with only \\, \", \n, \r, \t
        # escapes: json.dumps' \uXXXX form is not valid NOD3.
        return json.dumps(value, ensure_ascii=False)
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
                or fname in seen or fname in GEN_RESERVED:
            raise PkgError(f"gen: invalid/duplicate/reserved "
                           f"function {fname!r}")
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
        index, chosen = _resolve_from_registry(
            Path(args.registry), Path(args.key), deps)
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
        index, chosen = _resolve_from_registry(
            Path(args.registry), Path(args.key),
            {name: f"={version}"})
        graph_hashes = {
            n: index["packages"][n][pkg.version]["graph_hash"]
            for n, pkg in chosen.items()}
        _install_tree(project, False, chosen, graph_hashes)
        print(f"installed {name} {version} -> "
              f"{project}/.nod3/packages/{name} "
              f"(lockfile {project}/{LOCKFILE})")
    return 0


def _remote_install_selection(args: argparse.Namespace,
                              index: dict) -> frozenset:
    """Which (name, version) archives an HTTP install must download:
    resolve the request against the signed index metadata (the same
    resolution the install then repeats on the staged directory).
    Undeterminable requests (usage errors the command itself will
    report) select nothing, so no archive is fetched for them."""
    project = Path(getattr(args, "project", "."))
    locked = bool(getattr(args, "locked", False))
    roots: list[Package] = []
    if args.fn is cmd_registry_install:
        specs = list(args.specs)
        if locked:
            lock = _load_lock(project)
            root_deps = {n: f"={i['version']}"
                         for n, i in lock["packages"].items()}
            if not root_deps:
                return frozenset()
        else:
            if not specs:
                manifest_path = project / MANIFEST
                if not manifest_path.is_file():
                    return frozenset()
                deps = _read_manifest_bytes(
                    manifest_path.read_bytes(),
                    str(project))["dependencies"]
                specs = [f"{n}@{c}" for n, c in sorted(deps.items())]
                if not specs:
                    return frozenset()
            root_deps = {}
            for spec in specs:
                name, constraint = _parse_spec(spec)
                if name in root_deps:
                    raise PkgError(
                        f"duplicate install spec for {name}",
                        code="usage")
                root_deps[name] = constraint
    else:  # plain install --registry URL
        sources = list(args.sources)
        if locked:
            if sources:
                return frozenset()
            lock = _load_lock(project)
            root_deps = {n: f"={i['version']}"
                         for n, i in lock["packages"].items()}
            if not root_deps:
                return frozenset()
        else:
            specs = [x for x in sources if not Path(x).exists()]
            pinned = [x for x in sources if Path(x).exists()]
            roots = [Package(Path(x)) for x in pinned]
            if not pinned and not specs:
                manifest_path = project / MANIFEST
                if not manifest_path.is_file():
                    return frozenset()
                deps = _read_manifest_bytes(
                    manifest_path.read_bytes(),
                    str(project))["dependencies"]
                specs = [f"{n}@{c}" for n, c in sorted(deps.items())]
                if not specs:
                    return frozenset()
            root_deps = {}
            for spec in specs:
                name, constraint = _parse_spec(spec)
                root_deps[name] = constraint
    chosen = resolve(
        roots, root_deps, _index_pool(index),
        excluded=_yanked_set(index),
        source_label=f"registry {args.registry} (self-hosted; "
                     "publish it on the server first)")
    return frozenset((name, pkg.version)
                     for name, pkg in chosen.items())


def main(argv: list[str]) -> int:
    global JSON_MODE
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument(
        "--json", action="store_true",
        help="machine-readable JSON result on stdout; errors as "
             '{"ok": false, "error": {code, message, repair, '
             'detail}}')
    registry_args = argparse.ArgumentParser(add_help=False)
    registry_args.add_argument(
        "--registry",
        help="signed registry directory, or http(s):// URL of a "
             "self-hosted read-only registry (registry serve) for "
             "search/list/info/install/verify; read/install "
             "commands default to $NOD3PKG_REGISTRY or the project "
             "config written by `registry use`")
    registry_args.add_argument(
        "--key",
        help="registry key file (HMAC hex, or Ed25519 PEM; "
             "public key suffices to verify/install; read/install "
             "commands default to $NOD3PKG_KEY or the project "
             "config)")
    registry_args.add_argument(
        "--token",
        help="bearer token for an HTTP registry "
             "(or $NOD3PKG_TOKEN)")
    cache_args = argparse.ArgumentParser(add_help=False)
    cache_args.add_argument(
        "--cache",
        help="content-addressed verified-archive cache directory "
             "(or $NOD3PKG_CACHE)")
    cache_args.add_argument("--no-cache", action="store_true",
                            help="ignore $NOD3PKG_CACHE")

    parser = argparse.ArgumentParser(
        prog="nod3pkg", description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("pack", parents=[common],
                       help="pack a package directory to .nod3pkg")
    p.add_argument("source")
    p.add_argument("-o", "--output")
    p.set_defaults(fn=cmd_pack)

    p = sub.add_parser("verify", parents=[common],
                       help="verify hashes of packages/project")
    p.add_argument("sources", nargs="*")
    p.add_argument("--project")
    p.add_argument("--vendor", action="store_true")
    p.set_defaults(fn=cmd_verify)

    p = sub.add_parser(
        "install", parents=[common, cache_args],
        help="install packages (offline): sources, NAME[@CONSTRAINT] "
             "specs with --registry, project manifest deps, or "
             "--locked")
    p.add_argument("sources", nargs="*",
                   help=".nod3pkg/dir sources, or NAME[@CONSTRAINT] "
                        "specs when --registry is given")
    p.add_argument("--from", dest="from_dir",
                   help="local directory of .nod3pkg/package dirs "
                        "for dependency resolution (no network)")
    p.add_argument("--project", default=".")
    p.add_argument("--vendor", action="store_true",
                   help="install into vendor/ instead of "
                        ".nod3/packages/")
    p.add_argument("--registry",
                   help="signed registry directory or http(s):// "
                        "self-hosted registry URL (verified "
                        "before install)")
    p.add_argument("--key", help="registry key file")
    p.add_argument("--token",
                   help="bearer token for an HTTP registry "
                        "(or $NOD3PKG_TOKEN)")
    p.add_argument("--locked", action="store_true",
                   help="install exactly the lockfile versions, "
                        "refusing any content drift")
    p.set_defaults(fn=cmd_install)

    p = sub.add_parser("gen", parents=[common],
                       help="generate+verify a package from a "
                            "schema/intent JSON")
    p.add_argument("schema")
    p.add_argument("--out", required=True)
    p.add_argument("--force", action="store_true")
    p.add_argument("--registry")
    p.add_argument("--key")
    p.add_argument("--project",
                   help="also install into this project from the "
                        "registry")
    p.set_defaults(fn=cmd_gen)

    p = sub.add_parser("registry-keygen", parents=[common],
                       help="create a registry signing key")
    p.add_argument("--key", required=True)
    p.add_argument("--signing", choices=("hmac", "ed25519"),
                   default="hmac",
                   help="hmac: symmetric hex key, zero dependencies "
                        "(default). ed25519: asymmetric via the "
                        "openssl CLI; writes <key>.pub for "
                        "verifiers")
    p.set_defaults(fn=cmd_registry_keygen)

    p = sub.add_parser("publish", parents=[common],
                       help="publish to a signed offline registry "
                            "(alias: registry add)")
    p.add_argument("source")
    p.add_argument("--registry", required=True)
    p.add_argument("--key", required=True)
    p.set_defaults(fn=cmd_publish)

    p = sub.add_parser("registry-verify", parents=[common],
                       help="verify a signed offline registry "
                            "(alias: registry verify)")
    p.add_argument("--registry", required=True)
    p.add_argument("--key", required=True)
    p.set_defaults(fn=cmd_registry_verify)

    p = sub.add_parser("list", parents=[common],
                       help="list installed packages from lockfile")
    p.add_argument("--project", default=".")
    p.add_argument("--vendor", action="store_true")
    p.set_defaults(fn=cmd_list)

    # ---- registry <subcommand>: the offline registry as a tool
    reg = sub.add_parser(
        "registry", help="signed offline registry: init/add/search/"
                         "list/info/install/yank/deprecate/export/"
                         "import/verify")
    reg_sub = reg.add_subparsers(dest="registry_command",
                                 required=True)

    p = reg_sub.add_parser(
        "init", parents=[common],
        help="create an empty signed registry (+ key if needed)")
    p.add_argument("registry_dir")
    p.add_argument("--key",
                   help="signing key file (created if absent; "
                        "default: <registry>.key next to the "
                        "registry, never inside it)")
    p.add_argument("--signing", choices=("hmac", "ed25519"),
                   help="key type when creating a key (default "
                        "hmac; ed25519 = public key for verifiers)")
    p.add_argument("--name", help="registry display name")
    p.set_defaults(fn=cmd_registry_init)

    for verb in ("add", "publish"):
        p = reg_sub.add_parser(
            verb, parents=[common, registry_args],
            help="publish a package dir/.nod3pkg into the registry "
                 "(versions are immutable)")
        p.add_argument("source")
        p.set_defaults(fn=cmd_publish)

    p = reg_sub.add_parser(
        "search", parents=[common, registry_args],
        help="search name/description (key optional; without it "
             "the index is labelled unverified)")
    p.add_argument("query", nargs="?", default="")
    p.set_defaults(fn=cmd_registry_search)

    p = reg_sub.add_parser(
        "list", parents=[common, registry_args],
        help="list every package in the registry")
    p.set_defaults(fn=cmd_registry_list)

    p = reg_sub.add_parser(
        "info", parents=[common, registry_args],
        help="versions/deps/flags of one package")
    p.add_argument("name")
    p.add_argument("--version")
    p.set_defaults(fn=cmd_registry_info)

    p = reg_sub.add_parser(
        "install", parents=[common, registry_args, cache_args],
        help="install NAME[@CONSTRAINT] specs from the verified "
             "registry (or project manifest deps, or --locked)")
    p.add_argument("specs", nargs="*")
    p.add_argument("--project", default=".")
    p.add_argument("--vendor", action="store_true")
    p.add_argument("--locked", action="store_true",
                   help="install exactly the lockfile versions "
                        "(yanked versions still install when "
                        "locked/exactly pinned)")
    p.set_defaults(fn=cmd_registry_install)

    for verb, fn, help_text in (
            ("yank", cmd_registry_yank,
             "yank a version: no new resolutions select it, "
             "lockfiles/exact pins still install it"),
            ("deprecate", cmd_registry_deprecate,
             "deprecate a version: still installs, with a warning")):
        p = reg_sub.add_parser(verb, parents=[common, registry_args],
                               help=help_text)
        p.add_argument("name")
        p.add_argument("version", nargs="?")
        p.add_argument("--all", action="store_true",
                       help="apply to every version")
        p.add_argument("--reason", "--message", dest="reason",
                       help="reason recorded in the signed index")
        p.add_argument("--undo", action="store_true")
        p.set_defaults(fn=fn)

    p = reg_sub.add_parser(
        "export", parents=[common, registry_args],
        help="export the verified registry as one mirror bundle "
             "file")
    p.add_argument("-o", "--output", required=True)
    p.set_defaults(fn=cmd_registry_export)

    p = reg_sub.add_parser(
        "import", parents=[common, registry_args],
        help="import a mirror bundle (verified in staging, "
             "swapped in atomically)")
    p.add_argument("bundle")
    p.add_argument("--force", action="store_true",
                   help="replace a non-empty registry directory")
    p.add_argument("--from-key",
                   help="verify the bundle with this (old) key and "
                        "re-sign under --key: explicit trust "
                        "transfer, e.g. HMAC -> Ed25519")
    p.set_defaults(fn=cmd_registry_import)

    p = reg_sub.add_parser(
        "verify", parents=[common, registry_args],
        help="verify signature + archive hashes + hash graph")
    p.set_defaults(fn=cmd_registry_verify)

    p = reg_sub.add_parser(
        "serve", parents=[common, registry_args],
        help="serve a local registry read-only over HTTP for a "
             "LAN/self-hosted setup (clients pass the URL as "
             "--registry; publishing stays local)")
    p.add_argument("--host", default="127.0.0.1",
                   help="bind address (default 127.0.0.1; use "
                        "0.0.0.0 for the LAN, with --token)")
    p.add_argument("--port", type=int, default=8765,
                   help="bind port (default 8765; 0 = free port, "
                        "printed at startup)")
    p.add_argument("--allow-anonymous", action="store_true",
                   help="serve a non-loopback address without a "
                        "bearer token (trusted network only)")
    p.add_argument("--quiet", action="store_true",
                   help="do not log requests to stderr")
    p.set_defaults(fn=cmd_registry_serve)

    p = reg_sub.add_parser(
        "use", parents=[common],
        help="record the default registry+key for a project "
             "(.nod3/registry.json; token never stored) so "
             "search/install/verify need no flags")
    p.add_argument("registry_value",
                   help="registry directory or http(s):// URL")
    p.add_argument("--key", required=True,
                   help="registry key file (Ed25519 .pub for a "
                        "self-hosted registry)")
    p.add_argument("--project", default=".")
    p.add_argument("--force", action="store_true",
                   help="replace a different recorded registry")
    p.set_defaults(fn=cmd_registry_use)

    p = reg_sub.add_parser(
        "fingerprint", parents=[common],
        help="SHA256 fingerprint of an Ed25519 public key, for "
             "out-of-band comparison with the serve banner")
    p.add_argument("--key", required=True)
    p.set_defaults(fn=cmd_registry_fingerprint)

    args = parser.parse_args(argv[1:])
    JSON_MODE = bool(getattr(args, "json", False))
    LAST_WARNINGS.clear()
    # Client defaults (blocco D): explicit flag > $NOD3PKG_REGISTRY/
    # $NOD3PKG_KEY > project config (`registry use`), for read/
    # install commands only. Write/serve commands always name their
    # local registry directory explicitly, so a client config can
    # never silently retarget a publish.
    _read_fns = (cmd_registry_search, cmd_registry_list,
                 cmd_registry_info, cmd_registry_install,
                 cmd_registry_verify, cmd_install)
    try:
        # Plain install of existing local sources stays offline
        # even in a configured project: the config supplies a
        # registry for spec/manifest/locked installs, it does not
        # turn a local path install into a registry install.
        _local_only_install = (
            args.fn is cmd_install and bool(args.sources)
            and all(Path(x).exists() for x in args.sources)
            and not getattr(args, "registry", None))
        if args.fn in _read_fns and not _local_only_install:
            config_used = None
            if not getattr(args, "registry", None):
                env_registry = os.environ.get("NOD3PKG_REGISTRY")
                if env_registry:
                    args.registry = env_registry
                else:
                    start = Path(getattr(args, "project", ".")
                                 or ".")
                    found = _find_registry_config(start)
                    if found is not None:
                        project_dir, config = found
                        registry_value = config["registry"]
                        if not _is_registry_url(registry_value) \
                                and not Path(
                                    registry_value).is_absolute():
                            registry_value = str(
                                project_dir / registry_value)
                        args.registry = registry_value
                        config_used = project_dir
                        if not getattr(args, "key", None) and \
                                config.get("key"):
                            key_value = config["key"]
                            if not Path(key_value).is_absolute():
                                key_value = str(
                                    project_dir / key_value)
                            args.key = key_value
            if not getattr(args, "key", None) and \
                    os.environ.get("NOD3PKG_KEY"):
                args.key = os.environ["NOD3PKG_KEY"]
            if config_used is not None:
                warn(f"using registry {args.registry} from "
                     f"{config_used / '.nod3' / 'registry.json'} "
                     "(explicit --registry/--key or "
                     "$NOD3PKG_REGISTRY/$NOD3PKG_KEY override)")
    except PkgError as exc:
        print(f"nod3pkg: error: {exc}", file=sys.stderr)
        return 1
    if getattr(args, "registry", None) is None and \
            args.fn not in (cmd_install, cmd_registry_use,
                            cmd_registry_fingerprint,
                            cmd_registry_init, cmd_gen) and \
            hasattr(args, "registry"):
        print("nod3pkg: --registry DIR|URL is required (or record "
              "one with `registry use URL --key KEY.pub`, or set "
              "$NOD3PKG_REGISTRY)", file=sys.stderr)
        return 2
    # Registry read commands make --key optional, write/install
    # commands require it: one clear usage error, not a traceback.
    if getattr(args, "registry", None) and not getattr(args, "key",
                                                       None) and \
            args.fn not in (cmd_registry_search, cmd_registry_list,
                            cmd_registry_info, cmd_install,
                            cmd_registry_serve):
        print(f"nod3pkg: {args.command} needs --key FILE "
              "(the registry index is signed)", file=sys.stderr)
        return 2
    staging = None
    try:
        # Self-hosted HTTP registry: read/install/verify commands
        # accept --registry http(s)://... The remote registry is
        # staged locally (signature checked before any archive
        # download) and the unchanged local verification/install
        # path runs on the staging directory. Write commands
        # (add/publish/yank/deprecate/export/import/gen/serve)
        # stay local by design.
        if _is_registry_url(getattr(args, "registry", None)):
            read_fns = (cmd_registry_search, cmd_registry_list,
                        cmd_registry_info, cmd_registry_install,
                        cmd_registry_verify, cmd_install)
            if args.fn not in read_fns:
                raise PkgError(
                    "an HTTP registry is read-only: publish/yank/"
                    "export/serve operate on the local registry "
                    "directory on the server (e.g. over ssh), "
                    "clients only search/install/verify",
                    code="usage",
                    repair=["run the write command where the "
                            "registry directory lives; `registry "
                            "serve` picks the change up without a "
                            "restart"])
            # Blocco D selective download: install fetches exactly
            # the resolved closure, search/list/info fetch only the
            # (signature-verified) index, verify audits everything.
            if args.fn in (cmd_install, cmd_registry_install):
                select = lambda index: _remote_install_selection(
                    args, index)
            elif args.fn is cmd_registry_verify:
                select = None
            else:
                select = lambda index: frozenset()
            cache = _cache_dir(args) if args.fn in (
                cmd_install, cmd_registry_install) else None
            staging, staged = _materialize_remote_registry(
                args.registry, _registry_token(args),
                Path(args.key) if getattr(args, "key", None)
                else None, select, cache)
            args.registry_url = args.registry
            args.registry = str(staged)
        return args.fn(args)
    except PkgError as exc:
        if JSON_MODE:
            print(json.dumps(
                {"ok": False,
                 "error": {"code": exc.code, "message": str(exc),
                           "repair": exc.repair,
                           "detail": exc.detail}},
                indent=2, sort_keys=True))
        else:
            print(f"nod3pkg: error: {exc}", file=sys.stderr)
            for step in exc.repair:
                text = step if isinstance(step, str) else \
                    json.dumps(step, sort_keys=True)
                print(f"nod3pkg: repair: {text}", file=sys.stderr)
        return 1
    finally:
        if staging is not None:
            staging.cleanup()


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
