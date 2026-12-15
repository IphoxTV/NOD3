# Changelog

Current version string is `2.3.0-rc.7-dev` (source of truth:
`CMakeLists.txt`, `NOD3_VERSION`), published 2026-12-15 as a
public pre-release preview with tag `2.3.0-rc.7-dev`. It is not
a 1.0 and there is no binary distribution yet. The code is
licensed under the Apache License, Version 2.0
(`LICENSE`/`NOTICE`, copyright Dario Serafini / IphoxTV); any
1.0 decisions remain the maintainer's, recorded in
`docs/RELEASE_GATE.md`.

## 2.3.0-rc.7-dev — public preview (2026-12-15)

- Repository made public and pre-release preview published
  under the existing version string, no renumbering. Source
  archives only; no binaries attached.

## Unreleased — lathe winding + selection collapse (2026-12-15)

- `g3_lathe` (and `g3_sphere`/`g3_cone`/`g3_teapot_simple` built
  on it) now winds outward CCW (`a,d,c,b`; degenerate rings
  `a,d,c` / `a,c,b`): it was wound inward, so `cull=true`
  dropped the near side. Sphere/cone/lathe culled frames are
  now hash-identical to unculled (locked in
  `tests/blocco_a_unit.n3`, teapot anchor re-measured), and
  the Island renders with `cull=true` (drawn 1630 -> 892,
  spans 8727 -> 8722, 30 of 576,000 pixels changed, frame
  hash `0383056f8d3bdbe6`).
- Text editing collapses the click-armed selection anchor on
  insert/Return/BackSpace/Delete (`std/ui.n3`,
  `std/desktop.n3` textarea): left armed, the first typed
  character became a selection the next keystroke deleted
  (the Ledger scripted `-12.50` lost its minus; total is
  back to 96,550 cents, frame hash `3b498743cce8181b` at the
  canonical paths, executable 757,008 bytes).
- README CI citation updated to the most recent known run
  (#64 at `bec5590`, green 4/4, 2026-12-14); local work after
  that head is not uploaded and not CI-verified. Nothing
  published; version string unchanged.

## Unreleased — compile lever + preview re-measure (2026-12-15)

- Program compiles no longer pass `-Wall -Wextra` to GCC/Clang
  (kept for `--debug` and for building `nod3c` itself): measured
  -17% median compile CPU on the fib TU, byte-identical executable
  (`bench/perf-runtime/README.md` follow-up 13). PCH cache key
  bumped to pch-v4. Nothing published; version string unchanged.
- README/`examples/public` stale numbers corrected to measured
  values (spec sizes, installed-prefix size); clean-copy try60
  PASS and guided-example commands re-verified.

## Unreleased — Blocco B preview package (2026-12-14)

- Preview proposal: present the current tree, if the maintainer
  chooses, as `2.3.0-rc.7-dev` (preview proposal, untagged, not
  final); no renumbering, no tag, nothing published
  (`docs/preview-proposal.md`).
- `docs/STABILITY.md`: public stability contract — intended-stable
  core (candidate, not frozen), preview surface, experimental
  tier, deprecation and not-promised lists.
- Local ecosystem runnable in one command:
  `examples/local-registry/bootstrap.py` builds the signed
  registry from `libs/`, installs tablekit+datekit with
  transitive deps, verifies lockfile/registry, runs the consumer.
- Issue-maintenance simulation with environment reproduction and
  an unsent draft reply
  (`docs/maintenance/issue-simulation-2026-12-14.md`); product
  audit with ranked weak points
  (`docs/product-audit-2026-12-14.md`); README CSV comparison and
  hash-reverification/desktop/ML doc drift corrected to match the
  tree. Gate: `tests/blocco_b_preview_integration.py`, manifest
  `bench/blocco_b_preview/MANIFEST.json`.

## Unreleased — Apache-2.0 license (2026-12-14)

- License decided by the maintainer: Apache License, Version 2.0.
  `LICENSE` (official text) and `NOTICE` (copyright, third-party
  font attribution) added; both ship in the installed prefix and
  the prebuilt bundle. README/INSTALL/CONTRIBUTING/SECURITY/
  RELEASE_GATE updated to match. Nothing published; repository
  visibility and the 1.0 gate are unchanged.

## Unreleased — public package preparation (2026-12-13)

- External README rewritten around the thesis (programs written by
  models, running standalone, fast, under declared control), with
  honest limits and numbers attributed to in-repo reports.
- `examples/public/`: guided CLI / data / web / agent examples,
  every command and output verified from a clean copy.
- `CONTRIBUTING.md`, `SECURITY.md`, `docs/public-package.md` added.
- One-command start re-verified from a clean copy with no
  `build_general/` (Linux, Python 3.12): first run 13.4 s CPU,
  86 s wall on a throttled shared VM.
- State at preparation: head `e51ef03`, CI run #48 green 4/4
  (Linux GCC/Clang, Windows MSVC + PE64 parity incl. native
  threads, macOS executed), regression 100/100, General↔PE64
  parity without divergences (maintainer-attested, 2026-12-13).

## 2.3.0-rc.7-dev (current development line)

Release candidate under active development, not a 1.0. Zone-by-zone
coverage with evidence and limits: `docs/COVERAGE.md`. The chronological
checkpoint log that used to be the README is preserved verbatim in
`docs/history/README_HISTORY.md`; dated measurement reports live under `bench/`
and the `*_REPORT.md` files. Entries before this file existed are
not reconstructed here — the reports are the record.
