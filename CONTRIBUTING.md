# Contributing to NOD3

Read this first: NOD3 currently has **no license file** (default
copyright applies) and is not yet a public release. License and
repository visibility are the maintainer's open decisions
(`RELEASE_GATE.md`). Until they are taken, treat contributions as
proposals to the maintainer, who decides what lands. Do not assume
any right to redistribute the code.

## Before you write code

- The contract is `COVERAGE.md` (what is covered/partial/not, with
  evidence) and `TARGETS.md` (ceilings, backend divergences). If a
  change contradicts them, the change must update them in the same
  commit — docs never lag code here.
- The language spec is `LLM_SPEC_CORE.md` / `LLM_SPEC.md`. NOD3 is
  deliberately lean: a new builtin or syntax form must argue why the
  spec should grow, and the growth is measured in bytes.
- Numbers only from executed measurements, with environment and
  boundary stated. No extrapolated or unmeasured claims, in code,
  docs or commit messages.

## Build and test

Requirements: C11 compiler + Python 3 (see `INSTALL.md`).

```sh
python3 tools/nod3.py run examples/general/mod_main.n3   # one-command smoke
make test                                                # compiler + regression
python3 tests/check_consistency.py                       # anti-drift checks
python3 demo/logvault/test_logvault.py                   # demo vs Python + agent
```

`make test` compiles many programs and takes minutes on a throttled
machine. A change is done when the relevant suites pass and, for
anything user-visible, the README/examples still produce exactly
the output they claim.

## Issues

A useful issue contains: what you ran (exact command), what you
expected, what happened (exact output and exit code), platform and
compiler/Python versions, and the smallest `.n3` program that shows
it. For a wrong-result bug, state which backend (General C11 or
PE64 IR79) — divergences between them are declared in `TARGETS.md`
and anything beyond the declared list is a bug.

## Style

- Errors are values (`["ok"]`/`["error"]` maps); no exceptions, no
  silent fallbacks, no simulated data.
- Capabilities/intent are declared in source; never add a code path
  that bypasses a declared root or budget.
- Keep the spec small and the runtime dependency-free (system C
  library only for produced executables).
