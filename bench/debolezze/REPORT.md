# Debolezze Leva 1 — closure call cost (arity-specialised dispatch)

Date: 2026-12-13. Residual 1 of `bench/audit2_perf/REPORT.md`:
every fn-value call allocated an argument list
(`__fn_dispatch(callee, list(args...))`), then dispatch did
enter/roots + typed checks + `__fn_id`/`__fn_env` + if-chain with
`get(__args, j)` per argument. Measured there at ~1.28 µs/call.

## Change (one file, shared by both backends)

`src/nod3_closure_desugar.h` only. The desugar pass is the single
token lowering consumed by General C11 and PE64 IR79, so both
backends get the optimisation with no divergence:

- Indirect call with N<=8 arguments (arity known at the call site)
  lowers to `__fn_dispatchN(callee, arg0, ..., argN-1)`: arguments
  passed directly, **no argument list allocated per call**.
- N>8 keeps the legacy `__fn_dispatch(callee, list(args...))`.
  The cap keeps a generated dispatch at most 9 parameters — the
  same maximum a synthetic lambda of that arity already has
  (`__env` + params) — so no backend parameter budget grows.
- One dispatch function per arity actually called, branching only
  over callables of that arity. A callable of another arity fails
  the `__fn_id` check before the branch chain, same message.
  Dispatches for arities never called are not generated (before:
  one dispatch over every callable whenever any lambda existed).
- Evaluation order unchanged: callee, arguments left to right,
  then kind/arity check inside the dispatch (argument side effects
  still run before an arity/kind error). Callable id assignment
  order unchanged. `__fn_id(f, N)` uses the literal arity instead
  of `len(__args)`; error text identical.
- Indirect calls with >24 arguments fail in the desugar with the
  same message/position the frontend gave the old `list(...)`
  form ("too many arguments"), which also bounds the
  per-argument token buffers this pass allocates.

Not done, declared: the dispatch is still a real function call
(enter/roots/typed check + `__fn_id`/`__fn_env` + branch), and
the lambda itself still enters/registers roots. Inlining the
dispatch switch at the call site would need backend-specific
codegen (General C and IR79 separately) for the remaining cost;
the argument list was the dominant term (below). The only
observable difference is the synthetic frame name in stack
traces: `__fn_dispatchN` instead of `__fn_dispatch` (error text
is outside the parity contract). Recursion depth accounting is
unchanged: dispatch still counts as one frame.

## A/B (same session, interleaved, median of 9, startup included)

`run_ab.py --old <pre-change copy>`: both compilers and workloads
built gcc -O2, stdout byte-identical verified every rep,
old/new interleaved round-robin with rotating order.
`tree_plain` is the no-closure control (same tree, plain walk).

Session load average ~1.3-1.5 (shared VM, other agents running);
absolute times are session-bound, ratios are interleaved.

| workload | old ms | new ms | ratio |
|---|---:|---:|---:|
| sort (50k rows, 2-key comparator) | 343.1 | 172.2 | 0.502 |
| map (map_list 100k x4) | 114.6 | 65.4 | 0.571 |
| filter (filter_list 100k x4) | 113.7 | 68.7 | 0.604 |
| group (group_by 60k x3) | 177.4 | 143.5 | 0.809 |
| tree (depth 17, 262,143 visits) | 307.6 | 197.1 | 0.641 |
| tree_plain (control, no closure) | 149.8 | 150.1 | 1.002 |
| task (1,000 tasks x 50 steps) | 94.0 | 82.7 | 0.880 |

Raw reps in `results_ab.json`. The control moving 0.2% bounds
the noise band for this session.

Attribution: `tree` minus `tree_plain` isolates the 262,143
closure calls (plus the capture-cell increment in the body):
old 157.8 ms (0.60 µs/call), new 47.0 ms (0.18 µs/call) in this
session — the argument list was ~70% of the closure-call
overhead here; the remaining ~0.18 µs is dispatch+lambda
enter/roots/typed checks and the capture-cell increment.
(The audit session measured 1.28 µs/call total overhead under
heavier load; do not mix absolute numbers across sessions.)
Sort halves end-to-end: comparator calls dominate it.

## Correctness

- `test_closure_dispatch.py`: 30 differential cases, old vs new
  compiler, exit code + stdout + stderr compared (normalising
  only the work path and the dispatch frame name above): arity
  0..12 exact calls (specialised and legacy), arity too-many /
  too-few with argument side effects, legacy arity mismatch,
  not-a-function (0 and 2 args), typed-param mismatch, error
  inside lambda, let snapshot / var shared / param captures,
  let-of-list sharing, loop fresh cells, nested lambdas,
  shadowing (param over capture, local over builtin), currying
  chains, postfix calls, self/mutual recursion, top-level
  references and identity, evaluation order, GC stress (2,000
  live closures with cells, allocation churn between creation
  and calls), never-called closure, >24-argument error, std
  callback APIs. 30/30 match.
- PE64 IR79 under the Unicorn emulator
  (`tests/parity/pe64_emu_parity.py`): closure_capture_let,
  closure_counter_var, closure_nested_loop, closure_arity_error,
  closure_not_function, native_closure_dispatch (64 lambdas),
  native_many_params (8-argument indirect call = dispatch8),
  shadow_builtin: 8/8 PASS vs General. Plus 12 of the
  differential cases above (incl. arity 9/12 legacy, GC stress)
  emitted as IR79 and run under the emulator vs the General
  oracle: 12/12 PASS (the GC-stress case itself is too slow under
Unicorn to run there — declared, not skipped silently; the
parity `gc_cycle` and `growth_containers` cases pass under the
emulator instead, 2/2). Emulator evidence only, not real
  Windows.
- Gate: nod3c builds GCC and Clang `-Wall -Wextra -Werror`;
  generated C also Clang `-Werror` clean;
  `tests/general_regression.py` 100 checks PASS;
  `tests/parity/run_parity.py` General 74/74 PASS, native IR79
  74 SKIPPED on Linux (SKIPPED is not PASS; emulator evidence
  above is the native arm here);
  `tests/check_consistency.py` PASS;
  `tests/fuzz_parser.py` PASS (600 cases, 0 crash/timeout).

## Reproduce

```sh
# old = a copy of the repo before this change
python3 bench/debolezze/run_ab.py --old /path/to/old-repo --reps 9
python3 bench/debolezze/test_closure_dispatch.py --old /path/to/old-repo
PYTHONNOUSERSITE=0 python3 tests/parity/pe64_emu_parity.py \
  closure_capture_let closure_counter_var closure_nested_loop \
  closure_arity_error closure_not_function native_closure_dispatch \
  native_many_params shadow_builtin
```

# Debolezze Leva 2 — internal primitives __json_write / __upper / __parse_int_or

Residual 2 of `bench/audit2_perf/REPORT.md`: interpreted std where
neighbours already have native code (`__json_parse`, `__hash`,
`lower`, `try_parse_int`). Three internal primitives behind the
existing std wrappers; **zero new public builtins** — the 92-name
surface is unchanged (`tests/check_consistency.py` PASS, identical
sets), the documented surface stays `to_json` / `upper` /
`parse_int_or`.

## Change

- Lowering, same surfaces as `__json_parse`/`__hash`:
  `nod3_closure_desugar.h` callable names,
  `nod3_general_frontend.h` known types + call lowering,
  `nod3_ir37_control_core.h` builtin ids (value = argc),
  `nod3_ir37_general_emit.h`, `tools/nod3proof.py` known names.
  `std/json.n3` `to_json` -> `__json_write`, `std/text.n3`
  `upper` -> `__upper`, `std/idiom.n3` `parse_int_or` ->
  `__parse_int_or` (so idiom's own `parse_num_or` benefits too).
- General runtime (`include/nod3_general_runtime.h`) and the
  freestanding mirror (`include/nod3_freestanding_runtime.h`):
  `n3g_json_write` is a two-pass measure/fill writer allocating
  one exact output string plus the result map (integral
  |v| < 1e15 takes a decimal-digits fast path, exactly the
  `%.15g` output there; everything else keeps `%.15g` /
  the exact freestanding formatter); `n3g_upper` one pass;
  `n3g_parse_int_or` one scan. No GC inside (statement-boundary
  collection), inputs held in C locals.
- PE64 IR79 mirror: `src/nod3_ir89_native_json_write.h` (new,
  iterative two-pass traversal with an explicit 65-entry
  container stack in a reserved frame, numbers via the exact
  decimal15 formatter blob, result via the tracked allocator),
  `__upper` as the mirror of `lower` in
  `nod3_ir61_native_strings.h`, `__parse_int_or` in
  `nod3_ir66_try_parse_int.h`, validate/dispatch in
  `nod3_ir43_tagged_emit.h`, and one new JSON error literal
  `unsupported_value` (index 62) in `nod3_ir65_try_file_io.h`.
- Semantics are the former std definitions, exactly: compact
  JSON, insertion-order keys, depth > 64 (root 0, cycles
  included) is `too_deep` checked before the value kind and
  after the containing map key was escaped; strings escape
  quote/backslash/tab/LF/CR and pass printable ASCII, bytes
  128..191 and 194..244 raw (no UTF-8 sequence validation, lone
  continuations pass), other bytes are `unsupported_byte`;
  fn/record values are `unsupported_value`; numbers are
  `str()` formatting (`-0` -> `"-0"` where the backend carries
  it, `1e20` -> `1e+20`); `upper` is ASCII a-z only, other
  bytes raw, length preserved; `parse_int_or` is exactly
  `try_parse_int(s)` else `try_parse_int(trim(s))` else the
  fallback unchanged (magnitude bound 9007199254740991,
  leading zeros unlimited, internal whitespace invalid).

## A/B (same session, interleaved, median of 9, startup included)

Audit2 workload shapes (construction / CSV parse included) plus
pure-attribution variants that repeat only the operation.
Byte-identical stdout verified on every rep
(`results_ab_leva2.json`, load ~1.9):

| workload | old ms | new ms | ratio |
|---|---:|---:|---:|
| json_write (20k records, audit2) | 118.5 | 35.9 | 0.303 |
| upper (1.1 MB, audit2) | 61.3 | 5.6 | 0.091 |
| csv_roundtrip (30k rows, audit2) | 119.2 | 100.2 | 0.840 |
| leva2_json_pure (2k records x30 writes) | 199.6 | 25.4 | 0.127 |
| leva2_upper_pure (1.1 MB x10) | 576.2 | 18.5 | 0.032 |
| leva2_parse_int (300k calls) | 224.9 | 106.0 | 0.471 |

Attribution: the writer itself drops ~7.9x on the pure shape
(~0.85 ms per 100 KB write; the audit2 shape keeps record
construction, hence 0.303 overall). `upper` drops ~31x pure
(26 `replace` passes -> one pass; the audit2 shape is then
mostly `repeat_str` construction and startup). `parse_int_or`
saves ~0.4 us/call on the mixed pure loop (the remainder is
`str()` argument construction and the wrapper call) and
~19 ms of the CSV roundtrip (~0.6 us per row); the rest of
that workload is still interpreted `parse_csv`/`to_csv`.

## Correctness

- `test_leva2_prims.py`: 17 differential cases, old compiler+std
  vs new, exit code + stdout + stderr compared: JSON scalars
  (incl. 1e20, subnormal, 1e15 boundary digits), escapes and
  unicode, structures/order/round-trip, depth 62..100 for
  scalar/empty/map, cycles and shared DAG, fn/record values,
  every unsupported/supported raw byte class as value and as
  key (via a binary file round-trip), error precedence
  (traversal order, key-before-depth, depth-before-kind),
  210 KB string, upper at 32 KiB chunk boundaries and on raw
  bytes, parse_int_or forms (signs, all whitespace kinds,
  overflow boundary +-9007199254740991/2, huge digit strings,
  unicode digits, fallbacks, idiom internal users), wrapper
  type errors, shadowing, GC stress. 17/17 match.
- PE64 IR79 under the Unicorn emulator: `std_json` and
  `std_csv` parity PASS, plus 12 of the differential cases
  emitted as IR79 vs the General oracle (`test_leva2_pe64.py`):
  12/12 PASS. Emulator evidence only, not real Windows.
- Freestanding: a program using `upper`/`parse_int_or`/
  `__json_write` builds and runs under
  `tools/nod3_embedded.py build-freestanding` (`std/json.n3`
  itself stays outside the embedded subset via its bytes/file
  imports, as before).
- Gate: nod3c GCC and Clang `-Wall -Wextra -Werror`, generated
  C Clang `-Werror` clean; `tests/general_regression.py` 100
  checks PASS; `tests/parity/run_parity.py` General 74/74 PASS,
  native IR79 74 SKIPPED on Linux (SKIPPED is not PASS;
  emulator evidence above is the native arm here);
  `tests/check_consistency.py` PASS (92 builtins, identical
  sets); `tests/fuzz_parser.py` PASS (600 cases);
  `bench/audit2_perf/test_audit2.py` PASS.

## Confine (declared divergences)

- Memory/agent accounting drops, the same declared shift as
  `__json_parse`/`__hash`: one exact output string + result map
  instead of a parts list / split pieces / per-attempt result
  maps, and one native call instead of per-statement ticks.
  `memory_used()` and agent ops therefore read lower; results
  do not change.
- Resource-error crossing points move (never results below the
  caps): the native writer can succeed where the interpreted
  one hit its parts-list/memory caps. General expansion is
  capped during the measure pass at the 64 MiB allocation
  budget (defined `memory budget exceeded`); PE64 output is
  capped at the 4 MiB native text capacity, exactly the bound
  the former `join()` enforced, and a measuring pass visiting
  over 8,000,000 values (a shared-structure DAG whose
  expansion cannot fit that capacity) fails closed with the
  runtime error where the former writer hit its 1,000,000-entry
  parts cap. PE64 `upper` over 4 MiB fails like `lower`.
- Undocumented std helpers are removed with the interpreted
  bodies: `json_fail`/`json_err`/`json_escape`/`json_write`
  (std/json.n3) and `upper_chunk` (std/text.n3). They were not
  in the documented std surface; code calling them directly
  breaks.
- Per-backend byte quirks of the old compositions are
  replicated, not unified: on General, `upper` transforms only
  the prefix before the first NUL inside each 32 KiB chunk
  (the old `replace`/`strstr` behaviour; a NUL-bearing string
  is not constructible through the current text constructors,
  so this is defensive fidelity, untested by construction),
  and `parse_int_or` sees the C-string prefix; on PE64 both
  are length-prefixed and process every byte, as the old std
  did there. Likewise `-0`: PE64 `parse_int_or("-0", ...)`
  preserves the sign bit (old `try_parse_int` behaviour),
  General's int scalar is `+0` — pre-existing cross-backend
  divergence, unchanged on each backend.
- The `unsupported_value` literal raises the PE64 JSON literal
  budget 62 -> 63 also for hash-only programs (+1 literal slot
  of the 2048 pool).
- Direct `__json_write`/`__upper`/`__parse_int_or` calls are
  internal, like `__json_parse`/`__hash`: wrong arity is a
  compile error, a non-string `__parse_int_or`/`__upper`
  argument is the runtime `expected a string` error, and the
  fallback is returned as-is (the std wrapper's typed
  parameters are what enforce `int`).

## Reproduce

```sh
# old = a copy of the repo before this change
python3 bench/debolezze/run_ab_leva2.py --old /path/to/old-repo --reps 9
python3 bench/debolezze/test_leva2_prims.py --old /path/to/old-repo
PYTHONNOUSERSITE=0 python3 bench/debolezze/test_leva2_pe64.py
PYTHONNOUSERSITE=0 python3 tests/parity/pe64_emu_parity.py std_json std_csv
```

# Debolezze Leva 3 — compile time: cached runtime PCH, -O2 kept

Residual 3 of `bench/audit2_perf/REPORT.md`: every generated TU
re-optimises the ~200 KB all-`static` runtime header. Two
candidate fixes were measured interleaved in one session
(load ~1.2-1.6, medians of 5, stdout byte-identical every rep;
`results_ab_leva3.json`): default `-O1`, and a cached
precompiled header (PCH) at `-O2`.

## Why not default -O1 (measured, rejected as default)

Compile time, generated C produced once by nod3c:

| workload | gen B | gcc -O1 | gcc -O2 | clang -O1 | clang -O2 |
|---|---:|---:|---:|---:|---:|
| hello | 1,074 | 419 | 601 | 420 | 443 |
| hello_std (idiom+json+csv) | 267,023 | 459 | 623 | 653 | 703 |
| rows (idiom) | 225,123 | 1,850 | 2,889 | 1,371 | 1,850 |
| gestionale (idiom+json+csv+cli+text) | 375,948 | 2,581 | 3,152 | 2,304 | 2,632 |

(ms; exe sizes in the JSON: -O1 smaller for hello/rows,
larger for gestionale under GCC, 170,624 vs 111,896 B.)

Runtime of the same binaries:

| workload | gcc -O1 | gcc -O2 | clang -O1 | clang -O2 |
|---|---:|---:|---:|---:|
| loop (20M tight int loop) | 262 | 134 | 530 | 429 |
| fib(30) | 8 | 6 | 10 | 10 |
| sort (50k, comparator closure) | 220 | 170 | 172 | 190 |
| json_write (20k records) | 37 | 36 | 33 | 32 |
| tree (262k visits) | 198 | 205 | 181 | 189 |
| upper (1.1 MB) | 5 | 5 | 6 | 5 |

-O1 compiles 18-36% faster (GCC) but the tight numeric loop
runs ~2x slower under GCC and sort ~29% slower in this
session; the rest is noise-level. A silent 2x on numeric
loops is not a safe default for this language, so -O1 is
opt-in only: `nod3.py build/run --opt1` (mutually exclusive
with `--debug`, usage error rc 2; cache mode `opt1`; MSVC
maps it literally to `/O1`, unproven on Windows).

Also probed and rejected (same session, medians of 5):
`#pragma GCC optimize ("O1")` around the runtime include with
user code at -O2 — compile rows 1,828 ms but loop runtime
1,691 ms (the inline helpers stop inlining into user code);
`-Os` — loop 142 ms but sort 269 vs 171 ms; `-O1
-finline-small-functions` — loop still 257 ms. Splitting the
header into declarations + a precompiled runtime object was
not attempted: the header is all-`static` with hot
`static inline` helpers and globals the generated code uses,
so a safe split is a large invasive change, not this lever.

## Change: PCH cache in the runner (tools/nod3.py, INSTALL.md)

Normal builds stay `-O2` and now compile with a cached
precompiled runtime header for GCC and Clang
(`_runtime_pch`, generalising the blocco-C fast-path Clang
PCH; the REPL/debugger fast path keeps Clang -O0 PCH, GCC -O0
PCH stays unused — measured slower there). Attribution: the
PCH removes header parsing only; the executable is unchanged
(same size and output in every arm), so runtime perf is
exactly the -O2 numbers above.

End-to-end runner A/B (`build --no-cache`, PCH warm vs
`NOD3_NO_PCH=1` = pre-leva3 behaviour, interleaved):

| workload | gcc PCH | gcc plain | clang PCH | clang plain |
|---|---:|---:|---:|---:|
| hello | 525 | 756 | 470 | 559 |
| hello_std | 647 | 853 | 872 | 911 |
| rows | 2,936 | 3,294 | 1,982 | 2,158 |
| gestionale | 3,547 | 3,386 | 2,803 | 2,882 |

(ms, medians of 5.) Small/medium programs save ~90-230 ms
per compile; on the largest generated TUs the saving is
5-10% and within session noise (gestionale GCC arm). The
one-time PCH build costs ~350-390 ms (GCC, 8.5 MB `.gch`) /
~185 ms (Clang, 1.76 MB) per key, so it pays back from the
second changed/new program; unchanged programs already skip
the C compiler via the program cache. Disk cost is per key:
pack-define variants and --opt1 each add one PCH file.

Safety, by construction:
- Key = SHA-256 over every `include/*.h` byte, the
  `NOD3_PACK_*` defines in the generated C, the optimisation
  level, compiler family + resolved binary path/mtime/size,
  flags and platform. Any header/pack/compiler/flag change
  is a different PCH; a stale one cannot be served.
- Built to a per-process temp name, `os.replace()`d into
  place: concurrent builds never see a partial PCH (tested
  with 4 parallel runner builds sharing one cache).
- Any failure falls back to the identical plain compile:
  PCH build error (`.failed` marker keyed the same way stops
  retry storms), unwritable cache, or a corrupt PCH at
  compile time (first attempt captured, plain retry; tested
  by corrupting both `.gch` and `.pch`). `NOD3_NO_PCH=1`
  disables. `--debug` gets no PCH.
- Cache location unchanged: checkout `build_general/.cache/`,
  installed prefix there while writable, else the per-user
  cache (`$NOD3_CACHE_HOME`/XDG/`%LOCALAPPDATA%`); if even
  that is unwritable the build now falls back to a temp dir
  instead of failing (tested with an unwritable cache path).
  The prefix stays relocatable: no absolute paths are baked
  into the PCH key or the install tree (PCH lives in the
  cache, never in the prefix layout).
- No semantic change: same generated C, same flags, same
  executable; pack programs (sqlite) build and run through
  the PCH path under both compilers.

## Correctness / gate

- `test_leva3_pch.py`: 24 checks PASS — PCH built/reused,
  key changes with pack defines and opt level, corrupt-PCH
  fallback, sqlite pack end-to-end, `NOD3_NO_PCH`, unwritable
  cache fallback, 4 concurrent builds, `--opt1` output,
  `--debug --opt1` rejected (build and run), GCC and Clang.
- nod3c builds GCC and Clang `-Wall -Wextra -Werror`;
  `tests/general_regression.py` 100 checks PASS under both
  `CC=gcc` and `CC=clang`; `tests/parity/run_parity.py`
  General 74/74 PASS, native IR79 74 SKIPPED on Linux
  (SKIPPED is not PASS; this lever touches only the General
  runner, no frontend/IR79 change); `tests/check_consistency.py`
  PASS; `tests/fuzz_parser.py` PASS (600 cases);
  `tests/install_layout.py` PASS (CMake + Make install,
  relocatable prefix, launcher builds through the new path).

## Confine (declared)

- Windows/MSVC: no PCH (`cl` stays `/O2`, `--opt1` -> `/O1`
  literal mapping); GCC/Clang on Windows also get no PCH.
  None of this was executed on Windows.
- macOS: Clang `-include-pch` path is the same code as
  Linux but was not executed on macOS; the plain-compile
  fallback bounds the risk to compile time.
- Manual `cc -O2 -I<prefix>/include` (INSTALL.md/BUILDING.md)
  does not use the PCH; only `tools/nod3.py` builds do.
- Compile time for large std-importing programs is now
  dominated by optimising the generated std/user code itself
  (rows/gestionale), which neither PCH nor -O1 removes;
  tree-shaking the import graph remains the open lever.

## Reproduce

```sh
python3 bench/debolezze/run_ab_leva3.py --reps 5 --pch --runner
python3 bench/debolezze/test_leva3_pch.py
```

# Debolezze Leva 4 — compiler peak memory: interned token text

Residual 4 of `bench/audit2_perf/REPORT.md` / `bench/audit2_sec`:
~173 MB peak RSS compiling 8,000 statements, token ~1 KB.
Reproduced exactly before the change: `fn main(){print(1); x8000}`
173.3 MiB. Profiling (strace + struct sizes) found two terms:

1. `GPToken` was `char s[1024]` + 6 ints = **1,048 B/token**,
   copied by every frontend pass (module merge, namespace rewrite
   snapshot, sugar, closure desugar, capability insertions).
   32,005 tokens = 33.5 MB per array copy.
2. A ~13 MB floor even for hello: `gp_d_collect` allocated its
   max-size tables (1,040 `GpDFn` ~4.96 MB + 272 `GpDType`
   ~0.44 MB) with malloc+memset, twice per compile (capability
   reachability + map-key check), retained in the temps registry
   until exit: ~10.8 MB of touched pages for a 1-function program.

## Change

- Token text is **interned**: `GPToken` is now
  `{ const char* s; int kind,line,col,file_id,synthetic,local_call; }`
  = **32 B/token**. Identical strings share one copy in a
  parser-owned arena (open-addressing hash set, 64 KiB blocks),
  for the whole compilation across modules and passes. The arena
  is deliberately not in the temps registry
  (`gp_temps_release_to` frees per-statement temps and must never
  free live token text); `gp_intern_free` runs at all six entry
  cleanups (General, GP30, GP31, IR36/unified, GP36, typed-IR).
- Token text is immutable now. The three passes that rewrote it
  in place replace the pointer with the interned new text
  instead: anchored capability roots (`"./data"` -> `"data"` in
  the declaration and in literal path arguments — an identical
  plain string elsewhere is untouched, which is exactly the
  aliasing hazard interning creates), `__capdead_` rename/restore
  around the capability pass, and namespace mangling. Synthetic
  tokens (sugar, closure desugar, capability insertions, script
  wrap, EOF) go through `gp_token_set`, keeping the old
  1,024-byte limit (`GP_TOKEN_TEXT_MAX`) and its error message.
- The lexer builds into a stack buffer and interns on success;
  on a lexical error it interns the partial text first, so
  `near '...'` in diagnostics names exactly what the old inline
  buffer held (identifier/string/number/escape/unterminated/
  unexpected-character cases all differentially verified).
- `gp_d_collect` tables and the closure-desugar state are
  `calloc` instead of malloc+memset (zero semantics identical;
  pages stay untouched until an entry is collected), the collect
  tables are released after each of the two callers, and the
  capability pass / `gp_mark_local_calls` release their
  superseded token array and scratch tables instead of retaining
  them in temps until exit.

## A/B (same session, interleaved, median of 9, load ~1.3)

Compiler peak RSS + wall time via `bench/audit2_perf/rss_launch.c`
(a fork from Python would inherit its RSS into `ru_maxrss`);
generated C byte-identical verified on every rep
(`results_ab_leva4.json`):

| workload | old ms | new ms | old MiB | new MiB | RSS ratio |
|---|---:|---:|---:|---:|---:|
| hello | 10.4 | 2.5 | 13.3 | 3.3 | 0.248 |
| gestionale (9 modules) | 100.4 | 34.0 | 64.2 | 6.0 | 0.094 |
| large801 (801 fn) | 267.1 | 123.0 | 123.0 | 11.2 | 0.091 |
| stdgraph (23 std imports, 327 fn, 25 modules) | 258.2 | 81.5 | 146.5 | 10.6 | 0.072 |
| stmt8000 | 252.7 | 35.4 | 173.3 | 9.4 | 0.054 |

Attribution: stmt8000 drops 164 MiB — token arrays shrink 33x
(33.5 MB -> 1.0 MB per copy) and the collect-table floor
(~10.8 MB) is gone; the residual 9.4 MiB is the generated-C
buffer (~1.1 MB output, doubling capacity), a few 1 MB token
arrays, touched `GPParser` pages and the ~1.7 MiB
binary/libc floor. Compile time falls with it (0.14-0.46x):
passes were memcpy-ing 1 KB per token and memset-ing 5 MB
tables twice. Hello's floor drops 13.3 -> 3.3 MiB.

## Correctness

- `test_leva4_intern.py --pe`: 49/49 match old vs new (44 at leva4
  landing + 5 truncated-declaration cases added in final
  integration: fuzz_extended case 1797 segfaulted on `fn f(` —
  the desugar read one token past the end, whose slot read as ""
  pre-interning and `s=NULL` after; fixed with an EOF sentinel in
  the spare slot + graph-alias bound, messages identical to old) — exit
  code, stdout, stderr and generated C bytes (source path
  normalised) for closures/dispatch, sugar/f-strings, script
  mode, identical-string aliasing, anchored roots (declaration +
  path argument stripped, identical plain string not stripped),
  `__capdead_` restore, capability insertions, namespace/plain/
  std imports, records, 17 lexical/syntax/limit errors with
  positions and near-text, deep parens/blocks/lambdas against
  the nesting guards, 8,000 statements, 800 functions; plus
  PE64 IR79 emitted bytes byte-identical for 7 cases (unified
  entry built from the old sources vs the new).
- PE64 under the Unicorn emulator: closure_capture_let,
  closure_counter_var, shadow_builtin, std_json 4/4 PASS
  (emulator evidence only, not real Windows).
- ASan/UBSan compiler (`-fno-sanitize-recover=all`, leak check
  on): General on stmt8000/large801/stdgraph/gestionale/hello,
  anchored+capdead program and a lexical-error program, and the
  unified entry emitting IR79 for stdgraph/large801 — clean,
  no leaks (the intern arena is freed on success and error
  paths alike).
- Gate: nod3c GCC and Clang `-Wall -Wextra -Werror`;
  `tests/general_regression.py` 100 checks PASS;
  `tests/parity/run_parity.py` General 74/74 PASS, native IR79
  74 SKIPPED on Linux (SKIPPED is not PASS; PE byte-identity +
  emulator above are the native arm here);
  `tests/check_consistency.py` PASS; `tests/fuzz_parser.py`
  PASS (600 cases); `tests/large_program.py` PASS (801 fn).

## Confine (declared)

- No semantic change intended anywhere: same token stream, same
  limits (1,024-byte token text, 63-byte identifiers), same
  diagnostics. The one previously-undefined diagnostic is now
  deterministic: a synthetic/number token over the limit reports
  `near ''` where the old code read an uninitialised or stale
  inline buffer (in practice the calloc'd slot read as `''`,
  which is what the differential test observes on both sides).
- Interned text is retained for the whole compilation by design
  (distinct strings only; repeated keywords/names are free).
  Under OOM the new failure is the defined compile error
  `out of memory interning token text`.
- The `calloc`-instead-of-memset saving is measured on
  Linux/glibc (lazy zero pages); the token shrink is structural
  on every platform. Windows/MSVC was not executed: the change
  is plain C11 (malloc/calloc/free/memcpy), no platform API.
- `GPParser` still carries ~5.2 MB of fixed max-size tables as
  virtual calloc space (touched pages only); shrinking those
  caps is a separate lever, not needed for this peak.

## Reproduce

```sh
# old binary + sources: ~/workspace/nod3/backup-debolezze-leva4/
python3 bench/debolezze/run_ab_leva4.py \
  --old-binary ~/workspace/nod3/backup-debolezze-leva4/nod3c-old --reps 9
python3 bench/debolezze/test_leva4_intern.py \
  --old-binary ~/workspace/nod3/backup-debolezze-leva4/nod3c-old \
  --old-src ~/workspace/nod3/backup-debolezze-leva4/src --pe
```

# Debolezze Leva 5 — FFI fidata: known libc/libm signatures checked + adapted

Residual 5 / audit2_sec residual 1: `native fn` is trusted FFI; a
wrong declared signature segfaulted instead of a defined error
(`strlen -> str`), declared as structural because "the frontend
cannot know the true signature". For libc/libm it can. Hostile
audit first (each case isolated; pre-change behaviour measured):

| hostile declaration | before | after |
|---|---|---|
| `strlen(str) -> str` from "c" | **SIGSEGV** (integer dereferenced as pointer) | compile error, both signatures named |
| `hypot(num) -> num` (1 of 2 params) | ran, garbage 2nd argument (`3`) | compile error |
| `hypot(str,str) -> num` | ran, garbage result (5.4e-312) | compile error |
| `sin(num) -> int` | ran, `0` (xmm result read as integer) | compile error |
| `sinf(num) -> num` | ran, `1` (float through double prototype) | adapted: `0.841470956802368` |
| `strcmp(str,str) -> int`, a<b | **`4294967295`** (C int read as long long, upper bits unspecified) | `-1` (true signature, sign-extended) |
| `stdin() -> int` (data object) | **SIGSEGV** (call through variable address) | compile error "data object, not a function" |
| `printf(str,num) -> int` (variadic) | ran by luck (variadic ABI not set up) | compile error: declare fixed params only |
| `system(str) -> int` (correct) | ran | ran (by design; not a denylist) |
| lib `"../evil"`, `"a/b"`, `"a\\b"`; symbol `"hypot$"` | compile error (base name / C identifier) | unchanged |
| no/legacy capability, native in import, `intent agent` + native | compile error | unchanged (agent denies native) |
| call arity / known arg type wrong; dynamic wrong type | compile / runtime defined error | unchanged |
| `exp(1000) -> num`, `getenv(missing) -> str` | defined error exit 2 | defined error exit 2 (num message now names native) |
| library only in cwd (POSIX) | not found (dlopen never searches cwd) | unchanged, tested |
| `libfoo.so` + `libfoo.so.3` both present | unversioned `.so` loaded first | versioned soname first, `.so` last |

The `strcmp` row is the attribution surprise: the declared mapping
(`int`→`long long`) is not just unverifiable, it is **wrong width**
for every C-`int`-returning function; the existing tests only
compared equal strings (0, where the upper bits happen to be 0).

## Change

- Known-signature table (`src/nod3_capabilities.h`, 302 ISO C/POSIX
  libc/libm prototypes encoded by ABI class
  double/float/int32/uint32/int64/pointer/void/long-double),
  applied only for libraries `"c"`, `"m"`, `"msvcrt"`, `"ucrtbase"`
  — the same symbol name in another library may be a different
  function and stays trusted as declared. Declared arity and
  category must match the true prototype or compilation fails
  naming both signatures; known data objects (`stdin`, `environ`,
  `errno`, …) and long-double functions are rejected; variadic
  functions may declare only their fixed parameters. The table
  was verified entry-by-entry against the system glibc headers
  (clang AST dump): 301/302 exact, 1 parser artefact
  (`getaddrinfo` `**restrict`); the check itself caught and fixed
  5 wrong entries before landing (`setvbuf`, `open`, `execl`,
  `waitpid`, `fdopen` parameter order).
- Wrapper adaptation (`src/nod3_general_frontend.h`): a known
  symbol is called through its **true** C signature with boundary
  conversions instead of the declared mapping — int32 returns
  sign-extend, float converts to/from `num`, a pointer return may
  be declared `int` (opaque handle: `fopen`/`fclose` now usable)
  or `bool` (non-null: `getenv`), an `int` argument bound for a C
  `int`/`unsigned int` parameter is range-checked
  (`native int argument out of range …`, exit 2) instead of
  truncated, variadic fixed-parameter calls use a variadic
  prototype so the ABI is set up correctly. Unknown symbols keep
  the declared mapping byte-for-byte in behaviour.
- Bounded `str` return (`include/nod3_pack_native.h`): the old
  wrapper ran `strlen()` and checked the 1 MiB bound afterwards,
  reading a non-terminated buffer until its first NUL however far
  away, then copied twice. Now at most 1 MiB + 1 bytes are
  scanned and the copy is single; null/oversize are the same
  defined errors. `num` return non-finite is now
  `native num return non-finite: <name>` (was the generic
  `non-finite numeric result`; same exit 2).
- Loader candidate order (Linux): versioned sonames before the
  unversioned `.so` (`libssl.so.3`/`libsqlite3.so.0`/`libm.so.6`
  before `libssl.so`/…), `.so` still tried last so a library
  shipping only `libfoo.so` keeps loading. The packs declare
  versioned system libraries; trying `.so` first let a dev
  symlink or `LD_LIBRARY_PATH` copy shadow them. macOS/Windows
  order unchanged (Windows already restricts to System32 + app
  dir; POSIX loader-path/environment influence is now stated in
  `docs/native.md`, as is `"c"` = process-global symbols on POSIX).

Rejected after audit, declared: a dangerous-symbol denylist
(`system`/`dlopen`/… stay allowed with a correct signature — the
capability is arbitrary native code by design, and a denylist is
bypassable through any other library, so it would be false
security); a SIGSEGV-handler/canary guard around the call (masks
real faults, breaks libraries that handle SIGSEGV themselves,
thread/Windows divergence, and only converts a crash we can
mostly prevent at compile time into a later defined error);
narrowing `"c"` from `RTLD_DEFAULT` to a libc handle (would break
`hypot` from `"c"` and other cross-library declarations that work
today; scope is now documented instead).

## Overhead

Interleaved A/B, median of 9, 300k iterations ×
(hypot + strlen + strcmp) = 900k native calls, stdout identical:
old 44.1 ms, new 44.1 ms — no measurable overhead (conversions are
register-width, the str-return path does strictly less work).
Compile time: table lookup is linear over 302 entries per native
declaration (max 64), negligible next to the frontend.

## Correctness

- `test_leva5_native.py`: 45/45 — 8 legitimate programs
  differential old vs new (exit/stdout/stderr, path normalised),
  18 hostile declarations rejected at compile time, adaptation
  cases (strcmp sign, sinf, fopen handle, getenv bool, printf
  fixed-only, cross-library c/m), runtime boundary errors
  (i32/u32 range, non-finite, dynamic type), unknown-library
  custom `.so` (declared mapping trusted, null/2 MiB/exact-1 MiB
  str returns, inf), cwd library not searched, versioned-soname
  preference, generated C Clang `-Werror` clean. `--bench` adds
  the A/B above.
- PE64 IR79 (unified entry built locally): native declaration
  rejected by name as before; a wrong known signature is rejected
  by the shared capability pass even on the PE64 path. Emulator/
  Windows not executed for this lever (General-only surface).
- ASan/UBSan: generated native program (strcmp/sinf/getenv) and
  compiler `--check` on 64 native declarations — clean.
- Gate: nod3c GCC and Clang `-Wall -Wextra -Werror`;
  `tests/general_regression.py` 100 checks PASS;
  `tests/parity/run_parity.py` General 74/74 PASS, native IR79
  74 SKIPPED on Linux (SKIPPED is not PASS; PE64 rejection above
  is the native arm here); `tests/check_consistency.py` PASS;
  `tests/fuzz_parser.py` PASS (600 cases, 0 crash/timeout);
  `tests/m14_packs_integration.py` 13/13,
  `tests/m14_blocco_c_integration.py` 31/31,
  `tests/agent_integration.py` 12/12;
  `examples/general/native_packs.n3` runs (hypot/strlen/sqlite/
  event unchanged).

## Confine (declared divergences)

- **The trusted boundary remains structural for unknown
  libraries/symbols.** A wrong declared signature against a
  custom library (or a libc symbol outside the 302-entry table)
  still segfaults or reads garbage, exactly as in C. The table
  narrows the boundary to where the true signature is knowable;
  it does not sandbox native code, and capability roots/agent
  budgets are not enforced inside a native call (agent mode
  refuses `native` outright).
- Previously-accepted wrong declarations for known symbols are
  now compile errors (that is the point); previously-garbage
  results (`strcmp` negative, `sinf`) change to correct values.
  `int` arguments outside C int/uint32 range for known
  parameters are now defined errors instead of truncation.
- Linux loader picks a versioned soname over an unversioned `.so`
  when both exist; a program that relied on shadowing a system
  library via `LD_LIBRARY_PATH` `libfoo.so` now gets the system
  version (still shadowable via a versioned name in the loader
  path — environment control is declared, not eliminated).
- Table entries are ISO C/POSIX prototypes; platform variants
  (e.g. Windows `mkdir` taking one argument) were kept out of the
  table rather than guessed. On Windows/macOS the table check
  runs identically at compile time but was not executed there;
  symbol absence remains the defined unavailable error.
- `str` parameters still pass the NOD3 string storage address:
  a callee that writes through it (`strcpy` into a literal)
  corrupts runtime storage. That is the declared trusted-FFI
  contract, unchanged.

## Reproduce

```sh
# old compiler + headers: ~/workspace/nod3/backup-debolezze-leva5/
python3 bench/debolezze/test_leva5_native.py --bench
python3 tests/m14_packs_integration.py
```
