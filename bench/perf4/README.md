# Perf4 — fib / loop / closure / matmul vs C and Python

Same task in the three languages, identical stdout, `N` from argv
everywhere (no constant folding). `run.py` interleaves the runs
round-robin with rotating order and reports median + min over the
rounds, process startup included. The VM is shared and throttles in
bursts, so absolute numbers drift between sessions; gains below are
from same-session interleaved A/B of the old vs new NOD3 binary.

    python3 bench/perf4/run.py [rounds] [task,task]

## Final numbers (2026-12-14, 7 rounds, GCC 13.3 -O2, Python 3.12)

| task | N | NOD3 med/min ms | C med/min ms | Python med/min ms | NOD3/C | Py/NOD3 |
|---|---|---|---|---|---|---|
| fib | 32 | 21.43 / 14.30 | 6.27 / 5.98 | 505.0 / 403.8 | 3.42x | 23.6x |
| loop | 30M | 18.00 / 17.73 | 17.73 / 17.45 | 5772 / 4740 | 1.02x | 321x |
| closure | 10M calls | 576.9 / 570.8 | 6.96 / 6.73 | 1608 / 1321 | 82.9x | 2.79x |
| matmul | 220 | 156.6 / 147.1 | 13.59 / 11.09 | 3370 / 3024 | 11.5x | 21.5x |

Outputs identical in all three: fib `2178309`, loop
`450000015000000`, closure `50000005000000`, matmul `63889320`.

## Attribution (hand-edited generated C, interleaved A/B)

- **closure** was ~95x C. Removing enter/return frame bookkeeping
  from dispatch+lambda (attribution only) removed ~83% of the cost:
  the root is per-call frame writes to globals (`n3g_frames`,
  `n3g_call_depth`) plus the C compiler keeping
  `n3g_enter_roots_at`/`n3g_return_fast` out of line. Forcing those
  helpers inline (`N3G_HOT`) measured **-32% median** (20M calls,
  old vs new binary interleaved). Removing ticks was -14% but
  changes agent ops counting, so it was not taken. The remaining
  gap vs C is the boxed dispatch itself: two frame enters, kind /
  arity / env checks and boxed argument/result per indirect call,
  where C is a raw function-pointer call. Closing it needs a typed
  native dispatch variant, not a micro-lever.
- **matmul** was ~20x C. The inner `a[i][k] * b[k][j]` loads fell
  back to generic boxed `n3g_get` + `n3g_index` floor check because
  after the first index the element kind is unknown. Emitting
  `n3g_get_i` for a proved-exact integer index on an unknown-kind
  collection (the helper `get()` already used) measured -42% on
  the hand-edited variant; with `N3G_HOT` the shipped change
  measured **-38% median** (N=220, old vs new interleaved). Pair
  (int64) arithmetic for the product was tried and was *slower*
  than the double path, so it was not taken. Remaining gap: boxed
  list-of-lists loads with bounds/kind checks vs flat C arrays.
- **fib** ~2-3x C. Any per-call global frame store blocks the
  pure-function recursion transform GCC applies to the C version;
  removing enter/leave entirely (attribution only) made it faster
  than C, each individual store costs little. No semantics-identical
  lever was found that keeps the error trace, recursion limit and
  GC frame state; `N3G_HOT` is neutral here (min -9%, median within
  noise). Declared, not cured.
- **loop** is at parity with C (count-loop guard + unchecked
  int64 for-loop already shipped); no lever needed, no regression.

## Shipped levers (semantics identical)

1. `N3G_HOT` forced-inline macro (`__attribute__((always_inline))`
   / MSVC `__forceinline`) on the 28 small helpers on the
   call/index/statement path, in `include/nod3_general_runtime.h`
   and mirrored in `include/nod3_freestanding_runtime.h`.
2. Postfix index with a proved-exact integer index on an
   unknown-kind collection emits `n3g_get_i` instead of generic
   `n3g_get` (`src/nod3_general_frontend.h`). Exact-only: a
   non-exact pair may carry a fractional double, whose generic
   `invalid index` error the list fast path would not reproduce.

Differentials: `tests/perf4/test_index_hot_inline.py` (18 cases,
dump-diffed against the pre-change compiler: identical stdout,
stderr, exit codes and traces modulo temp paths), plus
`tests/perf-residui/test_set_load_closure.py` (25) and
`tests/general_regression.py` (100 checks) green.
