# Leva 4 — emitted proof + independent verifier (`tools/nod3proof.py`)

External tool, zero language surface: no compiler, runtime, builtin,
or shared-doc change. It answers one question for a program written
to run unsupervised: *can a third party check, from the source
alone, that the declared permissions/intent/budget cohere with every
effect the code can name, and that termination is either statically
bounded or covered by the ops budget — without trusting whoever
emitted the proof?*

```sh
python3 tools/nod3proof.py emit   prog.n3 -o prog.proof.json
python3 tools/nod3proof.py verify prog.n3 prog.proof.json
python3 tools/nod3proof.py check  prog.n3        # emit + verify
```

Exit 0 = proof emitted/verified, 1 = rejected (rule + file:line on
stderr), 2 = usage/IO error.

## Honest scope

This is **not general formal verification** and not a proof of
correctness. It is a machine-checkable certificate for exactly the
subset below, over exactly the rules listed in the proof. It does
not prove the program compiles (pair it with `nod3c --check`), that
it computes anything right, or that dynamic values behave. Budget
enforcement and dynamic path/host checks are the runtime's contract
(`docs/agent.md`); the proof names them as a declared trust boundary
instead of re-proving them. The SHA-256 `digest` is tamper-evidence,
not a signature — anyone can emit a proof; safety comes from the
verifier recomputing every rule from the source and requiring exact
equality with the claim.

## The declared subset (`nod3proof-subset/1`)

A proof is emitted only if **all** of these hold; anything else is
refused with a named rule (fail-closed, never a weaker silent claim):

- **Declarations.** A `capabilities` declaration is present in the
  root file, before any code. Legacy full access (no declaration)
  gets no proof. `intent agent`, when present, is well-formed:
  known clauses only, no duplicates, ranges and defaults exactly as
  the frontend (`time_ms` 1..3600000, `ops` 1..2e9, `memory_kb`
  256..65536, `output_bytes` 0..16MiB, `seed`, ≤8 unique `host`
  literals). Agent coherence mirrors `gp_agent_validate()`:
  capabilities required, `native`/`graphics`/`process` refused,
  file access must name roots, `network` requires a host clause.
  Two modes: `agent` (intent + capabilities) and `capped`
  (capabilities only).
- **Imports.** Only `import name;`, `import "std/name.n3";`, and
  relative `"sub/name.n3"` (no `pkg:`, no `../`, no absolute paths).
  Every transitively imported module is scanned and pinned in the
  proof by resolved path + SHA-256 + size; editing an import
  invalidates the proof. Declarations inside imports are refused.
- **Effects.** Every call site of an effect builtin in every scanned
  file (dead code and lambda bodies included; strings/comments
  excluded by the lexer) must have its category declared. The
  category table mirrors `gp_cap_required()` in
  `src/nod3_capabilities.h` exactly, including the two-category
  cases (`try_sqlite_open` = file_read+file_write,
  `try_gfx_save` = file_write+graphics) and the no-category handle
  builtins (`try_sqlite_exec/query/close`, `try_arr_*`). Effect
  builtins must be called directly — aliasing one into a variable
  is refused. Unknown callees are refused (their effects cannot be
  accounted); user fns, record constructors, variables holding
  lambdas, and known builtins are fine. `native` declarations and
  graph-profile keywords (`graph/port/prove/seek/clock/app`) are
  outside the subset: they are escape surfaces this analysis does
  not model.
- **Literal targets.** A path argument that is a string literal or
  a concatenation of string literals (`"data/" + "in.txt"`, folded)
  must sit under a declared root of the right kind (both arguments
  for `try_rename`, second for `try_gfx_save`). This is stricter
  than the capped-mode frontend, which only literal-checks agent
  programs: a capped program that *demonstrates* a denied read
  (`try_read_text("../secret.txt")` expecting `capability_denied`)
  gets no proof, by design. A literal TCP/HTTPS host
  (`try_tcp_connect/listen` arg 0, `try_https_request` arg 1) must
  be in the intent allowlist in agent mode. Non-literal targets are
  recorded as `dynamic_path`/`dynamic_host` and counted: the proof
  claims only that the runtime root/allowlist check wraps them,
  never their value.
- **Termination.** Every `while`/`for` in every scanned file is
  either *bounded* by a declared syntactic pattern or *budget*
  (covered by the intent ops budget: hard `budget_exceeded` exit,
  not successful completion). Bounded `while` pattern:
  `while (i < RHS)` / `<=` (mirror `>`/`>=`) where RHS mentions no
  `and/or`, no counter, and no call except `len(...)`; the body
  assigns `i` exactly once, at top level, as `i = i + LIT` /
  `i += LIT` with `LIT > 0` in the closing direction; RHS names are
  unassigned in the body; if RHS uses `len(...)` the body contains
  no `push(` (grows a list) and no `set(` (grows a map); the body
  contains no callable call at all — user function, variable
  holding a lambda/fn alias, index/member/parenthesised callee —
  because a callee can grow the bound collection through an alias
  the name checks cannot see (`ys = xs; grow(ys)`, the alias hole
  closed 2026-12-12: previously only passing the bound *name* to a
  user function declassed the loop, so the alias form was wrongly
  `statically-bounded`) or move the counter/RHS through a captured
  cell; builtin and record-constructor calls stay allowed. A
  member bound (`len(b.xs)`, `i < b.n`) also declasses if the body
  reassigns that field. If the body contains `continue`, the step
  must be its first statement.
  Bounded `for x in xs`: the body contains no `push(`, no callable
  call, and does not assign `xs` (`set(` stays allowed for a plain
  iterable: it cannot grow a list; for a non-plain iterable such
  as `b.xs`/`m["xs"]`, `set(` or field reassignment declasses,
  since either can replace the collection being iterated; the
  desugared loop re-reads `len(xs)`, so growing the list would
  extend it). No other list-growing builtin exists
  (`insert/append/extend/splice/pop` are not builtins; std helpers
  that mutate are user functions, covered by the callable rule).
  Named-function recursion (call-graph
  cycles) and anonymous lambdas calling variables likewise require
  the ops budget. No budget + unbounded loop/recursion = no proof.
  Overall verdict: `statically-bounded` or `ops-budget`.

## Proof format and independence

JSON: `{schema, rules, source:{name,sha256,bytes}, claim, digest}`.
The claim carries mode, capabilities (declared/roots/rootless),
intent with defaults applied, pinned imports, every effect site
(file, line, builtin, categories, literal/dynamic targets), every
loop with its verdict, recursion verdict, termination verdict, and
the dynamic-target count.

Emitter and verifier are separate sections of the one file with **no
shared analysis code**: different lexers (hand scanner vs regex),
duplicated category/builtin tables, separate derivations of
declarations, effects, loops, and recursion. The verifier trusts
nothing in the proof: it re-reads source and imports, recomputes
the whole claim, and requires exact equality field by field, plus
source pin and digest. A forged claim with a correctly recomputed
digest is still refused (tested). The integration test also asserts
the verifier section references no emitter function.

## Measured (2026-12-12, this VM; `bench/leve/proof_bench.py`)

Corpus: 92 programs (`examples/general`, three LLM candidate sets,
`bench/tesi`). 18 declare capabilities/intent; **4 proofs emitted
and verified** — all 3 agent-mode programs in the corpus
(`agent_report.n3`, `s20_agent_budget`, `t16_agent_budget`) plus 1
capped (`bench/tesi/glue.n3`). The 14 declaring rejections are
conservative, not unsound: 6 capped programs with unbounded loops
and no budget (games/embedded/web/http demos — termination is
genuinely unprovable for them), 5 literal paths outside roots
(denied-read demos, traversal, and `std/sqlite.n3`'s
`try_sqlite_open(":memory:")` under rooted capabilities, which the
runtime root check would also deny), 2 `native` programs, 1 hostile
undeclared-network program (also rejected by `nod3c --check`).
Hostile examples in `bench/leve/examples/`: 6/6 refused. Rechecked
after the 2026-12-12 alias fix: corpus verdicts unchanged (same 4
proofs, same rejections); inside the flagship, 7 loops moved from
`bounded` to `budget` (9→2 bounded of 37), termination unchanged.
False acceptance is the failure this design refuses to trade for
coverage.

Cost (process time, median of 5; shared-CPU wall clock is noisy):
not sub-millisecond in general — emit 0.65 ms and verify 0.49 ms
are median-of-medians over only the n=4 small accepted programs;
the flagship `agent_report.n3` (3,135 B root + 4 pinned
std imports) emits in 28.1 ms, verifies in 19.9 ms in-process,
proof 5,254 B compact (1.7× root source; median ratio 4.6× across
accepted programs, dominated by small sources with fixed claim
overhead). CLI `check` on the flagship: ~875 ms wall including
interpreter startup on this throttled VM.

## Examples and tests

- `bench/leve/examples/agent_ok.n3`, `capped_bounded.n3` — proofs
  emit and verify; both also pass `nod3c --check`.
- `bench/leve/examples/hostile_*.n3` — network/traversal/host/
  process/unbounded/legacy, all refused with named rules.
- `tests/leve_proof_integration.py` — 62 checks: honest programs,
  hostile programs (incl. the alias-growth regressions), tampered
  and forged proofs, swapped proofs, edited source,
  emitter/verifier separation, CLI, compiler check.
- `bench/leve/proof_results.json` — full corpus rows from the bench run.

## Recommendation

**Keep**, as an external tool only. It costs no language surface,
the agent-mode corpus passes 3/3, and the verifier is small enough
to audit. Do not widen the subset to chase capped-mode coverage
(games with unbounded loops, denied-read demos, native) — those
rejections are the honesty of the claim. Natural next steps if
wanted later, in order: a `--check-compiler` pairing flag, proof
emission from `tools/nod3_agent.py` snapshots, and a `:memory:`
special case only if the runtime root check grows one first.
