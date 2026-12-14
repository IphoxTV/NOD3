# NOD3 vs Julia official numbers — distance on Julia's home turf

Julia figures: official JuliaLang/Microbenchmarks, Julia 1.13.3,
AMD EPYC 9V45, single-thread, best-of-15, compile excluded
(bench/julia/JULIA-OFFICIAL.md, sources cited there).
NOD3 figures: this VM, AMD EPYC 9D25 4 CPUs shared,
NOD3_THREADS=1, min of 9 interleaved whole-process runs incl.
startup, bench/julia/micro/run.py (results.json; CPU throttling
makes medians bimodal, mins are the signal). Annotated and
unannotated variants generate identical C for these loops
(typed-local inference, blocco B), so their mins differ only by
layout/noise.
Different hardware/method: ratios to each side's own C are the
comparable signal, not absolute ms. No Julia installed here.

| task | Julia/C (official) | NOD3/C (local) | reading |
|---|---:|---:|---|
| fib(20) x200 | 3.45x | 2.03x unannotated / 2.02x annotated (9.55/9.51 vs 4.70 ms min) | ahead of band; accumulator/counter inferred int |
| pi_sum loop | 1.00x | 1.08x unannotated / 1.03x annotated (18.99/18.25 vs 17.66 ms min) | near; untyped boxed was 16x, inference removes the annotation contract |
| scalar loop (acc+i)%1e9+7 x20M | no official micro | 0.87x unannotated / 1.07x annotated vs C min (324/400 vs 373 ms) | same band; ann/unann gap is layout noise, generated C identical |
| matmul 1000x1000 | 0.79x (BLAS) | 9.9 GFLOPS 1-thread (201.9 ms min, 2 GFLOP); naive C 778 ms | Julia number is OpenBLAS multithread-capable; ours is own kernel 1-thread. Not same claim |
| startup | 22.7 ms bare / ~67 ms ttfx table (perf.julialang.org, hw undeclared) | 1.33 ms hello, 4.22 ms numeric first result | ahead, different hw |
| elementwise sigmoid/tanh 1M | no official micro | 1.475/1.833 ms, ahead of numpy 2.217/2.050 local (bench/kernel) | kernel gap closed locally |
| fused chain | broadcasting fusion is Julia core | plan-as-data 1.4x vs num chain, 67x behind numpy boxed loop (bench/plan) | honest loss: plan is inspectable/auditable, not throughput yet |

Distance summary: on scalar loops and fib we are in Julia's band
relative to C; on matmul/BLAS and fused broadcasting throughput
Julia (via OpenBLAS + JIT fusion) remains ahead; on startup,
distribution, determinism contract, budget/audit we are ahead.
Next levers named: fused plan lowered to pack kernel (one native
pass), matmul blocking vs tuned BLAS measure. Typed-local
inference landed (blocco B): pi_sum/fib/loop speed no longer
needs annotations; boxed initializers, parameters and
closure-captured vars remain uninferred by design.
