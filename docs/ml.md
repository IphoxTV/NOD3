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
  (numerically stable), `ml_zscore` (per column, population std,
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

## Measured advantage (local Linux, `bench/m14_blocco_c_bench.py`)

In-process medians; compile time (~3 s for the bench program,
mostly the C compiler on the runtime header) reported separately
by the bench script, not hidden in the numbers. numpy 1.26.4 was
present in this environment and is compared, not installed.

| Workload | NOD3 | Python pure | numpy |
|---|---|---|---|
| matmul 256×256 | ~10–12 ms | ~810 ms (~70×) | ~13 ms |
| matmul 512×512 | ~78–93 ms | (not run, ~30 s) | ~89–92 ms |
| dot 1,000,000 | ~1.1 ms | ~60 ms (~54×) | ~1.1 ms |
| MLP train 240 pts, h=8, 800 ep | ~318 ms | ~1062 ms (~3.3×) | — |
| MLP train XOR 4 pts, h=8, 2000 ep | ~176–199 ms | ~51 ms (**3.5× slower**) | — |

Honest reading: dense ops are numpy-class on this machine (this
numpy build's matmul is not a tuned multithreaded BLAS — on a
machine with one, numpy matmul will win, and that is declared,
not hidden). The real advantage is vs pure Python, which is the
dependency-free comparison. Tiny-model training loses to pure
Python: ~30 pack operations per epoch on 4×8 matrices is all
overhead. The advantage appears when the matrices are big enough
to amortize a call, which is exactly the demo-size row.

## Limits / what this is not

- f64 only. No f32/int8, no sparse, no tensors beyond 2-D, no
  broadcasting beyond `add_row`, no autograd (the MLP's gradients
  are hand-derived in `std/ml.n3`), no GPU, no threads.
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
