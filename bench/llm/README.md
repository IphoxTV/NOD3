# NOD3 LLM benchmark (milestone M3)

Measures what it costs a model to produce correct NOD3 General programs:
tokens in (spec + prompt), tokens out (code), and repair rounds.

## Files

- `tasks.json` — 10 tasks, increasing difficulty. Each `prompt` is exactly
  what the model receives; `expected_stdout`/`expected_exit` are exact.
- `run_benchmark.py` — harness. Given a candidate folder with one
  `<task_id>.n3` per task, it runs `nod3c --check`, compiles, runs each
  program in a temp dir with the task fixtures/stdin/args, and compares
  stdout and exit code exactly. Prints a table plus JSON.
- `candidates/<name>/` — one folder per model/run being measured.

```sh
python bench/llm/run_benchmark.py bench/llm/candidates/claude-baseline
python bench/llm/run_benchmark.py bench/llm/candidates/<name> --json results.json
```

## Measurement protocol

1. **Context**: paste `LLM_SPEC.md` (repo root) into the model context,
   unchanged. Record its size: currently ~9.3 KB, roughly 2,400 tokens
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
the Python comparison.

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
