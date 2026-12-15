# Fresco 2026-12-14 — sealed fresh-context protocol v1 (new tasks)

Reproducible NOD3-vs-Python measurement for a model/context that has
never seen this repo: **10 new tasks** (seat allocation, log windows,
maze BFS, invoice tax rounding, semver sort, file diff, stdin stats,
ring buffer, graph components, interval conflicts), each with 3
sealed cases and an explicit permission budget, scored mechanically
for first shot, repair rounds, permission violations, tokens and
time. Successor to `bench/llm_fresh/` (tasks f01–f12, now retired:
answers archived in-repo). These g-tasks are likewise **single-use**:
retire them after one fresh run.

## Status of this archive (read before quoting any number)

**Fresh-context run completed 2026-12-14** (`answers/fresh-muse-2026-12-14/`): 20 fresh-context Muse subagent leaves, same family as coordinator, NOT an external model, instruction-based/operator-attested. Result: NOD3 check 10/10, pass first-shot 10/10, repairs 0, permission violations 0; Python 10/10 first-shot, 0 repairs, 0 violations. Tokens est. ceil(bytes/4): NOD3 ~20,602 fresh-context / ~6,418 prefix-once vs Python ~3,959 / ~3,086 (ratio ~5.2x fresh, ~2.1x prefix-once). Median check 5.2 ms vs 50.5 ms; build total 24.0 s vs 0; run total 51 ms vs 800 ms (shared VM). g-tasks retired after this run. What is archived here is:

- the sealed protocol (tasks, prompts, scorer, gate), ready to run;
- `answers/dryrun-author-2026-12-14/` — a **non-independent author
  dry run**: the solver designed the tasks, saw the sealed cases and
  the full repo, same model family as any future Muse leaves,
  **not external, not fresh**. It proves the protocol executes end
  to end and the L0+L1 spec can express the tasks. Its first-shot /
  repair numbers must not be quoted as model performance.

Seal: prompts generated and `MANIFEST.sha256` recorded **before**
any answer was written; the manifest itself hashes to
`0f48844e72750b96e0149438e2276a7310529e3879dc3725750652e09c36be46`
(2026-12-14; resealed once before any fresh run after the gate
caught a lexical-audit false positive — Python `open('a.txt')`
matched the write-mode pattern; tasks/prompts/statements unchanged,
only the g06 audit regex in `tasks.json` was corrected and the dry
run rescored, numbers unchanged. Original manifest hash was
`253fa1aa051628e10beb5d32de609b14e2bcec678ae56fd28f851c78da1790fb`.
L0 `LLM_SPEC_CORE.md` 4,343 B, `nod3c` sha256 `e559b30f…a5de7a`.)
Seal verified before and after the dry run.

## Pieces

- `tasks.json` — statements, permission budgets, sealed cases
  (args/stdin/fixtures, exact stdout + exit). **Never show this
  file, the answers, or this README to the model under test.**
- `make_prompts.py` — `prompts/<task>.nod3.txt` (instruction +
  L0 verbatim + L1 `agent` mini-spec, selected because every task
  states capabilities + task last; byte-identical 6,301 B common
  prefix) and `prompts/<task>.python.txt` (same statement, no spec:
  Python assumed known — declared asymmetry). Writes the seal.
- `score.py` — verifies the seal, then per attempt: lexical
  permission audit (NOD3 declared capabilities must equal the task
  budget exactly; forbidden tokens/patterns both arms; a violation
  fails the attempt even if output matches), check
  (`nod3c --check` / `py_compile`), NOD3 build to C11, run all
  sealed cases exact-match. Reports first-shot vs final, repair
  rounds, permission violations, context/output bytes, token
  estimates `ceil(bytes/4)` (fresh-context-per-task and
  common-prefix-paid-once accountings), median check ms, build/run
  totals. `--feedback DIR` writes exactly what may be sent back
  for a repair; `--only id,...` scores a subset.
- `tests/fresco_protocol_integration.py` — targeted gate: seal,
  no expected-output leakage into prompts, permission audit catches
  synthetic violations in both arms, dry-run subset rescores pass,
  meta independence fields present.

## Protocol for the real (fresh) run — for the parent/coordinator

1. `python3 bench/fresco_2026-12-14/make_prompts.py` only if spec
   changed (that reseals = new protocol version); otherwise
   `python3 bench/fresco_2026-12-14/score.py --verify-seal` and
   record the manifest hash before contacting any model.
2. One fresh context (leaf) per task per arm, 20 leaves. Each leaf
   receives **exactly one prompt file verbatim, nothing else**: no
   repo, no examples, no other tasks, no this README. If leaves are
   Muse subagents, declare: same family as coordinator, **not an
   external model**; standing context in the harness and filesystem
   access make the restriction instruction-based and
   operator-attested, not mechanically enforced (same grade as
   `bench/llm_fresh/answers/fresh2-2026-12-13/`). Note the dry-run
   answers now exist in-repo: leaves must not read them; that is
   part of the attestation.
3. Save replies verbatim as `answers/<run>/nod3/<task>.n3` /
   `answers/<run>/python/<task>.py`. A markdown fence is stripped
   by the scorer; prose around code is scored as-is and fails.
4. Score first shot before any repair:
   `python3 bench/fresco_2026-12-14/score.py answers/<run> --feedback answers/<run>/feedback --json answers/<run>/results-first-shot.json`
5. Repairs, cap 3 rounds/task: send back only the generated
   feedback file (permission violations, check error verbatim, or
   first failing case expected-vs-actual) in a fresh context with
   the original prompt; save as `<task>.attempt2.n3`, etc. Declare
   that output feedback reveals one case's expected output;
   remaining hidden cases bound hardcoding, not eliminate it.
   Rescore to `results.json`.
6. Fill `answers/<run>/meta.json`: model, provider, date,
   `external_model`, `independence_grade` (exact procedure), and
   provider-reported token usage if available
   (`usage: {nod3: {...}, python: {...}}`); otherwise tokens stay
   labelled `ceil(bytes/4)` estimates. Record wall time per leaf
   if the harness reports it; scorer check/build/run times are
   machine times on a shared VM, not model time.
7. Report both token accountings. Fresh-context-per-task is the
   honest default; prefix-paid-once only if deployment really
   reuses/caches the prefix.

## Dry-run numbers (NON-independent, author-written)

2026-12-14, shared VM, `answers/dryrun-author-2026-12-14/results.json`.
Answers written without pre-testing; first scoring is their first
shot. The one failure was the author's own: a top-level
`fn contains(...)` — builtin names are reserved at top level (L0
says so); one repair round from the check-error feedback alone
(rename) fixed it. That is a spec-following data point about the
author, not about a fresh model.

| Arm | check 1st | pass 1st | pass final | repairs | perm. violations | context | output (all attempts) | tokens est. fresh / prefix-once |
|---|---|---|---|---|---|---|---|---|
| NOD3 (L0+L1 agent per prompt) | 9/10 | 9/10 | 10/10 | 1 | 0 | 68,163 B | 14,987 B (13,566 B first-shot) | ~20,788 / ~6,604 |
| Python (no spec) | 10/10 | 10/10 | 10/10 | 0 | 0 | 9,003 B | 4,329 B | ~3,334 / ~2,461 |

Honest read: token ratio ~6.2× fresh-context, ~2.7× with both
prefixes paid once (~2.0× if only NOD3's prefix is cached against
Python fresh). NOD3 first-shot output is 3.1× the Python bytes on
these tasks — the gap is not only the spec. Median check: NOD3
18.9 ms vs `py_compile` 83.9 ms this run (shared VM, noisy; earlier
runs differ). NOD3 build total 30.5 s (C compiler per task) vs
Python 0; run totals 92 ms vs 1,177 ms over 30 cases (interpreter
startup dominates Python). Scoring wall ~33 s. What the extra
tokens buy — compiled binary, declared/enforced capabilities the
Python arm can only be audited for lexically, `--check` repair
errors — is not measured by this table and must not be smuggled
into it.

## Limits

- Small single-file deterministic tasks, no network/GUI/
  concurrency: measures spec-following, basic composition and
  permission discipline, not ecosystem depth.
- Permission audit is lexical (regex over source): comments or
  strings naming a forbidden token false-positive; obfuscated
  access in Python can false-negative. NOD3 additionally enforces
  capabilities at compile/run time; Python has no equivalent here.
  That asymmetry is itself a finding, declared, not hidden.
- Seal is a hash manifest in the same repo: detects post-seal
  edits, does not prove the model never saw the tasks.
  Independence rests on procedure + `meta.json` attestation.
- Token estimates are bytes/4 until a provider reports usage.
- Exact-match stdout: formatting brittleness counts as failure,
  declared in every prompt.
