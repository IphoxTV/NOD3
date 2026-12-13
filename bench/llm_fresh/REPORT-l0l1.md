# Fronte B — token freddo: spec L0/L1/L2, prompt-cache, check cache

2026-12-13. Tokens are `ceil(bytes/4)` estimates (no provider usage).
No new fresh-context model run was made in this front (depth limit):
the 12 first-shot programs are the existing fresh2 answers rescored
as regression, and the 4 core probes are author-written. A new
fresh run with the resealed prompts is still owed before quoting
first-shot rates for the slimmed L0.

## What changed

- **L0** `LLM_SPEC_CORE.md` 5,487 -> **4,607 B** (-880, -16.0%;
  ~1,372 -> ~1,152 tok). Sandbox/agent/native/graph and the pack
  catalogue moved out; language, builtins, result/`?`, idiom/sort/
  text/list/math/json/csv/hash names stay (every idiom fn name is
  still in L0, per the maturita b4 docs gate). Bare if/while and
  builtin-shadowing anchors kept verbatim.
- **L1** `docs/spec/{agent,cli-fs,data,net-web,db,gfx,ml,task}.md`
  (361–1,619 B each) + `INDEX.md`: domain mini-specs extracted from
  L2, appended after L0 only when the task names the domain.
  L0+L1 worst case (cli-fs) 6,226 B vs L2 full 13,218 B (-53%);
  typical domain 5.0–5.9 KB. Gate checks every underscored name in
  a mini-spec exists in L2 (no invented signatures).
- **L2** `LLM_SPEC.md` unchanged except the level header
  (13,212 -> 13,218 B).
- **Prompt structure** (`make_prompts.py`): fixed order
  instruction > L0 > L1 (deterministic keyword selector, max 2,
  core-covered topics select none) > task last. Nothing per-task
  before the task, so all NOD3 prompts share a byte-identical
  prefix (5,013 B incl. instruction+L0+task marker) — the
  prompt-cacheable part. Header slimmed. Seal now covers tasks +
  L0 + all L1 + prompts; `score.py` "spec paid once" accounting
  now uses the measured common prefix, not the spec size alone.
- **Check cache** (`tools/nod3.py check [--no-cache]`): successful
  checks cached in `build_general/.cache/check-<hash>.ok`, key =
  compiler binary + source path + resolved path/bytes of source
  and transitive imports (resolution mirrors the frontend;
  `pkg:`, capabilities/intent/native/graph bypass — external
  state). Failures never cached, so repair errors stay fresh.

## Measures (12 sealed llm_fresh tasks, existing fresh2 answers)

| | before | after | delta |
|---|---|---|---|
| L0 spec | 5,487 B | 4,607 B | -16.0% |
| NOD3 context total (12 prompts) | 76,529 B / 19,136 tok | 65,249 B / 16,316 tok | -14.7% |
| per task | ~6,377 B | ~5,437 B | -940 B |
| total fresh-context (ctx+output) | 21,804 tok | 18,984 tok | -12.9% |
| total prefix-paid-once* | 5,425 tok | 5,190 tok | -4.3% |
| Python total (unchanged) | 3,636 tok | 3,636 tok | — |
| check/pass first shot (rescore) | 12/12, 12/12 | 12/12, 12/12 | same programs |

\* Same accounting both sides: fresh total minus 11 x
ceil(common-prefix/4); before prefix 5,953 B, after 5,013 B. (The
old scorer reported 6,712 tok "spec paid once" counting only the
spec, not the shared header; not comparable.) Honest read: cold
one-shot NOD3 is still ~5.2x Python tokens, prefix-cached ~1.43x.
The win is real but bounded by output size (10,654 B vs 6,191 B)
and by Python paying no spec.

Domain-task context example: a capabilities task now pays
L0+agent = 5,916 B of spec instead of L2 13,218 B (-55%) or the
old L0-with-sandbox 5,487 B (+8% vs old core, but with the full
sandbox rules the old core only summarized).

## Check-cache timing (shared VM, absolute values inflated)

Median of 9 interleaved `tools/nod3.py check` runs:
idiom import 1,563 -> 689 ms cached (2.3x), web import
4,270 -> 1,016 ms (4.2x), bare program 932 -> 940 ms (neutral;
Python startup dominates). Direct `nod3c --check` earlier:
bare ~12 ms, idiom ~285 ms, web ~1,193 ms.

## Gates

- `bench/llm_fresh/test_spec_levels.py` PASS: L0/L1 budgets,
  anchors, L1 names subset of L2, selector cases, common prefix
  >= L0, task last, seal, 4 core-only probes check+run exact
  stdout, check-cache hit/invalidate/--no-cache/bypass.
- `tests/check_consistency.py` PASS.
- Rescore `rescore-l0l1.json`: fresh2 answers 12/12 check,
  12/12 pass first shot (regression, not a fresh measurement).

## Residuals

- Fresh-context run with resealed slim L0 still owed (parent can
  spawn leaves; prompts ready, seal verified). Risk area: tasks
  needing a domain the keyword selector misses get L0 only and
  must not guess — selector is deliberately conservative.
- L1 mini-specs duplicate L2 text; drift is bounded by the
  name-subset gate, not by wording equality.
- Check cache bypasses capabilities/intent/native/graph/pkg:
  those checks always rerun (correctness over speed).
- Output bytes (1.7x Python) are now the larger cold-cost term;
  not addressed here.
