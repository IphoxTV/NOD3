# LLM fresh-context benchmark (blocco 5)

Executable protocol for the independent measurement that
`bench/llm/README.md` (M3/M12) and `RELEASE_GATE.md` still owe: a
model/context that has never seen this repo, given **only** the diet
spec, solving **new sealed tasks**, scored mechanically, with a
Python arm under the same procedure. This directory contains the
protocol, the sealed tasks, the prompt generator, the scorer, a
declared non-independent dry run, and one fresh-context run
(`answers/fresh-2026-12-12/`, first shot scored, repairs pending).
That run is same-family and operator-attested (see its section
below): nobody has run an **external** model through this yet, and
no number here may be quoted as external-model performance.

## Pieces

- `tasks.json` — 12 new tasks (intervals, RLE, inventory, wrap,
  brackets, matrix, config, queue simulation, CSV aggregation,
  pagination, JSON filter, FNV checksum), each with 2–3 sealed
  cases (fixtures/args/stdin, exact stdout + exit). **Never show
  this file to the model under test.**
- `make_prompts.py` — generates `prompts/<task>.nod3.txt`
  (instruction header + `LLM_SPEC_CORE.md` verbatim, 5,479 bytes,
  the diet spec + task statement) and `prompts/<task>.python.txt`
  (same statement, no spec: Python is assumed known — that
  asymmetry is the comparison, declared). Also writes
  `MANIFEST.sha256` sealing tasks + spec + prompts.
- `score.py` — verifies the seal, then scores an answers directory:
  check (`nod3c --check` / `py_compile`), build (NOD3), run every
  sealed case in a temp dir, exact stdout/exit. Reports first-shot
  vs final-after-repairs, repair rounds, context bytes/tokens and
  output bytes/tokens per task and total, median check time.
  `--feedback DIR` writes exactly what may be sent back for a
  repair round. Two directories = side-by-side comparison.
- `answers/dryrun-nonindependent/` — sample answers written by the
  benchmark author in the same session that designed the tasks,
  with full repo context (`meta.json`: `"independent": false`).
  `dryrun-results.json` is their score. This proves the protocol
  executes end to end and the diet spec can express the tasks;
  nothing more.

## Protocol for a real (independent) run

1. `python3 bench/llm_fresh/make_prompts.py` then
   `python3 bench/llm_fresh/score.py --verify-seal`. Record the
   manifest hash and date **before** contacting the model; publish
   or timestamp it somewhere the model cannot reach if the seal is
   to mean anything beyond "unchanged since sealing".
2. Fresh context per task. Send exactly one prompt file, verbatim,
   nothing else: no repo, no examples, no previous tasks. Same for
   the Python arm (its own fresh contexts, same task order).
3. Save each reply verbatim as
   `answers/<run>/nod3/<task_id>.n3` (resp. `python/<task_id>.py`).
   A markdown fence is stripped by the scorer; prose around code is
   scored as-is and will fail check — that is part of the measure.
4. Score: `python3 bench/llm_fresh/score.py answers/<run>
   --feedback answers/<run>/feedback --json answers/<run>/results.json`
5. Repairs, cap 3 rounds per task: send back only the generated
   feedback file (check error verbatim, or the first failing case's
   expected vs actual) plus "reply with only the complete corrected
   program". Save as `<task_id>.attempt2.n3`, etc. Note the feedback
   reveals one case's expected output; the remaining hidden cases
   bound hardcoding but do not eliminate it — declare this.
6. Fill `answers/<run>/meta.json`: model, provider, date,
   `"independent": true`, and provider-reported token usage if
   available (`usage: {nod3: {context_tokens, output_tokens},
   python: {...}}`). Without it the scorer estimates tokens as
   ceil(bytes/4) and labels them estimates.
7. Report both accountings the scorer prints: fresh context per
   task (spec paid 12×) and spec paid once (cached/shared context).
   The first is the honest default for independent one-shot tasks;
   the second only if the deployment really reuses the context.

## Dry-run numbers (NON-independent, author-written answers)

2026-12-12, shared VM, `dryrun-results.json`:

| Arm | check 1st try | pass 1st shot | context | output | total tokens est. |
|---|---|---|---|---|---|
| NOD3 (diet spec in every prompt) | 12/12 | 12/12 | 76,433 B (~19,112 tok) | 7,203 B (~1,806 tok) | ~20,918 fresh-context; ~5,848 if spec paid once |
| Python (no spec) | 12/12 | 12/12 | 8,321 B (~2,084 tok) | 3,101 B (~779 tok) | ~2,863 |

Read honestly: on one-shot fresh-context tasks NOD3 costs ~7.3× the
Python tokens, and even with the spec amortized over all 12 tasks
it is ~2.0×, because the NOD3 solutions themselves are 2.3× the
Python bytes on these tasks. The diet spec (5,479 B vs the full
13,191 B) cut the context cost, it did not erase it. What the extra
tokens buy — a compiled binary, capability/agent declarations the
Python arm cannot express in-language, `--check` repair errors —
is not measured by this table and must not be smuggled into it.
Median check time in the dry run: NOD3 387 ms vs `py_compile`
95 ms on this shared VM (idiom import graph dominates; earlier
small-program checks were ~3 ms — check cost is import-dependent,
declare the imports). Scoring 12 NOD3 answers took ~97 s wall,
mostly the C compiler per task.

## Fresh-context run 2026-12-12 (same-family, first shot; repairs pending)

24 fresh-context leaf agents (Muse Spark, same family as the
coordinator — **not** an external model), one per task per arm.
Procedure variant actually used: each leaf read **only its own
prompt file** via `muse.read`, under instruction to ignore injected
standing context/memory and reply with only program source.
Standing context was present in the harness and filesystem access
existed; restriction to the single prompt file was by instruction,
compliance operator-attested, not mechanically enforced. Seal
verified before and after collection (`MANIFEST.sha256` itself
hashes to `db275074…f4739`). Answers verbatim in
`answers/fresh-2026-12-12/{nod3,python}/`, score in its
`results.json`, repair feedback in its `feedback/`. Grade:
**fresh-context, same-family, operator-attested** — stronger than
the author dry run, weaker than an external-model run.

| Arm | check 1st try | pass 1st shot | context | output | total tokens est. |
|---|---|---|---|---|---|
| NOD3 (diet spec in every prompt) | 1/12 | 1/12 | 76,433 B (~19,112 tok) | 10,543 B (~2,640 tok) | ~21,752 fresh-context; ~6,682 if spec paid once |
| Python (no spec) | 12/12 | 12/12 | 8,321 B (~2,084 tok) | 6,191 B (~1,552 tok) | ~3,636 |

Token ratios: ~6.0× fresh-context, ~1.8× with the spec paid once;
NOD3 output bytes 1.7× Python. Tokens are `ceil(bytes/4)`
estimates; no provider usage was available.

**All 11 NOD3 failures are the same first error**: `expected '('`
at the first `if` (10 tasks) or `while` (f09) condition. Root
cause is in the diet spec, not (yet) in the solutions:
`LLM_SPEC.md` line 33 declares
`if(b){}else if(b){}else{} while(b){break;continue;} for x in xs{}`,
but `LLM_SPEC_CORE.md` dropped that line — it shows the
`for x in xs { }` sugar and never states `if`/`while` syntax at
all. 11 of 12 leaves guessed the Rust/Python-style parenthesis-free
form the `for` sugar suggests; the one leaf that guessed C-style
parentheses (f10) passed check and all sealed cases. Whether the
other 11 programs are otherwise correct is **unknown** until
repair rounds run: the check error masks everything after it.
Repair rounds (cap 3/task, feedback files already generated) are
pending fresh leaves; feedback reveals the check error verbatim,
no case output, so this round carries no hardcoding risk. Do not
fix the spec before repairs finish — that would break the seal
and change the prompt mid-run. After repairs: add the control-flow
line (~60 bytes) to `LLM_SPEC_CORE.md`, re-seal, and re-run; that
is a new protocol version, not a continuation of this one.

Median check time this run: NOD3 90.8 ms (11 programs rejected at
parse, before import resolution dominates) vs `py_compile`
193.3 ms, shared VM — not comparable to the dry run's 387 ms,
which checked 12 parseable programs.


## Postscript 2026-12-13: bare if/while cure + NON-fresh rescore

The language now accepts the parenthesis-free form the leaves
guessed (`if cond { }` / `while cond { }` desugar to the
parenthesized core, shared General/PE64; `bench/ifwhile/REPORT.md`),
and both specs declare it at no byte growth. Rescoring the
same verbatim answers with the new compiler — **not** a fresh
measurement, the answers predate the cure — gives NOD3 11/12 check
and pass (was 1/12), Python 12/12 unchanged; the residual f09
failure is `var keys = [];` (builtin names cannot be declared,
undeclared in the core spec). The seal is broken by the
`LLM_SPEC_CORE.md` entry only (tasks/prompts unchanged; the spec
had already drifted before this change), so the rescore ran with
`--no-verify`. The next real run must regenerate prompts and
re-seal first: a new protocol version, not a continuation.

## Limits

- Tasks are small, single-file, deterministic, no network/GUI/
  concurrency: they measure spec-following and basic composition,
  not ecosystem depth. A model could pass all 12 and still fail a
  real project; `demo/logvault/` is the serious-project evidence.
- Sealing is a hash manifest in the same repo. It detects edits
  after sealing; it does not prove the model never saw the tasks.
  Independence rests on procedure (fresh context, prompt only),
  which only the run operator can attest in `meta.json`.
- Token estimates are bytes/4 until a provider reports real usage;
  different tokenizers shift both arms, the spec arm most.
- Python arm pays no spec because models know Python; that is a
  real advantage of an incumbent language, not a protocol flaw —
  but it also means this benchmark can never show a token win for
  NOD3 on short tasks. Its value is measuring the size of the gap
  and the first-shot/repair rates, not winning the table.
- One fixture set per task, exact-match stdout: formatting
  brittleness is counted as failure by design (declared in every
  prompt).

## Postscript 2026-12-13 (audit2_token): L0 slimmed, resealed

`LLM_SPEC_CORE.md` 4,607 -> 4,345 B (cuts + verified trap
additions; see `bench/audit2_token/README.md`). Prompts and seal
regenerated with the new core/L1 (`make_prompts.py`, seal OK,
manifest hashes to `3ed78e63...`); tasks unchanged. Existing
answers were written against the older spec and are **not**
rescored here as a fresh measurement. A separate new sealed
8-task run is prepared in `bench/audit2_token/fresh/`.
