# NOD3 vs Julia's home turf: four measurable advantages (bench/julia)

Machine: AMD EPYC 9D25 126-Core Processor, 4 CPUs, Linux-7.0.0-56-generic-x86_64-with-glibc2.39; loadavg at start [3.61, 1.43, 0.54], at end [2.53, 1.45, 0.59] (shared VM: other work was running; startup uses interleaved rounds; contention only adds time, so the min is the comparable number and medians can invert between near-equal contenders). Python 3.12.3, numpy 1.26.4, gcc (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0.

**Julia is not installed in this environment (`shutil.which('julia')` = None), so this report contains no Julia timing or size figure and claims none.** The comparisons measured here are against python3 / python+numpy / C references and against the structural properties (declared intent, budgets, audit, fixed reduction order) that are the actual claimed advantages. Reproduce: `python3 bench/julia/run.py`.

## 1. Bit-identical determinism across threads/SIMD/matmul path

`determinism.n3`: matmul 160x160@160x128 (all 20480 outputs bit-encoded), tanh(add(mul(d,d),d)) elementwise (all outputs), 512x256 elementwise + colsum/rowsum + sum/mean/std/norm, dot over 131072. `print`/`str` are `%.15g` (LLM_SPEC_CORE.md), which can hide last-ulp differences, so the program prints an exact sign/exponent/52-bit-mantissa encoding (two 26-bit halves, exact power-of-two scaling) of every output element; the harness sha256's the whole stdout. Knobs are the real ones from `include/nod3_pack_array.h`: `NOD3_THREADS`, `NOD3_SIMD=off|avx2` (unset = CPU-detected, here AVX-512+FMA), `NOD3_MATMUL=simple|packed`.

| threads | SIMD | matmul | stdout bytes | sha256 |
|---|---|---|---|---|
| 1 | off | simple | 947813 | `ff284c7e0e2dcf45…` |
| 1 | off | packed | 947813 | `ff284c7e0e2dcf45…` |
| 1 | avx2 | simple | 947813 | `ff284c7e0e2dcf45…` |
| 1 | avx2 | packed | 947813 | `ff284c7e0e2dcf45…` |
| 1 | on | simple | 947813 | `ff284c7e0e2dcf45…` |
| 1 | on | packed | 947813 | `ff284c7e0e2dcf45…` |
| 2 | off | simple | 947813 | `ff284c7e0e2dcf45…` |
| 2 | off | packed | 947813 | `ff284c7e0e2dcf45…` |
| 2 | avx2 | simple | 947813 | `ff284c7e0e2dcf45…` |
| 2 | avx2 | packed | 947813 | `ff284c7e0e2dcf45…` |
| 2 | on | simple | 947813 | `ff284c7e0e2dcf45…` |
| 2 | on | packed | 947813 | `ff284c7e0e2dcf45…` |
| 4 | off | simple | 947813 | `ff284c7e0e2dcf45…` |
| 4 | off | packed | 947813 | `ff284c7e0e2dcf45…` |
| 4 | avx2 | simple | 947813 | `ff284c7e0e2dcf45…` |
| 4 | avx2 | packed | 947813 | `ff284c7e0e2dcf45…` |
| 4 | on | simple | 947813 | `ff284c7e0e2dcf45…` |
| 4 | on | packed | 947813 | `ff284c7e0e2dcf45…` |

Distinct stdout hashes over 18 configurations: **1** (all identical: True). In-program summary hash line: `summary_sha256 91c49cb64eb314a575e91cca6b15780feaae8a8580d97bd3eabbf7304ae0c1b9`.

Attribution: disjoint output tiles per thread, matmul accumulation `fma(a[i][k], b[k][j], acc)` with k ascending on every path, and a fixed 16384-element block / 8-lane reduction decomposition (`include/nod3_pack_array.h`, `docs/ml.md`) — threads decide who computes a block, never the arithmetic. Boundaries: measured on this one x86-64 machine; the bit encoding maps -0.0 and +0.0 to the same code (no -0.0 arises from these inputs); NOD3_SIMD=off + NOD3_MATMUL=packed falls back to the simple kernel (packed microkernel requires SIMD+FMA, include/nod3_pack_array.h), so that cell does not exercise the packed path; packed is exercised in the avx2/on cells.

## 2. Startup and distribution

Interleaved rotating-order rounds: 2 warmup + 21 measured per contender, wall clock of the whole process. Numeric work: 256x256 @ 256x128 pattern matmul + sum (8,388,608 MACs), same shape both sides. Peak RSS is the median of 5 `wait4` `ru_maxrss` values measured via a tiny C helper (from Python it would inherit this process's own peak across fork+exec); the helper floor on `/bin/true` is 1256 KiB, so small-executable RSS values are upper bounds.

| contender | min ms | median ms | p90 ms | peak RSS KiB | output |
|---|---|---|---|---|---|
| nod3_hello | 1.33 | 2.57 | 3.88 | 1496 | `hello` |
| nod3_numeric | 4.22 | 5.86 | 56.81 | 5432 | `-43240.9482410459` |
| c_hello_gcc_o2 | 0.95 | 1.59 | 2.94 | 1376 | `hello` |
| python3_c_hello | 25.73 | 80.30 | 87.65 | 10236 | `hello` |
| python3_c_pass | 25.78 | 78.65 | 99.90 | 10220 | `` |
| python_numpy_numeric | 313.19 | 402.30 | 499.93 | 33920 | `-43240.94824104588` |

Sizes: nod3 hello exe 26184 B, nod3 numeric exe 138888 B, C hello 15960 B, python binary (realpath) 8020928 B, numpy package 34374538 B in 1191 files. The python figure understates a python+numpy distribution: it excludes the standard library and shared libraries. `ldd` nod3 numeric: `linux-vdso.so.1 (0x000078171e437000); libm.so.6 => /lib/x86_64-linux-gnu/libm.so.6 (0x000078171e2f7000); libc.so.6 => /lib/x86_64-linux-gnu/libc.so.6 (0x000078171e0e4000); /lib64/ld-linux-x86-64.so.2 (0x000078171e439000)`.

Attribution: a NOD3 program is a native executable; there is no interpreter or package import between exec and the computation, and the array pack is included only when a `try_arr_*` builtin is used (hello vs numeric exe size above). Boundary: the numeric sums can differ in the last ulps between NOD3's declared FMA accumulation and numpy/BLAS accumulation — this section measures time to first result at equal shape/work, not bit identity; and numpy here links the system BLAS named `blas` (see `numpy.show_config()`), not a tuned BLAS claim either way.

## 3. Budget / permission / audit around numeric work

`examples/general/numeric_agent.n3` declares `intent agent, time_ms 5000, ops 2000000, memory_kb 16384, output_bytes 4096, seed 42` and `capabilities file_write "out"` — nothing else — then runs a 256x256@256x128 matmul pipeline, tanh, reductions, OLS and k-means, and writes `out/report.txt`.

- Supervised run (`tools/nod3_agent.py run`): exit 0, quotas {'cpu_seconds': 6, 'memory_mb': 144, 'file_mb': 16, 'wall_seconds': 15.0}, audit events `[{"seq": 0, "op": "agent_init", "time_ms": 5000, "ops": 2000000, "memory_kb": 16384, "output_bytes": 4096, "seed": 42}, {"seq": 1, "op": "try_mkdir", "target": "out", "ok": true}, {"seq": 2, "op": "try_write_text_atomic", "target": "out/report.txt", "ok": true}]`, final files `{"out/report.txt": {"sha256": "658ce0ffe5bf42378daffc556942d726a15fdd9888c312b13a7a3e6fb1347032", "bytes": 248}}`.
- Replay: exit 0, `{"replay": "identical", "exit": 0, "audit_events": 3}`.
- Report written:

```
numeric_agent report
matmul_shape=256x128
matmul_sum=-43240.948241
matmul_mean=-1.319609
matmul_std=8.903433
matmul_norm=1629.299561
tanh_sum=-1765.033715
linreg_slope=2.499461
linreg_intercept=-0.990749
linreg_r2=0.999937
kmeans_inertia=12.159249
```
- Hostile literal `../escape.txt` under `file_write "out"`: check exit 1 (['[NOD3 General] ERROR /tmp/nod3-julia-bench-mxd9jw96/hostile_literal.n3:3:55: intent violation: literal path ../escape.txt is outside declared file_write roots repair:{"action":"move_path_under_root","kind":"file_write"} near \'"../escape.txt"\'']).
- Hostile dynamic path `../escape.txt` (argv): {'exit': 0, 'stdout': ['false capability_denied'], 'escape_created': False}.
- Ops budget (example source with ops 2000000 -> 1000): exit 2, `['[NOD3 runtime] budget_exceeded:ops repair:{"action":"raise_budget","budget":"ops"}']`.
- Time budget (`time_ms 50`, `sleep_ms(5000)`): exit 2, `['[NOD3 runtime] budget_exceeded:time_ms repair:{"action":"raise_budget","budget":"time_ms"}']`.
- **Memory boundary (measured):** with the minimum `memory_kb 256` budget, a 1024x1024 pack array (8388608 B of f64) was created and summed successfully: exit 0, stdout `['pack_sum 518880.154639175', 'memory_used 698']`. So `memory_kb` / `memory_used()` do **not** count pack buffers — they live outside the GC heap (`docs/ml.md` declares this). What bounds them is the pack's own cap, probed next: `['too_large false array_too_large', 'live_total false array_memory_budget', 'sums 2075522.84536082 2075522.84536082']` (per-array 4,194,304 elements, 8,388,608 live elements = 64 MiB). The supervising runner's OS quota is also not tight here: `memory_mb = memory_kb/1024 + 128` MiB of address space (`tools/nod3_agent.py`), so a small `memory_kb` must not be read as a small process-memory bound for pack programs.
- Ops boundary: ops ticks are statement boundaries, so one `ml_matmul` statement (8,388,608 MACs in the example) is not ops-ticked internally; it is bounded by the pack caps and by the time-budget check at the next tick (`docs/agent.md`).

## 4. Lean generation spec

`LLM_SPEC_CORE.md` 4343 B + `docs/ml.md` 8329 B = **12672 B**, i.e. about **3168 tokens estimated as bytes/4** (declared estimate, not a tokenizer count). `docs/numeric.md` does not exist (9579); the full `LLM_SPEC.md` is 14421 B for scale. Three numeric programs written restricting the API to core+mini-spec (`bench/julia/spec_programs/`):

| program | bytes | first check (authoring session) | check now | output correct |
|---|---|---|---|---|
| spec1_matmul_stats.n3 | 460 | pass (attempts 1) | exit 0 | True |
| spec2_linreg_dot.n3 | 431 | pass (attempts 1) | exit 0 | True |
| spec3_elementwise_reduce.n3 | 588 | fail (attempts 2) | exit 0 | True |

spec3_elementwise_reduce.n3 first-shot failure, honestly: static type mismatch: expected int, got map (nested ml_shift(ml_scale(a, 3), -1) forgot the inner ["value"] unwrap); fix: one-token edit: ml_scale(a, 3)["value"].

Boundary: written by the same Muse session as this bench, restricting the API used to LLM_SPEC_CORE.md + docs/ml.md; not an independent fresh-context generation trial. The 2/3 first-shot figure is an authoring-session record, not a measured generation benchmark.

