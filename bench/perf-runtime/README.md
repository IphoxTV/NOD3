# Perf-runtime — loop / fib / closure / matmul / csv / json

General runtime profile (2026-12-14) and the two semantics-identical
levers it produced. `loop/fib/closure/matmul` are the perf4 programs
(same sizes: loop 30M, fib 32, closure 10M indirect calls, matmul
220 list-of-lists); `csv` parses a 20k-row x 6-col text (quoted field
per row) 60 times, `json` parses a 5k-object array 60 times. N from
argv everywhere, outputs asserted identical old vs new.

    python3 bench/perf-runtime/run_ab.py <old-include-dir> [rounds] [task,...] [new-include-dir]

The old include dir is a copy of `include/` with the pre-change
`nod3_general_runtime.h` / `nod3_pack_thread.h` (backup kept outside
the repo). Runs interleave old/new with rotating order and report
median + min of **CPU time** (rusage): the shared VM throttles
wall-clock in bursts, so wall medians drifted by tens of percent
between sessions while CPU medians stayed comparable.

## Profile (gprof -pg, GCC 13.3 -O2, pre-change)

- **loop / fib**: at/near C parity already (perf4); no lever taken,
  no regression expected — they are in the suite as guards.
- **closure**: all time inside the generated dispatch + lambda
  (frame enter/leave, kind/arity/env checks, boxed arg/result).
  Closing the remaining gap needs a typed native dispatch variant,
  not a micro-lever (perf4 attribution); declared, not cured.
- **matmul**: boxed list-of-lists loads (`n3g_get_i`) in the inner
  loop; pair arithmetic was already measured slower (perf4).
- **csv**: ~85% collector (`n3g_gc_collect` + worklist): 377
  collections over 60 parses, each building a pointer->header hash
  index over every allocation (calloc + n inserts) and probing it
  per live pointer, plus a queue push/pop per string element.
  ~9.8M `n3g_malloc` calls (row list + 6 field strings + step list
  per row).
- **json**: collector ~half, then `n3g_json_string`/`_scan` and
  ~4.3M `n3g_malloc` calls over 120 parses.

## Shipped levers (semantics identical)

1. **Direct-header GC mark** (`include/nod3_general_runtime.h`,
   `include/nod3_pack_thread.h`): every managed block already is
   header+16 in one malloc; the header's `reserved` field now
   carries a magic anchor, so marking validates and marks the
   header directly — no per-collection hash index to build, no
   probe per live pointer. Singleton strings are range-checked
   before any dereference; fused interior pointers are still
   skipped by the caller; anything without the magic is ignored
   exactly as an index miss was. Strings (leaves) are marked at
   visit time instead of a worklist push/pop per element. Same
   live set, same sweep, same charges; the only removed failure
   mode is the index calloc ("GC index out of memory").
2. **Inline allocator fast path**: `n3g_malloc` inlines the common
   case (valid size, no agent budget, registry room, malloc
   succeeds); errors, agent budget, registry growth, thread lock
   and the arena profile take the exact previous body as
   `n3g_malloc_slow`. Charges, error messages and `tick_slow`
   transitions are identical.

Measured separately (interleaved, CPU median): lever 2 on top of
lever 1 gave csv +1.4%, json +4.2% (15 rounds), so lever 1 is the
dominant term. Reducing allocation count further (e.g. a native
whole-document `parse_csv`) or a generational collector are the
next structural steps, not taken here because they change agent
ops accounting / pause-vs-memory tradeoffs decided elsewhere.

## Final numbers (9 rounds interleaved, CPU median/min ms, outputs identical)

| task | N | old med/min | new med/min | new/old med |
|---|---|---|---|---|
| loop | 30M | 17.8 / 17.6 | 17.8 / 17.5 | 1.000 |
| fib | 32 | 14.8 / 13.9 | 17.0 / 13.9 | 1.153 |
| closure | 10M | 410.1 / 393.5 | 411.4 / 383.7 | 1.003 |
| matmul | 220 | 130.1 / 126.4 | 145.5 / 125.6 | 1.118 |
| csv | 60 parses | 1928.5 / 1777.3 | 940.0 / 870.8 | 0.487 |
| json | 60 parses | 376.6 / 347.8 | 248.3 / 232.8 | 0.659 |

Csv -51% and json -34% median (min -51% / -33%). Loop/fib/
closure/matmul medians in that run are throttle noise -- mins are
equal or better, and a 15-round rerun measured fib 1.012, matmul
0.959, closure 0.996, loop 0.840 median with equal mins: no
regression on the guard tasks, as expected (neither lever is on
their hot path except matmul's setup allocations).

Differentials: `tests/perf-runtime/test_gc_direct_mark.py`
(singletons, fused/grown storage, cycles, closure env, records,
literal cache, memory accounting, csv/json trees; dump-diffed
against the pre-change runtime), plus `tests/general_regression.py`
and `tests/check_consistency.py` green.

## Matmul nested-load lever (follow-up)

`a[i][k]*b[k][j]` used to stay on the double path: after the
first index the element kind is unknown, so both inner loads
were boxed `n3g_get_i`, then `n3g_number` x2, a finite check
and a trunc bound check per iteration. The frontend now marks
unknown-kind exact-index loads (`a[i][k]`, `get(cell,0)`) as
fused `G`, like the known-list `L` mark: int slots and int
arithmetic re-emit them as `n3g_get_i_pair`/`n3g_get_i_int`,
and a load*load multiply sequences the left load boxed (as
before) into `n3g_mul_boxed_get_i`, whose fast path (right
list, in bounds, both elements small exact ints,
|v|<=94906265 so the product is provably inside the safe
bound) is a plain int64 multiply. Every miss replays the
original load + extraction, so map keys, fractional/past-bound
flow-through, string concatenation (`G+G` never fuses) and
error messages/precedence are unchanged. Supporting pieces:
single unsigned bounds compare in `n3g_get_i`/`n3g_list_get_i`
(the 1e6 list-length cap keeps the index in the 1e7 domain;
an explicit `i<=1e7` conjunct measured +29% and was dropped),
magic-round integrality extraction inside its |d|<=2^51 safe
bound (larger exact ints fall back), and a small-operand fast
path in `n3g_imul` instead of the __int128 check. Two
measured dead ends: runtime-only get_i fast path alone was
neutral, and pair extraction + pair multiply without the
fused helper was ~14% slower than the double path.

Interleaved A/B, CPU time, 31 rounds, outputs identical:
matmul 220 old med/min 130.7/122.9 ms, new 119.7/115.5 ms
(+8.4% median, -6.0% min); fib 32 guard 14.0/13.6 ->
14.0/13.4 ms (parity). Differentials: nested loads with
fractional/big/negative-fractional elements, string element
and concatenation, out-of-bounds left/right, negative and
>1e7 indices, map collection, known-list loads, product
overflow, side-effecting indices -- stdout/stderr/exit
identical old vs new; `general_regression.py`,
`check_consistency.py` and `runtime_split_integration.py`
green. Freestanding runtime carries the same helpers.

## Typed closure dispatch + branch hint (follow-up 2)

Indirect arity-1 calls with a proved-exact int argument feeding
int arithmetic now dispatch through `n3g_dispatch1_pair`: a
synthetic lambda/ref of shape `(__env:list, x:int)->int` gets an
unboxed int entry beside the boxed wrapper, so neither argument
nor result is boxed on the fast path; every miss replays the
boxed dispatch with identical errors, ticks and agent ops
(`tests/perf-runtime/test_typed_dispatch.py`, 20 cases).
Closure 10M CPU median 418 -> 127 ms plain (split 138 ms).

Interaction found while merging: the matmul `list_get_i` fast
return, without a branch hint, made GCC lay the closure
env-capture load out cold and doubled closure time (262 ms);
`N3G_LIKELY` on that one test restores 124 ms and keeps matmul
at 125 ms. MSVC gets the plain test (no equivalent hint).

Split-runtime tradeoff, measured same binaries plain vs split:
closure 127/138 ms, fib 14.2/14.8, matmul 126/252 ms CPU
median. The split buys compile time (PC try60 warm 31.30 s,
Studio build 50.9 -> 42.5 s) and costs tight-loop runtime
where extern runtime state defeats hoisting.

## Split opt-in for large programs (follow-up 3)

Policy flipped to runtime-first: plain single-TU is the default;
the split TU engages automatically only when the generated C is
>= 256 KiB (Ledger 514 KiB, Island 480 KiB, Studio 1.2 MiB --
compile-dominated, app-shaped) or at any size with
`NOD3_RUNTIME_SPLIT=1`. `NOD3_NO_RUNTIME_SPLIT=1` /
`NOD3_RUNTIME_SPLIT=0` force plain;
`NOD3_RUNTIME_SPLIT_MIN_BYTES=N` moves the threshold. The bench
programs generate <6 KiB, so they are plain by default again.

Re-measured locally (GCC 13.3 -O2, interleaved, CPU median/min,
15 rounds, outputs identical): fib 32 plain 13.8/13.5 ms vs
split 14.7/14.0 (split/plain 1.06x); matmul 220 plain
125.6/120.0 vs split 245.4/240.0 (1.95x); closure 10M plain
126.0/122.8 vs split 138.3/131.5 (1.10x); loop 30M plain
17.3/17.0 vs split 17.2/16.9 (0.99x). Plain C fib 32 reference
(same machine): 5.8/5.5 ms, so NOD3 plain fib is ~2.4x C; the
gap is per-call frame bookkeeping (name/file/line/call-depth
stores for error traces) plus checked arithmetic -- removing the
enter stores in a hand-edited generated C measured 14.8 -> 9.9 ms
but conditional stores measured worse (21.0 ms) and a
single-descriptor frame is a frontend+runtime refactor, declared
not taken here. Compile side of the trade, same machine: small
program warm build plain ~2.0 s vs split ~0.5 s; Ledger build
auto-split warm 15.9 s vs forced-plain 19.7 s. Gate:
`tests/runtime_split_integration.py` 24/24 (policy units, forced
split == plain on thread+sqlite+gfx+array+https, small default
build creates no runtime object).

## Single-descriptor frame + MSVC split policy (follow-up 4)

The declared refactor is taken: everything constant per function
(name, file, enter line, GC root counts) lives in one
`static const N3GFrameDesc` the frontend emits beside the
function; an activation stores only the descriptor pointer plus
its stack root arrays. Frame 40 -> 32 bytes (power-of-two
stride); native enter 4 -> 3 frame stores, boxed enter 8 -> 5.
Legacy `n3g_enter_at`/`n3g_roots_register` callers (pre-descriptor
generated C) fill a per-depth legacy descriptor slot, semantics
identical; `roots_register` on a const descriptor with mismatched
counts is a defined error, never a const write. Freestanding
runtime mirrors the same frame/descriptor API.

Local A/B (GCC 13.3 -O2, old nod3c+runtime vs new, interleaved,
CPU median/min, 15 rounds, outputs identical): fib 32
14.0/13.4 -> 13.1/12.9 ms (+6.5% median; a first run measured
+8.4%), closure 10M 126.4/122.8 -> 113.6/112.4 (+10.1%), loop
30M 17.2 -> 17.2 (parity), matmul 220 126.8/123.1 ->
128.1/124.2 (-1.1%, noise; descriptor is not on its hot path).
Compile side: generated C grows by one descriptor line per
function (fib +122 B, closure +468 B, Ledger 514242 -> 523340 B,
+9.1 KiB over 121 descriptors); Ledger `cc -O2` wall median of 3
interleaved 19.18 s old vs 19.05 s new -- compile-neutral within
noise, the win is runtime, not compile time. Gates:
`tests/perf-runtime/test_frame_descriptor.py` (trace file:line
for native/boxed/lambda/FFI frames, recursion depth, GC roots,
generated-C shape), typed-dispatch and GC differentials,
`general_regression.py`, `check_consistency.py`,
`runtime_split_integration.py`.

PC benchmark, NOD3 vs Python on the Windows machine (MSVC,
median of 5, core outputs equal): loop 19.01x (0.0130 vs
0.2471 s), fib 4.78x, CSV 50k rows 1.88x, JSON parse 3.30x,
JSON write 2.55x, matmul 180 2.86x, closure-sort 50k 0.96x
(NOD3 slightly slower -- the one sub-1.0 ratio). Split vs plain
on the same PC: matmul split 1.207 s vs plain 3.128 s (2.6x
faster, opposite of GCC's 1.95x cost), fib split 3.260 vs plain
2.812 (+16%), closure split 3.754 vs plain 3.037 (+24%).
Policy is therefore per compiler *and* shape: GCC/Clang keep
plain-by-default with the 256 KiB auto-split threshold; MSVC
keeps that gate and additionally auto-splits at any size when
the generated C carries `n3g_mul_boxed_get_i` (the fused
nested-load multiply, i.e. the list-of-lists matmul shape --
fib/closure/loop/csv/json generate none).
`NOD3_RUNTIME_SPLIT=0`/`NOD3_NO_RUNTIME_SPLIT=1` force plain
everywhere, `NOD3_RUNTIME_SPLIT_MIN_BYTES=N` moves the size
threshold, `--debug` stays plain. Boundary declared: a program
mixing the matmul shape with heavy closure/fib work is
unmeasured on MSVC.

Test fixes from the same PC run: `test_typed_dispatch.py` (and
the identical latent bug in `test_gc_direct_mark.py`) passed GCC
flags to `cl` (D8021) -- both are now compiler-aware like
`test_frame_descriptor.py`; `runtime_split_integration.py`
looked only for `runtime-*.o` and reported the cached object
missing on MSVC (23/24) where it is `runtime-*.obj` -- it now
globs both and checks the per-family small-program policy.

## Keyed sort decoration + scale (follow-up 5)

PC closure-sort vs Python `sorted(key=)`: 50k 0.90x, 200k
0.58x, 1M `memory budget exceeded`. Cause: `sort_by` decorated
every element as a `[key, payload]` pair list and copied that
list twice for the merge -- ~3 managed allocations per element
plus boxed-pair comparisons in interpreted merge loops.
Reproduced locally (GCC, process wall incl. input generation):
50k 83 ms, 200k 325 ms, 1M budget error in `sort_by`.

Fix: flat decoration + native primitive. `sort_by`/
`sort_desc_by` now compute keys once into a flat key list and
call internal `__sort_keyed(keys, xs, desc)` (no new public
builtin; General/freestanding runtimes, PE64 refuses by name --
declared in TARGETS.md, sort_num/sort_str/sort_with stay pure).
The primitive sorts flat (key, index) scratch from plain malloc
(collector-scratch class, not charged to the managed budget,
freed before return): numeric keys by LSD radix sort over the
order-preserving double-bit transform (NaN last ascending,
-0/+0 equal-stable), string keys by bottom-up merge, byte
order. Stable both directions; mixed/other keys are the
defined error `sort_by keys must be all num or all str`;
singleton key unchecked, as before. Only managed allocation:
the output list (plus the caller's flat key list).

Local after (same program, min of 3 process wall): 50k 15 ms,
200k 57 ms, 1M 270 ms and completes (input generation and key
closure included; Python sort-only on the same data measured
17/80/480 ms). Gate: `tests/perf-runtime/test_sort_keyed.py`
10/10 (stability asc/desc, str keys, key-once, mixed/bool key
errors, empty/singleton, floats, 300k numeric + 50k string
scale with sortedness asserted).

## Hardening pass (follow-up 6)

Audit of follow-ups 4-5 found and fixed: numeric `sort_by` paid the
16-bit radix count array at every size (20k sorts of 2 elements:
4.87 s vs 0.009 s string). Now n<=2048 stable merge, <16384 radix
8-bit stack count, >=16384 radix 16-bit, stack scratch for n<=128,
identity byte passes skipped: 20k n=2 sorts 0.0066 s, 1M completes
gated (`scale_1m`), boundary sizes 127..16385 gated both directions.
Split policy gate is no longer host-tautological: fake-cc matrix
(cl/gcc/clang/unknown x shape/size/debug/force/opt-out/MIN_BYTES)
plus real generated-C marker checks (matmul present, fib/closure
absent) -- `runtime_split_integration.py` 83/83. The four
perf-runtime tests share byte-identical MSVC-aware `cc_command`
(cl-first on Windows, /Fo, /INCREMENTAL:NO) and `ensure_compiler`
rebuild-if-stale helpers.

## App-shaped audit vs Python (follow-up 7)

Audit of app-shaped runtime/idiom shapes against idiomatic
Python (same data and rep counts; NOD3 kernel ms via
`monotonic()`, Python median of 5 via `perf_counter`; the shared
VM throttles in bursts, so ratios are audit-grade, not exact).
Programs: `unique.n3`, `sorted_keys.n3`, `text_build.n3`,
`record_field.n3`, `app_shapes.n3` + `app_shapes.py`.

Already at/above Python, no lever: map iteration keys+get
(44 vs 101 ms), record field (80 vs 141), map-row field
(80 vs 199), closure arity-2 (891 vs 939), index_of (644 vs
856), string equality (30 vs 32), join build (5.5 vs 5.1),
sort_with vs `cmp_to_key` (416 vs 891; vs key-tuple 355, 0.85x).

Weaknesses found, shipped (semantics identical, gate
`tests/perf-runtime/test_runtime_audit2.py` 13/13 plus an
old-vs-new differential dump, byte-identical):

- `unique` was the headline: pair-list decoration + interpreted
  merge, 100k strings 1475 ms vs Python `dict.fromkeys` 101,
  100k nums 1001 vs 61. Runtime maps are hash-indexed now (the
  old comment claiming linear map scan was stale), so str
  elements deduplicate through a seen-map O(n), num elements
  through flat indices + native `__sort_keyed` radix (a
  `str(x)`-keyed seen-map measured slower), homogeneous lists
  take a speculative fast path that restarts into the general
  mixed path on the first foreign element. `pairs_sort_by_key`
  itself is unchanged (public API).
- `sorted_keys`/`diff_keys` used sort_str's interpreted merge
  (1033 vs 259 ms): now `__sort_keyed(ks, ks, 0)`; keys are
  all-str by construction so the homogeneous-key error is
  unreachable. Supporting runtime fix: the primitive's string
  compare is full-length memcmp, not strcmp, so NUL-bearing
  keys (binary TCP receive) order by full byte order as
  sort_str/str `<` always did; identical for NUL-free keys.
- `join_str` on all-str input copied every element via `str(x)`
  before join copied it again (322 vs 141 ms): type scan, then
  direct `join`; mixed input keeps the exact old form.
- `lines` scanned every line for a trailing CR even on LF-only
  text: one C `contains(s, "\r")` guard skips the scan.
- `sum_field` read `row[key]` twice (type probe + sum): one
  `get`, missing key is nil exactly as before.
- Record field access scanned fields with strcmp: pointer
  equality first (pooled literals in the generated TU), exact
  strcmp fallback; general + freestanding runtimes.
- `upper` byte loop with a per-byte NUL break check did not
  vectorise (17.6 vs Python 6.3 ms): memchr finds each 32 KiB
  chunk's NUL horizon, then a counted loop transforms the span;
  transformed bytes identical, chunk horizon preserved.

Interleaved A/B, whole-process CPU min/median, outputs
identical (old = backup runtime+idiom, new = this change):
unique str+num+mixed x10 reps 2373/2986 -> 460/513 ms (5.2x
min); sorted_keys+diff_keys 50k x20 2004/2032 -> 740/775
(2.7x); text_build (join_str+lines LF/CRLF+upper) x20
780/844 -> 581/652 (1.34x); record_field 20k x100 68/71 ->
58/59 (-15%). Kernel-level mins in the same sessions:
unique_str 1805 -> 143 ms, unique_num 1010 -> 208,
sorted_keys 1064 -> 292, upper 15.9 -> 11.0. Decls header
regenerated with `tools/nod3_runtime_split.py --write`: byte
identical (all three runtime changes are in COLD bodies).

Declared boundaries, measured, no lever in this front
(runtime headers + idiom only; a new internal primitive needs
frontend registration in src/):

- String concat-build loop `s = s + p`: 11258 vs Python 17 ms
  (CPython in-place append via refcount). NOD3 values copy
  freely with no refcount, so in-place append would mutate
  aliases; join is at parity (5.5 vs 5.1) and is the idiom.
  A rope/refcount is a value-representation change.
- copy_list/take/drop: 609 vs Python slice 80 ms. Interpreted
  push loops; identity-key `__sort_keyed` tricks (range keys,
  empty-string keys) measured slower at 100k and charge extra
  managed memory. Needs a native list-copy/slice primitive.
- split: 220 vs 80 ms; per-piece `n3g_malloc` + registry
  dominates (memchr single-byte separator measured neutral
  once the NUL horizon is preserved). Fused carve-one-block
  pieces need GC mark redesign (interior string pointers).
  chars (218 vs 11 ms for 5x577k) and words (225 vs 93) sit
  on the same allocation/loop costs; `split(s, "")` is a
  defined error today, changing it is a language decision.
- count_by/group_by/merge_maps: 282/173, 454/198, 182/70 ms.
  Interpreted loop + get/set double lookup; sort-based
  count_by and single-lookup group_by prototypes measured
  neutral or worse. Needs a fused map-accumulate primitive.
- parse_num_or: 647 vs float() 183 ms; per-digit interpreted
  scan. A strtod primitive changes last-ulp results vs the
  current accumulation, so it is a semantics decision, not a
  silent lever.
- sort_with multi-key: beats cmp_to_key, 0.85x key-tuple;
  successive stable sort_by passes are the idiom. Closure
  arity-2 dispatch is at Python parity; typed dispatch beyond
  arity-1 int is a frontend change.

## Compile-time audit: Ledger/Studio/Island (follow-up 8)

Audit of `tools/nod3.py`/`tools/try60.py` only (no `include/`,
`src/`, `std/`, `examples/` changes). Method: isolated tree
copies, empty cache per cold cell, nod3c prebuilt; cold =
empty program/PCH/runtime-object cache, hit = identical rebuild
(program cache), warm = `--no-cache` recompile with PCH/runtime
object warm. GCC 13.3 default (`cc`), Clang 23.1.8 for the Clang
cells; single run per cell, CPU s primary (the shared VM
throttles wall in bursts; wall was 1.0-1.4x CPU). Generated C:
Ledger 505 KiB, Studio 1.18 MiB, Island 466 KiB.

Warm-recompile CPU s (cold CPU s in parentheses):

| app | plain | split | opt1-auto (split) | opt1-plain | clang auto (split) |
|---|---|---|---|---|---|
| Ledger | 18.91 (20.27) | 15.90 (22.04) | 9.51 (13.39) | 12.49 (13.23) | 7.18 (11.15) |
| Studio | 44.67 (46.01) | 43.27 (48.65) | 25.14 (27.87) | 32.59 (29.50) | 17.59 (23.12) |
| Island | 17.75 (18.35) | 14.57 (20.34) | 9.40 (13.14) | 12.57 (13.62) | 6.92 (10.21) |

Attribution. The program TU is the compile: runtime TU alone
is 4.95-5.25 CPU s, and `gcc -ftime-report` on the Ledger split
program TU shows parsing 4%, opt+generate 96% (IPA 12%), so
PCH/decls-parse levers are exhausted for large programs; Studio
split saves only 3% warm because its 1.18 MiB of user functions
dominate. Split cold costs +6-11% total CPU vs plain cold
(extra runtime TU; the two TUs already compile in parallel,
but prog:runtime is ~43:5 CPU s for Studio, so on this
1.5-CPU VM cold split wall was worse than plain for
Studio/Island) and pays from the second recompile (warm
-3/-16/-18%). Shared-cache sequential default builds
(Ledger+Studio+Island, one tree) reuse the graphics runtime
object: Island cold-shared 14.82 CPU s vs 20.34 isolated.
Cache hit is 0.19-0.49 s wall, dominated by nod3c generation
(0.11/0.20/0.54 s wall Island/Ledger/Studio; `--check` direct
0.11/0.23/0.46) plus ~80 ms Python startup; hashing all
`include/*.h` is 1.4 ms, hashing nod3c 0.5 ms, `cc -v` probe
2 ms -- all measured negligible, no lever taken there.
`check` warm equals cold for all three apps (0.22/0.57/0.28 s
wall): the check cache bypasses `capabilities` programs by
design, so apps never hit it; narrowing that bypass needs a
frontend audit, declared not taken. `--opt1` headless app runs
were at parity with -O2 (Ledger/Studio; Island +7% CPU) but
tight loops run ~2x slower (leva 3), so it stays opt-in.
nod3c itself builds in 10.5 CPU s at -O2 (83% opt+generate);
-O1 halves that (5.6 CPU s) but generation runs +16% CPU
(0.140 -> 0.163 s Ledger), break-even ~210 generations per
compiler rebuild, and Clang -O2 nod3c is 8.5 CPU s compile /
+11% generation -- neither taken, the compiler is rebuilt
rarely and invoked constantly.

Shipped (tools only, semantics identical, outputs/hashes
unchanged):

- **Large-program Clang preference**: generated C >= 256 KiB
  (the auto-split gate: compile-dominated, app-shaped) on Unix
  with `CC` unset prefers Clang when present. Warm CPU
  -53/-59/-53% (table), headless app runs -20..-34% CPU with
  identical hashes. Small programs keep the default compiler:
  bench CPU median Clang/GCC fib 1.71x, closure 1.14x, csv
  1.04x, json 1.00x, matmul 0.97x (outputs identical), though
  small-program compile is also ~60% faster under Clang.
  `CC=...` always wins, `NOD3_NO_CLANG_AUTO=1` disables,
  `--debug`/Windows never switch, any auto-Clang failure
  retries with the default compiler. Boundary: a large
  program hot in deep recursion/closure dispatch is unmeasured
  and could run slower; Clang here is 23.1.8, distro Clang
  magnitude unproven (direction is the claim, fallback bounds
  the failure mode). try60 clean copy on this VM: 29.70 ->
  19.11 s wall (Ledger phase 18.79 -> 8.47 s, same hash);
  nod3c build (10.6 s) is now 55% of clean try60.
- **`$NOD3_CACHE_HOME` honoured in a checkout** (was
  installed-layout only): one cache shared across checkouts
  (key carries generated C + headers + compiler + flags) or
  isolated per CI job for a true cold measure. Default
  unchanged.
- **`_cc_family` classifies the `cc` symlink chain** by
  resolved basename (gcc-13/clang) instead of spawning
  `cc -v` per invocation; probe remains the fallback.
- **Lazy `difflib` import** (~10 ms of the ~100 ms runner
  import; only the unknown-command hint uses it).

Gates: `tests/compile_time_policy_integration.py` 15/15
(policy matrix, symlink family without exec, recorded-compiler
build, rigged-Clang fallback, cache-home hit, lazy difflib),
`runtime_split_integration.py` 83/83, `check_consistency.py`
PASS, `general_regression.py` 102 PASS,
`first_contact_integration.py --quick` 26/26, clean-copy
try60 PASS above. Not taken, with numbers: program-TU
splitting across cores (generated functions are static with
shared descriptors/globals; a tools-side splitter is a
frontend-shaped change), source-hash hit path skipping nod3c
generation (import-closure mirroring risk vs 0.1-0.5 s),
default `--opt1` or default Clang at any size (runtime trades
above), header-digest memoisation / copy skipping (ms).
Docs outside `tools/` that name the compiler order
(INSTALL.md, BUILDING.md) still describe cc-first without the
large-program exception and need a sync pass.

## Rope concat + flattened chains (follow-up 9)

The concat-build boundary declared in follow-up 7 (`s = s + p`
11258 vs Python 17 ms; 100k x 16B measured 45.0 s inner vs
Python `+=` 7.1 ms) is closed with a real rope, not in-place
append (aliases stay safe: `t = s` never sees later appends).
A concat whose total reaches 8192 bytes becomes a
height-balanced (AVL-join) rope node: header len carries a
rope flag, the body is left/right/flat/depth, len stays O(1),
and every byte consumer flattens once through
`n3g_str_flat_c`/`n3g_string` and caches the flat string in
the node. The GC marks children + cached flat; hash/equality/
order/map keys are unchanged. A first weight-by-length join
degenerated to depth 199489 at 200k appends (a huge flat leaf
next to 16-byte chunks cannot satisfy a weight invariant);
AVL join by height measures depth 18 at 200k appends.
Declared accounting, singleton class: `memory_used`/agent
budget charge rope nodes (~56 B each, ~100k live nodes for
the 100k-append tree) instead of prefix copies, and a flatten
charges the flat copy when first needed. Freestanding keeps
flat concat (the arena never frees; a rope would retain every
node for the program lifetime).

Same pass, expression chains: `a+b+c+...` (f-strings desugar
to this) now emits one fixed-arity inline `n3g_str_concatN`
(3..8 operands, then a fresh chain) instead of k-1 prefix
copies; complex operands sequence into GC-rooted slots in
order, var reads stay inline and are captured only before a
later complex operand. This needed `gp_known_type` blindness
fixed first: a concat chain is proved str via its fused
marker, without which flattening never fired past two
operands. Empty operand is the identity and `str(s)` returns
`s` (immutable, already shared everywhere).

Measured this VM, inner ms, outputs identical old vs new:
accum 100k x 16B 45047 -> ~167 (Python `+=` 7.1, join 2.0:
rope removes the quadratic, it does not beat the idiom);
accum 50k x 64B 33082 -> ~64; chain8 x200k 60 -> 24;
fstr8 x200k 108 -> 28; `big + ""` x20k on 1 MiB 869 -> 0.21.
Guards (min/med ms): loop 17.6/17.8, fib 13.1/13.3, closure
103.5/106.3, matmul 123.0/124.1, csv 881.9/908.7, json
242.2/244.1, text_build 628.8/644.8 -- no regression.
Gate: `tests/perf-runtime/test_rope_concat.py` 8/8 (alias,
rope/flat equality + map key, consumers, GC survival, chain
side-effect order, >8 chain, any+any error, timing),
`general_regression.py` 102, `check_consistency.py` PASS,
`runtime_split_integration.py` 83/83, thread integration
15/15, try60 PASS. Not proven here: MSVC build of the new
frontend emit and rope runtime (APPLY on the PC), and the
embedded checker already rejects `n3g_desc_main` before this
change (descriptor follow-up), so freestanding was verified
by direct compile of the generated C only.

## String/list ops vs Python (follow-up 9)

Profile of app-shaped string/list ops against idiomatic Python
(`strlist.n3`/`strlist.py` twins, op+reps from argv, identical
checksum output; `run_strlist.py` interleaves NOD3/old/Python
with rotating order and reports CPU median/min, generation and
interpreter startup inside the measured process on both sides,
reps sized so the op dominates). Worst ratios before (py/nod3,
audit session): trim 0.21x, reverse 0.26x, copy 0.30x,
starts/ends ~0.47x, take 0.49x, split 0.52x, count_by 0.55x,
group_by 0.64x; join/contains/replace already at/above parity.

Shipped: one kind-multiplexed internal primitive
`__strlist_op(a, b, c, kind)` (the `__hash(value, kind)`
precedent, no new public builtin, 100-name surface unchanged)
behind the existing std wrappers: clamped range copy
(copy/take/drop/pop/reverse, one memcpy), extend, index_of/
contains_value/count_value scan, count_by/group_by/index_by/
group_sum/group_count/merge_maps map accumulation (one hash
lookup per element instead of get+set/has+index; key closure
still interpreted, keys/values snapshotted into preallocated
copies -- push-built decoration measured slower than the loop
it replaced), trim/starts_with/ends_with byte forms (no slice
allocation), replace single construction (contains+split+join
scanned three times and allocated a piece list), chars exact
capacity. Runtime-only levers: single-byte split/contains via
memchr inside the same C-string horizon strstr searched,
string equality hash pre-check only when both hashes are
already cached (computing them scanned both strings before
memcmp did), and a split piece-count guard (a >1M-piece split
wrote past the clamped list allocation; now the defined
"list too large"). Transform-while-copying upper/lower was
measured slower (the in-place loop vectorises, the copy loop
does not) and reverted. Semantics identical including NUL
horizons (differential old-vs-new dump, byte-identical, NUL
input via binary file), first-key order, last-wins position,
string-value group_sum concatenation, nil-first group_sum
error, inputs untouched; declared shifts are the usual ones
for a native primitive: memory/agent accounting (no
intermediate piece/key lists, one native ops charge), gc()
collected count, group/index key-closure mutation snapshot
(pre-call values; the old form read at visit time, sort_by
reads after -- all differ only when f mutates xs), and a
replace whose `from` starts with a NUL byte returns s (the
contains/split/join form hung there). General/freestanding
only: PE64 IR79 refuses the primitive by name (no native
blob yet, the `__sort_keyed` class), so PE64 programs reaching
these std wrappers are a compile-time refusal -- TARGETS.md
needs the matching declared-divergence paragraph at merge.

Final numbers (7 rounds interleaved, CPU median ms; new/old
is the same-session old-runtime+old-std variant):

| op | reps | new | old | py | py/new | new/old |
|---|---|---|---|---|---|---|
| split | 40 | 383 | 386 | 196 | 0.51x | 0.993 |
| join | 200 | 78 | 71 | 79 | 1.01x | 1.109 |
| replace | 200 | 140 | 186 | 180 | 1.28x | 0.754 |
| contains | 1000 | 72 | 70 | 185 | 2.58x | 1.032 |
| index_of | 100 | 220 | 335 | 296 | 1.35x | 0.656 |
| upper | 200 | 186 | 174 | 129 | 0.70x | 1.067 |
| lower | 200 | 163 | 163 | 120 | 0.74x | 0.997 |
| trim | 40 | 489 | 1122 | 203 | 0.41x | 0.436 |
| starts | 40 | 352 | 490 | 189 | 0.54x | 0.719 |
| ends | 40 | 400 | 527 | 241 | 0.60x | 0.759 |
| copy | 300 | 244 | 742 | 119 | 0.49x | 0.330 |
| take | 300 | 163 | 233 | 71 | 0.44x | 0.698 |
| drop | 300 | 158 | 238 | 73 | 0.46x | 0.663 |
| reverse | 300 | 230 | 602 | 102 | 0.44x | 0.382 |
| count_by | 40 | 327 | 706 | 378 | 1.15x | 0.464 |
| group_by | 40 | 834 | 820 | 576 | 0.69x | 1.017 |

Join/upper new/old above 1 is session drift (both untouched
by the change; mins are at parity). Declared boundaries,
measured, no lever in this front: split/copy/take/drop/
reverse stay ~0.45-0.51x Python -- per-piece/per-copy managed
allocation + GC registry + auto-GC marking dominate (fused
carve-one-block pieces and allocation reuse need GC mark
redesign, as follow-up 7 declared); trim/starts/ends stay
0.41-0.60x -- the std wrapper call frame + primitive dispatch
per short string is the floor without frontend inlining;
group_by is parity with old and 0.69x Python-with-lambda --
the per-element key closure call and decoration dominate the
native accumulate saving (typed dispatch beyond arity-1 int
is a frontend change); upper/lower 0.70-0.74x -- CPython's
SIMD case transform plus allocation reuse. Gate:
`tests/perf-runtime/test_strlist_op.py` 9/9,
`tests/general_regression.py` 102 checks,
`tests/check_consistency.py` green, guard A/B loop/fib/
closure/matmul at parity (mins equal or better, matmul min
+1.8% noise), freestanding and split-TU builds of a program
using the ops verified by hand.

## Trim/starts/ends wrapper inline (follow-up 10)

The boundary declared above (trim/starts/ends 0.41-0.60x Python,
the std wrapper call frame + primitive dispatch per short string
is the floor without frontend inlining) is taken: a call whose
callee signature and body are exactly the known std/text wrapper
(`return __strlist_op(s, nil, nil, 7)` / `(s, p, nil, 8|9)`, any
name, so qualified `Text__trim` qualifies and a same-named user
function with a different body never does; a shadowing local was
already lowered to `__fn_dispatch`) now emits a direct runtime
form at the call site -- `n3g_trim_v` (boxed str) /
`n3g_starts_with_b` / `n3g_ends_with_b` (scalar bool, so
`if (starts_with(...))` pays no box + truth check) -- instead of
the wrapper frame (enter/tick/return, tmp/slot zeroing) plus the
kind-multiplexed `n3g_strlist_op` dispatch. The helpers reproduce
the wrapper in its order: cancel/depth check, the str parameter
checks (same `type mismatch: expected str`), the agent ops tick
(the wrapper's statement tick; the agent ops boundary of a
trim/starts/ends loop is unchanged, measured), then the primitive
body (rope flatten only when rope, byte scan, interned copy,
nothing-to-trim returns the argument itself; affix compare is a
byte loop up to 16 bytes, memcmp past that, full headed length
including NUL). Argument evaluation order is the boxed call's.
The wrapper function is still generated for indirect calls (fn
values, `map_list(xs, trim)`), which keep the frame.
General/freestanding mirrors; decls regenerated. Declared
shifts, the class the native primitive already declared: the
wrapper frame is gone from error traces, and its GC safepoint
with it (collection at the next statement boundary;
`memory_used()`/`gc()` timing shifts -- in a 50k-trim loop the
retained garbage at the print point dropped 177383 -> 143,
because collection now happens at the caller statement tick with
caller temporaries cleared). No new public builtin, PE64
unchanged (it refuses `__strlist_op` by name as before).

Interleaved A/B, CPU median/min ms, 11 rounds, outputs identical
(old = pre-change nod3c + runtime, same session):

| op | reps | new | old | py | py/new | new/old |
|---|---|---|---|---|---|---|
| trim | 40 | 443/429 | 495/486 | 189/184 | 0.43x | 0.895 |
| starts | 40 | 301/282 | 354/346 | 190/184 | 0.63x | 0.850 |
| ends | 40 | 346/330 | 405/384 | 259/233 | 0.75x | 0.853 |

Guard A/B loop/fib/closure/matmul at parity (new/old median
0.988/0.982/1.021/1.009, mins equal or within +1.4% noise).
Differentials old vs new: values incl. rope input/affix, type
errors (message identical, trace loses the wrapper frame as
declared), side-effect argument order, shadow/own-function/
qualified/indirect, native-signature caller, depth boundary
253 ok / 254 `recursion depth exceeded` both sides, agent ops
boundary identical. Gate: `tests/perf-runtime/test_strlist_op.py`
13/13, `tests/general_regression.py` 102 checks,
`tests/check_consistency.py` green, `runtime_split_integration.py`
83/83, split-TU and freestanding builds of a trim program
verified by hand. Declared boundary, measured: Python still
leads -- trim's remaining floor is the result allocation + GC
registry per call (2M allocations in the bench; CPython reuses
freed blocks), starts/ends' is list iteration + the preserved
depth/agent/kind checks per call. Closing those needs allocator
reuse / GC redesign or dropping the preserved checks, neither
taken here.

## Allocator freelist + GC scalar scan + SWAR case (follow-up 11)

Profile of the boundaries declared in follow-ups 9-10 (gprof,
GCC 13.3 -O2): copy/take/drop/reverse spent the collection in
`n3g_queue_push` -- one out-of-line call per element even for
scalars (60M calls over copy 300 reps, marking source and copy);
split/trim/csv/json paid a malloc/free pair per small object
although the collector had just freed same-size blocks (the
CPython allocator-reuse lead); a 6-key JSON object paid 3
allocations (cap-4 fused map, then separate keys and values
growth arrays); the upper/lower counted byte loop did not
vectorise at plain -O2 (transform-only 62 ms/200 reps of 577k).

Shipped, runtime headers only (no frontend, no new primitive,
PE64 untouched, decls regenerated):

- **GC mark scalar scan**: `n3g_gc_visit` inlines the kind test;
  scalars (nil/num/bool) return without a queue call. Same live
  set, same sweep.
- **Small-block freelist**: dead blocks of charged size <= 512 B
  go on per-size-class freelists (16 classes, 32..512) in the
  sweep instead of `free()`; `n3g_malloc` pops before calling
  malloc. The class is a pure function of the charged size in
  the header, so no per-block state is added. Charged bytes are
  unchanged (`memory_used`, agent budget, `gc()` freed count,
  64 MiB cap); declared price is bounded retention -- up to
  `N3G_FREELIST_MAX_BYTES` (4 MiB) of dead blocks stay resident
  for reuse, the libc-arena retention class made explicit;
  `n3g_cleanup` frees them. Thread builds pop under the
  allocator lock (slow path) and the sweep already runs only
  with no worker alive; the embedded arena has no freelist.
  Layout note, measured: declaring the freelist state beside
  the registry shifted the hot frame/tick globals and cost
  closure dispatch +12% (the freelist is not on that path);
  the state now sits after those globals and closure is back
  at parity -- same class as the follow-up 2 branch hint.
- **Fused map growth**: growth storage is one `[keys|values]`
  block like the initial `map_cap` block. One allocation and
  one allocator header less per growth; charged bytes drop by
  16 per growth (declared accounting class, pinned in the
  gate: 6-key map delta 376 -> 360). The collector marks the
  keys block head; its values probe reads an interior word,
  never the magic anchor, and is ignored as fused interiors
  always were.
- **SWAR upper/lower**: 8-byte case transform (high-bit-masked
  range test, no cross-lane carry, bytes >= 128 excluded),
  verified byte-for-byte over all 256 values in every lane;
  transform-only 62 -> 22 ms/200. Both NUL horizons preserved
  exactly (upper resumes at the next 32 KiB chunk, lower stops
  at the first NUL). Freestanding mirrors the transform; it
  has no collector, so no freelist/scan there.

Interleaved A/B vs the pre-change runtime, CPU median/min ms,
11 rounds (guards 15), outputs identical:

| task | reps | old med/min | new med/min | new/old med |
|---|---|---|---|---|
| copy | 300 | 214.0/200.0 | 87.0/85.9 | 0.407 |
| take | 300 | 154.1/142.2 | 58.0/57.4 | 0.377 |
| drop | 300 | 150.0/139.0 | 58.4/56.9 | 0.389 |
| reverse | 300 | 219.7/208.2 | 87.5/86.6 | 0.398 |
| split | 40 | 397.8/371.9 | 237.1/218.8 | 0.596 |
| trim | 40 | 473.8/423.7 | 383.2/359.5 | 0.809 |
| starts | 40 | 307.6/279.4 | 279.0/253.0 | 0.907 |
| ends | 40 | 331.1/322.5 | 319.9/311.3 | 0.966 |
| upper | 200 | 182.4/167.8 | 125.1/116.9 | 0.686 |
| lower | 200 | 170.9/157.3 | 122.5/115.4 | 0.717 |
| group_by | 40 | 810.3/699.9 | 718.4/658.3 | 0.887 |
| count_by | 40 | 252.4/239.1 | 232.4/224.7 | 0.921 |
| csv | 60 | 900.0/864.6 | 750.7/697.2 | 0.834 |
| json | 60 | 255.0/250.1 | 167.1/163.2 | 0.655 |
| join | 200 | 69.3/66.7 | 70.8/68.2 | 1.021 |
| replace | 200 | 134.9/132.1 | 134.3/131.2 | 0.996 |
| index_of | 100 | 224.4/220.8 | 219.0/214.0 | 0.976 |
| loop | 30M | 17.8/17.2 | 17.7/17.1 | 0.997 |
| fib | 32 | 13.9/13.0 | 14.0/13.2 | 1.013 |
| closure | 10M | 110.7/103.4 | 108.8/105.1 | 0.983 |
| matmul | 220 | 124.9/121.0 | 123.9/120.6 | 0.991 |

Attribution (same-session intermediate builds): GC scan +
map fusion + SWAR alone gave copy 0.43x, upper 0.72x, json
0.85x, csv 0.96x; the freelist increment on top gave split
-38%, json -27%, csv -24%, trim -15% (medians). Against the
Python twin in the same session (median): copy 87.7 vs 112.3
(now ahead, was 0.49x), upper 119.3 vs 121.8 (parity, was
0.70x), split 220.3 vs 179.3 (0.81x, was 0.51x), trim 381.9
vs 191.1 (0.50x, was 0.43x), group_by 671.6 vs 526.7 (0.78x).

Gate: `tests/perf-runtime/test_alloc_freelist.py` 6/6 (churn
alias/reuse, numeric mark scan, map growth order, accounting
delta, case lanes, large-block + retention-cap churn);
against the pre-change include the same gate fails only the
accounting case (376 vs 360, the declared -16). Also green:
`general_regression.py` 102, `check_consistency.py`,
`runtime_split_integration.py` 83/83, GC/strlist/audit2/rope/
sort perf-runtime gates, thread-pack coexistence 7/7 (TSan
clean), freestanding and embedded-arena header compiles.

Declared boundaries, measured, no lever in this front: trim
stays 0.50x Python -- the remaining floor is the per-call
wrapper/primitive path plus GC marking of the retained lines,
not allocation; split 0.81x -- per-piece header/registry/mark
remains (fused carve-one-block pieces still need GC interior
marking); group_by 0.78x -- per-element key closure dispatch
(typed dispatch beyond arity-1 int is a frontend change);
csv still allocates a step list per row through the cursor
(a whole-document `__csv_parse` primitive is the structural
next step, with the agent-ops accounting shift that class
carries); join +2% median is session noise on an untouched
path (mins +2.3%, within the drift seen on replace/index_of).
MSVC build of the new runtime code is unproven here (APPLY on
the PC); the SWAR/freelist code is plain C11 with no
compiler-specific intrinsics.

## Follow-up 12: precise closure cells, type-kind equality, wider GC gap (2026-12-14)

Root cause found first: the closure desugar was all-or-nothing --
if a function body contained any lambda, *every* var/param in it
became a cell (a 1-element list: allocation plus get/set per
access, no native int storage). In the strlist bench the key
lambda in `main` celled every loop variable, so the trim loop
allocated a list per iteration. The desugar now marks, per
declaration, only the mutable bindings a lambda actually captures
(free-variable analysis with declaration positions; shadowing and
self-recursion preserved, capture of a plain binding is a
fail-closed internal error). Uncaptured locals keep native
storage. Declared shifts: no cell charge in `memory_used`/agent
budget for uncaptured vars, and their type checks take the plain
frontend path, exactly as in a lambda-free function. Generated C
for strlist shrinks 55660 -> 42655 bytes and its cc -O2 compile
with it (~4.9 -> ~4.2 s CPU, same-session A/B).

On top, three smaller levers, each measured interleaved against
the previous step (CPU median/min, outputs identical):

- `type(x)=="str"` (and nil/num/bool/list/map/fn literals) lowers
  to a kind compare instead of `n3g_b_type` + literal-cache lookup
  + string equality per element; nominal/other literals keep the
  string form. group_by -12% median on its own.
- Auto-GC gap live/4 -> live/2 (512 KiB minimum unchanged, so
  small-live server shapes collect as before): group_by -21%,
  trim -13%, csv -7%, json neutral. Declared price: up to live/2
  of dead blocks stay charged between collections (peak charged
  heap ~1.5x live instead of ~1.25x, `memory_used()` drops later);
  cap and trigger ceiling clamp unchanged.
- Accumulator micro: map hash index pre-sized for the known key
  bound (icap = cap rounded up to a power of two; cap/0.7 measured
  +10% on group_by from the sparser index footprint), direct group
  append, in-place count increment; known-kind `len()` reads the
  length field. count_by -6% min, group_by parity min.

Final state vs the Python twin, same session, 9 interleaved
rounds (median CPU ms): trim 87.5 vs 189.8 (2.17x faster, was
0.50x in follow-up 11), group_by 542.1 vs 530.6 (0.98x, was
0.78x), count_by 225.9 vs 386.7 (1.71x), starts 66.6 vs 217.7
(3.27x), ends 60.6 vs 265.2 (4.38x), copy 57.3 vs 105.9 (1.85x),
split 269.0 vs 182.0 (0.68x, still behind). Guards unchanged
within noise: fib32 13.4, loop30M 17.3, closure10M 110.8,
matmul220 128.3, csv 799.2, json 171.4 median CPU ms.

Gate: new `tests/perf-runtime/test_precise_cells.py` 11/11
(counter sharing, let snapshot, for-capture, param/nested
capture, shadowing, self-recursion, type-kind equality incl.
record nominal, known-kind len + unknown-kind error); also green
`general_regression.py` 102, `check_consistency.py`,
`test_strlist_op.py` 13/13, `test_typed_dispatch.py` 20/20,
`test_frame_descriptor.py` 11/11, `test_alloc_freelist.py` 6/6,
`test_gc_direct_mark.py` 11/11, `runtime_split_integration.py`
83/83, `superare2_int64_integration.py` 41/41,
`numeric_integration.py` 165/165.

Declared boundaries, measured, not taken: fib is already native
i64 inline; its remaining overhead is the call frame (enter/tick/
leave stores). Removing the frame entirely in generated C
measured 13.6 -> 2.6 ms median (~5x), but error traces, GC roots,
agent accounting and cancellation all read the frame, and tests
pin the trace shape -- a semantics change, not an optimization.
-O3 as default: compile +16-21% CPU for runtime parity (trim,
fib) to -3% min (group_by); rejected. group_by at Python parity
is now bounded by per-element key-closure dispatch plus GC
marking of the retained groups; split by per-piece header/
registry/mark. MSVC build of the new code is unproven here; it
is plain C11 with no compiler-specific constructs.

## Follow-up 13: compile warnings lever + preview re-measure (2026-12-15)

State re-measured on the shared VM while other fronts were editing
(load average 1-11 during the session; CPU time is the portable
column, wall was inflated up to ~3.5x). Interleaved rotating-order
runs, outputs identical per family, CPU median/min ms:

| workload | NOD3 | C -O2 | Python |
|---|---|---|---|
| fib int 32 | 13.7/13.2 | 6.3/6.0 | fib28: 88.5/82.6 (NOD3 int28 3.4/3.1, dyn28 14.2/13.6) |
| loop 50M | 28.8/28.3 | 28.4/28.1 | 5M: 827.9/738.0 |
| closure lambda 6M | 86.0/77.0 | direct 45.4/43.6 (NOD3 direct 41.6/41.2) | lambda 2M: 543.9/493.8 |
| matmul flat ijk 256 | 176.0/163.6 | 45.8/43.0 | 96: 289.5/249.0 (NOD3 ikj256 207.0/202.5) |

Compile, `--no-cache` default path (split + auto-Clang for the
apps), wall/CPU s under load: Ledger 24.4/12.7, Studio 90.6/25.5,
Island 39.8/12.3; cache hit Ledger 1.23/0.19, Studio 1.11/0.23
(Island recompiled: its source changed mid-run). Clean-copy
`tools/try60.py --headless` PASS 46.5 s wall / 21.1 s child CPU
(compiler build 17.2/6.3, Ledger compile 29.0/14.8, headless run
0.30/0.09) after one earlier FAIL caused by a mid-edit `std/ui.n3`
from a parallel front, not by try60.

Shipped lever (tools only): `-Wall -Wextra` dropped from program
compiles (plain, split TUs, PCH build; PCH key bumped to pch-v4),
kept for `--debug` and for building `nod3c` itself. On generated C
the warnings are not actionable by the NOD3 author. A/B interleaved
reps 9, GCC 13.3 -O2 on the fib TU: compile CPU median 2.56 ->
2.13 s (-17%), min 2.27 -> 2.06, executable byte-identical
(same sha256). Errors still fail and are replayed; MSVC path
unchanged (it never carried warning flags). Gate:
`tests/compile_time_policy_integration.py` 15/15,
`tests/check_consistency.py` PASS, fib/mod_main builds + runs
verified (plain and `--debug`).

Not taken, re-measured: fib frame elision (enter/leave/tick removed
in hand-edited generated C: fib34 CPU median 30.9 -> 4.3 ms, below
plain C's 14.2 because GCC then optimises the pure recursion) --
same boundary as follow-up 12: error-trace shape is pinned by
`tests/perf-runtime/test_frame_descriptor.py`, and agent ops /
cancellation read the frame; a semantics decision, not a lever.
Matmul inner-loop tick removal: neutral (CPU min 163.4 -> 161.8,
median worse). `-fno-unwind-tables` / `-pipe` / `-fno-plt` compile
variants all clustered with the no-warnings variant (the warning
analysis was the cost); none adopted beyond it. trim/group_by
residuals are as follow-up 12 left them (native primitives,
group_by at Python parity); no std change in this front.

Preview audit in the same pass: README spec sizes and installed
prefix size corrected to measured values (LLM_SPEC.md 14,700 B;
prefix 219 files / 3.94 MB content, `make install` from a clean
copy, LICENSE/NOTICE at prefix root, installed `nod3 run` of a
std/json program verified); duplicated "From the repository root"
line removed; `examples/public/README.md` spec sizes corrected.
Still stale but owned by other fronts / dated claims, not edited
here: README Ledger hash/total/exe-size (2026-12-14 measure; today
hash `512bc09dc0a01667`, 99,050 cents, 757,008 B), Studio PNGs in
the tree are 3.6/3.6/5.6 MB against ~120-146 KB declared in
`examples/app/STUDIO.md` (README first contact loads the 3.6 MB
`studio_00.png`), README CI citation (#53/`446303d`) predates later
heads and needs the maintainer's verified run, `snake.png`
(901 KB) is unreferenced by README/docs. Version `2.3.0-rc.7-dev`,
Apache-2.0, limits-up-front and untagged-preview stance are
consistent across README/INSTALL/CHANGELOG/STABILITY/
docs/public-package.md; publication/tag/signing remain the
maintainer's decisions.
