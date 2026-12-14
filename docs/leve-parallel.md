# Leva1 — deterministic physical parallelism (array pack)

Mini-spec for the parallel/SIMD execution inside
`include/nod3_pack_array.h` (the dense f64 array pack behind
`std/ml.n3`, see `docs/ml.md`). No new syntax, no new builtin, no
capability: existing `try_arr_*` operations simply run faster on
large inputs, with output bits that do not depend on how many
threads ran, how they were scheduled, or which SIMD clone the CPU
selected. Parent integration into COVERAGE/ROADMAP/LLM_SPEC is
pending; this file is the leva-local spec.

## Execution model

- Work is split into independent blocks. Sequential and parallel
  execution run the *identical* blocks; in parallel (Linux,
  pthread) an atomic counter hands blocks to whichever worker is
  free. Workers come from a small persistent pool (Blocco C):
  spawned lazily on the first parallel operation, parked on a
  condition variable between operations (no spin, no CPU while
  idle, 256 KiB stacks). Spawn-per-operation measured 63-93 us
  for 3 workers on the local EPYC, comparable to a whole 1M
  elementwise op; waking the pool measures ~16-30 us. Runs are
  serialized by a mutex (pack work functions are leaves and never
  re-enter the executor), participation is by slot index with an
  exact check-in per generation, and a `pthread_atfork` child
  handler resets the pool so a forked child never waits on
  workers that do not exist there. Workers touch only pack
  buffers and a stack context (no GC, no language values), and
  partitions are disjoint, so there is no data race on the data.
  If `pthread_create` fails, the caller plus already-spawned
  workers drain the queue: slower, identical result, never an
  error. Non-Linux platforms run the same blocks sequentially.
- Worker count: `NOD3_THREADS=n` if set to a positive integer
  (clamped to 32), else online CPUs capped at 8.
- Hot loops (elementwise add/sub/mul/scale/shift/relu, matmul,
  reductions, colsum, finite scan) have baseline / AVX2 / AVX-512F
  clones on x86-64 GCC/Clang, selected at runtime
  (`NOD3_SIMD=off|avx2|avx512` can only cap the detected level).
  No clone enables FMA: multiply and add round separately exactly
  as the baseline loop, which is what makes the SIMD level
  invisible in the output bits (GCC: `no-fma` in the target
  string; Clang contracts by default under AVX targets, so the
  pack sets `#pragma STDC FP_CONTRACT OFF` for its own code and
  restores it after — verified zero `vfmadd` and bit-identical
  hashes under both compilers). This assumes the supported build
  flags (`-O2 -std=c11`, generic x86-64); compiling generated C
  with `-ffast-math`/`-march=native` voids the bit contract, as it
  already did for the sequential pack.

## Determinism contract

Output bits are independent of thread count, scheduling and SIMD
level:

- Elementwise, row-wise (add_row, transpose, hstack, rowsum,
  softmax_rows, normalize_rows), column-wise (zscore) and matmul
  work partitions disjoint output ranges; every output element is
  computed by the same expression in the same order as
  sequentially. Matmul keeps `k` ascending per output element
  (4-row tile sharing each `b` row; tiling cannot change a bit).
  These results are bit-identical to the pre-leva1 sequential
  pack.
- Reductions (`dot`, `sum`, `mean`, `std`, `norm`, `rowsum`,
  `colsum`) use a fixed decomposition that is part of the
  semantics: blocks of 16384 elements, 8 fixed lanes inside a
  block (element `i` of a block goes to lane `i % 8`; a tail of
  fewer than 8 goes to lane 0 in order), lanes combined by the
  fixed tree `((l0+l1)+(l2+l3))+((l4+l5)+(l6+l7))`, block
  partials added in block order. `colsum` blocks are row ranges
  of `max(1, 16384/cols)` rows (doubled only to cap partials at
  1M doubles), partials combined in block order; `rowsum` applies
  the 8-lane order within each row. Threads decide *who* computes
  a block, never the arithmetic. This changes last ulps versus a
  naive left-to-right sum on large/fractional inputs — it is the
  declared reduction order on every machine, thread count and
  sequential fallback. (Integer-valued data whose partial sums
  stay below 2^53 is exact under any order, as before.)
- `min`/`max` are exact under any partitioning (inputs finite).
- `join_groupby`/`groupby_agg` stay sequential: per-group
  accumulation order is their semantics. Dictionary encoding in
  `try_arr_create` stays sequential: first-appearance order is
  its semantics. `join_lookup` builds its hash sequentially and
  parallelises only the read-only lookup rows.
- Finite-result validation is unchanged in outcome: ops that can
  overflow fuse an exact exponent scan into each block over the
  slice it wrote; bounded-output ops (relu/sigmoid/tanh/
  softmax/zscore/normalize) and pure copies of finite inputs
  (transpose/hstack/join_lookup) cannot produce inf/nan and skip
  the scan. Error names and handle/budget semantics are
  unchanged; the only new error path is `out_of_memory` for
  colsum partials allocation.

## Thresholds (below: sequential, no spawn overhead)

| work | parallel from |
| --- | --- |
| elementwise, transpose, hstack, add_row, rowsum, colsum, zscore, create fill/pattern/seq/list | 65536 elements |
| sigmoid, tanh, softmax_rows, normalize_rows (exp/div-bound) | 16384 elements |
| dot, sum/mean/std/norm, min/max | 131072 elements |
| matmul | 2,000,000 flops (`rows*cols*k`) |
| join_lookup lookup phase | 65536 keys |

Block sizes (non-semantic except reductions): 65536 elements for
elementwise work, ~65536 elements per row block, ~256K flops per
matmul row block, at most 1024 blocks per op.

Known shape limits: matmul/rowsum/softmax/normalize parallelise
over output rows (a 1-row matmul is sequential, SIMD only);
zscore over columns (1 column is sequential); colsum over row
blocks. Transcendentals (exp/tanh) use libm scalar code in every
thread — no vector libm, because its last-ulp behaviour would
depend on the CPU.

## Evidence

- `tests/leve_parallel_integration.py` (+
  `tests/leve_parallel_c_test.c`): FNV-1a hashes of the raw f64
  buffers for every large op, byte-identical stdout across
  `NOD3_THREADS=1,2,3,4,8` x `NOD3_SIMD=off,avx2,avx512` and
  under `taskset -c 0`; exact reference checks (matmul/elementwise
  vs naive loops, dot/sum/colsum vs the declared reduction order
  reimplemented from this spec, on fractional data where order
  changes last ulps); ASan+UBSan and TSan builds clean at 4
  threads (`--sanitizers`).
- `bench/leve/parallel_bench.py`: same-harness before/after and
  thread/SIMD scaling, min-of-reps (this VM is shared/throttled:
  4 vCPU, ~1.5 CPU quota shared with other work, so absolute
  numbers move; interleaved configs and minima are the honest
  comparison), numpy comparison when importable.
- `examples/leve/parallel_ml.n3`: ordinary `std/ml.n3` program;
  identical output for any `NOD3_THREADS`.

Measured 2026-12-12 on this VM (AMD EPYC, 4 vCPU, ~1.5 CPU quota
shared with concurrent work; GCC 13.3 `-O2` generic; interleaved
before/after binaries from the same generated C, min-of-reps,
3 rounds; allocation of the fresh result included, as in numpy):

| op | before T1 | after T1 | after T4 | vs before | numpy 1.26.4 |
| --- | ---: | ---: | ---: | ---: | ---: |
| matmul 256 | 11.96 ms | 6.94 (AVX-512) | 3.87 ms | 3.1x | 1.0-6.2 ms (BLAS 4T, load-dependent) |
| matmul 512 | 203 ms | 144 ms | 99 ms (45 ms AVX2 best round) | 2.0x | 9.0-9.7 ms (BLAS) |
| matmul 768 | 718 ms | 497 ms | 374 ms | 1.9x | 37-77 ms (BLAS) |
| add 2M | 2.94 ms | 3.11 ms | 1.17 ms | 2.5x | 0.94-1.19 ms |
| mul 2M | 2.84 ms | 3.03 ms | 1.76 ms | 1.6x | 0.91-1.06 ms |
| scale 2M | 3.54 ms | 2.76 ms | 1.34 ms | 2.6x | 0.60-0.81 ms |
| sigmoid 2M | 14.5 ms | 14.0 ms | 5.16 ms | 2.8x | 4.7-5.9 ms |
| transpose 2M | 5.11 ms | 2.81 ms | 1.51 ms | 3.4x | 3.3-4.9 ms (copy) |
| colsum 2M | 2.17 ms | 1.24 ms | 0.93 ms | 2.3x | 0.49-0.54 ms |
| rowsum 2M | 2.05 ms | 0.42 ms | 0.52 ms (0.29 AVX2) | 3.9x | 0.79-1.01 ms |
| softmax 2M | 20.7 ms | 20.6 ms | 13.7 ms | 1.5x | — |
| dot 2M | 2.15 ms | 1.05 ms (0.65 SIMD-off) | 0.81 ms | 2.7x | 3.0-3.9 ms |
| sum 2M | 2.12 ms | 0.49 ms (0.29 SIMD-off) | 0.43 ms | 4.9x | 0.72-0.95 ms |
| std 2M | 4.26 ms | 0.96 ms | 0.91 ms | 4.7x | 3.5-10.9 ms |
| add 100k | 0.136 ms | 0.136 ms | 0.102 ms | 1.3x | — |
| add 1k/10k | 0.002/0.014 ms | same | same (sequential) | 1.0x | — |

Reading: the 8-lane reduction + SIMD clones are the single-thread
win (sum/dot/std/rowsum 2-7x at T1; AVX-512 clones are not always
the fastest lane pack — SIMD-off/AVX2 sometimes win reductions,
declared), threads add up to ~2.7x on compute-bound ops at T4
under a ~1.5-CPU shared quota (efficiency/core 0.33-0.67 there;
an unshared 4-core machine should scale further, not evidenced
here). Elementwise T1 is bandwidth/alloc-bound and unchanged;
matmul remains well behind BLAS (no FMA, no cache blocking —
declared next lever). Checksums before/after differ only in last
ulps where the declared reduction order applies.

## Limits and next steps

- Linux/pthread only for threads (glibc >= 2.34 links pthread
  from libc; older glibc would need `-lpthread` added by the
  runner — declared, not yet evidenced). Windows/macOS/WASI run
  the identical blocks sequentially; SIMD clones still apply on
  x86-64 GCC/Clang (MSVC: baseline loops, 8-lane reductions and
  4-row matmul tile still apply).
- No persistent thread pool: spawn-per-op is simple and safe
  (no lifecycle/GC interaction) and thresholds amortise it, but
  a pool would lower the useful threshold for medium ops.
- Matmul has no cache blocking beyond the 4-row tile and no FMA
  (FMA would change bits per CPU); a register-blocked microkernel
  with a declared FMA semantics decision is the next lever if
  BLAS-class matmul is wanted.
- Vector exp/tanh (libmvec) is deliberately not used: it would
  make sigmoid/tanh/softmax bits CPU-dependent.


> Sistema update (2026-12-13): matmul now uses declared FMA
> semantics with packed register-blocked microkernels; see
> `docs/ml.md`. The no-FMA statements above are historical.
