# Blocco C perf: fib / closure / matmul vs local BLAS

Measured 2026-12-13 on the shared VM (4 vCPU visible, load ~3 at
start, other agents running): absolute times are inflated and
medians are noisy, so contenders were interleaved round-robin and
the headline is the best round's minimum. Reproduce:
`python3 bench/blocco_c_perf/bench.py --rounds 3` (results of every
contender verified: fib value, closure count, matmul c[0][0]).

## fib(28), process wall, startup included

| Contender | min | median |
|---|---|---|
| NOD3 exe | 3.08 ms | 3.60 ms |
| C -O2, same algorithm | 1.91 ms | 2.10 ms |
| Python 3 | 103 ms | 108 ms |
| Node | 130 ms | 237 ms (startup/JIT dominates) |

NOD3 is ~1.6x the equivalent C and ~33x faster than Python on
this shape. It is close to C, not faster than C.

## Closure counter, 5M calls through a captured mutable variable

| Contender | min | median | per call (min) |
|---|---|---|---|
| NOD3 | 644 ms | 970 ms | ~129 ns |
| Python closure | 838 ms | 896 ms | ~168 ns |
| Node closure | 100 ms | 116 ms | ~20 ns |
| C function pointer | 12.5 ms | 17.3 ms | ~2.5 ns |

Declared boundaries: the C row is a floor, not a closure (no
capture, no boxed values, no arity/type checks). The honest
reading is: NOD3 closure calls are ~1.3x faster than Python's and
~6.4x slower than Node's JIT on this micro-shape. The cost is
architectural - a captured mutable variable is boxed in a list and
every access goes through list get/set + type check, and each call
pays dispatch + frame enter/roots. Fixing it means a different
capture representation in both backends (General + PE64), which
was **not** done in this block; no number here should be read as
"closures are fast", only as measured.

## Matmul f64, in-process reps, c[0][0] cross-checked identical

Local BLAS reality check first: this machine's BLAS is the system
**reference (netlib) BLAS** (`libblas.so.3`, numpy 1.26.4 links
it, single-threaded). It is not OpenBLAS/MKL. Beating it by 10x
says the NOD3 packed kernel is real; it says nothing about a tuned
BLAS, which would be expected to reach far higher GFLOPS and win.
No tuned BLAS is installed here, so no such number is claimed.

512x512x512 (0.268 GFLOP):

| Contender | min | GFLOPS |
|---|---|---|
| NOD3 pack t=1 | 8.61 ms | 31.2 |
| NOD3 pack t=4 | 2.72 ms | 98.9 |
| numpy @ (reference BLAS) | 88.2 ms | 3.0 |
| cblas_dgemm direct (same BLAS, row-major) | 189 ms (best of 2 interleaved rounds; medians far worse under load) | 1.4 |

1024x1024x1024 (2.147 GFLOP):

| Contender | min | GFLOPS |
|---|---|---|
| NOD3 pack t=1 | 90.8 ms | 23.7 |
| NOD3 pack t=4 | 81.4 ms | 26.4 (thread scaling poor at this size under VM load; 512 scaled ~3.2x) |
| numpy @ (reference BLAS) | 1144 ms | 1.9 |
| cblas_dgemm direct | 1774 ms (best round) | 1.2 |

So against the BLAS actually available locally, NOD3 matmul is
~10-13x faster single-threaded (numpy comparison, same data,
c[0][0] identical to all printed digits). The remaining honest
gap is versus a tuned BLAS that is not present to measure.
