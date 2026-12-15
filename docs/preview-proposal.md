# Preview proposal — `2.3.0-rc.7-dev` (published as pre-release 2026-12-15)

Prepared 2026-12-14 (Blocco B) as a proposal to the maintainer;
approved and published 2026-12-15 as a public pre-release
preview under the same version string. The text below is kept as
the original proposal record.

## The proposal in one paragraph

Present the current tree, if and when the maintainer chooses, as a
**preview** under its existing version string
`2.3.0-rc.7-dev` — the string `nod3c --version` already prints and
`CMakeLists.txt` records as `NOD3_VERSION`. Do not renumber, do
not drop `-dev`, and do not call it 1.0 or final. The public
contract for that preview is `STABILITY.md`: an intended-stable
core that is explicitly **not frozen**, a preview surface that may
change with notice, and an experimental tier with no compatibility
expectation.

Why keep the awkward string: every dated measurement, parity run,
and report in `bench/` cites `2.3.0-rc.7-dev`. A fresh
`0.1.0-preview` label would look cleaner and silently detach the
preview from its evidence. Honesty over cosmetics; the maintainer
can still choose a clean number at tag time, with the mapping
recorded in `CHANGELOG.md`.

## What "preview" would mean, concretely

- Source-first: build from source or install the self-contained
  prefix (`INSTALL.md`). No binary release is proposed.
- Apache-2.0 (`LICENSE`/`NOTICE`), as already decided
  2026-12-14. The license is not a stability promise.
- Ecosystem story is the self-hosted signed registry, runnable
  end to end locally: `examples/local-registry/` builds a registry
  from the bundled `libs/`, installs tablekit+datekit (with
  transitive textkit/statkit) into a consumer project, verifies
  the lockfile, and runs the consumer. No public registry is
  promised or implied.
- Weak points are stated up front, ranked, with evidence:
  `docs/product-audit-2026-12-14.md`. A preview that hides its
  ceilings (4 MiB file read, opt-in capabilities, emulator-only
  PE64 evidence for new cases) would break the project's own rule:
  numbers and limits only as measured and declared.
- Issue maintenance is rehearsed before it is needed:
  `docs/maintenance/issue-simulation-2026-12-14.md` simulates a
  report, reproduces it in this environment, and drafts a reply.
  The draft is not sent; public replies need maintainer approval.

## Decisions that stay with the maintainer

1. Approve, rename, or reject the preview label; any tag.
2. Repository visibility and any publication.
3. Freezing Tier 1 of `STABILITY.md` (the 1.0 contract question,
   `RELEASE_GATE.md` section C).
4. Signing/notarization, binary releases, package-manager
   presence, a public registry — each an operator commitment, not
   a code gap.
5. Clean-Windows acceptance and real-device evidence, or explicit
   out-of-scope declarations (`RELEASE_GATE.md` sections D–E).

## Evidence for this proposal (local, 2026-12-14)

Targeted gates only; full regression and parity were not re-run
for this document batch, and no result below is extrapolated:

- `tests/blocco_b_preview_integration.py` — version-string
  consistency across `CMakeLists.txt`, `src/nod3c.c`, `README.md`,
  `CHANGELOG.md`, `STABILITY.md`; no final/tag claim; local
  registry bootstrap in a temp directory (build, search, install,
  lockfile, consumer run, verify); issue-simulation and audit
  documents present with their required sections; manifest hashes
  in `bench/blocco_b_preview/MANIFEST.json` match the tree.
- `tests/check_consistency.py` — anti-drift gate (builtins,
  limits, cited files).
- `tests/registry_http_integration.py` — the pre-existing
  self-hosted HTTP registry suite (build+serve+search+install+run,
  hostile cases), re-run as the ecosystem gate.

Exact counts and outcomes are recorded in
`bench/blocco_b_preview/MANIFEST.json` after the runs; if a gate
fails, the manifest says so and this proposal is not ready.
