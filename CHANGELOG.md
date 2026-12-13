# Changelog

Version state is **proposed, not released**: the current version
string is `2.3.0-rc.7-dev` (source of truth: `CMakeLists.txt`,
`NOD3_VERSION`). There is no public release, no binary distribution
and **no license file yet** — license choice, repository visibility
and any 1.0 tag are the maintainer's (Dario's) decisions, recorded
as open in `RELEASE_GATE.md`. Nothing in this file grants rights
beyond default copyright.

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
coverage with evidence and limits: `COVERAGE.md`. The chronological
checkpoint log that used to be the README is preserved verbatim in
`README_HISTORY.md`; dated measurement reports live under `bench/`
and the `*_REPORT.md` files. Entries before this file existed are
not reconstructed here — the reports are the record.
