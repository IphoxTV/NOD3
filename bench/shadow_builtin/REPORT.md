# Builtin-name shadowing by locals/parameters — root cure for fresh f09

2026-12-13, local only, no push.

## Problem

Rescore after the bare-if/while cure: fresh answers 11/12. The one
residual failure, f09, declares `var keys = [];` and builtin names
could not be declared (`reserved identifier near 'keys'`), although
the core spec never said builtin names are reserved as variables
(it said "shadow OK"; the full spec said reserved words `+builtins`).

## Semantics (defined, never guessed)

- A builtin name may be declared as a local variable (`let`/`var`),
  a function or lambda parameter, or a `for` variable (single and
  pair). Resolution is local-first: reads, writes, indexing,
  compound assignment, capture and calls all see the local.
- `keys(m)` with no local `keys` in scope is still the builtin.
  In its own initializer the name still means the outer/builtin
  meaning (`var keys = keys(m);` calls the builtin on the right),
  except inside a lambda in the initializer, which captures the
  declaration itself (existing self-recursion rule).
- Calling a shadowed non-function is the defined runtime error
  `type mismatch: expected fn`, exit 2 — identical to calling any
  other non-fn local. Calling a shadowed fn value works.
- Top-level `fn`/`type`/graph/import/native names stay reserved
  (a top-level `fn keys` would be ambiguous at every call site),
  as do true keywords and record field names. `type`, the one
  keyword+builtin name, follows the builtin rule for locals.
- Synthetic sugar calls keep the builtin meaning inside a
  shadowing scope: `for` (len/type/keys/get), `[..]` (list),
  `a[i]=v` (set), `a[k]+=e` (set/get), f-strings (str) and the
  result guard (type/assert) are marked `synthetic` on the token
  and never resolve to the local. Without this, `var len = ...`
  would break every `for` in scope.
- Capability/agent enforcement is scope-aware for marked local
  calls (`gp_mark_local_calls`: fn/lambda params and let/var
  bindings, declaration binds after its initializer, top-level fn
  bodies do not inherit script locals). A shadowed effect builtin
  call is not denied/root-wrapped/host-checked as the builtin;
  the builtin in another scope, after the block, or in the
  initializer is still denied. Fail-closed declared limits:
  `for`-variable shadows stay name-checked under capabilities
  (marking them could mark a builtin call in a map-literal
  iterable), and marking overflow over-denies, never under-denies.

## Implementation (one resolution point, both backends)

Local-first call resolution already lived in the shared closure
desugar (`g_primary`: a call through a binding lowers to
`__fn_dispatch`); the cure removes the declaration bans that made
it unreachable for builtin names and protects generated calls:

- `src/nod3_general_frontend.h`: `GPToken.synthetic/local_call`;
  `gp_name` mode 2 (local/param: builtin allowed, keywords still
  reserved) used by let/var and fn parameters; sugar `for`
  variables likewise; sugar/f-string generated tokens marked
  synthetic; map-key check treats a local name as non-builtin.
  Backends keep builtin-first for the builtin-name calls that
  reach them, which by construction are the builtin or synthetic
  (comment at the branch).
- `src/nod3_closure_desugar.h`: synthetic builtin calls stay
  direct; `type` reads resolve through a binding; free-variable
  analysis does not capture a shadow for a synthetic call.
- `src/nod3_capabilities.h`: `gp_mark_local_calls` scope pass;
  graphics/category/root-wrap/agent scans skip marked calls;
  reachability and anchored-root literal stripping likewise.
- No new builtin, no runtime change, no second parser. PE64 IR79
  and GP36 consume the same desugared tokens; the parity case
  `shadow_builtin` covers it in the Windows CI job (native side
  SKIPPED on Linux, declared).

## Spec (byte-defended)

- `LLM_SPEC_CORE.md`: 5,487 -> 5,487 bytes. Added "builtin names
  shadowable by locals/params/for only (local-first; top fn/type
  reserved)", paid for with lossless trims.
- `LLM_SPEC.md`: 13,212 -> 13,212 bytes. Reserved line now ends
  "builtins shadowable by locals/params/for only (local-first;
  top fn/type/graph/import/native reserved)".
- `grammar/nod3_general.gbnf`, `GENERAL_LANGUAGE.md`: same rule.
  `tests/check_consistency.py` guards all seven surfaces.

## Tests

- `bench/shadow_builtin/test_shadow_builtin.py`: 27 checks —
  f09 shape, unshadowed builtin, initializer-sees-builtin,
  param/lambda-param/for-var, fn-valued shadow, sugar traps
  (list/set/get/str/f-string, for-pair, result guard), capture
  and celled mode, nested restore, `type` local, annotated
  shadow, capability local-call/root/graphics/self-capture
  positives and other-fn/after-block/initializer/script-vs-topfn/
  for-var fail-closed negatives, top-fn/type/keyword/graph
  reserved, shadowed non-fn runtime error exit 2.
- `tests/general_regression.py`: 100 checks PASS (5 new).
- `tests/parity/run_parity.py`: General 71/71 PASS including new
  `shadow_builtin` (identical); native 71 SKIPPED (Linux).
- `tests/check_consistency.py`: PASS, incl. 7 new surface checks.
- Fuzz: `fuzz_parser.py` 600 cases 0 crash/timeout (seed programs
  now include `tests/parity/cases/shadow_builtin.n3`);
  `fuzz_extended.py` parser surface 1,500 cases 0 failures.
- Formatter/lint smoke on `var keys = [];`: formats, 0 findings.

## Rescore of the existing fresh answers (NON-fresh, declared)

Same verbatim answers (`bench/llm_fresh/answers/rescore-bare-if`),
same sealed cases, new compiler:
`score.py --no-verify answers/rescore-bare-if`
(`rescore-nonfresh.json` here). Seal broken only by the
`LLM_SPEC_CORE.md` entry — tasks and prompts unchanged; the spec
content changed at identical byte size. This is **not** a fresh
measurement: the answers were written against the old spec and
the language changed under them twice (bare if/while, then this).

| Arm | fresh 2026-12-12 | bare-if rescore | shadow rescore (non-fresh) |
|---|---|---|---|
| NOD3 check / pass first shot | 1/12 | 11/12 | **12/12** |
| Python check / pass first shot | 12/12 | 12/12 | 12/12 |

Token accounting unchanged (context/output bytes identical;
NOD3 spec paid once ~6,660 tok est., fresh-context ~21,752;
Python ~3,636). A real fresh run needs `make_prompts.py` +
re-seal first (new protocol version), then fresh leaves.
