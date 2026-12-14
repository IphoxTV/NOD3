# ML / data science (M14 Blocco C): `std/ml.n3` + array pack

Dense numeric arrays and a small, honest ML surface. No numpy, no
BLAS, no vendored anything, nothing loaded at runtime: the pack
(`include/nod3_pack_array.h`, included only when a program uses a
`try_arr_*` builtin) is our own portable C11 over one contiguous
`double` buffer per array. A NOD3 list element is a boxed value and
every arithmetic step goes through the dynamic dispatcher, so
list-based matmul is Python-class slow; here only handles (ints)
and small result maps cross into the language.

```nod3
import "std/ml.n3";
fn main() -> int {
    let a: int = ml_from(list(list(1, 2), list(3, 4)))["value"];
    let b: int = ml_from(list(list(5, 6), list(7, 8)))["value"];
    let c: int = ml_matmul(a, b)["value"];
    print(ml_get(c)["value"][0][0]);   // 19
    return 0;
}
```

No capability declaration is needed: this is pure computation on
data the program already holds. It opens nothing and talks to
nobody, so — unlike `native`/`graphics` — there is no outward act
to declare. The resource bound is explicit instead (below).

## Surface

Every function returns a result map `{ok, value, error}`. Arrays
are immutable: each operation returns a **new handle** and leaves
its inputs untouched. Close handles with `ml_close` when done;
handles are generation-tagged, so use-after-close and forged
handles are `invalid_handle`, never a crash.

- Create: `ml_from(list of row lists)`, `ml_fill(r,c,v)`,
  `ml_zeros`, `ml_ones`, `ml_pattern(r,c)` (deterministic
  `((index % 97) / 97)`, for benchmarks/tests),
  `ml_rand(r,c,seed,scale)` (deterministic Park-Miller LCG,
  uniform in `[-scale/2, scale/2)`).
- Binary: `ml_add`, `ml_sub`, `ml_mul` (elementwise),
  `ml_matmul`, `ml_add_row` (1×cols broadcast), `ml_dot`
  (vectors, result num).
- Unary: `ml_transpose`, `ml_scale(a,s)`, `ml_shift(a,s)`,
  `ml_relu`, `ml_sigmoid`, `ml_tanh`, `ml_softmax_rows`
  (numerically stable; sigmoid/tanh/softmax use the pack's own
  vectorized exp, <=3/5 ulp vs libm measured, bit-identical
  across thread/SIMD levels), `ml_zscore` (per column, population std,
  constant column → 0), `ml_normalize_rows` (L2, zero row stays
  zero), `ml_colsum`, `ml_rowsum`.
- Reduce/inspect: `ml_sum`, `ml_mean`, `ml_std` (population),
  `ml_min`, `ml_max`, `ml_norm` (Frobenius), `ml_shape` →
  `{rows, cols, elems}`, `ml_get` → list of row lists (boxed copy;
  for small results — doing this in a hot loop defeats the pack).
- Models: `ml_linreg(xs, ys)` → `{slope, intercept, r2}` (OLS;
  `degenerate_input` if x is constant);
  `ml_kmeans(data, k, iters)` → `{centroids, labels, inertia}`
  (Lloyd, deterministic init rows `floor(i*n/k)`, distances via
  one matmul per round, assignment over the boxed copy — small/
  medium data);
  `ml_mlp_train(x, y, hidden, epochs, lr, seed)` → model
  `{w1, b1, w2, b2, loss_first, loss_last}` (two-layer sigmoid
  MLP, full-batch gradient descent on MSE, y in [0,1]);
  `ml_mlp_predict(model, x)` → output activations handle.

Example: `examples/general/ml_demo.n3` trains an MLP on 240
XOR-quadrant points (loss 0.256 → 0.045, accuracy 233/240),
fits a noisy line (slope 2.495 vs true 2.5, r² 0.9997) and
clusters three blobs. Deterministic on every machine.

## Errors and bounds

Defined errors, never aborts: `invalid_shape`, `invalid_data`
(non-numeric/non-finite element, wrong flat length),
`dimension_mismatch`, `invalid_handle`, `invalid_op`,
`invalid_scalar`, `non_finite_result` (overflow in an operation —
inf/nan never appear silently, same rule as the language),
`array_too_large`, `array_memory_budget`, `too_many_arrays`,
`out_of_memory`.

Bounds: at most 64 live arrays, 4,194,304 elements (32 MiB) per
array, 8,388,608 live elements (64 MiB) across all arrays — the
same order as the language heap budget. Array buffers live
outside the GC heap (like the graphics framebuffer) but inside
this declared budget; `memory_used()` does not count them.

## Matmul semantics and kernel (Fronte F, 2026-12-13)

Declared accumulation, on every path and machine:
`acc = fma(a[i][k], b[k][j], acc)` with k ascending from +0 --
one rounding per step instead of two. The scalar fallback calls
`fma()` (correctly rounded even in software libm), the AVX2 /
AVX-512 clones use hardware FMA (runtime-detected; AVX2 without
FMA, or `NOD3_SIMD=off`, runs the scalar loop -- bit-identical,
slower), and large shapes run a packed register-blocked
microkernel (A/B packed once into MCxKC / KCxNC panels,
zero-padded edges; 8x16 accumulator tile in zmm registers on
AVX-512, 6x8 in ymm on AVX2, held across the whole k range;
disjoint output tiles across threads). Bits therefore do not
depend on thread count, SIMD level, blocking, packing, or
`NOD3_MATMUL=simple|packed` (path-forcing knob for A/B evidence;
auto picks packed when the shape amortizes packing: dims >= 32,
>= 4M multiply-accumulates, enough reuse; transient scratch
capped at 64 MiB, allocation failure falls back to the simple
kernel -- never an error). Versus a naive mul-then-add loop the
results differ only in the last ulps: measured max relative
difference <= 4.4e-16 on the test shapes, declared bound
`4*k*eps`. This is a semantics change from the pre-Fronte-F
mul+add accumulation (hashes of matmul results changed; every
other operation is bit-identical, verified against the backup).
All other kernels keep separate mul/add and their old bits.

## Measured advantage (local Linux, `bench/sistema_ml/bench_matmul.py`)

Interleaved A/B in one session (baseline = pre-Fronte-F headers
from backup, same harness), min over reps, best of 3 rounds;
shared 4-vCPU EPYC VM (AVX-512+FMA), so medians run far above
mins under contention -- mins are the comparable numbers.
Allocation of the fresh result handle included (pack semantics);
packing included. numpy 1.26.4 here links the system *reference*
BLAS (netlib, single-threaded): it is not a tuned BLAS and the
comparison must not be read as "beats BLAS".

| matmul | baseline t=4 | now t=1 | now t=4 | numpy (ref BLAS) |
|---|---|---|---|---|
| 256x256x256 | 2.92 ms (11.5 GFLOPS) | 1.25 ms (26.8) | 0.72 ms (46.8) | 11.9 ms (2.8) |
| 512x512x512 | 30.6 ms (8.8) | 7.77 ms (34.6) | 3.54 ms (75.9) | 114.9 ms (2.3) |
| 1024x1024x1024 | 506.8 ms (4.2) | 58.3 ms (36.8) | 23.5 ms (91.4) | 725.8 ms (3.0) |
| 1024x64x512 | 5.79 ms (11.6) | 1.80 ms (37.2) | 1.19 ms (56.6) | 21.6 ms (3.1) |
| 64x1024x64 | 0.64 ms (13.2) | 0.28 ms (29.8) | 0.22 ms (39.0) | 2.31 ms (3.6) |

Attribution (profile before): the old kernel was load/store-
bound -- C tile in memory reloaded/restored every k step, B
re-streamed per 4-row tile, no FMA; SIMD level barely mattered
(512 single-thread: scalar 3.5, AVX2 3.2 GFLOPS). Register
blocking + packing + FMA is the whole gain (512: 8.6x at t=4,
1024: 21x, 256: 4.1x vs baseline same session).

Honest boundary vs a tuned BLAS (OpenBLAS/MKL, not present in
this environment, so not measured here): single-thread we reach
~35-37 GFLOPS on this VM; a tuned BLAS on the same core would
typically reach a higher fraction of the FMA peak (better
prefetch/scheduling, huge-shape blocking, f32 paths we do not
have). We are now in BLAS's performance class instead of 10x
below it; claiming parity would need the measurement, on a
machine that has one. The dependency-free comparison remains
pure Python (~70x at 256, earlier bench). Tiny-model training
still loses to pure Python: ~30 pack operations per epoch on
4x8 matrices is all overhead.

## Limits / what this is not

- f64 only. No f32/int8, no sparse, no tensors beyond 2-D, no
  broadcasting beyond `add_row`, no autograd (the MLP's gradients
  are hand-derived in `std/ml.n3`), no GPU. Threads/SIMD: Leva1
  deterministic parallelism (docs/leve-parallel.md) plus the
  Fronte F matmul kernel above; `NOD3_THREADS`, `NOD3_SIMD`,
  `NOD3_MATMUL` knobs cannot change results.
- No plotting, no dataframe, no CSV-to-array shortcut (parse with
  `std/csv.n3`, convert with `ml_from`).
- Both backends since Fronte C (2026-12-13): PE64 IR79 emits the
  six `try_arr_*` builtins from the same freestanding pack blob
  as SQLite (pure computation, nothing loaded); parity cases
  `std_ml_pack` and `ml_ops_errors` are `identical` in the
  74-case manifest, PE64 arm emulator-verified only, real
  Windows not yet verified.
- Windows/macOS: pure C11 + libm, expected to work, **not yet
  evidenced there** (local Linux only in this block).
