# NOD3 packages (M11)

Packages with semantic versions and SHA-256 verification. Packages
come from local directories, `.nod3pkg` archives, a **signed
registry** - a local directory (or a single-file mirror bundle)
whose index is signed and hash-pinned, below - or **the same
registry served read-only over HTTP** on a LAN / self-hosted box
(`registry serve`, last section). There is no public/central
registry and no account system: the registry is yours, its signing
key is the trust root, and installs verify it before trusting a
single byte, whatever the transport. Ready-made libraries shipped
in the repo live in `libs/` (textkit/statkit/datekit/tablekit,
`libs/README.md`).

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
- Resolution is a backtracking search (highest versions first,
  most-constrained package first): if the highest version of a
  dependency drags in an unsatisfiable constraint, lower versions
  are tried before giving up, so a solvable graph is not refused
  because of one greedy choice. A conflict, a missing dependency,
  or a dependency cycle is a defined error naming the constraints,
  who required them and the available versions, with
  machine-readable repairs (below); nothing is installed. Search is
  node-budgeted, so a hostile graph cannot make resolution
  exponential.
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
  nothing and writes nothing outside the destination. The swap is
  atomic with rollback: replaced trees are moved aside, the
  lockfile is written last by tmp+rename, and any failure mid-swap
  restores the old trees and the old lockfile bytes. **Install
  scripts are never executed**: package files (including a stray
  install scripts) are copied as data; the only code that ever runs
  is NOD3 modules the program imports.
- Destination: `<project>/.nod3/packages/<name>/` by default, or
  `<project>/vendor/<name>/` with `--vendor` (`--project DIR`
  selects the project, default `.`). Reinstalling replaces the
  installed tree of that name (upgrade/downgrade by installing
  another version).
- `<project>/nod3.lock.json` records, per package: version, entry,
  dependencies, install location, and the per-file SHA-256 map
  (plus the registry graph hash for registry installs). It is
  reproducible: sorted keys, no timestamps, no absolute paths -
  the same resolution produces byte-identical lockfiles anywhere.
  `list` reads it; `verify --project` re-hashes the installed trees
  against it (tamper detection after install);
  `install --locked` reinstalls exactly the locked versions and
  refuses any content drift under the same version number.

Exit codes: `0` ok, `1` defined refusal (bad/tampered package,
conflict, cycle, missing dependency), `2` usage error. The same
commands are reachable as `python tools/nod3.py pkg ...`. Every
command accepts `--json`: results as one JSON object on stdout,
refusals as `{"ok": false, "error": {"code", "message", "repair",
"detail"}}` where `repair` is a list of concrete next actions
(dicts an agent can act on, e.g.
`{"action": "provide_package", "package": "x", ...}`) and `detail`
carries the structured facts (constraints + requirers, available
versions, ...). Without `--json` the same repairs print as
`nod3pkg: repair: ...` lines under the error.

## Declared limits

- No network registry and no public PKI: the offline registry
  below is signed with a local key (HMAC, or Ed25519 with a public
  key file distributed out of band; custody = trust root, no
  revocation list). A `.nod3pkg` from an untrusted source is
  untrusted code, exactly like a source file.
- Package names colliding with the language/tool or Windows
  devices (`std`, `nod3`, `pkg`, `core`, `vendor`, `registry`,
  `index`, `con`, `aux`, `com1`, ...) are reserved and refused.
  Two sources offering the same name+version with different
  content are a collision refusal, never a silent pick.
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
archives plus `index.json`, signed (below). Each index entry records
the archive SHA-256, per-file hashes, the description, the exact
resolved dependency versions, yank/deprecate flags, and a **graph
hash** over (name, version, file hashes, dependency graph hashes) -
so the whole dependency graph is pinned, not just each archive.
`publish`/`registry add` requires dependencies to already be in the
registry (the graph hash names exact versions, never a floating
constraint) and published versions are **immutable**: re-publishing
the same name+version with different content is refused (bump the
version; identical re-publish is idempotent and keeps flags).
`registry-verify` and every registry install verify the signature,
every archive hash, manifest/file hashes and the hash graph before
installing anything; an archive sitting in the registry but absent
from the signed index is refused, never installed by proximity.
The lockfile then records each package's `graph_hash`.

### Trust model (declared)

No home-grown cryptography: SHA-256/HMAC from `hashlib`, Ed25519
from the system OpenSSL. The signature covers the canonical index
JSON - every entry, including yank/deprecate flags. Two modes:

- **HMAC-SHA256** (default, zero dependencies): symmetric. Whoever
  can verify can also forge, so the key file is the trust root and
  must stay private on every machine that installs. Right for a
  personal/team registry on trusted machines.
- **Ed25519** (`--signing ed25519`): asymmetric, via the `openssl`
  CLI at runtime (no new mandatory dependency; a missing `openssl`
  is a defined refusal with a repair, never a silent downgrade).
  The publisher keeps the private key; verifiers need only the
  `<key>.pub` file, obtained out of band, and cannot forge. This is
  the mode for a registry that travels - mirror bundle, shared
  drive, USB stick, CI cache.

There is no revocation list in either mode: key custody is the
root, and `yank` (below) is signed index state, not key revocation.
Migrating HMAC -> Ed25519 is explicit: `registry import
--from-key OLD --key NEW` verifies the bundle under the old key and
re-signs under the new one, with both keys present.

### Registry commands

```sh
python tools/nod3pkg.py registry init ./reg --key ./reg.key [--signing ed25519] [--name NAME]
python tools/nod3pkg.py registry add <pkgdir|.nod3pkg> --registry ./reg --key ./reg.key
python tools/nod3pkg.py registry search [QUERY] --registry ./reg [--key ./reg.key.pub]
python tools/nod3pkg.py registry list|info NAME --registry ./reg [--key FILE]
python tools/nod3pkg.py registry install NAME[@CONSTRAINT] [...] --registry ./reg --key FILE [--project DIR] [--vendor] [--cache DIR]
python tools/nod3pkg.py registry install --locked --registry ./reg --key FILE
python tools/nod3pkg.py registry yank NAME VERSION --registry ./reg --key ./reg.key [--reason TEXT] [--undo]
python tools/nod3pkg.py registry deprecate NAME VERSION|--all --registry ./reg --key ./reg.key [--message TEXT] [--undo]
python tools/nod3pkg.py registry export --registry ./reg --key FILE -o mirror.nod3reg
python tools/nod3pkg.py registry import mirror.nod3reg --registry ./reg2 --key FILE [--force] [--from-key OLD]
python tools/nod3pkg.py registry verify --registry ./reg --key FILE
python tools/nod3pkg.py registry use http://<host>:8765 --key FILE.pub [--project DIR]
python tools/nod3pkg.py registry fingerprint --key FILE.pub
```

- `init` creates an empty signed registry; the key is created if
  absent and never lives inside the registry directory (default
  `<registry>.key` next to it), so the directory can be shared
  without leaking it. `publish`/`registry-verify` remain as aliases
  of `registry add`/`registry verify`.
- `search` matches name/description; `list`/`info` show versions,
  dependencies, yank/deprecate flags and the import line. With
  `--key` the index is fully verified first; without, output is
  labelled NOT verified (read-only convenience - install always
  verifies).
- `install` takes specs (`demo-app`, `demo-app@^1.0.0`,
  `demo-lib@=1.1.0`), the project manifest's dependencies, or
  `--locked`. Plain `install NAME@CONSTRAINT --registry ...` works
  too; a pinned local source mixed into a registry install must
  itself be in the signed index at that exact version.
- `yank`: no new resolution selects that version, but exact pins
  and existing lockfiles (`--locked`) still install it - the
  bad-release escape hatch that does not break reproducibility.
  `deprecate`: still installs, with a warning carrying the message.
  Both re-sign the index; `--undo` reverses them.
- `export` writes the whole verified registry as one deterministic
  mirror bundle (`.nod3reg`: bundle manifest hashes + `index.json` +
  archives). `import` verifies the bundle completely in staging -
  entry shapes (flat index/archives only; traversal, symlink and
  encrypted entries refused), declared-size zip-bomb caps before
  extraction and streaming caps during it, bundle hashes, signed
  index, archive hashes, hash graph - then swaps it in atomically
  (refusing a non-empty target without `--force`, with rollback).
  Nothing in a bundle is ever executed.
- `--cache DIR` (or `$NOD3PKG_CACHE`) is a content-addressed store
  of verified archives (`<sha256>.nod3pkg`). Only bytes hashing to
  exactly the signed index digest are stored or trusted; a corrupt
  entry is evicted with a warning and re-verified from the
  registry. On the install path a digest-matching cache entry may
  stand in for the registry archive bytes (the digest pinned by
  the signed index is the proof), so a tampered/missing registry
  archive cannot affect the install; `registry verify` never
  trusts the cache and verifies the registry as it stands.

Worked examples: `examples/local-registry/` (one command: signed
registry from `libs/`, install tablekit+datekit, verify, run the
consumer, offline) and `examples/packages/` (`demo-lib`,
`demo-app`, a consumer). Measured end to end (publish -> install -> run, cold vs
warm cache, mirror, HMAC vs Ed25519, backtracking resolution):
`bench/sistema_pkg/bench.py`. Hostile coverage - tampered
index/archive, unindexed archive, wrong key, public-key publish
attempt, traversal/symlink/zip-bomb bundles, corrupt cache,
mid-swap rollback - lives in `tests/package_integration.py`
alongside the original package checks.

Compile-time integrity: `import "pkg:..."` re-verifies the module's
SHA-256 in the compiler (shared frontend, so General and PE64
resolve identically) against the packed manifest and, for
`vendor/`/`.nod3/packages/` trees, against `nod3.lock.json` - the
anchor outside the package, so re-hashing a tampered manifest does
not help. A source vendor tree with unhashed file lists and no
lockfile stays importable (legacy untrusted local code, like a
plain path import).

Declared limits: see "Trust model" above - no public PKI, no
revocation list, key custody is the trust root. Publish verifies
the whole existing registry before signing over it, so publish cost
grows with registry size (the honest price of never blessing a
tampered index; fine at offline-registry scale, measured in the
bench). Measured: `bench/superare/ecosystem_bench.py` (generated
packages end to end + hostile tampering) and
`bench/sistema_pkg/bench.py` (registry commands, mirror, cache,
backtracking).

## Self-hosted HTTP registry (LAN) + bundled libraries

The signed registry directory can be served read-only over HTTP,
so machines on a LAN install from one box instead of copying
directories around:

```sh
# on the server (key stays there; .pub is what clients need)
python3 libs/make_registry.py --registry /srv/nod3-reg --key /srv/nod3-reg.key
python3 tools/nod3pkg.py registry serve --registry /srv/nod3-reg \
    --key /srv/nod3-reg.key.pub --host 0.0.0.0 --token SECRET

# on a client (copy nod3-reg.key.pub over out of band first, and
# compare `registry fingerprint --key nod3-reg.key.pub` with the
# fingerprint the serve banner prints)
export NOD3PKG_TOKEN=SECRET
python3 tools/nod3pkg.py registry use http://<host>:8765 \
    --key nod3-reg.key.pub --project ./myapp
cd myapp
python3 ../tools/nod3pkg.py registry search
python3 ../tools/nod3pkg.py registry install tablekit datekit
```

`registry use` records `{registry, key}` in
`<project>/.nod3/registry.json` once; afterwards
search/list/info/install/verify in that tree (config is found
walking up from the project/cwd) need no `--registry`/`--key`
flags. Precedence: explicit flags > `$NOD3PKG_REGISTRY` /
`$NOD3PKG_KEY` > project config. The credential is never stored
in the config (a config containing one is refused): it stays in
`$NOD3PKG_TOKEN`. Relative registry/key paths in the config
resolve against the project directory, so a committed config plus
a committed `.pub` key works for a whole team. `registry use`
refuses to silently retarget a project to a different registry
(`--force` replaces it), and every config-driven command prints
which registry/config it used. Write/serve commands never read
the client config: publishing always names its local directory
explicitly.

`search`/`list`/`info`/`install`/`verify` (and plain
`install --registry URL`) accept an `http://` or `https://` URL,
optionally with a path prefix behind a reverse proxy. The server
is **transport, never a trust root**:

- The client downloads `index.json`, verifies its signature and
  hash graph **before** fetching any archive, resolves the request
  against that signed index metadata, then downloads **exactly the
  chosen closure** (blocco D selective install; same locally: only
  the chosen archives are hashed) and verifies each chosen archive
  (archive hash, manifest identity, per-file hashes) before
  installing. A hostile server can withhold or corrupt bytes; it
  cannot make a client install anything the signed index does not
  pin. A tampered archive inside the closure is a defined refusal
  that installs nothing; a tampered archive outside the closure
  neither blocks nor is blessed by the install - it is never
  downloaded, and `registry verify` (below) still refuses it
  (tested, `tests/registry_http_integration.py`).
- Responses are size-capped while streaming (index 16 MiB, archive
  40 MiB, 1 GiB total), redirects are refused (the URL must serve
  directly, so a bearer token never bounces to another origin),
  credentials in the URL are refused, and every fetch times out
  (30 s). A digest-matching `--cache` entry skips its download.
- The server is GET/HEAD only and serves only `/` (status JSON),
  `/healthz`, `index.json` and the archives the index names -
  never the key or any other file, traversal probes are 404,
  writes are 405. With `--key` it fully verifies the registry
  before serving and refuses a tampered one. The index is re-read
  per request, so publishing locally (`registry add` on the server,
  e.g. over ssh) is visible without a restart. Publishing over
  HTTP does not exist by design.
- Auth is one optional bearer token (`--token` / `$NOD3PKG_TOKEN`,
  constant-time compared). Binding a non-loopback address without
  a token is refused unless `--allow-anonymous` is explicit.
  Plain HTTP is for trusted LANs (the token and package bytes are
  readable on the wire; integrity still comes from the signature);
  put it behind a TLS reverse proxy and use the `https://` URL for
  anything else. There are no accounts, no per-user permissions,
  and no rate limiting - that is the declared boundary of a
  self-hosted LAN registry, not a public one.
- `search`/`list`/`info` answer from the signature+graph-verified
  index alone (no archive download, with or without `--key`;
  without a key the index is labelled unverified, as locally).
  `registry verify` is the full audit: it downloads and hashes
  every archive and refuses unindexed ones, exactly as locally.
  Publish/export/serve `--key` also verify the whole registry.
  Measured on a synthetic 60-package registry
  (`bench/blocco_d_eco_perf/registry_bench.py`, report alongside):
  selective install of one package ~0.25 s vs ~2.5 s full-audit
  verify over HTTP; the remaining install floor is mostly Python
  CLI startup, not the registry.

Bundled libraries (`libs/`): `textkit`, `statkit`, `datekit` and
`tablekit` (depends on textkit+statkit), each a normal versioned
package with tests. `libs/make_registry.py` builds a signed
registry from them in dependency order; nothing binary and no key
is committed - the operator's key signs the operator's registry.
