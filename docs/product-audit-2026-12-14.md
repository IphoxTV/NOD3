# Product audit — weak points, ranked (2026-12-14)

Blocco B audit, local only: no push, no publication, no decision
taken here. Method: read the current-facing docs against the tree
(`README.md`, `COVERAGE.md`, `TARGETS.md`, `RELEASE_GATE.md`,
`PACKAGES.md`, `docs/confronto.md`), re-ran targeted gates, and
reproduced one weakness end to end
(`docs/maintenance/issue-simulation-2026-12-14.md`). Every claim
below cites its evidence; where docs disagreed with the tree, the
drift itself is listed as a finding. `COVERAGE.md`/`TARGETS.md`
remain normative over this audit.

## Ranked weak points

### 1. Distribution: there is no easy install yet

No binary release and no package-manager presence; a C11 compiler
is required once to build `nod3c` and again per program, plus
Python 3 for the `nod3` runner (not for `nod3c` or produced
executables). The self-contained prefix is ~2 MB and relocatable
(`INSTALL.md`, `tests/install_layout.py`), which is genuinely
good — but "build from source" is the first-run experience, and
the 60-second trial is **not demonstrated** on the reference VM
(82.9 s wall / 25.6 s CPU, `docs/try60.md`; the script exits 1
rather than rounding down). Compile times for programs importing
much of `std/` are seconds of C compilation (no import
tree-shaking on the General backend).
*Next measurable step:* maintainer decision on binary releases;
until then, keep the honest boundary in the README and re-measure
try60 on an unthrottled machine before quoting it.

### 2. Ecosystem: a registry you own, four libraries, no discovery

The signed self-hosted registry is real and now runnable in one
command (`examples/local-registry/`), with immutable versions,
graph hashes, yank/deprecate, mirror bundles, and hostile-case
coverage (`tests/package_integration.py`,
`tests/registry_http_integration.py`). But there is no
public/central registry, no accounts, no discovery, no revocation
list — key custody is the trust root — and the bundled catalogue
is four libraries (textkit/statkit/datekit/tablekit). One version
per name per project; no prerelease semver; publish cost grows
with registry size because the whole registry is re-verified
before signing. This is a deliberate operator model, and it caps
adoption until the maintainer chooses otherwise.
*Next measurable step:* none in code; it is a maintainer/operator
decision (`STABILITY.md`, not-promised list). Grow `libs/` only
with packages that have tests and a real consumer.

### 3. Data-scale ceilings bite ordinary jobs

File read ≤4 MiB, heap budget 64 MiB, HTTP body ≤256 KiB, JSON
depth ≤64, recursion ≤256 (`TARGETS.md`). The CSV cursor streams
rows but over whole text in memory, so a ~4.2 MB sales export
fails with `error too_large` where Python streams any size —
reproduced 2026-12-14 in the issue simulation. The failure is
loud and defined, never silent truncation; it is still the wall a
new user hits first on real data. Byte-string semantics
(`len`/`slice` are bytes, ASCII-only `lower`, no Unicode case
folding) and text-only I/O (NUL rejected) belong to the same
family.
*Next measurable step:* wording fix so "streaming" always carries
the ceiling (done in README/audit wording this batch); a
file-streaming reader is a scoped runtime milestone, both
backends plus parity, not a cap bump.

### 4. Platform evidence is asymmetric

General C11 on Linux is the proven core. PE64 IR79 parity for
newer cases is Unicorn-emulator evidence, real Windows
unverified; clean-Windows acceptance is owed
(`RELEASE_GATE.md` section D); HTTPS/SQLite system-library loading
on Windows/macOS is unproven; Android APK/AAB build is proven,
on-device run is not, and there is no iOS; WASM works locally
with an external toolchain and is not in CI. A SKIP is never a
PASS, and the docs say so — but a preview user on Windows or
macOS is still trusting declarations more than runs.
*Next measurable step:* clean-Windows acceptance and one
real-device Android run, or explicit out-of-scope declarations
per surface. Both need hardware/maintainer time, not code.

### 5. Stability and trust boundaries are opt-in

Preview semantics are not frozen (`STABILITY.md` is a proposal,
not a freeze). Capabilities are opt-in: no declaration = legacy
full access. File roots are lexical (symlinks not resolved
outside agent mode). Typed native declarations are trusted once
declared; a wrong signature for an unknown library can crash, as
in C. These are declared, tested boundaries — and they are the
exact places a hostile or careless program surprises a user who
assumed a sandbox by default.
*Next measurable step:* maintainer freeze decision for Tier 1;
keep the opt-in boundary stated wherever capabilities are
introduced, never only in `TARGETS.md`.

### 6. Language and library breadth

No classes/generics/interfaces, no bigint/decimal/complex, no
async/await syntax, threads are copy-semantics only (no shared
mutable heap, GC paused while workers alive), regex is a declared
subset, datetime is UTC civil math without timezone database, no
UDP/IPv6 literals, no TLS server, HTTP client without
cookies/auth helpers or streaming. `COVERAGE.md` rows say
"partial" with the exact limit; the product risk is a user
discovering the row after choosing the tool.
*Next measurable step:* none wholesale; each addition must argue
against spec size (`CONTRIBUTING.md`). The audit's job is that the
README's honest-limits section stays complete.

### 7. Tooling is declared-minimal

LSP has diagnostics/repair/formatting/symbols but no
hover/completion/rename; the debugger is batch record/replay, not
live breakpoints; no profiler; REPL compiles C per chunk. The
formatter, lint, and `--check` repair loop are real strengths for
model-written programs; editor-grade tooling is not there yet.
*Next measurable step:* hover/completion only if spec/tooling
budget allows; measure before promising.

### 8. The LLM claim is not independently measured

The thesis — programs written by models, standalone, fast, under
declared control — rests partly on generation measurements that
are same-family/operator-attested, not external
(`bench/llm_fresh/README.md`), and the spec is a fixed context
cost Python does not pay. Quoting those numbers as external-model
performance would be the fastest way to lose the credibility the
honest-limits stance earns.
*Next measurable step:* independent fresh-context run, or keep
the claim softened to what was measured (`RELEASE_GATE.md`
item 13).

### 9. GUI/mobile/embedded are partial by declaration

Software framebuffer, software 3D, no GPU pack (OpenGL via typed
native declarations), desktop widgets are pixels not native
controls, no IME/text-selection/OS screen-reader exposure;
embedded is freestanding/arena profiles without a board port.
Ledger/Studio prove composition; they do not prove a desktop
platform.
*Next measurable step:* none without a target user; keep
boundaries attached to every screenshot claim.

### 10. Documentation drift (found and fixed in this batch)

Drift is a product defect here because the docs are the contract:

- `README.md` still quoted the pre-cursor CSV result ("Python
  3.3–4.1× faster, far less memory") after `docs/confronto.md`
  measured NOD3 1.9× faster at equal RSS with the streaming
  cursor. Fixed: README now matches the confronto page, ceiling
  included.
- `RELEASE_GATE.md`/`TARGETS.md` said the compiler does not
  re-verify package hashes at import; `PACKAGES.md` documents
  compile-time SHA-256 re-verification against manifest and
  lockfile. Fixed to the `PACKAGES.md` behaviour.
- `COVERAGE.md` ML row said "General only (PE64 rejects
  `try_arr_*`)" while `TARGETS.md`/README record ML arrays on
  both backends (emulator-verified). Fixed with the boundary.
- `COVERAGE.md` desktop row still described app-state clipboard
  and scripted-only modifiers/wheel after the Studio improvement
  (system clipboard in window mode, native events). Fixed with
  the remaining limits (no IME/selection, a11y not OS
  screen-reader).

*Next measurable step:* the anti-drift gate
(`tests/check_consistency.py`) covers builtins/limits/cited
files; prose claims like the four above are only caught by
audits like this one. Keep auditing on a cadence; do not claim
the gate covers prose.

## What is not weak (so the ranking stays honest)

Startup ~1–2 ms and single-file native executables; declared
capabilities/budgets/audit enforced by the compiled program;
errors as values with machine-readable repairs; the signed
registry's hostile-case coverage; byte-identical demo parity
against a Python equivalent (logvault); and a docs culture that
states ceilings next to claims. The preview proposal
(`docs/preview-proposal.md`) leans on exactly these, with the
weak points above attached rather than hidden.
