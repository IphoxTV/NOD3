# Local registry — the ecosystem you can run today

One command, offline, no account:

```sh
python3 examples/local-registry/bootstrap.py
```

It builds a **signed registry** from the bundled libraries in
`libs/` (textkit, statkit, datekit, tablekit — real versioned
packages with tests), installs `tablekit` + `datekit` into a
consumer project (resolving the transitive textkit/statkit
dependencies), writes `nod3.lock.json` with graph hashes, verifies
the registry and the installed tree, then compiles and runs the
consumer in `main.n3`:

```nod3
import "pkg:tablekit";
import "pkg:datekit";
import "pkg:textkit";
fn main() -> int {
    print(tb_summary("latency", [1, 2, 3, 4, 5]));
    print(dk_format(2026, 12, 13), dk_weekday(2026, 12, 13));
    print(tk_slug("Hello, Registry!"));
    return 0;
}
```

Expected consumer output:

```text
latency n=5 mean=3.00
2026-12-13 6
hello-registry
```

Generated state (registry, signing key, consumer project, verified
cache) lands in `examples/local-registry/.local/` by default —
delete it freely; re-running is idempotent. The signing key is
generated locally and never committed: the registry is yours, its
key custody is the trust root, and clients verify the signed index
before downloading any archive. `--work DIR` puts the state
elsewhere; `--serve` prints the read-only LAN serve/install
commands (bearer token, plain HTTP = trusted LAN only, TLS via
reverse proxy).

## Honest boundaries

- **No public/central registry**, no accounts, no discovery
  service, no revocation list. Publishing stays local
  (`registry add` where the registry directory lives); HTTP serving
  is read-only transport, never a trust root.
- Four bundled libraries are a starting kit, not an ecosystem.
  Your own packages use the same format: `nod3-package.json` +
  entry module, strict semver, immutable published versions,
  yank/deprecate, mirror bundle for offline transport — full
  reference in `docs/PACKAGES.md`.
- One installed version per package name per project; conflicting
  constraints are an error, not a nest. No prerelease semver.
- Compile-time integrity: `import "pkg:..."` re-verifies module
  SHA-256 against the packed manifest and `nod3.lock.json`
  (`docs/PACKAGES.md`); `nod3pkg verify --project` re-hashes the whole
  installed tree.

Gate: `tests/blocco_b_preview_integration.py` runs this bootstrap
in a temp directory and checks the lockfile and consumer output;
`tests/registry_http_integration.py` covers serving, hostile
tampering, and publish-while-serving.
