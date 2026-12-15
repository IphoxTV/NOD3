# Public package — what is prepared, what is still a decision

Prepared 2026-12-13 at head `e51ef03` (CI run #48 green 4/4,
maintainer-attested). This document is the checklist of the
public-facing package. **Nothing here publishes anything**: no
visibility change, no signing/notarization, no release, no push
performed by this preparation. Update 2026-12-14: the license
decision has since been taken — Apache-2.0, `LICENSE` + `NOTICE`
in the tree and in the installed prefix/bundle (`RELEASE_GATE.md`
section B); every other decision below is unchanged.

## In the package

| Piece | State |
|---|---|
| `README.md` | External, thesis-first (model-written programs, standalone, fast, under declared control), honest limits, numbers attributed to in-repo reports with boundaries |
| `INSTALL.md` | One-command start + self-contained prefix; re-verified from a clean copy 2026-12-13 |
| `examples/public/` | CLI / data / web / agent guided examples; every command+output executed and verified from a clean copy |
| `demo/logvault/` | Serious demo, byte-identical Python equivalent, guided walkthrough (`demo/logvault/README.md`) |
| `bench/maturita/gestionale.n3` | Larger management-style workload vs Python equivalent; measured in `bench/maturita*/REPORT.md` with frictions declared — benchmark, not a product |
| `CHANGELOG.md` | Proposed version state (`2.3.0-rc.7-dev`), no release claimed |
| `STABILITY.md` / `docs/preview-proposal.md` | Proposed preview contract (untagged, not frozen) and preview proposal (2026-12-14) |
| `examples/local-registry/` | One-command signed local registry + consumer, offline |
| `docs/product-audit-2026-12-14.md` | Ranked weak points with evidence |
| `CONTRIBUTING.md` / `SECURITY.md` | Contribution rules, issue contents, private reporting, declared non-goals |
| `LICENSE` / `NOTICE` | Apache-2.0 (decided 2026-12-14); copyright Dario Serafini / IphoxTV, third-party font attribution |
| `COVERAGE.md` / `TARGETS.md` | Normative coverage, ceilings, divergences — win over README on any disagreement |

## Verified in this preparation (executed, not asserted)

- Clean copy (no `build_general/`) in `/tmp`, Linux, Python 3.12:
  `python3 tools/nod3.py run examples/general/mod_main.n3` →
  `red 3 distinct 3`; first run 13.4 s CPU / 86 s wall (throttled
  shared 1.5-CPU VM).
- `examples/public/01_cli.n3` on the sample CSV → lines/bytes as
  documented; on `/etc/hostname` → `error capability_denied`, exit 1.
- `02_data.n3` → `{"count":3,"total":405,"best":"carla"}`.
- `03_web.n3 18099 2` → `GET /` = `hello from nod3`,
  `GET /api/ping` = `{"pong":true}`, then `served 2` and exit.
- `04_agent.n3 /etc/hostname` → report written (`total=405`),
  outside-root read refused: `capability_denied`.
- Two example defects found and fixed by running them: missing
  `std/format.n3` import for `parse_num`, capability roots must be
  relative, `app` is a reserved identifier, web pack requires a
  declared `file_read` root. A literal outside-root path in an
  agent program is refused at compile time (observed).

## Still the maintainer's decisions (not taken here)

1. **License** — decided 2026-12-14: Apache-2.0 (`LICENSE`,
   `NOTICE`). No longer an open decision (`RELEASE_GATE.md`).
2. **Repository visibility / publication** — not changed.
3. **Version/tag** — `2.3.0-rc.7-dev` is the development string;
   any 1.0 or public tag is the maintainer's call.
4. **Signing/notarization, binary releases, package-manager
   presence, public package registry** — none exist; each is an
   operator decision with ongoing cost, not a code gap.
5. **Android store submission** — APK/AAB prepared, on-device run
   unverified; submission is the maintainer's call.

## Known honest limits carried into the package

Threads copy-semantics only; no async/await syntax; no
classes/generics/bigint; ceilings in `TARGETS.md`; no TLS server,
no UDP/IPv6 literals; mobile partial (no iOS, device run
unverified); embedded partial (no board port); GUI software
framebuffer + software 3D; LLM fresh-context numbers are
same-family/operator-attested, never quotable as external-model
performance (`bench/llm_fresh/README.md`).
