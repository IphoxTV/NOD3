# Bundled libraries, ready to package

Four real NOD3 libraries, versioned and packaged with the normal
package format (`nod3-package.json` + `main.n3` + `test.n3` +
`README.md` each). They are sources in the repo, not prebuilt
archives: a registry is built from them on demand, so the signing
key is always the operator's own and nothing binary is committed.

| Package | Version | What | Depends on |
|---|---|---|---|
| `textkit` | 1.0.0 | slug, truncate, wrap, initials, title, centering | — |
| `statkit` | 1.0.0 | mean/median/percentile/stdev/moving average/histogram | — |
| `datekit` | 1.0.0 | Gregorian civil dates: convert, weekday, add/diff, parse/format | — |
| `tablekit` | 1.0.0 | ASCII tables + numeric summaries | textkit, statkit |

All four are pure NOD3 with no std imports and no capabilities, so
they compile on the General backend and stay inside the PE64
ceilings for small programs. Function names are prefixed
(`tk_`/`sk_`/`dk_`/`tb_`) so merged `pkg:` imports do not collide.

## Build a registry and serve it on your LAN

```sh
python3 libs/make_registry.py --registry /srv/nod3-reg --key /srv/nod3-reg.key
python3 tools/nod3pkg.py registry serve --registry /srv/nod3-reg \
    --key /srv/nod3-reg.key.pub --host 0.0.0.0 --token SECRET
```

## Install from another machine (or the same one)

Copy `nod3-reg.key.pub` to the client out of band, then:

```sh
python3 tools/nod3pkg.py registry search --registry http://<host>:8765 \
    --key nod3-reg.key.pub --token SECRET
python3 tools/nod3pkg.py registry install tablekit \
    --registry http://<host>:8765 --key nod3-reg.key.pub \
    --token SECRET --project ./myapp
```

```nod3
import "pkg:tablekit";
import "pkg:datekit";
fn main() -> int {
    print(tb_summary("latency", [1, 2, 3, 4, 5]));
    print(dk_format(2026, 12, 13), dk_weekday(2026, 12, 13));
    return 0;
}
```

The HTTP server is read-only transport: the client verifies the
signed index before downloading any archive and then runs the same
verification as a local registry (see `docs/PACKAGES.md`). Publishing a
new version stays local: bump `version` in the package manifest,
re-run `make_registry.py` (or `registry add`) where the registry
directory lives; the running server picks it up without a restart.

## Tests

```sh
python3 tools/nod3.py run libs/textkit/test.n3
python3 tools/nod3.py run libs/statkit/test.n3
python3 tools/nod3.py run libs/datekit/test.n3
python3 tests/registry_http_integration.py   # build+serve+install+run, incl. tablekit
```
