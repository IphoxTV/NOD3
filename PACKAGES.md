# NOD3 packages (M11)

Offline packages with semantic versions and SHA-256 verification.
There is **no network registry**: packages come from local directories
or `.nod3pkg` archives you already have (copied, downloaded by other
means, produced by `pack`). The tool never fetches anything.

## Using a package

```nod3
import "pkg:demo-greet";              // the package's entry module
import "pkg:demo-greet/extra.n3";     // a specific module
import "pkg:demo-greet" as Greet;     // qualified, like any import
```

Resolution (shared compiler front-end, so General and PE64 IR79
resolve identically): starting from the importing file's directory
and walking up its ancestors, the first existing
`.nod3/packages/<name>/` or `vendor/<name>/` wins; then the same two
under the working directory; then `$NOD3_PACKAGES/<name>/`.
`pkg:name` reads the entry module from the installed
`nod3-package.json` (`main.n3` if absent); `pkg:name/module.n3`
names a module directly. Package names are
`[a-z0-9][a-z0-9_-]{0,63}`; module paths follow the normal import
rules (relative, `.n3`, no `..`, no absolute paths). Inside a package,
relative imports and `pkg:` imports of its dependencies work as
usual. Plain path imports of an installed tree
(`import "vendor/demo-greet/main.n3";`) also work, unadorned.

The compiler re-verifies the imported module's SHA-256 at compile
time (below); `verify --project` re-checks the whole installed
tree against the lockfile. Do not hand-edit installed trees.

## Package format

A package source is a directory with `nod3-package.json`:

```json
{
  "name": "demo-greet",
  "version": "1.2.0",
  "entry": "main.n3",
  "description": "optional, free text",
  "dependencies": { "demo-shout": "^1.0.0" },
  "files": ["main.n3", "extra.n3"]
}
```

- `name` (required): the regex above; it is also the install
  directory name, so it can never traverse.
- `version` (required): strict `MAJOR.MINOR.PATCH` semver. No
  prerelease/build metadata in M11 (rejected, not ignored).
- `entry` (default `main.n3`): a `.n3` module inside the package.
- `dependencies`: name → constraint (below). A package may not
  depend on itself; dependency cycles are refused at install time.
- `files` (optional in a source directory): explicit file list.
  Without it, `pack` takes every regular file recursively except
  `.nod3/`, `vendor/`, `__pycache__/`, `.git/`, `nod3.lock.json` and
  `*.nod3pkg`. Symlinks are refused, never followed.

`python tools/nod3pkg.py pack <srcdir> [-o out.nod3pkg]` writes a zip
archive (default `<name>-<version>.nod3pkg`) whose manifest records
`"files": { "<path>": "<sha256 hex>", ... }` for every file. Packing
the same tree twice is byte-identical (fixed timestamps). The
per-file hash is **canonical**: SHA-256 over the bytes with CRLF and
lone CR line endings normalized to LF, in both `tools/nod3pkg.py`
(`file_digest`) and the compiler frontend (`gp_sha256_file`).
Package files are text modules, so the hash names the module text:
a tree recorded on Linux verifies on a Windows `core.autocrlf`
checkout and vice versa (CI #25), and existing LF
manifests/lockfiles verify unchanged. Archive (`.nod3pkg` zip)
hashes stay raw-byte exact. Limits,
aligned with the compiler: at most 256 files, 8 MiB per file,
32 MiB total, manifest at most 64 KiB, archive at most 40 MiB
and 320 zip entries (blocco C: entry-flood and oversized-archive
refusals happen before any entry is read).

## Constraints

Comma-separated clauses are ANDed. Each clause is an operator plus a
full `MAJOR.MINOR.PATCH` version: `=`, `==`, `>=`, `<=`, `>`, `<`,
`^` (compatible: `^1.2.3` = `>=1.2.3, <2.0.0`; `^0.2.3` =
`>=0.2.3, <0.3.0`; `^0.0.3` = exactly `0.0.3`), `~` (`~1.2.3` =
`>=1.2.3, <1.3.0`). A bare version means `=`; `*` matches anything.

## Installing

```sh
python tools/nod3pkg.py install demo-greet-1.2.0.nod3pkg --from ./pkgs
python tools/nod3pkg.py install --from ./pkgs            # project manifest deps
python tools/nod3pkg.py install demo-greet-1.2.0.nod3pkg --vendor
python tools/nod3pkg.py list
python tools/nod3pkg.py verify demo-greet-1.2.0.nod3pkg
python tools/nod3pkg.py verify --project .
```

- Sources are `.nod3pkg` archives or package directories given on
  the command line (pinned to exactly those), plus `--from DIR`, a
  local directory scanned for `.nod3pkg` files and package
  directories to satisfy transitive dependencies. With no sources,
  the dependencies declared by `<project>/nod3-package.json` are
  installed (the project itself is not).
- Resolution picks, per package, the highest available version
  satisfying **all** constraints from every requirer. A conflict, a
  missing dependency, or a dependency cycle is a defined error
  naming the constraints and who required them; nothing is installed.
- Every file's SHA-256 is verified against the packed manifest
  before anything is accepted. Archives with unlisted extra files,
  missing files, duplicate entries, symlink entries, absolute or
  `..` paths, Windows reserved names (`CON`, `AUX`, `COM1`, …),
  trailing dot/space components, case-insensitive path collisions
  (paths differing only by letter case, one file on
  Windows/macOS), or a manifest
  without hashes are refused (blocco C). Installation
  stages into a temporary directory inside the destination and only
  then swaps package directories in, so a refused package installs
  nothing and writes nothing outside the destination.
- Destination: `<project>/.nod3/packages/<name>/` by default, or
  `<project>/vendor/<name>/` with `--vendor` (`--project DIR`
  selects the project, default `.`). Reinstalling replaces the
  installed tree of that name (upgrade/downgrade by installing
  another version).
- `<project>/nod3.lock.json` records, per package: version, entry,
  dependencies, install location, and the per-file SHA-256 map.
  `list` reads it; `verify --project` re-hashes the installed trees
  against it (tamper detection after install).

Exit codes: `0` ok, `1` defined refusal (bad/tampered package,
conflict, cycle, missing dependency), `2` usage error. The same
commands are reachable as `python tools/nod3.py pkg ...`.

## Declared limits

- No network registry and no public PKI: the offline registry
  below is HMAC-signed with a local key (custody = trust root, no
  revocation). A `.nod3pkg` from an untrusted source is untrusted
  code, exactly like a source file.
- One installed version per package name per project (no side-by-side
  versions); conflicting constraints are an error, not a nest.
- Package code runs with the importing program's capabilities: the
  M9 capability declaration in the root file governs builtins used
  inside packages too (shared front-end enforcement).
- IR79 ceilings (32 functions, literal slots) apply to the whole
  program including package modules, as with `std/` imports.

## Generation + signed offline registry (SUPERARE blocco 3)

A new package end-to-end in one session, no registry account, no
network:

```sh
python tools/nod3pkg.py registry-keygen --key registry.key
python tools/nod3pkg.py gen schema.json --out mypkg \
    --registry ./registry --key registry.key --project ./consumer
```

The schema/intent JSON declares `name`, `version`, `intent`,
`dependencies`, typed `functions` (each with an `expr` or `body` of
NOD3 code; imports/capabilities/native declarations inside a body
are refused - generated packages are pure, dependencies are
declared) and `tests` (`{call, expect}`). `gen` emits the module,
a mini-spec (`SPEC.md`: intent, import line, signatures, verified
examples) and `test.n3`, then verifies with the real compiler and
by running the tests; a generated package that fails is a defined
refusal and is never published or installed.

The registry is a local directory: `<name>-<version>.nod3pkg`
archives plus `index.json`, HMAC-SHA256 signed with the key file.
Each index entry records the archive SHA-256, per-file hashes, the
exact resolved dependency versions, and a **graph hash** over
(name, version, file hashes, dependency graph hashes) - so the
whole dependency graph is pinned, not just each archive.
`publish` requires dependencies to already be in the registry (the
graph hash names exact versions, never a floating constraint).
`registry-verify` and `install --registry DIR --key FILE` verify
the signature, every archive hash, manifest/file hashes and the
hash graph before installing anything; the lockfile then records
each package's `graph_hash`.

Compile-time integrity: `import "pkg:..."` re-verifies the module's
SHA-256 in the compiler (shared frontend, so General and PE64
resolve identically) against the packed manifest and, for
`vendor/`/`.nod3/packages/` trees, against `nod3.lock.json` - the
anchor outside the package, so re-hashing a tampered manifest does
not help. A source vendor tree with unhashed file lists and no
lockfile stays importable (legacy untrusted local code, like a
plain path import).

Declared limits: the HMAC key authenticates the registry to
whoever holds the key; it is not a public PKI and there is no
revocation list. Treat key custody as the trust root. Measured:
`bench/superare/ecosystem_bench.py` (2 generated packages, one
with a dependency, consumer included, plus hostile tampering of
module/manifest/index/archive/key).
