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
# capped program, termination not provable: certify permissions
# with termination="unproven" stated in the claim (see below)
python3 tools/nod3proof.py check --allow-unproven-termination prog.n3
python3 tools/nod3proof.py verify --require-termination prog.n3 prog.proof.json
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

## The declared subset (`nod3proof-subset/2`)

A proof is emitted only if **all** of these hold; anything else is
refused with a named rule (fail-closed, never a weaker silent claim):

- **Declarations.** A `capabilities` declaration is present in the
  root file, before any code. Legacy full access (no declaration)
  gets no proof. `intent agent`, when present, is well-formed:
  known clauses only, no duplicates, ranges and defaults exactly as
  the frontend (`time_ms` 1..3600000, `ops` 1..2e9, `memory_kb`
  256..65536, `output_bytes` 0..16MiB, `seed`, ≤8 unique `host`
  literals). Agent coherence mirrors `gp_agent_validate()`:
  capabilities required, `native`/`graphics`/`process`/`thread` refused,
  file access must name roots, `network` requires a host clause.
  Two modes: `agent` (intent + capabilities) and `capped`
  (capabilities only).
- **Imports.** Only `import name;`, `import "std/name.n3";`, and
  relative `"sub/name.n3"` (no `pkg:`, no `../`, no absolute paths).
  Every transitively imported module is scanned and pinned in the
  proof by resolved path + SHA-256 + size; editing an import
  invalidates the proof. Declarations inside imports are refused.
- **Effects.** Every *reachable* call site of an effect builtin
  must have its category declared. Reachability (subset/2) mirrors
  the compiler's `gp_d_cap_reachability()`: roots are `main` plus
  top-level statements of every scanned file (imported top-level
  code executes), closed over name references — a fn named as a
  value or inside a lambda counts; with no `main` and no root
  script every fn is reachable (library). Effects, loops and
  recursion in unreachable fns are not claimed: the compiler
  renames dead capability calls (`__capdead_*`) and they cannot
  execute, so counting them was a false refusal on real programs
  (an unused `std/json` write helper demanded `file_write` from a
  read-only data program). The claim lists `reachable_functions`.
  A builtin name shadowed by a local/param/for binding in scope
  is that binding, not the builtin (the compiler's `local_call`
  rule); a use before the binding, after its block, or in another
  fn still counts as the builtin, and aliasing the builtin in an
  initializer (`let f = try_read_text;`) is refused. The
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
- **Termination.** Every reachable `while`/`for` is
  either *bounded* by a declared syntactic pattern or *budget*
  (covered by the intent ops budget: hard `budget_exceeded` exit,
  not successful completion). Bounded `while` pattern:
  `while (i < RHS)` / `<=` (mirror `>`/`>=`) where RHS mentions no
  `and/or`, no counter, and no call except `len(...)`; the body
  assigns `i` exactly once, at top level, as `i = i + LIT` /
  `i += LIT` with `LIT > 0` in the closing direction; RHS names are
  unassigned in the body; if RHS uses `len(...)` the body contains
  no `push(` (grows a list) and no `set(` (grows a map); the body
  contains no dangerous callable call — variable holding a
  lambda/fn alias, index/member/parenthesised callee, or a named
  user fn that could reach the bound (bound collection or an
  alias passed to it, counter/bound as top-level globals, a
  lambda created in the body); a named fn called with elements
  or unrelated values cannot capture caller locals and stays
  allowed, as do unshadowed builtin calls (`push(out, ...)`
  under a `len(xs)` bound grows a different list; `push(xs)` or
  `push(alias)` declasses). A trailing `and REST` condition and
  an `i + 1 < RHS` counter form are recognised —
  because a variable callee can grow the bound collection through
  an alias the name checks cannot see (`ys = xs; grow(ys)`, the
  alias hole closed 2026-12-12) or move the counter/RHS through a
  captured cell; record-constructor calls stay allowed. A
  member bound (`len(b.xs)`, `i < b.n`) also declasses if the body
  reassigns that field. If the body contains `continue`, the step
  must be its first statement.
  Bounded `for x in xs`: the body contains no `push(` growing
  `xs`/an alias, no dangerous callable call, and does not assign
  `xs` (`set(` stays allowed for a plain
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
  Overall verdict: `statically-bounded` or `ops-budget`. A capped
  program whose termination is not provable (server/game/cursor
  loops) is refused by default; with
  `--allow-unproven-termination` the certificate instead states
  `termination: "unproven"` with per-loop `unbounded` verdicts —
  permissions and budget are still proven exactly, termination
  is explicitly not, an unproven claim can never verify as
  bounded/budget, and `verify --require-termination` refuses it.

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

## Measured (subset/2, 2026-12-14, this VM)

Real corpus: 52 programs (`examples/public`, `examples/general`,
`examples/app`). Strict tier: **6 proofs emitted and verified**
(3 agent/`ops-budget` — `04_agent`, `agent_report`,
`numeric_agent`; 3 capped/`statically-bounded` — `01_cli`,
`embedded_control`, `embedded_sensor`), 10 capped programs
refused only on termination (server/game/cursor/dashboard/ledger
loops), 26 legacy (no capabilities declaration), 8 native, 2
graph-profile lex. With `--allow-unproven-termination` those 10
also certify: **16 verified** (10 capped/`unproven` incl.
`02_data`, `03_web`, `dashboard`, `ledger`), permissions proven,
termination explicitly not. Before subset/2 the same corpus
yielded 4 strict proofs and false refusals on effects in
unreachable std helpers (`std/json`/`std/cli`/`std/bytes`),
`std/sqlite`'s `:memory:` in an unused fn, and `||`/`!` lexing.
Hostile examples in `bench/leve/examples/`: 6/6 refused in the
strict tier. False acceptance is the failure this design refuses
to trade for coverage: every widening above (reachability,
shadowing, named-call bounded loops, unproven tier) ships with
its hostile counterpart in the tests.

## Examples and tests

- `bench/leve/examples/agent_ok.n3`, `capped_bounded.n3` — proofs
  emit and verify; both also pass `nod3c --check`.
- `bench/leve/examples/hostile_*.n3` — network/traversal/host/
  process/unbounded/legacy, all refused with named rules.
- `tests/leve_proof_integration.py` — 63 checks: honest programs,
  hostile programs (incl. the alias-growth regressions), tampered
  and forged proofs, swapped proofs, edited source,
  emitter/verifier separation, CLI, compiler check.
- `tests/repair_proof_real_integration.py` — 69 checks: repair
  loop multi-error chains to green plus proof on real programs,
  reachability/shadow hostile counterparts, unproven tier.
- `bench/leve/proof_results.json` — subset/1 corpus rows (historical).

## Recommendation

**Keep**, as an external tool only. It costs no language surface,
the agent-mode real corpus passes 3/3 strict, capped real
programs certify permissions with termination bounded or
explicitly unproven, and the verifier is small enough to audit.
Do not widen further to chase termination of server/game loops —
`unproven` stated in the claim is the honesty of the certificate.
Natural next steps if wanted later, in order: a
`--check-compiler` pairing flag and proof emission from
`tools/nod3_agent.py` snapshots.
