#!/usr/bin/env python3
"""Integration tests for std/numeric.n3 (docs/numeric.md).

    python3 tests/numeric_integration.py

Builds and runs one NOD3 program through tools/nod3.py that
exercises broadcasting, slicing, reductions, statistics, linear
algebra and special functions, then compares every printed value
against Python oracles (math / statistics / exact known values /
algebraic properties such as PA=LU, QR=A, LL^T=A, A V = V diag).

Declared tolerances: general 1e-12 (abs/rel combined),
erf/gamma/lgamma/beta 1e-12, Bessel 1e-10 (series region
|x|<=20 and asymptotic region alike), gelu 1e-12 against its
declared tanh approximation and 2e-3 against the exact erf form.
Bessel oracle values are tabulated constants (mpmath, 15 digits);
no numpy/scipy/mpmath dependency at test time.
Exit 0 = all checks passed.
"""
from __future__ import annotations

import math
import pathlib
import statistics
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
FAILURES: list[str] = []
CHECKS = 0


def check(name: str, ok: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    if ok:
        print(f"  ok   {name}")
    else:
        FAILURES.append(name)
        print(f"  FAIL {name} {detail}")


def close(a: float, b: float, tol: float = 1e-12) -> bool:
    return abs(a - b) <= tol * max(1.0, abs(b))


PROGRAM = r"""
import "std/numeric.n3";

fn wrap(h: int) -> map {
    var r: map = map();
    set(r, "ok", true);
    set(r, "value", h);
    set(r, "error", nil);
    return r;
}

fn peek(label: str, a: int) -> int {
    let rows: list = num_get(a)["value"];
    print("M", label, len(rows), len(rows[0]));
    var i: int = 0;
    while (i < len(rows)) {
        var j: int = 0;
        while (j < len(rows[0])) {
            print("E", label, i, j, rows[i][j]);
            j = j + 1;
        }
        i = i + 1;
    }
    return 0;
}

fn show(label: str, r: map) -> int {
    if (not r["ok"]) {
        print("X", label, r["error"]);
        return 0;
    }
    peek(label, r["value"]);
    num_close(r["value"]);
    return 0;
}

fn show_num(label: str, r: map) -> int {
    if (not r["ok"]) {
        print("X", label, r["error"]);
        return 0;
    }
    print("S", label, r["value"]);
    return 0;
}

fn show_bool(label: str, r: map) -> int {
    if (not r["ok"]) {
        print("X", label, r["error"]);
        return 0;
    }
    if (r["value"]) { print("S", label, 1); }
    else { print("S", label, 0); }
    return 0;
}

fn show_err(label: str, r: map) -> int {
    if (r["ok"]) {
        print("X", label, "OK");
        return 0;
    }
    print("X", label, r["error"]);
    return 0;
}

fn grid(label: str, xs: list, which: int) -> int {
    var i: int = 0;
    while (i < len(xs)) {
        var r: map = num_erf_scalar(xs[i]);
        if (which == 1) { r = num_gamma_scalar(xs[i]); }
        if (which == 2) { r = num_lgamma_scalar(xs[i]); }
        if (which == 3) { r = num_sigmoid_scalar(xs[i]); }
        if (which == 4) { r = num_softplus_scalar(xs[i]); }
        if (which == 5) { r = num_gelu_scalar(xs[i]); }
        if (which == 6) { r = num_bessel_j0_scalar(xs[i]); }
        if (which == 7) { r = num_bessel_j1_scalar(xs[i]); }
        if (which == 8) { r = num_log1p_scalar(xs[i]); }
        if (which == 9) { r = num_expm1_scalar(xs[i]); }
        if (which == 10) { r = num_tanh_scalar(xs[i]); }
        if (r["ok"]) { print("G", label, i, r["value"]); }
        else { print("G", label, i, "ERR", r["error"]); }
        i = i + 1;
    }
    return 0;
}

fn main() -> int {
    # --- broadcasting and elementwise ---
    let a: int = num_from(list(list(1,2,3),list(4,5,6)))["value"];
    let col: int = num_from(list(list(10),list(20)))["value"];
    let row: int = num_from(list(list(100,200,300)))["value"];
    let one: int = num_from(list(list(2)))["value"];
    show("bcast_col", num_add(a, col));
    show("bcast_row", num_sub(a, row));
    show("bcast_scalar", num_mul(a, one));
    show("bcast_div", num_div(a, row));
    let base: int = num_from(list(list(2),list(3)))["value"];
    let expo: int = num_from(list(list(0,1,2)))["value"];
    show("bcast_pow", num_pow(base, expo));
    num_close(base); num_close(expo);
    show_err("err_div_zero", num_div(a, num_zeros(1,1)["value"]));
    show_err("err_bcast_mismatch", num_add(a, num_zeros(3,3)["value"]));
    show_err("err_bad_op", num_broadcast("mod", a, a));
    show_err("err_bad_handle", num_add(999999, a));
    show("elem_exp", num_exp(num_ones(1,1)["value"]));
    let e1: int = num_from(list(list(1, 2.718281828459045)))["value"];
    show("elem_log", num_log(e1));
    show("elem_log10", num_log10(num_from(list(list(1000)))["value"]));
    let sq: int = num_from(list(list(4,9),list(-16,25)))["value"];
    show("elem_abs", num_abs(sq));
    show("elem_neg", num_neg(one));
    show("elem_square", num_square(a));
    show("elem_recip", num_reciprocal(num_from(list(list(4)))["value"]));
    show("elem_pow_scalar", num_pow_scalar(a, 2));
    show("elem_clip", num_clip(a, 2, 5));
    show_err("err_clip_range", num_clip(a, 5, 2));
    show_err("err_sqrt_neg", num_sqrt(sq));
    show_err("err_log_zero", num_log(num_zeros(1,1)["value"]));
    show_err("err_recip_zero", num_reciprocal(num_zeros(1,1)["value"]));
    let big: int = num_from(list(list(1e308)))["value"];
    show_err("err_mul_overflow", num_mul(big, one));
    show_err("err_exp_overflow",
             num_exp(num_from(list(list(1000)))["value"]));
    show_bool("allclose_true", num_allclose(a, a, 0));
    let shifted: int = num_shift(a, 1)["value"];
    show_bool("allclose_false", num_allclose(a, shifted, 0));
    num_close(shifted);
    num_close(e1); num_close(sq); num_close(big);

    # --- creation, slicing, reshaping, joining ---
    show("eye3", num_eye(3));
    show_err("err_eye0", num_eye(0));
    let vec: int = num_from(list(list(7),list(8),list(9)))["value"];
    show("diag_vec", num_diag(vec));
    show("diag_mat", num_diag(a));
    show("linspace", num_linspace(0, 1, 5));
    show("linspace1", num_linspace(3, 9, 1));
    show("arange", num_arange(0, 1, 0.3));
    show("arange_neg", num_arange(1, 0, -0.25));
    show("arange_int_ratio", num_arange(0, 1, 0.1));
    show_err("err_arange_empty", num_arange(0, 1, -1));
    show_err("err_arange_step0", num_arange(0, 1, 0));
    show("slice_step", num_slice(a, 0, 2, 0, 3, 1, 2));
    show("slice_block", num_slice(a, 1, 2, 1, 3, 1, 1));
    show("rows_1", num_rows(a, 1, 2));
    show("cols_02", num_cols(a, 0, 2));
    show("row_0", num_row(a, 0));
    show("col_2", num_col(a, 2));
    show_err("err_slice_oob", num_slice(a, 0, 3, 0, 3, 1, 1));
    show_err("err_slice_step0", num_slice(a, 0, 2, 0, 3, 0, 1));
    show_err("err_row_neg", num_row(a, -1));
    show("reshape32", num_reshape(a, 3, 2));
    show_err("err_reshape_mismatch", num_reshape(a, 4, 2));
    show("flatten", num_flatten(a));
    show("concat_h", num_concat_h(a, col));
    show("concat_v", num_concat_v(a, row));
    show_err("err_concat_h", num_concat_h(a, row));
    show_err("err_concat_v", num_concat_v(a, col));
    show("tile", num_tile(one, 2, 3));
    show_err("err_tile_reps", num_tile(a, 0, 1));
    show("transpose", num_transpose(a));
    let mm: int = num_from(list(list(1,0),list(0,1),list(1,1)))["value"];
    show("matmul", num_matmul(a, mm));
    num_close(mm);
    show_num("dot", num_dot(vec, vec));
    show("scale", num_scale(a, 10));
    show("shift", num_shift(a, -1));
    show_err("err_from_ragged",
             num_from(list(list(1,2),list(3))));

    # --- reductions and statistics ---
    let m3: int = num_from(list(list(1,2,3),list(4,5,6),
                                list(7,8,10)))["value"];
    show("sum0", num_sum_axis(m3, 0));
    show("sum1", num_sum_axis(m3, 1));
    show("sum2", num_sum_axis(m3, 2));
    show("mean0", num_mean_axis(m3, 0));
    show("mean2", num_mean_axis(m3, 2));
    show("prod1", num_prod_axis(m3, 1));
    show("min0", num_min_axis(m3, 0));
    show("max1", num_max_axis(m3, 1));
    show("argmin0", num_argmin_axis(m3, 0));
    show("argmax1", num_argmax_axis(m3, 1));
    show("argmax2", num_argmax_axis(m3, 2));
    show("var0_pop", num_var_axis(m3, 0, 0));
    show("var2_sample", num_var_axis(m3, 2, 1));
    show("std0_sample", num_std_axis(m3, 0, 1));
    show_err("err_var_ddof", num_var_axis(m3, 2, 9));
    show_err("err_axis", num_sum_axis(m3, 3));
    show("median0", num_median_axis(m3, 0));
    show("median2", num_median_axis(m3, 2));
    show("quantile25", num_quantile_axis(m3, 2, 0.25));
    show("quantile90_axis0", num_quantile_axis(m3, 0, 0.9));
    show_err("err_quantile_q", num_quantile_axis(m3, 2, 1.5));
    let skewd: int = num_from(list(list(1,1,1,2,10)))["value"];
    show("skewness", num_skewness_axis(skewd, 2));
    show("kurtosis", num_kurtosis_axis(skewd, 2));
    show("skewness_axis1", num_skewness_axis(m3, 1));
    num_close(skewd);
    show_err("err_skew_const",
             num_skewness_axis(num_ones(1,4)["value"], 2));
    show("cumsum0", num_cumsum_axis(m3, 0));
    show("cumsum1", num_cumsum_axis(m3, 1));
    show_err("err_cumsum_axis2", num_cumsum_axis(m3, 2));
    show("diff0", num_diff_axis(m3, 0));
    show("diff1", num_diff_axis(m3, 1));
    let data: int = num_from(list(list(1,2),list(2,4),
                                  list(3,5),list(4,8)))["value"];
    show("cov_sample", num_cov(data, 1));
    show("cov_pop", num_cov(data, 0));
    show("corr", num_corr(data));
    num_close(data);
    let const_col: int = num_from(list(list(1,5),list(2,5),
                                       list(3,5)))["value"];
    show_err("err_corr_const", num_corr(const_col));
    num_close(const_col);
    let hist_in: int = num_from(list(list(0,1,2,3,4,5,6,7,8,9)))["value"];
    let hist: map = num_histogram(hist_in, 5);
    show("hist_counts", wrap(hist["value"]["counts"]));
    show("hist_edges", wrap(hist["value"]["edges"]));
    num_close(hist_in);
    let hist_c: map = num_histogram(num_fill(1, 4, 3)["value"], 2);
    show("hist_const_counts", wrap(hist_c["value"]["counts"]));
    show("hist_const_edges", wrap(hist_c["value"]["edges"]));
    show_err("err_hist_bins", num_histogram(m3, 0));

    # --- linear algebra ---
    let la: int = num_from(list(list(2,1,-1),list(-3,-1,2),
                                list(-2,1,2)))["value"];
    let lb: int = num_from(list(list(8),list(-11),list(-3)))["value"];
    show("solve3", num_solve(la, lb));
    show_num("det3", num_det(la));
    show("inv3", num_inv(la));
    let lu: map = num_lu(la);
    show("lu_l", wrap(lu["value"]["l"]));
    show("lu_u", wrap(lu["value"]["u"]));
    show("lu_p", wrap(lu["value"]["p"]));
    num_close(lb);
    let sing: int = num_from(list(list(1,2),list(2,4)))["value"];
    show_num("det_singular", num_det(sing));
    show_err("err_solve_singular",
             num_solve(sing, num_ones(2,1)["value"]));
    show_err("err_inv_singular", num_inv(sing));
    show_err("err_solve_mismatch", num_solve(la, num_ones(2,1)["value"]));
    show_err("err_det_nonsquare", num_det(a));
    num_close(sing);
    let qa: int = num_from(list(list(1,2),list(3,4),
                                list(5,6),list(7,9)))["value"];
    let qr: map = num_qr(qa);
    show("qr_q", wrap(qr["value"]["q"]));
    show("qr_r", wrap(qr["value"]["r"]));
    num_close(qa);
    show_err("err_qr_wide", num_qr(a));
    let fit_a: int = num_from(list(list(1,0),list(1,1),
                                   list(1,2),list(1,3)))["value"];
    let fit_b: int = num_from(list(list(1),list(3),
                                   list(5),list(7)))["value"];
    show("lstsq_exact", num_lstsq(fit_a, fit_b));
    let noisy_b: int = num_from(list(list(1),list(2),
                                     list(2),list(4)))["value"];
    show("lstsq_noisy", num_lstsq(fit_a, noisy_b));
    num_close(fit_a); num_close(fit_b); num_close(noisy_b);
    let rank_def: int = num_from(list(list(1,2),list(2,4),
                                      list(3,6)))["value"];
    show_err("err_lstsq_rank",
             num_lstsq(rank_def, num_ones(3,1)["value"]));
    show_num("rank1", num_rank(rank_def));
    num_close(rank_def);
    show_num("rank_full", num_rank(la));
    let spd: int = num_from(list(list(4,2),list(2,3)))["value"];
    show("cholesky", num_cholesky(spd));
    num_close(spd);
    show_err("err_chol_notpd",
             num_cholesky(num_from(list(list(1,2),list(2,1)))["value"]));
    show_err("err_chol_asym",
             num_cholesky(num_from(list(list(4,3),list(2,3)))["value"]));
    let sym2: int = num_from(list(list(2,1),list(1,2)))["value"];
    let eig2: map = num_eig_sym(sym2);
    show("eig2_values", wrap(eig2["value"]["values"]));
    show("eig2_vectors", wrap(eig2["value"]["vectors"]));
    num_close(sym2);
    let sym3: int = num_from(list(list(2,0,0),list(0,3,1),
                                  list(0,1,3)))["value"];
    let eig3: map = num_eig_sym(sym3);
    show("eig3_values", wrap(eig3["value"]["values"]));
    show("eig3_vectors", wrap(eig3["value"]["vectors"]));
    num_close(sym3);
    show_err("err_eig_asym", num_eig_sym(la));
    show_num("trace", num_trace(la));
    num_close(la);
    let v34: int = num_from(list(list(3,4)))["value"];
    show_num("norm1", num_norm_p(v34, 1));
    show_num("norm2", num_norm_p(v34, 2));
    show_num("norm3", num_norm_p(v34, 3));
    show_num("norm_inf", num_norm_inf(v34));
    show_num("norm_fro", num_norm_fro(
        num_from(list(list(1,2),list(2,4)))["value"]));
    show_err("err_norm_p", num_norm_p(v34, 0.5));
    num_close(v34);
    let va: int = num_from(list(list(1),list(2)))["value"];
    let vb: int = num_from(list(list(3,4,5)))["value"];
    show("outer", num_outer(va, vb));
    num_close(va); num_close(vb);
    let ex: int = num_from(list(list(1),list(0),list(0)))["value"];
    let ey: int = num_from(list(list(0),list(1),list(0)))["value"];
    show("cross", num_cross(ex, ey));
    num_close(ex); num_close(ey);
    show_err("err_cross_len", num_cross(a, a));

    # --- scalar specials ---
    grid("erf", list(-3,-1,0,0.5,1,2.2,2.5,5), 0);
    grid("gamma", list(0.5,1,5,10.5,-0.5,-1.5), 1);
    grid("lgamma", list(0.5,5,-0.5,100), 2);
    grid("sigmoid", list(-100,0,2,100), 3);
    grid("softplus", list(-40,0,2,30), 4);
    grid("gelu", list(-2,0,1,3), 5);
    grid("j0", list(0,1,5,10,15,20,25,50,-5), 6);
    grid("j1", list(0,1,5,10,15,20,25,50,-5), 7);
    grid("log1p", list(0.000000001,0.5,10,-0.5), 8);
    grid("expm1", list(0.000000001,0.5,-1,2), 9);
    grid("tanh", list(-2,0,0.5,30), 10);
    show_num("beta_2_3", num_beta_scalar(2, 3));
    show_num("beta_half", num_beta_scalar(0.5, 0.5));
    show_err("err_beta_domain", num_beta_scalar(-1, 2));
    show_err("err_gamma_pole", num_gamma_scalar(-2));
    show_err("err_gamma_overflow", num_gamma_scalar(200));
    show_num("asin", num_asin_scalar(0.5));
    show_num("acos", num_acos_scalar(0.5));
    show_num("atan", num_atan_scalar(1));
    show_err("err_asin_domain", num_asin_scalar(2));
    show_num("sinh", num_sinh_scalar(1));
    show_num("cosh", num_cosh_scalar(1));
    show_num("sinh_small", num_sinh_scalar(0.000001));
    let spec_in: int = num_from(list(list(0,1),list(4,9)))["value"];
    show("arr_sigmoid", num_sigmoid(spec_in));
    show("arr_erf", num_erf(spec_in));
    show("arr_gamma", num_gamma(
        num_from(list(list(1,5),list(0.5,3)))["value"]));
    show("arr_bessel_j0", num_bessel_j0(spec_in));
    num_close(spec_in);

    # --- determinism, immutability, handle-leak loop ---
    show("mean0_again", num_mean_axis(m3, 0));
    peek("a_after", a);
    var ok_count: int = 0;
    var iter: int = 0;
    while (iter < 300) {
        let x: map = num_add(a, col);
        let y: map = num_slice(x["value"], 0, 2, 0, 2, 1, 1);
        let sa: int = num_from(list(list(2,1),list(1,3)))["value"];
        let sb: int = num_from(list(list(5),list(10)))["value"];
        let z: map = num_solve(sa, sb);
        let w: map = num_mean_axis(m3, 2);
        if (x["ok"] and y["ok"] and z["ok"] and w["ok"]) {
            ok_count = ok_count + 1;
        }
        num_close(x["value"]);
        num_close(y["value"]);
        num_close(sa);
        num_close(sb);
        num_close(z["value"]);
        num_close(w["value"]);
        iter = iter + 1;
    }
    print("S", "leak_loop_ok", ok_count);
    num_close(a); num_close(col); num_close(row);
    num_close(one); num_close(vec); num_close(m3);
    return 0;
}
"""


def run_program() -> tuple[dict, dict, dict, dict]:
    """Returns (matrices, scalars, errors, grids)."""
    with tempfile.TemporaryDirectory() as tmp:
        src = pathlib.Path(tmp) / "numeric_case.n3"
        src.write_text(PROGRAM, encoding="utf-8")
        proc = subprocess.run(
            [sys.executable, str(ROOT / "tools" / "nod3.py"),
             "run", str(src)],
            capture_output=True, text=True, cwd=ROOT, timeout=600)
    if proc.returncode != 0:
        print(proc.stdout)
        print(proc.stderr, file=sys.stderr)
        raise SystemExit(f"NOD3 program failed rc={proc.returncode}")
    mats: dict[str, list[list[float]]] = {}
    shapes: dict[str, tuple[int, int]] = {}
    scalars: dict[str, float] = {}
    errors: dict[str, str] = {}
    grids: dict[str, dict[int, float]] = {}
    elems: dict[str, dict[tuple[int, int], float]] = {}
    for line in proc.stdout.splitlines():
        parts = line.split()
        if not parts:
            continue
        kind = parts[0]
        if kind == "M":
            shapes[parts[1]] = (int(parts[2]), int(parts[3]))
            elems[parts[1]] = {}
        elif kind == "E":
            elems[parts[1]][(int(parts[2]), int(parts[3]))] = \
                float(parts[4])
        elif kind == "S":
            scalars[parts[1]] = float(parts[2])
        elif kind == "X":
            errors[parts[1]] = parts[2]
        elif kind == "G":
            if parts[3] == "ERR":
                errors[f"{parts[1]}[{parts[2]}]"] = parts[4]
            else:
                grids.setdefault(parts[1], {})[int(parts[2])] = \
                    float(parts[3])
    for label, (r, c) in shapes.items():
        mats[label] = [[elems[label][(i, j)] for j in range(c)]
                       for i in range(r)]
    return mats, scalars, errors, grids


def main() -> int:
    mats, scalars, errors, grids = run_program()

    def mat(name: str, expected: list[list[float]],
            tol: float = 1e-12) -> None:
        got = mats.get(name)
        ok = (got is not None and len(got) == len(expected) and
              all(len(gr) == len(er) and
                  all(close(g, e, tol) for g, e in zip(gr, er))
                  for gr, er in zip(got, expected)))
        check(name, ok, f"got {got} want {expected}")

    def scalar(name: str, expected: float,
               tol: float = 1e-12) -> None:
        got = scalars.get(name)
        check(name, got is not None and close(got, expected, tol),
              f"got {got} want {expected}")

    def err(name: str, expected: str) -> None:
        check(f"{name} -> {expected}", errors.get(name) == expected,
              f"got {errors.get(name)}")

    def grid(name: str, xs: list[float], fn, tol: float = 1e-12) -> None:
        got = grids.get(name, {})
        ok = len(got) == len(xs) and all(
            close(got[i], fn(x), tol) for i, x in enumerate(xs))
        check(f"grid {name}", ok,
              f"got {[got.get(i) for i in range(len(xs))]} "
              f"want {[fn(x) for x in xs]}")

    # broadcasting / elementwise
    mat("bcast_col", [[11, 12, 13], [24, 25, 26]])
    mat("bcast_row", [[-99, -198, -297], [-96, -195, -294]])
    mat("bcast_scalar", [[2, 4, 6], [8, 10, 12]])
    mat("bcast_div", [[0.01, 0.01, 0.01], [0.04, 0.025, 0.02]])
    mat("bcast_pow", [[1, 2, 4], [1, 3, 9]])
    err("err_div_zero", "division_by_zero")
    err("err_bcast_mismatch", "dimension_mismatch")
    err("err_bad_op", "invalid_argument")
    err("err_bad_handle", "invalid_handle")
    mat("elem_exp", [[math.e]])
    mat("elem_log", [[0.0, 1.0]])
    mat("elem_log10", [[3.0]])
    mat("elem_abs", [[4, 9], [16, 25]])
    mat("elem_neg", [[-2]])
    mat("elem_square", [[1, 4, 9], [16, 25, 36]])
    mat("elem_recip", [[0.25]])
    mat("elem_pow_scalar", [[1, 4, 9], [16, 25, 36]])
    mat("elem_clip", [[2, 2, 3], [4, 5, 5]])
    err("err_clip_range", "invalid_argument")
    err("err_sqrt_neg", "domain_error")
    err("err_log_zero", "domain_error")
    err("err_recip_zero", "division_by_zero")
    err("err_mul_overflow", "non_finite_result")
    err("err_exp_overflow", "non_finite_result")
    scalar("allclose_true", 1)
    scalar("allclose_false", 0)

    # creation / slicing / reshaping / joining
    mat("eye3", [[1, 0, 0], [0, 1, 0], [0, 0, 1]])
    err("err_eye0", "invalid_shape")
    mat("diag_vec", [[7, 0, 0], [0, 8, 0], [0, 0, 9]])
    mat("diag_mat", [[1], [5]])
    mat("linspace", [[0], [0.25], [0.5], [0.75], [1]])
    mat("linspace1", [[3]])
    mat("arange", [[0], [0.3], [0.6], [0.9]])
    mat("arange_neg", [[1], [0.75], [0.5], [0.25]])
    check("arange_int_ratio length 10",
          len(mats.get("arange_int_ratio", [])) == 10 and
          close(mats["arange_int_ratio"][-1][0], 0.9))
    err("err_arange_empty", "invalid_shape")
    err("err_arange_step0", "invalid_argument")
    mat("slice_step", [[1, 3], [4, 6]])
    mat("slice_block", [[5, 6]])
    mat("rows_1", [[4, 5, 6]])
    mat("cols_02", [[1, 2], [4, 5]])
    mat("row_0", [[1, 2, 3]])
    mat("col_2", [[3], [6]])
    err("err_slice_oob", "invalid_shape")
    err("err_slice_step0", "invalid_argument")
    err("err_row_neg", "invalid_shape")
    mat("reshape32", [[1, 2], [3, 4], [5, 6]])
    err("err_reshape_mismatch", "dimension_mismatch")
    mat("flatten", [[1], [2], [3], [4], [5], [6]])
    mat("concat_h", [[1, 2, 3, 10], [4, 5, 6, 20]])
    mat("concat_v", [[1, 2, 3], [4, 5, 6], [100, 200, 300]])
    err("err_concat_h", "dimension_mismatch")
    err("err_concat_v", "dimension_mismatch")
    mat("tile", [[2, 2, 2], [2, 2, 2]])
    err("err_tile_reps", "invalid_argument")
    mat("transpose", [[1, 4], [2, 5], [3, 6]])
    mat("matmul", [[4, 5], [10, 11]])
    scalar("dot", 7 * 7 + 8 * 8 + 9 * 9)
    mat("scale", [[10, 20, 30], [40, 50, 60]])
    mat("shift", [[0, 1, 2], [3, 4, 5]])
    err("err_from_ragged", "invalid_shape")

    # reductions / statistics
    m3 = [[1, 2, 3], [4, 5, 6], [7, 8, 10]]
    flat = [x for r in m3 for x in r]
    cols = [[m3[r][c] for r in range(3)] for c in range(3)]
    mat("sum0", [[sum(c) for c in cols]])
    mat("sum1", [[sum(r)] for r in m3])
    mat("sum2", [[sum(flat)]])
    mat("mean0", [[statistics.fmean(c) for c in cols]])
    mat("mean2", [[statistics.fmean(flat)]])
    mat("prod1", [[math.prod(r)] for r in m3])
    mat("min0", [[min(c) for c in cols]])
    mat("max1", [[max(r)] for r in m3])
    mat("argmin0", [[0, 0, 0]])
    mat("argmax1", [[2], [2], [2]])
    mat("argmax2", [[8]])
    mat("var0_pop", [[statistics.pvariance(c) for c in cols]])
    mat("var2_sample", [[statistics.variance(flat)]])
    mat("std0_sample", [[statistics.stdev(c) for c in cols]])
    err("err_var_ddof", "degenerate_input")
    err("err_axis", "invalid_argument")
    mat("median0", [[statistics.median(c) for c in cols]])
    mat("median2", [[statistics.median(flat)]])

    def quantile7(xs, q):
        s = sorted(xs)
        h = (len(s) - 1) * q
        lo = math.floor(h)
        if lo >= len(s) - 1:
            return s[-1]
        return s[lo] * (1 - (h - lo)) + s[lo + 1] * (h - lo)

    mat("quantile25", [[quantile7(flat, 0.25)]])
    mat("quantile90_axis0", [[quantile7(c, 0.9) for c in cols]])
    err("err_quantile_q", "invalid_argument")

    def skew(xs):
        mu = statistics.fmean(xs)
        m2 = statistics.fmean([(x - mu) ** 2 for x in xs])
        m3v = statistics.fmean([(x - mu) ** 3 for x in xs])
        return m3v / m2 ** 1.5

    def kurt(xs):
        mu = statistics.fmean(xs)
        m2 = statistics.fmean([(x - mu) ** 2 for x in xs])
        m4 = statistics.fmean([(x - mu) ** 4 for x in xs])
        return m4 / m2 ** 2 - 3

    mat("skewness", [[skew([1, 1, 1, 2, 10])]])
    mat("kurtosis", [[kurt([1, 1, 1, 2, 10])]])
    mat("skewness_axis1", [[skew(r)] for r in m3])
    err("err_skew_const", "degenerate_input")
    mat("cumsum0", [[1, 2, 3], [5, 7, 9], [12, 15, 19]])
    mat("cumsum1", [[1, 3, 6], [4, 9, 15], [7, 15, 25]])
    err("err_cumsum_axis2", "invalid_argument")
    mat("diff0", [[3, 3, 3], [3, 3, 4]])
    mat("diff1", [[1, 1], [1, 1], [1, 2]])
    xs = [1, 2, 3, 4]
    ys = [2, 4, 5, 8]
    cov_xy = statistics.covariance(xs, ys)
    mat("cov_sample", [[statistics.variance(xs), cov_xy],
                       [cov_xy, statistics.variance(ys)]])
    cov_xy_p = cov_xy * 3 / 4
    mat("cov_pop", [[statistics.pvariance(xs), cov_xy_p],
                    [cov_xy_p, statistics.pvariance(ys)]])
    corr = statistics.correlation(xs, ys)
    mat("corr", [[1, corr], [corr, 1]])
    err("err_corr_const", "degenerate_input")
    mat("hist_counts", [[2, 2, 2, 2, 2]])
    mat("hist_edges", [[0, 1.8, 3.6, 5.4, 7.2, 9]])
    mat("hist_const_counts", [[0, 4]])
    mat("hist_const_edges", [[2.5, 3.0, 3.5]])
    err("err_hist_bins", "invalid_argument")

    # linear algebra
    mat("solve3", [[2], [3], [-1]])
    scalar("det3", -1)
    la = [[2, 1, -1], [-3, -1, 2], [-2, 1, 2]]

    def matmul(p, q):
        return [[sum(p[i][k] * q[k][j] for k in range(len(q)))
                 for j in range(len(q[0]))] for i in range(len(p))]

    inv = mats.get("inv3", [])
    prod = matmul(la, inv) if inv else []
    check("inv3 A*inv=I",
          len(prod) == 3 and all(
              close(prod[i][j], 1.0 if i == j else 0.0, 1e-11)
              for i in range(3) for j in range(3)),
          f"got {prod}")
    l_m, u_m, p_m = mats.get("lu_l"), mats.get("lu_u"), mats.get("lu_p")
    check("lu PA=LU",
          None not in (l_m, u_m, p_m) and all(
              close(matmul(p_m, la)[i][j], matmul(l_m, u_m)[i][j],
                    1e-11)
              for i in range(3) for j in range(3)))
    scalar("det_singular", 0)
    err("err_solve_singular", "singular_matrix")
    err("err_inv_singular", "singular_matrix")
    err("err_solve_mismatch", "dimension_mismatch")
    err("err_det_nonsquare", "invalid_shape")
    qa = [[1, 2], [3, 4], [5, 6], [7, 9]]
    q_m, r_m = mats.get("qr_q"), mats.get("qr_r")
    check("qr Q*R=A and Q^T Q=I, R upper",
          None not in (q_m, r_m) and
          all(close(matmul(q_m, r_m)[i][j], qa[i][j], 1e-11)
              for i in range(4) for j in range(2)) and
          all(close(matmul([[q_m[t][i] for t in range(4)]
                            for i in range(2)], q_m)[i][j],
                    1.0 if i == j else 0.0, 1e-11)
              for i in range(2) for j in range(2)) and
          close(r_m[1][0], 0.0))
    err("err_qr_wide", "invalid_shape")
    mat("lstsq_exact", [[1], [2]])
    # Normal-equations oracle for the noisy fit (independent path).
    mat("lstsq_noisy", [[0.9], [0.9]])
    err("err_lstsq_rank", "singular_matrix")
    scalar("rank1", 1)
    scalar("rank_full", 3)
    mat("cholesky", [[2, 0], [1, math.sqrt(2)]])
    err("err_chol_notpd", "not_positive_definite")
    err("err_chol_asym", "invalid_argument")
    mat("eig2_values", [[3], [1]])
    ev = mats.get("eig2_vectors", [])
    sym2 = [[2, 1], [1, 2]]
    check("eig2 A V = V diag, unit columns",
          len(ev) == 2 and all(
              close(matmul(sym2, ev)[i][j],
                    ev[i][j] * [3, 1][j], 1e-11)
              for i in range(2) for j in range(2)) and
          all(close(math.hypot(ev[0][j], ev[1][j]), 1.0, 1e-11)
              for j in range(2)))
    mat("eig3_values", [[4], [2], [2]])
    ev3 = mats.get("eig3_vectors", [])
    sym3 = [[2, 0, 0], [0, 3, 1], [0, 1, 3]]
    check("eig3 A V = V diag",
          len(ev3) == 3 and all(
              close(matmul(sym3, ev3)[i][j],
                    ev3[i][j] * [4, 2, 2][j], 1e-11)
              for i in range(3) for j in range(3)))
    err("err_eig_asym", "invalid_argument")
    scalar("trace", 3)
    scalar("norm1", 7)
    scalar("norm2", 5)
    scalar("norm3", (27 + 64) ** (1 / 3))
    scalar("norm_inf", 4)
    scalar("norm_fro", 5)
    err("err_norm_p", "invalid_argument")
    mat("outer", [[3, 4, 5], [6, 8, 10]])
    mat("cross", [[0], [0], [1]])
    err("err_cross_len", "invalid_shape")

    # scalar specials
    grid("erf", [-3, -1, 0, 0.5, 1, 2.2, 2.5, 5], math.erf)
    grid("gamma", [0.5, 1, 5, 10.5, -0.5, -1.5], math.gamma)
    grid("lgamma", [0.5, 5, -0.5, 100],
         lambda x: math.lgamma(x) if x > 0 else
         math.log(math.pi) - math.log(abs(math.sin(math.pi * x)))
         - math.lgamma(1 - x))
    grid("sigmoid", [-100, 0, 2, 100],
         lambda x: 1 / (1 + math.exp(-x)) if x >= 0
         else math.exp(x) / (1 + math.exp(x)))
    grid("softplus", [-40, 0, 2, 30],
         lambda x: math.log1p(math.exp(x)) if x < 30 else x)
    grid("gelu", [-2, 0, 1, 3],
         lambda x: 0.5 * x * (1 + math.tanh(
             math.sqrt(2 / math.pi) * (x + 0.044715 * x ** 3))))
    gelu_exact = [0.5 * x * (1 + math.erf(x / math.sqrt(2)))
                  for x in [-2, 0, 1, 3]]
    check("gelu within 2e-3 of exact erf form",
          all(abs(grids["gelu"][i] - gelu_exact[i]) <= 2e-3
              for i in range(4)))
    # Tabulated Bessel values (mpmath, 15 digits).
    j0 = {0: 1.0, 1: 0.765197686557967, 5: -0.177596771314338,
          10: -0.245935764451348, 15: -0.0142244728267808,
          20: 0.167024664340583, 25: 0.0962667832759581,
          50: 0.0558123276692518}
    j1 = {0: 0.0, 1: 0.440050585744934, 5: -0.327579137591465,
          10: 0.0434727461688614, 15: 0.205104038613523,
          20: 0.06683312417585, 25: -0.12535024958029,
          50: -0.0975118281251751}
    xs_b = [0, 1, 5, 10, 15, 20, 25, 50, -5]
    grid("j0", xs_b, lambda x: j0[abs(x)], tol=1e-10)
    grid("j1", xs_b,
         lambda x: j1[abs(x)] if x >= 0 else -j1[abs(x)],
         tol=1e-10)
    grid("log1p", [1e-9, 0.5, 10, -0.5], math.log1p)
    grid("expm1", [1e-9, 0.5, -1, 2], math.expm1)
    grid("tanh", [-2, 0, 0.5, 30], math.tanh)
    scalar("beta_2_3", 1 / 12)
    scalar("beta_half", math.pi)
    err("err_beta_domain", "domain_error")
    err("err_gamma_pole", "domain_error")
    err("err_gamma_overflow", "non_finite_result")
    scalar("asin", math.asin(0.5))
    scalar("acos", math.acos(0.5))
    scalar("atan", math.pi / 4)
    err("err_asin_domain", "domain_error")
    scalar("sinh", math.sinh(1))
    scalar("cosh", math.cosh(1))
    scalar("sinh_small", math.sinh(1e-6))
    mat("arr_sigmoid",
        [[0.5, 1 / (1 + math.exp(-1))],
         [1 / (1 + math.exp(-4)), 1 / (1 + math.exp(-9))]])
    mat("arr_erf", [[math.erf(0), math.erf(1)],
                    [math.erf(4), math.erf(9)]])
    mat("arr_gamma", [[1, 24], [math.sqrt(math.pi), 2]])
    mat("arr_bessel_j0", [[j0[0], j0[1]],
                          [-0.397149809863847, -0.0903336111828761]],
        tol=1e-10)

    # determinism / immutability / leaks
    check("determinism mean0 repeat",
          mats.get("mean0") == mats.get("mean0_again"))
    mat("a_after", [[1, 2, 3], [4, 5, 6]])
    scalar("leak_loop_ok", 300)

    print(f"\n{CHECKS - len(FAILURES)}/{CHECKS} checks passed")
    if FAILURES:
        print("FAILURES:", ", ".join(FAILURES))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
