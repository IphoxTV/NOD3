# Numeric package: `std/numeric.n3` over `std/ml.n3`

A serious dense-numeric surface (broadcasting, slicing,
reductions, statistics, linear algebra, special functions) built
on the ml array pack. Mini-spec L1: this file plus the header of
`std/numeric.n3`; evidence is `tests/numeric_integration.py`
(165 checks against Python `math`/`statistics` oracles, exact
known values, and algebraic properties PA=LU / QR=A / LL^T=A /
A·V=V·diag).

```nod3
import "std/numeric.n3";
fn main() -> int {
    let a: int = num_from(list(list(1,2,3),list(4,5,6)))["value"];
    let col: int = num_from(list(list(10),list(20)))["value"];
    let r: map = num_add(a, col);   // broadcasting: 2x3 + 2x1
    print(num_get(r["value"])["value"][1][2]);   // 26
    return 0;
}
```

Importing `std/numeric.n3` also imports `std/ml.n3` and
`std/sort.n3` (relative imports inside `std/`, same convention as
`std/fs.n3`), so `ml_*` and `sort_num` are available too. No
capability declaration: pure computation, no I/O, no dependency,
nothing loaded at runtime. General C11 only, like the array pack
(PE64 IR79 rejects `try_arr_*`; declared divergence, TARGETS.md).

## Contract

- Arrays are ml handles: dense row-major **f64, 2D only**, at
  least 1×1. Every `num_*` function returns a result map
  `{ok, value, error}`.
- Inputs are **never mutated and never closed** by this module;
  array results are new handles the caller closes with
  `num_close`/`ml_close`. Operations create at most the handle(s)
  they return (internal temporaries are boxed row lists), so
  loops do not leak against the 64-live-array budget — verified
  by a 300-iteration loop in the test.
- **Determinism**: no randomness. Reductions sum in a fixed
  declared order — ascending index along the axis, row-major for
  axis=2; variance/covariance are two-pass (mean, then central
  moments ascending). Same input, same bits, every run.
- **No inf/nan, ever**: division by zero is `division_by_zero`,
  domain violations are `domain_error`, and overflow that would
  produce a non-finite f64 is `non_finite_result`, checked before
  the arithmetic that would overflow (the language itself errors
  on non-finite results; this package turns the reachable cases
  into defined result errors instead).

## Surface

Creation/inspection: `num_from`, `num_get`, `num_shape`,
`num_close`, `num_zeros`, `num_ones`, `num_fill` (ml delegates),
`num_eye(n)`, `num_diag(a)` (vector → diagonal matrix, matrix →
column vector of the diagonal), `num_linspace(start,stop,n)`
(column, endpoints included, last point exactly `stop`,
n=1 → `[[start]]`), `num_arange(start,stop,step)` (column,
half-open, count = ceil((stop−start)/step − 1e-9)).

Elementwise: `num_broadcast(op,a,b)` with op in
`"add"|"sub"|"mul"|"div"|"pow"`, plus `num_add/sub/mul/div/pow`.
General 2D broadcasting: each dimension must match or be 1
(1×N, N×1, 1×1 scalar array). `num_scale`/`num_shift` are the
scalar forms. Unary: `num_neg/abs/square/reciprocal/sqrt/exp/
log/log10/tanh/sigmoid/softplus/gelu/erf/gamma/lgamma/
bessel_j0/bessel_j1`, `num_pow_scalar(a,p)`, `num_clip(a,lo,hi)`,
`num_allclose(a,b,atol)` → result bool (same shape required).
`num_matmul`, `num_transpose`, `num_dot` delegate to ml (matmul
keeps its declared FMA accumulation, docs/ml.md).

Slicing/joining: `num_slice(a,r0,r1,c0,c1,rstep,cstep)` half-open
block with positive steps — no negative indices, no clamping;
`num_rows/num_cols/num_row/num_col`; `num_reshape` (row-major,
exact element count), `num_flatten` (column vector),
`num_concat_h/v`, `num_tile(a,reps_r,reps_c)`.

Reductions/statistics. Axis convention everywhere: `0` = per
column (1×cols), `1` = per row (rows×1), `2` = all elements
(1×1, row-major). Results are handles even for axis=2.
`num_sum/mean/prod/min/max/argmin/argmax_axis` (arg* = first
occurrence on ties; axis=2 gives the flat row-major index),
`num_var/std_axis(a,axis,ddof)` (ddof explicit: 0 population,
1 sample), `num_median_axis`, `num_quantile_axis(a,axis,q)`
(linear interpolation, type 7 = numpy default),
`num_skewness_axis` / `num_kurtosis_axis` (population moment
ratios, kurtosis is excess; computed on scale-normalized data so
moments cannot overflow), `num_cumsum_axis` / `num_diff_axis`
(axis 0/1 only). `num_cov(a,ddof)` / `num_corr(a)` treat rows as
observations, columns as variables. `num_histogram(a,bins)` →
`{counts, edges}` handles, equal-width over [min,max], last bin
includes max, constant data expands to [v−0.5, v+0.5].

Linear algebra: `num_solve(a,b)` (Gauss, partial pivoting, b may
be n×k), `num_inv`, `num_det` (result num; singular within
tolerance → exactly 0), `num_lu` → `{l,u,p}` with PA=LU,
`num_qr` → thin `{q,r}` by Householder (m≥n; rank-deficient A
still factorizes with a zero R diagonal), `num_lstsq(a,b)`
(m≥n, via QR — not normal equations; no minimum-norm fallback),
`num_cholesky` (A=LL^T), `num_eig_sym` → `{values, vectors}`
(cyclic Jacobi; values descending, vector columns unit-norm,
sign-fixed so the largest-|component| entry is positive),
`num_rank`, `num_trace`, `num_norm_p(a,p)` (p≥1, all elements as
one vector — **not** an induced matrix norm; max-scaled against
overflow), `num_norm_inf` (max |element|), `num_norm_fro`,
`num_outer`, `num_cross` (length-3 vectors → 3×1).

Scalar specials (result num): `num_sigmoid_scalar` (stable
branch), `num_softplus_scalar`, `num_gelu_scalar`,
`num_tanh_scalar`, `num_erf_scalar`, `num_gamma_scalar`,
`num_lgamma_scalar`, `num_beta_scalar(x,y)` (x,y>0),
`num_bessel_j0/j1_scalar`, `num_log1p_scalar`,
`num_expm1_scalar`, `num_atan/asin/acos_scalar`,
`num_sinh/cosh_scalar`. Plain names without `_scalar` are the
array versions where both exist.

## Errors

Defined names, never aborts for the cases above:
`invalid_shape` (empty/non-square/wrong-rank shape, slice out of
range, empty arange), `invalid_data` and `invalid_handle`
(from ml), `dimension_mismatch` (broadcast/concat/reshape/b
shapes), `invalid_argument` (unknown op, bad axis/step/ddof<0/
q∉[0,1]/bins<1/p<1, non-symmetric input to cholesky/eig_sym),
`domain_error` (sqrt/log of ≤0 as applicable, gamma poles,
beta x or y ≤0, asin/acos outside [−1,1], negative base to
non-integer power), `division_by_zero` (including 0^negative and
reciprocal of 0), `singular_matrix`, `not_positive_definite`,
`degenerate_input` (n−ddof≤0, constant column in corr, constant
data in skewness/kurtosis), `non_finite_result`,
`array_too_large`, `array_memory_budget` / `too_many_arrays`
(from the pack).

Singularity tolerance, where used: pivot ≤ scale·n·eps with
scale = max |a_ij|, eps = 2.22e-16 (lstsq: R diagonal ≤
scale·max(m,n)·eps; rank likewise). Symmetry for
cholesky/eig_sym: |a_ij−a_ji| ≤ 1e-9·scale.

## Accuracy (declared, measured in the test)

- erf: Maclaurin series |x|≤2.2, continued fraction for
  erfc beyond; |x|≥6 saturates to ±1 (exact in f64). Error
  ≲1e-14 vs `math.erf` on the test grid.
- gamma/lgamma: Lanczos g=7, reflection for x<0.5; relative
  error ≲1e-13 on the test grid. Poles are `domain_error`;
  x>171.63 is `non_finite_result`; negative x below −1e6 is
  `domain_error` (sin(πx) is meaningless in f64 there).
- beta: exp of lgamma combination; arguments whose lgamma
  values overflow the combination return `non_finite_result`
  even if the beta value itself would be finite.
- gelu: **tanh approximation**, declared — max abs error vs the
  exact erf form ≈1.5e-3 (test asserts ≤2e-3); saturates
  outside [−10,10].
- Bessel J0/J1: power series |x|≤12, Hankel asymptotic (15
  terms) beyond; abs error <1e-11 everywhere on the test grid
  (worst near the crossover), vs tabulated values.
- sigmoid/softplus/tanh: stable branches, no overflow at
  |x|=100…1e308-scale inputs; softplus returns x for x>20 and
  exp(x) for x<−30.
- Linalg: partial pivoting / Householder / Jacobi are backward
  stable for the small/medium dense matrices this targets;
  the test checks residuals (PA−LU, QR−A, A·V−V·diag) at 1e-11.

## Honest boundaries

- 2D f64 only. No sparse, no complex, no autograd, no GPU, no
  SVD (hence no cond/pinv/minimum-norm lstsq), no FFT, no
  random distributions (ml_rand exists in ml.n3; this package
  adds no randomness).
- Most operations run over boxed row lists (`ml_get` copies):
  O(n) or O(n³) with a large constant. Right for small/medium
  matrices and for correctness-critical code; `num_matmul` is
  the fast path, elementwise/reduction ops are not BLAS-class.
  There is no claim against numpy/scipy performance — none was
  measured for this package.
- Pack bounds apply: ≤64 live arrays, ≤4,194,304 elements per
  array, ≤8,388,608 live elements total. Result-size checks
  return `array_too_large` before allocating where the size is
  known up front (tile/concat/broadcast/eye/diag/linspace/
  arange/histogram/cov/outer).
- Mean is sequential-sum/n: a mean of huge same-sign values can
  return `non_finite_result` from the sum even though the mean
  itself is finite. Declared order beats silent rescaling.
- `num_lu` on singular A is `singular_matrix` (the factorization
  does not complete), unlike LAPACK getrf. `num_qr`/`num_lstsq`
  require m≥n. Determinant underflow to 0 for tiny pivots is
  possible and not distinguished from singularity.
- Extreme magnitudes (≈1e308) in intermediate linalg steps are
  checked where the operation is a single mul/add/div; a few
  composite steps (e.g. Jacobi rotation entries, already
  scale-normalized) rely on that normalization rather than
  per-step checks.
