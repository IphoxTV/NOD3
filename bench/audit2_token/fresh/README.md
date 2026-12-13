# Fresh-context run v1 (audit2_token) — RUN 2026-12-13 (run1)

8 **new** tasks (none reused from `bench/llm_fresh` f01–f12),
difficulty easy→hardest, sealed 2026-12-13 against core L0
4,345 B. Run1 executed 2026-12-13: one fresh-context leaf per task
per arm, **NOD3 8/8 first-shot, Python 8/8 first-shot**, zero
repairs. Token estimates ceil(bytes/4), no provider usage:
fresh-context total 12,233 vs 2,583 tok (4.7x Python),
prefix-paid-once 3,917 vs 2,107 (1.86x), output 7,668 vs 4,923 B.
Grade: same family (Muse Spark), operator-attested, NOT an
external model; prompt-only restriction by instruction, not
mechanically enforced. Answers/results: `answers/run1/`.
Author references (`../work/ref/`, non-independent) also 8/8+8/8.

## Tasks

| id | difficulty | shape |
|---|---|---|
| g01_stats | easy | stdin ints → count/sum/min/max |
| g02_word_count | easy | arg + stdin, case-insensitive token count |
| g03_top_scores | medium | file, top-3 sort with ties |
| g04_config_merge | medium | stdin key=value, last-wins, duplicates |
| g05_orders_json | medium | JSON file, per-item aggregation |
| g06_grid_components | hard | grid flood fill, components+largest |
| g07_sessions | hard | HH:MM session minutes per user |
| g08_rpn | hardest | RPN evaluator, floor division, error cases |

Each has 2–4 sealed cases (fixtures/args/stdin, exact
stdout+exit) in `tasks.json`. **Never show `tasks.json` to the
model under test.**

## Pieces

- `prompts/<task>.nod3.txt` — instruction + `LLM_SPEC_CORE.md`
  verbatim + task last. Nothing else: no repo, no L1, no
  examples beyond the spec's own. Common prefix 4,751 B
  (instruction+L0+marker), byte-identical across tasks.
- `prompts/<task>.python.txt` — identical statement, no spec
  (Python assumed known; declared asymmetry, as in llm_fresh).
- `make_prompts.py` — regenerates prompts + `MANIFEST.sha256`
  seal (tasks + core + prompts). Manifest itself hashes to
  `bf79f410…ef90e3` at preparation time.
- `score.py` — `--verify-seal`; scores `answers/<run>/`:
  check, build, run all sealed cases, exact stdout/exit;
  first-shot vs final-after-repairs; context/output bytes and
  `ceil(bytes/4)` token estimates, both accountings (spec per
  task / common prefix paid once); `--feedback DIR` writes the
  only text allowed back for a repair round.

## Protocol for the coordinator

1. `python3 bench/audit2_token/fresh/score.py --verify-seal`
   before launching; record manifest hash + date.
2. One fresh-context leaf per task per arm (16 leaves). Send
   exactly one prompt file verbatim, nothing else. If leaves
   read the prompt file from disk under instruction to ignore
   standing context/repo, grade it **fresh-context,
   same-family, operator-attested** (as llm_fresh 2026-12-12):
   restriction by instruction, not mechanically enforced.
   An external model with no repo access would grade higher;
   say which one actually ran.
3. Save replies verbatim:
   `answers/<run>/nod3/<task_id>.n3`, `.../python/<task_id>.py`.
4. Score: `python3 bench/audit2_token/fresh/score.py
   answers/<run> --feedback answers/<run>/feedback
   --json answers/<run>/results.json`
5. Repairs cap 3 rounds/task: send only the feedback file +
   "reply with only the complete corrected program"; save as
   `<task_id>.attempt2.n3` etc. Feedback reveals the check
   error or one case's expected output; remaining hidden cases
   bound hardcoding, do not eliminate it — declare.
6. `answers/<run>/meta.json`: model, provider, date,
   `"independent": true/false`, provider token usage if any
   (else estimates, labelled).
7. Report both accountings. Fresh-context (spec paid 8×) is
   the honest default; prefix-paid-once only if deployment
   really reuses/caches the context.

## Context cost at preparation (estimates, ceil(bytes/4))

| arm | context total | per task | common prefix |
|---|---|---|---|
| NOD3 (L0 in every prompt) | 41,264 B (~10,316 tok) | ~5,158 B | 4,751 B |
| Python (no spec) | 5,408 B (~1,352 tok) | ~676 B | 269 B |

Author-reference outputs (dry run, not a model): NOD3 3,347 B,
Python 2,260 B; totals ~11,153 vs ~1,917 tok fresh-context,
~2,837 vs ~1,441 prefix-paid-once. Reference solutions are
author-written with full repo context — output sizes are a
floor sketch, not a prediction.

## Limits

Small single-file deterministic tasks: spec-following and
composition, not ecosystem depth. Seal detects post-sealing
edits; independence rests on procedure. Token estimates shift
with tokenizer, spec arm most. Python paying no spec is an
incumbent advantage this benchmark cannot erase on short
tasks; it measures the gap and first-shot/repair rates.
