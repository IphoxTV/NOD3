# Fused plan benchmark (bench/plan)

Machine: AMD EPYC 9D25 126-Core Processor, 4 CPUs, Linux-7.0.0-56-generic-x86_64-with-glibc2.39; loadavg at start [3.81, 2.87, 1.33], at end [3.56, 3.0, 1.48] (shared VM: contention only adds time, so the min is the comparable number and medians can invert between near-equal contenders). Python 3.12.3, numpy 1.26.4. Run 2026-12-14 01:48 UTC, 5 interleaved rounds with rotating + reversing contender order (AB/BA). Reproduce: `python3 bench/plan/run.py`.

**Julia is not installed in this environment (`shutil.which('julia')` = None), so this report contains no Julia timing and claims none.** The comparison is against the previous boxed plan executor, the shipped boxed `num_*` chain, the native `ml_*` chain, and numpy.

Workload, identical data and math for every contender: `out = tanh(clamp(2*x + y, -1, 1)) * 3 - 0.5` with `x[i] = ((i % 97) / 97) * 2 - 1` and `y[i] = ((i % cols) % 89) / 89 - 0.5` (y depends only on the column, so `plan_row` computes identical output without ever expanding y). In-process timing: startup/import and input construction excluded for all sides; plan build+validate+specialize+describe+hash is measured separately below and excluded from reps (a plan is built once, run many times), while per-run validation + program encoding is inside every plan rep and isolated by the validate/encode contenders at 64x64. `plan_ml` timing includes result-handle creation and closing, because that is what calling it costs; there is no boxed extraction anymore. Checksum = sum of all outputs from one untimed run per invocation; native-vs-boxed equality (exact on non-transcendental ops, tolerance on tanh/sigmoid) is proven in `tests/plan_integration.py`, not here.

## chain_16x16 (256 elements)

| contender | min ms/rep | median ms/rep | vs plan_list (min) | intermediates |
|---|---|---|---|---|
| plan_list | 0.044 | 0.046 | 1.00x | 0 (one output list, native fused pass) |
| plan_ml | 0.028 | 0.055 | 0.63x | 0 handles (1 result handle; dense buffers read directly, no extraction) |
| plan_boxed | 0.117 | 0.128 | 2.65x | 0 (one output list, boxed executor) |
| numpy | 0.012 | 0.014 | 0.27x | 5 temporary arrays (one per operation) |

Checksum agreement: max relative difference 0 across contenders (tolerance 1e-9; tanh last-ulp and summation order differ). Plan build+validate+specialize+describe+hash, median over invocations: 0.335 ms, once per plan, excluded above.

## chain_64x64 (4096 elements)

| contender | min ms/rep | median ms/rep | vs plan_list (min) | intermediates |
|---|---|---|---|---|
| plan_list | 0.083 | 0.088 | 1.00x | 0 (one output list, native fused pass) |
| plan_row | 0.083 | 0.134 | 1.00x | 0 (one output list; y never expanded) |
| plan_ml | 0.057 | 0.128 | 0.68x | 0 handles (1 result handle; dense buffers read directly, no extraction) |
| plan_boxed | 1.555 | 2.259 | 18.75x | 0 (one output list, boxed executor) |
| num_chain | 1.549 | 1.583 | 18.68x | 5 intermediate handles; add/clip also copy boxed row lists per op |
| ml_chain | 0.032 | 0.033 | 0.39x | 10 intermediate handles (11 native passes) |
| numpy | 0.029 | 0.030 | 0.35x | 5 temporary arrays (one per operation) |
| validate | 0.018 | 0.019 | 0.21x | n/a (overhead attribution only) |
| encode | 0.004 | 0.004 | 0.05x | n/a (overhead attribution only) |

Checksum agreement: max relative difference 3.48e-15 across contenders (tolerance 1e-9; tanh last-ulp and summation order differ). Plan build+validate+specialize+describe+hash, median over invocations: 0.311 ms, once per plan, excluded above.

## chain_512x512 (262144 elements)

| contender | min ms/rep | median ms/rep | vs plan_list (min) | intermediates |
|---|---|---|---|---|
| plan_list | 4.742 | 5.381 | 1.00x | 0 (one output list, native fused pass) |
| plan_row | 4.810 | 5.181 | 1.01x | 0 (one output list; y never expanded) |
| plan_ml | 1.339 | 3.166 | 0.28x | 0 handles (1 result handle; dense buffers read directly, no extraction) |
| plan_boxed | 105.7 | 142.8 | 22.29x | 0 (one output list, boxed executor) |
| num_chain | 157.4 | 170.3 | 33.20x | 5 intermediate handles; add/clip also copy boxed row lists per op |
| ml_chain | 3.075 | 4.139 | 0.65x | 10 intermediate handles (11 native passes) |
| numpy | 2.391 | 3.491 | 0.50x | 5 temporary arrays (one per operation) |

Checksum agreement: max relative difference 6.25e-14 across contenders (tolerance 1e-9; tanh last-ulp and summation order differ). Plan build+validate+specialize+describe+hash, median over invocations: 0.326 ms, once per plan, excluded above.

## chain_1024x1024 (1048576 elements)

| contender | min ms/rep | median ms/rep | vs plan_ml (min) | intermediates |
|---|---|---|---|---|
| plan_ml | 7.847 | 8.775 | 1.00x | 0 handles (1 result handle; dense buffers read directly, no extraction) |
| ml_chain | 19.99 | 24.81 | 2.55x | 10 intermediate handles (11 native passes) |
| numpy | 7.116 | 11.93 | 0.91x | 5 temporary arrays (one per operation) |

Checksum agreement: max relative difference 1.84e-15 across contenders (tolerance 1e-9; tanh last-ulp and summation order differ). Plan build+validate+specialize+describe+hash, median over invocations: 0.340 ms, once per plan, excluded above.

## Reading the numbers

- Native fused vs the previous boxed executor at 512x512: `plan_list` 4.742 ms vs `plan_boxed` 105.7 ms (min/min), i.e. plan_list is 22.29x faster than the boxed executor it replaced. The boxed cost was structural: a checked-arithmetic dispatch and boxed register list per op per element. The native kernel is one pass over dense f64 with the same checked arithmetic, parallel across disjoint blocks from 16,384 elements, no intermediate for any op.
- Against numpy at 512x512: `plan_ml` 1.339 ms vs numpy 2.391 ms (min/min), i.e. plan_ml is 1.79x faster than numpy; at 1024x1024 `plan_ml` 7.847 ms vs numpy 7.116 ms, i.e. 1.10x slower than numpy. Attribution: numpy runs 5 vectorized temporaries (SIMD tanh, single thread); the plan kernel runs one fused pass, op by op over cache blocks (pack SIMD kernels including tanh, whose bits are the ml_tanh bits), spread over the pack's worker threads, plus fixed per-run validation/encoding (below). Which side wins therefore depends on size, op mix, and how many cores are actually free on this shared VM; the table, not this paragraph, is the claim.
- Against the native `ml_*` chain (11 passes, 10 intermediate handles) at 512x512: `plan_ml` is 2.30x faster than ml_chain; against the shipped boxed `num_*` chain `plan_list` is 33.20x faster than num_chain. Fusion removes every intermediate pass and handle; that is the win this package exists for.
- Fixed per-run overhead at 64x64: validate 0.018 ms + encode 0.004 ms (min), inside every plan rep. At 16x16 `plan_ml` is 0.028 ms vs numpy 0.012 ms: below a few thousand elements the validated-plan overhead, not the kernel, is the cost, and numpy's bare expression has no equivalent. That is the declared price of a plan you can inspect, validate, and hash before it runs; it amortizes as size grows.
- `plan_row` vs `plan_list` isolates row broadcast: same math, y stored as one row. Any difference is the column indexing and the smaller input, not a different computation; the kernel difference is declared in the plan either way.

## Boundaries

- One workload shape family (6-op chain with tanh), four sizes, one shared VM. Ops with cheaper/expensive per-element math (pure add/mul vs exp/log) shift the ratios; the intermediate-count column does not move. The kernel interprets the op sequence over blocks, it does not generate code per plan: exp/log/pow ops stay scalar libm where numpy vectorizes them.
- Inputs are pre-materialized in each contender's native form (flat lists / handles / ndarrays); conversion between forms is excluded. Startup is excluded for all sides, which favors numpy most (its import is the expensive one) and is declared rather than hidden. Thread count is the pack default (CPU count capped at 8; this VM reports 4 CPUs, shared with other tenants).
- At 1024x1024 there is no plan_list contender: the output list would exceed the 1,000,000-element language list cap, so `plan_run_list` stays on the boxed executor there by design; `plan_ml` is the native path at that size (pack cap 4,194,304 elements).
- `ml_chain` needs 11 passes because the pack has no clamp (relu identity); a pack clamp would make it 6 passes and faster still. `num_chain` is measured as shipped, including its native delegates — it is not a pure boxed strawman. `plan_boxed` is the previous executor measured in the same run, not a remembered number.
- Elementwise only: no matmul/reduction claim, no GPU, f64 only, pack caps apply. Correctness evidence (exact native-vs-boxed equality on non-transcendental ops, tolerance on tanh/sigmoid whose bits are the pack ml_tanh/ml_sigmoid bits, first-error precedence, forged programs, thread/SIMD determinism) is `tests/plan_integration.py`, not this benchmark.
