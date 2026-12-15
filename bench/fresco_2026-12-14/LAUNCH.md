# Fresco 2026-12-14 — launch pack for the parent/coordinator

**Status: BLOCKED at the coordinator, ready to launch one level up.**
The Blocco A coordinator ran at subagent depth 2/2 and cannot spawn
fresh-context leaves, so **no fresh-context run has happened** and
no fresh number exists. The only archived run is still the
non-independent author dry run (`answers/dryrun-author-2026-12-14/`,
see `README.md`). This file is the exact handoff so the parent
agent (depth < 2, able to spawn) can execute the run without
re-deriving the protocol — and without contaminating it.

Seal verified by the Blocco A coordinator on 2026-12-14 before
writing this file: `python3 bench/fresco_2026-12-14/score.py
--verify-seal` -> `seal OK`; `MANIFEST.sha256` itself hashes to
`0f48844e72750b96e0149438e2276a7310529e3879dc3725750652e09c36be46`.
This LAUNCH.md is not part of the seal (the manifest covers
`tasks.json`, `prompts/*`, `LLM_SPEC_CORE.md`, `docs/spec/*`);
adding it does not reseal or alter any task. Re-verify the seal
immediately before contacting any leaf and record the manifest
hash in the run's `meta.json`. If the seal fails, stop: that is
a new protocol version, not this run.

## Declaration that must accompany any result

> Leaves are Muse subagents: **same model family as the
> coordinator, not an external model**. Each leaf received
> exactly one sealed prompt file verbatim and was instructed to
> use nothing else; the harness standing context and filesystem
> access mean the restriction is instruction-based and
> operator-attested, not mechanically enforced. Token figures
> are `ceil(bytes/4)` estimates unless provider usage is
> recorded in `meta.json`.

Never quote the dry-run numbers as model performance, and never
present a same-family leaf run as an external-model measurement.

## The 20 leaves

One fresh context per task per arm. Each leaf receives **exactly
one prompt file verbatim, nothing else**: no repo browsing, no
`tasks.json`, no this file, no `README.md`, no `answers/` (the
dry-run answers exist in-repo — leaves must not read them; that
is part of the attestation), no other task, no examples beyond
what the prompt itself contains. Do not add hints, summaries or
"helpful" framing around the prompt; if the harness forces a
wrapper, keep it content-free and declare it in `meta.json`.

| Leaf | Prompt to send verbatim | Save reply verbatim as |
|---|---|---|
| g01 nod3 | `prompts/g01_seat_allocator.nod3.txt` | `answers/<run>/nod3/g01_seat_allocator.n3` |
| g01 python | `prompts/g01_seat_allocator.python.txt` | `answers/<run>/python/g01_seat_allocator.py` |
| g02 nod3 | `prompts/g02_log_windows.nod3.txt` | `answers/<run>/nod3/g02_log_windows.n3` |
| g02 python | `prompts/g02_log_windows.python.txt` | `answers/<run>/python/g02_log_windows.py` |
| g03 nod3 | `prompts/g03_maze_bfs.nod3.txt` | `answers/<run>/nod3/g03_maze_bfs.n3` |
| g03 python | `prompts/g03_maze_bfs.python.txt` | `answers/<run>/python/g03_maze_bfs.py` |
| g04 nod3 | `prompts/g04_invoice_tax.nod3.txt` | `answers/<run>/nod3/g04_invoice_tax.n3` |
| g04 python | `prompts/g04_invoice_tax.python.txt` | `answers/<run>/python/g04_invoice_tax.py` |
| g05 nod3 | `prompts/g05_semver_sort.nod3.txt` | `answers/<run>/nod3/g05_semver_sort.n3` |
| g05 python | `prompts/g05_semver_sort.python.txt` | `answers/<run>/python/g05_semver_sort.py` |
| g06 nod3 | `prompts/g06_file_diff.nod3.txt` | `answers/<run>/nod3/g06_file_diff.n3` |
| g06 python | `prompts/g06_file_diff.python.txt` | `answers/<run>/python/g06_file_diff.py` |
| g07 nod3 | `prompts/g07_stdin_stats.nod3.txt` | `answers/<run>/nod3/g07_stdin_stats.n3` |
| g07 python | `prompts/g07_stdin_stats.python.txt` | `answers/<run>/python/g07_stdin_stats.py` |
| g08 nod3 | `prompts/g08_ring_buffer.nod3.txt` | `answers/<run>/nod3/g08_ring_buffer.n3` |
| g08 python | `prompts/g08_ring_buffer.python.txt` | `answers/<run>/python/g08_ring_buffer.py` |
| g09 nod3 | `prompts/g09_components.nod3.txt` | `answers/<run>/nod3/g09_components.n3` |
| g09 python | `prompts/g09_components.python.txt` | `answers/<run>/python/g09_components.py` |
| g10 nod3 | `prompts/g10_conflicts.nod3.txt` | `answers/<run>/nod3/g10_conflicts.n3` |
| g10 python | `prompts/g10_conflicts.python.txt` | `answers/<run>/python/g10_conflicts.py` |

Suggested `<run>` name: `fresh-muse-2026-12-14` (same-family
declared in the name itself; adjust the date to the run date).
A markdown fence around the code is stripped by the scorer;
prose around code is scored as-is and fails — save replies
exactly as received, do not clean them up.

## Scoring and repairs (coordinator only, after all 20 replies)

```sh
python3 bench/fresco_2026-12-14/score.py --verify-seal
python3 bench/fresco_2026-12-14/score.py \
  bench/fresco_2026-12-14/answers/<run> \
  --feedback bench/fresco_2026-12-14/answers/<run>/feedback \
  --json bench/fresco_2026-12-14/answers/<run>/results-first-shot.json
```

Score the first shot before any repair. Repairs: cap 3
rounds/task; send back only the generated feedback file for
that task, in a fresh context with the original prompt; save as
`<task>.attempt2.n3` / `.attempt2.py`, etc. Declare that output
feedback reveals one case's expected output (remaining hidden
cases bound hardcoding, not eliminate it). Rescore to
`results.json`. Report both token accountings (fresh-context
per task is the honest default; prefix-paid-once only if the
deployment really reuses/caches the prefix).

Note on the compiler: the scorer uses `build_general/nod3c`.
Its sha256 at Blocco A handoff was
`280242b35426d7303a469af5c08745b42f85c7315848f87b5c2e08921787a2ce`
(rebuilt since the dry run's `e559b30f…a5de7a`); record the
hash actually used at scoring time in `meta.json` — do not copy
the dry run's.

## meta.json template (fill at run time, do not pre-fill)

```json
{
  "model": "<exact model name reported by the harness>",
  "provider": "<provider>",
  "date": "<run date>",
  "external_model": false,
  "independent": true,
  "independence_grade": "Fresh-context Muse subagent leaves, same family as coordinator, NOT an external model; one sealed prompt verbatim per leaf, no repo/tasks/answers access by instruction; harness standing context + filesystem access make this instruction-based and operator-attested, not mechanically enforced.",
  "leaves": 20,
  "wrapper": "<content-free wrapper text if the harness forced one, else null>",
  "seal_manifest_sha256_before_answers": "<sha256 of MANIFEST.sha256, verified before contacting leaves>",
  "nod3c_sha256": "<sha256 of build_general/nod3c at scoring time>",
  "l0_spec_bytes": 4343,
  "token_source": "estimate ceil(bytes/4); no provider usage available",
  "usage": null,
  "wall_time_per_leaf": "<harness-reported, or null>"
}
```

`independent: true` means fresh-context under the procedure
above — it never upgrades the run to external. If any leaf saw
more than its prompt, say so here and downgrade the grade;
do not silently keep the label.

## After the run

- Retire the g-tasks (single-use): note the retirement in
  `README.md` with the run name and headline numbers, keeping
  the same-family/not-external declaration next to them.
- Update the `README.md` status section: it currently says no
  fresh run has happened; that sentence must not survive a
  completed run.
- Gate: `python3 tests/fresco_protocol_integration.py`.
