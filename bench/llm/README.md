# NOD3 LLM benchmark (milestones M3 + M12)

Measures what it costs a model to produce correct NOD3 General programs:
tokens in (spec + prompt), tokens out (code), and repair rounds.

## Files

- `tasks.json` — the original 10 M3 tasks. Each `prompt` is exactly
  what the model receives; `expected_stdout`/`expected_exit` are exact.
- `tasks_m12.json` — 15 tasks: the M3 ten plus M12 tasks for std JSON
  (11), std regex (12), capabilities (13), HTTP error handling (14),
  and package import (15). Each task carries `prompt_nod3` and
  `prompt_python` with identical expected stdout/exit.
- `run_benchmark.py` — harness. Given a candidate folder with one
  `<task_id>.n3` per task, it runs `nod3c --check`, compiles, runs each
  program in a temp dir with the task fixtures/stdin/args, and compares
  stdout and exit code exactly. Prints a table plus JSON.
- `candidates/<name>/` — one folder per model/run being measured.

```sh
python bench/llm/run_benchmark.py bench/llm/candidates/claude-baseline
python bench/llm/run_benchmark.py bench/llm/candidates/<name> --json results.json
python bench/llm/run_benchmark.py bench/llm/candidates/m12-nod3 \
    --tasks bench/llm/tasks_m12.json --json bench/llm/results-m12-nod3.json
python bench/llm/run_benchmark.py bench/llm/candidates/m12-python \
    --tasks bench/llm/tasks_m12.json --lang python \
    --json bench/llm/results-m12-python.json
```

## Measurement protocol

1. **Context**: paste `LLM_SPEC.md` (repo root) into the model context,
   unchanged. Record its size: 23,270 bytes at M12, roughly 5,800 tokens
   (bytes/4 estimate; use the model's own tokenizer when available).
   This fixed cost is part of every NOD3 measurement — a language the
   model already knows (Python) pays ~0 here, and that is the honest
   comparison.
2. **Prompt**: send one task prompt verbatim, in a fresh context per task
   (spec + prompt only, no previous tasks, no examples beyond the spec).
3. **First shot**: save the model's program as
   `candidates/<name>/<task_id>.n3` exactly as produced. Run the harness.
   `check_pass_first_try` is the fraction that passes `nod3c --check`
   with zero repairs.
4. **Repair rounds**: for each failing task, send back only the
   `nod3c --check` error (or runtime error / output diff) and ask for a
   corrected complete program. One round = one model response. Repeat up
   to a declared cap (suggested: 3). Record rounds per task and the token
   size of each error message sent back.
5. **Metrics to report per candidate**:
   - pass rate first shot and after repair cap;
   - `--check` pass rate first shot;
   - total cost = spec tokens (once per task, or amortized if the spec
     stays in a cached context — declare which) + prompt tokens +
     code tokens (all attempts) + error-message tokens;
   - repair rounds total and per task;
   - wall time of `--check` (harness reports `check_ms`).

## Comparing with Python

Run the same 10 prompts asking for Python 3 instead, with **no spec** in
context (the model already knows Python), same fresh-context and repair
rules, checking with `python3 -m py_compile` as the `--check` equivalent
and the same expected outputs. The comparison that matters:

- NOD3 total tokens vs Python total tokens, spec cost included;
- first-shot pass rate and repair rounds;
- where each language fails: syntax, invented APIs, semantics, output
  formatting.

NOD3 wins only if spec + code + repairs beats Python's code + repairs,
or matches it while delivering a compiled native binary.

## Baseline result (2026-12-11)

`candidates/claude-baseline/`: solutions written from `LLM_SPEC.md` only.
**10/10 pass, 10/10 `--check` first try**, 3,922 source bytes total
(~981 tokens estimated), `--check` 2–63 ms per program on a shared VM.

Caveats: the baseline author had seen the spec's own examples (tally,
records, try_parse_int map pattern), and tasks were designed in the same
session. This is a smoke baseline proving the harness and that the spec
is sufficient for these tasks — not an independent model measurement.
Next step: run the protocol with a fresh model context per task, then
the Python comparison. (M12 ran an extended, still non-independent
version of that comparison — see below.)

## Spec uncertainties found while writing the baseline

Points where `LLM_SPEC.md` left doubt (all resolved by trial or by
choosing the safest reading; each is a candidate spec improvement):

1. `split` on a trailing separator or empty fields (e.g. CSV ending with
   `\n`): does it produce a final empty string? Not stated. Baseline
   avoided trailing newline in embedded CSV.
2. Assigning `any` values to typed locals (`let n: int = get(counts, w);`,
   `total = total + parsed["value"]`): spec says runtime-checked, but
   whether the static checker accepts `any` -> `int` without complaint
   was a guess. It does.
3. `len()` return annotated `int` while `type(3)` is `"num"`: printing
   and arithmetic worked, but the int/num boundary in annotations is
   fuzzy in the spec.
4. No sort builtin and no list literal: expected, but a model may invent
   `sort(xs)`; the spec's builtin list is the only guard.
5. `join` requires a list of `str`; converting numbers needs explicit
   `str(...)` per element — easy to miss, spec states it once.
6. `print` of a `num` that is integral prints without decimals (`145`,
   not `145.0`): spec says `%.15g`, correct but a model must know printf
   semantics to predict output.
7. File paths in `try_read_text` are relative to the process working
   directory: spec does not say so explicitly.
8. `range` bounds and the 100,000 cap are stated, but there is no
   `for`-style idiom example; models must compose `while` counters.

## M12 extended run (2026-12-11) — measured, NOT independent

Candidates `candidates/m12-nod3/` (15 `.n3`) and
`candidates/m12-python/` (15 `.py`), results in
`results-m12-nod3.json` / `results-m12-python.json`, harness extended
with `--tasks` and `--lang python` (`py_compile` as the `--check`
equivalent).

**Independence caveat, stated plainly:** the author is the same model
family that built NOD3 M8–M11 in this project, writing with full
project context — not a fresh context with only `LLM_SPEC.md`, and the
tasks were designed in the same session. This run therefore measures
"can the spec + std mini-specs express these tasks, and at what source
size", plus harness correctness. It does **not** measure an
independent model's first-shot success, and must not be quoted as
doing so. The protocol above remains the way to get that number: a
model/context that has never seen this repo, spec pasted unchanged,
one fresh context per task, Python arm with no spec, repair cap 3,
error text fed back verbatim. That external run is still owed
(`docs/RELEASE_GATE.md`).

First-shot results (before any repair; harness bugs excluded, see
below):

| Arm | `--check`/`py_compile` first try | Pass first shot | Pass after repairs | Source bytes | Tokens est. (bytes/4) |
|---|---|---|---|---|---|
| NOD3 | 14/15 as run (15/15 candidate code; task 15 check initially lacked the task env in the harness) | 13/15 | 15/15 (1 candidate repair) | 5,487 | ~1,372 |
| Python | 15/15 | 14/15 | 15/15 (1 candidate repair) | 2,910 | ~728 |

- NOD3 failures first shot: task 12 regex — argument order guessed
  text-first; the real order is pattern-first and `LLM_SPEC.md` did
  not say so. Fixed in the spec and `std/README.md` (repair round 1,
  two call sites swapped). Task 15 package import failed only because
  the harness did not pass the task `env` (`NOD3_PACKAGES`) to
  `--check`/codegen; harness fixed, candidate unchanged.
- Python failure first shot: task 13 capability emulation — a
  `commonpath` logic error denied the allowed path too (repair
  round 1). Python has no capability declaration, so the task asks
  for manual emulation; NOD3 declares it in one line. Conversely
  tasks 14/15 are asymmetric the other way: Python is asked to
  implement the error contract / import a provided module, NOD3 uses
  the real `std/http.n3` and `pkg:` import.
- Source size: NOD3 solutions are 1.89x the Python bytes on these
  tasks (5,487 vs 2,910), before counting the spec. Prompt bytes are
  comparable (NOD3 4,085 vs Python 3,764 across 15 tasks). The spec
  itself is 23,270 bytes (~5,800 tokens est.) paid once per fresh
  context (or amortized if cached — declare which); Python pays ~0.
  On a single-task fresh context NOD3 total cost is therefore far
  above Python's; the spec only amortizes over many tasks in one
  context. That is the honest comparison, and it is not yet a win.
- `--check` wall time: NOD3 median 3.1 ms (min 2.6, max 53.2 — the
  max is the std/http import), Python `py_compile` median 50.4 ms.
  The repair loop itself is ~16x cheaper per round on the NOD3 side;
  that does not offset the spec cost above.
- What this run does prove: every M8–M11 surface exercised here
  (JSON, regex, capabilities, HTTP errors, package import) is
  expressible from the spec/mini-specs alone, the harness runs both
  arms with identical expected outputs, and the one spec ambiguity
  found (regex argument order) is now documented.
