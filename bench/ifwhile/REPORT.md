# Bare if/while conditions — root cure for the fresh-context 11/12

2026-12-13, local only, no push.

## Problem

Fresh-context run 2026-12-12 (`bench/llm_fresh/`): NOD3 1/12 first
shot. All 11 failures were the same first error, `expected '('` at
the first `if`/`while` condition: 11 of 12 leaves wrote the
parenthesis-free form (`if len(w) >= 2 {`) that the `for x in xs {}`
sugar suggests, because `LLM_SPEC_CORE.md` never declared if/while
syntax at all.

## Cure (ergonomic, one desugaring, both backends)

`if cond { }`, `else if cond { }` and `while cond { }` are now sugar
for the parenthesized core `if (cond) { }`. Implementation is a
single token desugaring in the shared sugar pass
(`gp_sugar_cond_body` in `src/nod3_general_frontend.h`, run from
`gp_rewrite_namespaces`, which General C11, PE64 IR79 and GP36 all
consume): it finds the body brace and inserts `(` `)` around the
condition. No new builtin, no runtime change, no second parser.
Both spellings emit identical core tokens — proven byte-identical at
the generated-C level in `test_ifwhile.py`, so the count-loop and
bounds-elision proofs, static bool check, agent ops tick and error
positions behave exactly as the parenthesized form. PE64 consumes
the same tokens; the parity corpus case `bare_if_while` covers it
in the Windows CI job (native side SKIPPED on Linux, declared).

## Ambiguity rules (defined, never guessed)

The body brace is the first `{` at bracket depth 0 that cannot
start a map literal or a lambda body:

- Map literal: `{` after an operator (`==`, `and`, `not`, `+`, ...)
  or map-shaped as the whole condition (`if {"k": true}["k"] { }`,
  `if {} { }`) is skipped whole. `if m == {"k": 1} { }` compares
  identity, as in core.
- Lambda: `fn(params) [-> type] { }` inside the condition is
  skipped whole (`if apply(fn(x) { ... }, 3) { }`,
  `if f == fn() -> bool { return true; } { }`); a lambda inside
  call parens is at depth > 0 anyway.
- Record: records have no literal form (ctor `Player(...)`), so
  `if {hp: 1} == r { }` is a defined error naming both
  constructions, never a silent record.
- Parenthesized first operand: a leading `(` is the core form only
  when its match is followed by `{`; `if (a) or (b) { }` and
  `while (i > 0) and true { }` are bare conditions (this shape was
  in fresh answers f03/f05).
- `type(x)` is a builtin call, not the `type` declaration:
  `if type(v) == "map" { }` works (fresh f11/f12; caught by the
  rescore, fixed, regression case added).

Defined errors (file:line:col + repair hint where mechanical):
empty condition (`if { }` with a non-map brace), `;`/`}`/`else`/EOF
before the body (no single-statement body), assignment or compound
assignment in the condition (`use '=='`), statement keyword inside
the condition, unterminated `(`/map/lambda. Non-bool conditions
keep the core behaviour: static mismatch when provable
(`if 1 { }`), runtime `condition must be bool` exit 2 otherwise
(`if {} { }`, identical in both spellings).

## Spec (byte-defended)

- `LLM_SPEC_CORE.md`: 5,487 -> 5,487 bytes. Added the clear example
  `` `if c {} else if c {} while c {}` (()opt.) `` to the sugar
  list, paid for with lossless trims (`Sugar (=core)`, annotation
  and capability wording, compact `for` examples).
- `LLM_SPEC.md`: 13,214 -> 13,212 bytes. Line 33 now shows both
  spellings (`if b{}else if(b){}else{} while b{break;continue;}
  // () optional`), paid for by `Sugar=core(...)` wording.
- `grammar/nod3_general.gbnf`: if/while accept both forms, with the
  map/lambda brace rule noted. `GENERAL_LANGUAGE.md`: both forms
  declared. `tests/check_consistency.py` now guards all seven
  surfaces (frontend, PE64/GP36 entries, core+full spec, grammar,
  doc) so the declaration cannot drift again.

## Tests

- `bench/ifwhile/test_ifwhile.py`: 21 checks — ambiguity matrix
  (map/lambda/record/list/brace-string/type-cond/else-if/for
  nesting), defined-error table, runtime bool parity, generated C
  byte-identical bare vs parenthesized. PE64 byte-identity check
  runs only on Windows (unified entry needs `<windows.h>`); on
  Linux it prints SKIPPED, never PASS.
- `tests/general_regression.py`: 95 checks PASS (5 new: bare
  if/while success, 4 defined errors).
- `tests/parity/run_parity.py`: General 70/70 PASS including new
  `bare_if_while` (identical); native 70 SKIPPED (Linux).
- `tests/check_consistency.py`: PASS, incl. 7 new surface checks.
- Fuzz: `fuzz_parser.py` 600 cases (seed programs now include
  `examples/general/bare_if_while.n3`) 0 crash/timeout;
  `fuzz_extended.py` parser surface 1,500 cases 0 failures.
- Formatter/lint smoke: bare form formats; the pre-existing fmt
  quirks (`i + = 1`, `} var`) are identical in the parenthesized
  form and were not touched.

## Rescore of the existing fresh answers (NON-fresh, declared)

Same verbatim answers, same sealed cases, new compiler:
`score.py --no-verify answers/fresh-2026-12-12` (seal broken only
by the `LLM_SPEC_CORE.md` entry — tasks and prompts unchanged;
the spec had already drifted 5,479 -> 5,487 before this change).
This is **not** a fresh measurement and must not be quoted as one:
the answers were written against the old spec, and the language
changed under them. It measures only that the cure removes the
masking error. Result in
`rescore-fresh-2026-12-12-nonfresh.json`:

| Arm | before | rescore (non-fresh) |
|---|---|---|
| NOD3 check / pass first shot | 1/12 | **11/12** |
| Python check / pass first shot | 12/12 | 12/12 |

The one residual failure is a different ergonomic trap, out of
scope here and left for a decision: f09 declares `var keys = [];`
and builtin names cannot be declared (`reserved identifier near
'keys'`) — the core spec never says builtin names are reserved as
variables. Options: declare it in the spec, allow shadowing
builtins, or a repair hint naming the builtin. A real fresh run
needs `make_prompts.py` + re-seal first (new protocol version),
then fresh leaves; token accounting is unchanged by this cure
(context/output bytes identical, spec paid once ~6,660 tok est.).
