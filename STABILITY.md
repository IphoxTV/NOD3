# NOD3 stability contract — proposed preview, not frozen

Status: **proposal for the maintainer, prepared 2026-12-14.** This
document is the public contract a preview user can rely on to judge
risk. It does **not** freeze the language, create a tag, publish a
release, or change repository visibility. Those remain the
maintainer's decisions (`RELEASE_GATE.md`).

## Proposed preview version

- Proposed preview label: **`2.3.0-rc.7-dev` (preview proposal,
  untagged)**. This is the exact string already reported by
  `nod3c --version` and recorded as `NOD3_VERSION` in
  `CMakeLists.txt`; no renumbering is proposed here, so every
  measurement and report that cites it stays traceable.
- It is not a final version and not a 1.0. The `-dev`
  suffix is deliberate: it says the tree can still move.
- No git tag, binary release, signing, or publication is created by
  this proposal. If the maintainer approves a preview, dropping
  `-dev` (for example to `2.3.0-rc.7`), tagging, and publishing are
  separate, explicit steps taken then — never inferred from this
  file.
- Until then, pin the exact tree/commit you tested. "Latest" is not
  a compatibility promise.

Licensing is separate from stability: the code is Apache-2.0
(`LICENSE`/`NOTICE`, copyright Dario Serafini / IphoxTV). The
license grants the rights it states in a copy you received; it is
not a stability, support, or fitness promise.

## Stability tiers

### Tier 1 — intended-stable core (candidate, not yet frozen)

These surfaces are the ones a freeze would cover first. In the
preview they may still change, but a change here is treated as
breaking: it needs a `CHANGELOG.md` entry, a migration note, and a
version-string bump proposal.

- Language syntax and semantics as specified in `LLM_SPEC_CORE.md`
  and `LLM_SPEC.md`, on the General C11 backend (the reference
  semantics; `TARGETS.md`).
- The 100 public builtin names and their arities. Internal
  primitives (names starting `__`) are not public and may change
  or disappear without notice.
- Errors-as-values: fallible operations return result maps with
  `ok`/`error` keys; defined error names for declared failure
  modes. Programming errors abort with a diagnostic; they are not
  values.
- Declared-control surface: `capabilities` roots, `intent agent`
  budgets, audit/replay record shape as documented in
  `docs/agent.md`. A program with **no** capability declaration
  has legacy full access — that opt-in boundary is itself part of
  the contract and will not silently become a sandbox.
- Package format: `nod3-package.json` fields, strict
  `MAJOR.MINOR.PATCH` package versions, `nod3.lock.json` format
  version 1, and the signed-registry verification rules in
  `PACKAGES.md` (immutable published versions, graph hash,
  yank/deprecate semantics).
- Standard-library module paths (`std/...`) and the documented
  function signatures in `std/README.md`.

### Tier 2 — preview surface (usable, may change with notice)

- PE64 IR79 ceilings and its declared divergences from General
  (`TARGETS.md` is normative; anything beyond the declared list is
  a bug).
- Capability packs that are General-only today (HTTPS client,
  graphics/desktop, native declarations) and their
  `*_unavailable` error behaviour when a system library is absent.
- Tooling CLIs: `tools/nod3.py`, formatter, REPL, minimal LSP,
  lint, `tools/nod3pkg.py` command names and `--json` shapes.
  Human-readable output wording may change; `--json` keys are the
  machine surface.
- Bundled libraries in `libs/` (textkit, statkit, datekit,
  tablekit), each versioned as a normal package.

### Tier 3 — experimental (no compatibility expectation)

- IR80 profile, WASM/WASI target, Android packaging, embedded
  freestanding/arena profiles, software 3D/GPU-via-FFI examples,
  numeric plan/fusion internals, and anything a document labels
  experimental, partial, or emulator-verified only.
- Generated C, cache layout, registry index internals beyond the
  verification rules above, and benchmark harnesses under `bench/`.

## What a preview user should expect

- Breaking changes are possible between preview trees. They must
  be announced in `CHANGELOG.md` with what changed and how to
  migrate; silent breakage of a Tier 1 surface is a bug in the
  process, and a report of it is a valid issue.
- Deprecation, where feasible: announce in `CHANGELOG.md`, keep
  the old form working for at least one subsequent preview tree,
  then remove with a migration note. Security or correctness fixes
  may skip the grace period, with the reason stated.
- Versioning after a freeze (proposal, not in force): semantic
  versioning over Tier 1 — breaking change = major bump, additive
  = minor, fix = patch. Package versions already follow strict
  semver; the language version joins that rule only when the
  maintainer freezes it.
- Support is best-effort with no SLA (`SECURITY.md`). Security
  reports go through the private channel, never a public issue.

## What is explicitly not promised

- No public/central package registry, account system, or package
  discovery service. The registry is self-hosted and signed; see
  `PACKAGES.md` and the runnable local example in
  `examples/local-registry/`.
- No binary release, package-manager presence, signing, or
  notarization.
- No platform evidence beyond what `COVERAGE.md` declares:
  emulator-verified is not real-Windows-verified, APK-built is not
  device-run, and a SKIP is never a PASS.
- No performance claim beyond the dated, attributed measurements
  in `bench/` and `docs/confronto.md`, on the hardware stated
  there.

## How to report a stability problem

Open an issue with: exact version string (`nod3c --version`),
backend (General C11 or PE64 IR79), platform and C compiler/Python
versions, the smallest `.n3` program that shows the change, what
the previous tree did, and what this tree does (exact output and
exit code). See `CONTRIBUTING.md`. A worked, simulated example of
maintainer triage — reproduction in a clean environment, verdict,
and a draft reply that is **not** sent without approval — is in
`docs/maintenance/issue-simulation-2026-12-14.md`.
