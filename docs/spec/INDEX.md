# Spec levels (cold-context cost)
L0 `LLM_SPEC_CORE.md`: always, stable prompt-cache prefix, never
per-task edits. L1 `docs/spec/<domain>.md`: append at most the
1-2 domains the task names (agent/cli-fs/data/net-web/db/gfx/ml/
task), after L0, before the task. L2 `LLM_SPEC.md`: full, only
when L0+L1 lacks a signature. Order is fixed
instruction>L0>L1>task so the shared prefix stays byte-identical
across tasks/domains; volatile text (task, dates, paths) goes last.
Mini-specs are extracts of L2 (gate: bench/llm_fresh/test_spec_levels.py
checks names exist in L2, size budgets, prefix stability).
