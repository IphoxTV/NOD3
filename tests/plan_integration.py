#!/usr/bin/env python3
"""Integration tests for std/plan.n3 (docs/plan.md).

    python3 tests/plan_integration.py

Builds and runs one NOD3 program through tools/nod3.py. The
elementwise cases are generated from the same op/input data the
Python oracle evaluates directly (SSA per element), so the
differential is plan-executor vs direct calculation, for the
vector, row_broadcast and scalar kernels and for ml handles.
The native fused kernel is additionally checked exact against
the boxed executor on a non-transcendental plan at parallel
size, to tolerance on the tanh/sigmoid chain (pack bits,
declared), exact against ml_tanh, for
row-major first-error precedence across blocks, forged internal
programs, and byte-identical output at NOD3_THREADS=1 /
NOD3_SIMD=off.
Validation errors, specialization, canonical hash, view sharing
rules and defined runtime errors are checked by name, repair
problem and index. Exit 0 = all checks passed.
"""
from __future__ import annotations

import hashlib
import json
import os
import math
import pathlib
import struct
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


def vec_close(got, want, tol: float = 1e-12) -> bool:
    return (got is not None and len(got) == len(want)
            and all(close(g, w, tol) for g, w in zip(got, want)))


# ------------------------------------------------------------------
# Differential cases: (label, inputs, ops, shape, oracle_inputs)
# inputs are what NOD3 receives; oracle_inputs are the same data
# with broadcast already expanded, evaluated element by element.
# ------------------------------------------------------------------

X = [0.25, 1.0, 2.0, 4.0, -0.5, -2.0]
Y = [2.0, 0.5, -1.0, 0.25, 4.0, -0.5]
XP = [0.25, 1.0, 2.0, 4.0, 0.5, 9.0]  # positive, for sqrt/log


def case(label, inputs, ops, rows=2, cols=3, shape_extra=None,
         oracle_inputs=None):
    shape = {"rows": rows, "cols": cols}
    if shape_extra:
        shape.update(shape_extra)
    return (label, inputs, ops, shape, oracle_inputs or inputs)


CASES = []
for op in ["add", "sub", "mul", "div", "min", "max"]:
    CASES.append(case(f"bin_{op}", {"x": X, "y": Y},
                      [{"op": op, "a": "x", "b": "y"}]))
    CASES.append(case(f"bink_{op}", {"x": X},
                      [{"op": op, "a": "x", "k": 1.5}]))
CASES.append(case("bin_pow", {"x": XP, "y": [2, 0.5, 3, -1, 2, 0.5]},
                  [{"op": "pow", "a": "x", "b": "y"}]))
CASES.append(case("bink_pow", {"x": XP},
                  [{"op": "pow", "a": "x", "k": 1.5}]))
for op, xs in [("square", X), ("sqrt", XP), ("exp", X),
               ("log", XP), ("log10", XP), ("tanh", X),
               ("sigmoid", X), ("abs", X), ("neg", X),
               ("reciprocal", XP), ("relu", X)]:
    CASES.append(case(f"un_{op}", {"x": xs},
                      [{"op": op, "a": "x"}]))
CASES.append(case("scale", {"x": X},
                  [{"op": "scale", "a": "x", "k": -2.5}]))
CASES.append(case("shift", {"x": X},
                  [{"op": "shift", "a": "x", "k": 0.75}]))
CASES.append(case("clamp", {"x": X},
                  [{"op": "clamp", "a": "x", "lo": -1, "hi": 2}]))
CASES.append(case("const_vec", {},
                  [{"op": "const", "k": 3.25}]))
# DAG: sqrt(x^2 + y^2), then clamp, then sigmoid. No intermediate
# array exists for $0..$3 in the executor.
CASES.append(case("dag_norm", {"x": X, "y": Y}, [
    {"op": "square", "a": "x"},
    {"op": "square", "a": "y"},
    {"op": "add", "a": "$0", "b": "$1"},
    {"op": "sqrt", "a": "$2"},
    {"op": "clamp", "a": "$3", "lo": 0.5, "hi": 3},
    {"op": "sigmoid", "a": "$4"},
]))
# Chain: tanh(clamp(2x + y, -1, 1)) * 3 - 0.5
CASES.append(case("chain", {"x": X, "y": Y}, [
    {"op": "scale", "a": "x", "k": 2},
    {"op": "add", "a": "$0", "b": "y"},
    {"op": "clamp", "a": "$1", "lo": -1, "hi": 1},
    {"op": "tanh", "a": "$2"},
    {"op": "scale", "a": "$3", "k": 3},
    {"op": "shift", "a": "$4", "k": -0.5},
]))
# Row broadcast: y is one row of 3, broadcast over 2 rows.
CASES.append(case("row_bcast", {"x": X, "y": [10, 20, 30]},
                  [{"op": "add", "a": "x", "b": "y"},
                   {"op": "scale", "a": "$0", "k": 0.5}],
                  shape_extra={"row_inputs": ["y"]},
                  oracle_inputs={"x": X,
                                 "y": [10, 20, 30, 10, 20, 30]}))
# Scalar broadcast input under the vector kernel.
CASES.append(case("scalar_bcast", {"x": X, "s": [100]},
                  [{"op": "add", "a": "x", "b": "s"}],
                  shape_extra={"scalar_inputs": ["s"]},
                  oracle_inputs={"x": X, "s": [100] * 6}))
# Row + scalar broadcast together.
CASES.append(case("row_scalar_bcast",
                  {"x": X, "y": [1, 2, 3], "s": [0.5]},
                  [{"op": "mul", "a": "x", "b": "y"},
                   {"op": "add", "a": "$0", "b": "s"}],
                  shape_extra={"row_inputs": ["y"],
                               "scalar_inputs": ["s"]},
                  oracle_inputs={"x": X, "y": [1, 2, 3, 1, 2, 3],
                                 "s": [0.5] * 6}))

# Every op again under row_broadcast (strided indexing) and the
# scalar kernel, as one domain-safe chain, so no kernel path
# escapes the differential.
ALL_OPS_CHAIN = [
    {"op": "add", "a": "x", "b": "y"},
    {"op": "mul", "a": "$0", "k": 0.5},
    {"op": "square", "a": "$1"},
    {"op": "sqrt", "a": "$2"},
    {"op": "exp", "a": "$3"},
    {"op": "log", "a": "$4"},
    {"op": "log10", "a": "$5"},
    {"op": "reciprocal", "a": "$6"},
    {"op": "clamp", "a": "$7", "lo": 0, "hi": 2},
    {"op": "sigmoid", "a": "$8"},
    {"op": "tanh", "a": "$9"},
    {"op": "scale", "a": "$10", "k": 4},
    {"op": "shift", "a": "$11", "k": -3},
    {"op": "abs", "a": "$12"},
    {"op": "neg", "a": "$13"},
    {"op": "relu", "a": "$14"},
    {"op": "min", "a": "$15", "k": 0.25},
    {"op": "max", "a": "$16", "k": 0.125},
    {"op": "sub", "a": "$17", "b": "y"},
    {"op": "div", "a": "$18", "k": 2},
    {"op": "pow", "a": "$19", "k": 2},
]
CASES.append(case("row_all_ops", {"x": XP, "y": [1, 2, 0.5]},
                  ALL_OPS_CHAIN,
                  shape_extra={"row_inputs": ["y"]},
                  oracle_inputs={"x": XP,
                                 "y": [1, 2, 0.5, 1, 2, 0.5]}))
CASES.append(case("scalar_all_ops", {"x": [2.0], "y": [0.5]},
                  ALL_OPS_CHAIN, rows=1, cols=1))


def oracle(ops, inputs):
    """Direct per-element SSA evaluation, no plan machinery."""
    n = max((len(v) for v in inputs.values()), default=6)
    env = dict(inputs)
    out = None
    for i, op in enumerate(ops):
        name = op["op"]
        a = env[op["a"]] if "a" in op else [0.0] * n
        if "b" in op:
            b = env[op["b"]]
        elif "k" in op:
            b = [op["k"]] * n
        else:
            b = [0.0] * n
        vals = []
        for x, y in zip(a, b):
            if name == "add":
                v = x + y
            elif name == "sub":
                v = x - y
            elif name == "mul" or name == "scale":
                v = x * y
            elif name == "div":
                v = x / y
            elif name == "pow":
                v = x ** y
            elif name == "min":
                v = min(x, y)
            elif name == "max":
                v = max(x, y)
            elif name == "shift":
                v = x + y
            elif name == "square":
                v = x * x
            elif name == "sqrt":
                v = math.sqrt(x)
            elif name == "exp":
                v = math.exp(x)
            elif name == "log":
                v = math.log(x)
            elif name == "log10":
                v = math.log10(x)
            elif name == "tanh":
                v = math.tanh(x)
            elif name == "sigmoid":
                v = 1 / (1 + math.exp(-x)) if x >= 0 else \
                    math.exp(x) / (1 + math.exp(x))
            elif name == "abs":
                v = abs(x)
            elif name == "neg":
                v = -x
            elif name == "reciprocal":
                v = 1 / x
            elif name == "relu":
                v = max(x, 0.0)
            elif name == "clamp":
                v = min(max(x, op["lo"]), op["hi"])
            elif name == "const":
                v = op["k"]
            else:
                raise AssertionError(name)
            vals.append(v)
        env[f"${i}"] = vals
        out = vals
    return out


def nod3_num(v) -> str:
    return repr(float(v))


def nod3_list(xs) -> str:
    return "list(" + ", ".join(nod3_num(x) for x in xs) + ")"


def nod3_op(op) -> str:
    parts = []
    for key in ["op", "a", "b", "k", "lo", "hi"]:
        if key in op:
            val = op[key]
            rendered = json.dumps(val) if isinstance(val, str) \
                else nod3_num(val)
            parts.append(f"{json.dumps(key)}: {rendered}")
    return "{" + ", ".join(parts) + "}"


def nod3_shape(shape) -> str:
    parts = [f'"rows": {shape["rows"]}', f'"cols": {shape["cols"]}']
    for key in ["row_inputs", "scalar_inputs"]:
        if key in shape:
            names = ", ".join(json.dumps(n) for n in shape[key])
            parts.append(f'"{key}": list({names})')
    return "{" + ", ".join(parts) + "}"


def generated_cases() -> str:
    lines = []
    for case_index, (label, inputs, ops, shape, _) in \
            enumerate(CASES):
        names = ", ".join(json.dumps(n) for n in inputs)
        in_map = ", ".join(
            f"{json.dumps(n)}: {nod3_list(v)}"
            for n, v in inputs.items())
        # Ops are pushed one by one: a 21-op list literal in one
        # expression exceeds the compiler temporary budget.
        decl = "var " if case_index == 0 else ""
        lines.append(f"    {decl}case_ops: list = list();"
                     if decl else "    case_ops = list();")
        for o in ops:
            lines.append(f"    push(case_ops, {nod3_op(o)});")
        lines.append(
            f'    run_case("{label}", list({names}), '
            f'case_ops, {nod3_shape(shape)}, '
            f'{{{in_map}}});')
    return "\n".join(lines)


PROGRAM = r"""
import "std/plan.n3";
import "std/numeric.n3";

fn show_vec(label: str, r: map) -> int {
    if (not r["ok"]) {
        print("X", label, r["error"]);
        return 0;
    }
    print("V", label, len(r["value"]));
    var i: int = 0;
    while (i < len(r["value"])) {
        print("E", label, i, r["value"][i]);
        i = i + 1;
    }
    return 0;
}

fn show_scalar(label: str, r: map) -> int {
    if (not r["ok"]) { print("X", label, r["error"]); return 0; }
    print("S", label, r["value"]);
    return 0;
}

# Error line: X label error nrepairs problems fields op elem
fn show_err(label: str, r: map) -> int {
    if (r["ok"]) { print("X", label, "OK"); return 0; }
    var problems: list = list();
    var fields: list = list();
    var i: int = 0;
    while (i < len(r["repairs"])) {
        push(problems, r["repairs"][i]["problem"]);
        push(fields, r["repairs"][i]["field"]);
        i = i + 1;
    }
    var op_i: int = -99;
    var el_i: int = -99;
    if (has(r, "op_index")) { op_i = r["op_index"]; }
    if (has(r, "element_index")) { el_i = r["element_index"]; }
    print("X", label, r["error"], len(r["repairs"]),
          join(problems, ","), join(fields, ","), op_i, el_i);
    return 0;
}

fn run_case(label: str, inputs: list, ops: list, shape: map,
            values: map) -> int {
    let made: map = plan_make(inputs, ops);
    if (not made["ok"]) { show_err(label, made); return 0; }
    let spec: map = plan_specialize(made["value"], shape);
    if (not spec["ok"]) { show_err(label, spec); return 0; }
    print("K", label, spec["value"]["kernel"]);
    show_vec(label, plan_run_list(spec["value"], values));
    return 0;
}

fn main() -> int {
    print("S", "catalog_ops", len(keys(plan_catalog())));

    # ---- generated differential cases ----
__CASES__

    # ---- scalar kernel ----
    let smade: map = plan_make(list("x"), list(
        {"op": "scale", "a": "x", "k": 2},
        {"op": "tanh", "a": "$0"}));
    let sspec: map = plan_specialize(smade["value"],
                                     {"rows": 1, "cols": 1});
    print("K", "scalar_case", sspec["value"]["kernel"]);
    show_scalar("scalar_case",
                plan_run_scalar(sspec["value"], {"x": 0.25}));
    show_err("err_scalar_on_vector",
             plan_run_scalar(
                 plan_specialize(smade["value"],
                                 {"rows": 2, "cols": 2})["value"],
                 {"x": 0.25}));
    # Original plan is unchanged by specialization.
    print("T", "orig_kernel", smade["value"]["kernel"]);
    # Re-specialization is explicit and visible.
    let respec: map = plan_specialize(sspec["value"],
                                      {"rows": 3, "cols": 1});
    print("K", "respec", respec["value"]["kernel"]);

    # ---- describe / canonical / hash ----
    let p1: map = plan_make(list("y", "x"), list(
        {"op": "scale", "a": "x", "k": 0.1},
        {"op": "add", "a": "$0", "b": "y"}))["value"];
    let p2: map = plan_make(list("x", "y"), list(
        {"k": 0.1, "a": "x", "op": "scale"},
        {"b": "y", "op": "add", "a": "$0"}))["value"];
    let p3: map = plan_make(list("x", "y"), list(
        {"op": "scale", "a": "x", "k": 0.2},
        {"op": "add", "a": "$0", "b": "y"}))["value"];
    print("H", "hash_p1", plan_hash(p1)["value"]);
    print("H", "hash_p2", plan_hash(p2)["value"]);
    print("H", "hash_p3", plan_hash(p3)["value"]);
    print("C", "canon_p1", plan_canonical(p1)["value"]);
    let p1s: map = plan_specialize(p1,
                                   {"rows": 2, "cols": 3})["value"];
    print("H", "hash_p1_spec", plan_hash(p1s)["value"]);
    let desc: list = split(plan_describe(p1s)["value"], "\n");
    var di: int = 0;
    while (di < len(desc)) {
        print("D", "describe", di, desc[di]);
        di = di + 1;
    }
    # Caller mutating its op map after plan_make changes nothing.
    var mut_op: map = {"op": "scale", "a": "x", "k": 2};
    let pmut: map = plan_make(list("x"), list(mut_op))["value"];
    set(mut_op, "k", 99);
    print("H", "hash_mut_after", plan_hash(pmut)["value"]);
    let pmut_ref: map = plan_make(list("x"), list(
        {"op": "scale", "a": "x", "k": 2}))["value"];
    print("H", "hash_mut_ref", plan_hash(pmut_ref)["value"]);

    # ---- validation errors (all with repairs) ----
    show_err("err_unknown_op", plan_make(list("x"), list(
        {"op": "fft", "a": "x"})));
    show_err("err_forward_ref", plan_make(list("x"), list(
        {"op": "add", "a": "x", "b": "$1"},
        {"op": "tanh", "a": "$0"})));
    show_err("err_unknown_input", plan_make(list("x"), list(
        {"op": "tanh", "a": "z"})));
    show_err("err_dead_op", plan_make(list("x"), list(
        {"op": "scale", "a": "x", "k": 2},
        {"op": "tanh", "a": "x"})));
    show_err("err_unused_input", plan_make(list("x", "y"), list(
        {"op": "tanh", "a": "x"})));
    show_err("err_clamp_range", plan_make(list("x"), list(
        {"op": "clamp", "a": "x", "lo": 2, "hi": 1})));
    show_err("err_b_and_k", plan_make(list("x", "y"), list(
        {"op": "add", "a": "x", "b": "y", "k": 1})));
    show_err("err_unknown_field", plan_make(list("x"), list(
        {"op": "tanh", "a": "x", "fast": true})));
    show_err("err_bad_name", plan_make(list("9x"), list(
        {"op": "tanh", "a": "9x"})));
    show_err("err_dup_input", plan_make(list("x", "x"), list(
        {"op": "tanh", "a": "x"})));
    show_err("err_empty_ops", plan_make(list("x"), list()));
    show_err("err_not_a_plan", plan_validate(list(1, 2)));
    var hand: map = {"kind": "plan", "version": 1,
                     "inputs": list("x"),
                     "ops": list({"op": "tanh", "a": "x"}),
                     "kernel": "vector",
                     "shape": {"rows": 1, "cols": 1,
                               "dtype": "f64",
                               "row_inputs": list(),
                               "scalar_inputs": list()}};
    show_err("err_hand_kernel", plan_validate(hand));
    var hand2: map = {"kind": "plan", "version": 1,
                      "inputs": list("x"),
                      "ops": list({"op": "tanh", "a": "x"}),
                      "shape": {"rows": 2, "cols": 2,
                                "dtype": "f64",
                                "row_inputs": list(),
                                "scalar_inputs": list()}};
    show_err("err_shape_no_kernel", plan_validate(hand2));
    show_err("err_dtype", plan_specialize(pmut,
        {"rows": 2, "cols": 2, "dtype": "f32"}));
    show_err("err_row_unknown", plan_specialize(p1,
        {"rows": 2, "cols": 3, "row_inputs": list("z")}));
    show_err("err_bcast_scalar", plan_specialize(p1,
        {"rows": 1, "cols": 1, "scalar_inputs": list("y")}));
    show_err("err_shape_too_large", plan_specialize(pmut,
        {"rows": 3000, "cols": 3000}));
    # Several problems at once are all reported.
    show_err("err_multi", plan_make(list("x", "y"), list(
        {"op": "fft", "a": "x"},
        {"op": "clamp", "a": "z", "lo": 2, "hi": 1})));

    # ---- run-time errors ----
    show_err("err_unspecialized",
             plan_run_list(pmut, {"x": list(1, 2)}));
    let vspec: map = plan_specialize(p1,
                                     {"rows": 2, "cols": 3})["value"];
    show_err("err_missing_input",
             plan_run_list(vspec, {"x": list(1, 1, 1, 1, 1, 1)}));
    show_err("err_extra_input", plan_run_list(vspec,
        {"x": list(1, 1, 1, 1, 1, 1),
         "y": list(1, 1, 1, 1, 1, 1), "z": list(1)}));
    show_err("err_wrong_length", plan_run_list(vspec,
        {"x": list(1, 2, 3), "y": list(1, 1, 1, 1, 1, 1)}));
    let sqrt_plan: map = plan_specialize(
        plan_make(list("x"), list(
            {"op": "shift", "a": "x", "k": 1},
            {"op": "sqrt", "a": "$0"}))["value"],
        {"rows": 1, "cols": 4})["value"];
    show_err("err_domain", plan_run_list(sqrt_plan,
        {"x": list(3, 8, -2, 15)}));
    let div_plan: map = plan_specialize(
        plan_make(list("x", "y"), list(
            {"op": "div", "a": "x", "b": "y"}))["value"],
        {"rows": 1, "cols": 3})["value"];
    show_err("err_div_zero", plan_run_list(div_plan,
        {"x": list(1, 2, 3), "y": list(1, 0, 1)}));
    let exp_plan: map = plan_specialize(
        plan_make(list("x"), list(
            {"op": "exp", "a": "x"}))["value"],
        {"rows": 1, "cols": 2})["value"];
    show_err("err_exp_overflow", plan_run_list(exp_plan,
        {"x": list(1, 1000)}));
    show_scalar("exp_underflow", plan_run_scalar(
        plan_specialize(plan_make(list("x"), list(
            {"op": "exp", "a": "x"}))["value"],
            {"rows": 1, "cols": 1})["value"], {"x": -1000}));
    let mul_plan: map = plan_specialize(
        plan_make(list("x"), list(
            {"op": "square", "a": "x"}))["value"],
        {"rows": 1, "cols": 2})["value"];
    show_err("err_mul_overflow", plan_run_list(mul_plan,
        {"x": list(2, 1e200)}));
    show_err("err_invalid_data", plan_run_list(vspec,
        {"x": list(1, 1, "oops", 1, 1, 1),
         "y": list(1, 1, 1, 1, 1, 1)}));
    # Inputs are not mutated by a run, even a failing one.
    var keep: list = list(3, 8, -2, 15);
    plan_run_list(sqrt_plan, {"x": keep});
    print("S", "input_kept", keep[2]);

    # ---- ml handles ----
    let ha: int = ml_from(list(list(0.25, 1, 2),
                               list(4, -0.5, -2)))["value"];
    let hb: int = ml_from(list(list(2, 0.5, -1),
                               list(0.25, 4, -0.5)))["value"];
    let chain_plan: map = plan_specialize(
        plan_make(list("x", "y"), list(
            {"op": "scale", "a": "x", "k": 2},
            {"op": "add", "a": "$0", "b": "y"},
            {"op": "clamp", "a": "$1", "lo": -1, "hi": 1},
            {"op": "tanh", "a": "$2"},
            {"op": "scale", "a": "$3", "k": 3},
            {"op": "shift", "a": "$4", "k": -0.5}))["value"],
        {"rows": 2, "cols": 3})["value"];
    let hres: map = plan_run_ml(chain_plan, {"x": ha, "y": hb});
    print("S", "ml_ok", 0);
    if (hres["ok"]) {
        print("S", "ml_rows", ml_shape(hres["value"])["value"]["rows"]);
        let rows_out: list = ml_get(hres["value"])["value"];
        var flat_out: list = list();
        var rr: int = 0;
        while (rr < 2) {
            var cc: int = 0;
            while (cc < 3) {
                push(flat_out, rows_out[rr][cc]);
                cc = cc + 1;
            }
            rr = rr + 1;
        }
        var wrap: map = map();
        set(wrap, "ok", true);
        set(wrap, "value", flat_out);
        show_vec("ml_chain", wrap);
        ml_close(hres["value"]);
    }
    # Inputs survive: still readable, unchanged.
    print("S", "ml_input_kept", ml_get(ha)["value"][1][2]);
    show_err("err_ml_shape", plan_run_ml(chain_plan,
        {"x": ha, "y": ml_from(list(list(1, 2)))["value"]}));
    show_err("err_ml_handle", plan_run_ml(chain_plan,
        {"x": ha, "y": 424242}));
    # Row broadcast over handles: y is 1x3.
    let hrow: int = ml_from(list(list(10, 20, 30)))["value"];
    let row_plan: map = plan_specialize(
        plan_make(list("x", "y"), list(
            {"op": "add", "a": "x", "b": "y"}))["value"],
        {"rows": 2, "cols": 3, "row_inputs": list("y")})["value"];
    let hrow_res: map = plan_run_ml(row_plan, {"x": ha, "y": hrow});
    if (hrow_res["ok"]) {
        print("S", "ml_row_bcast_11",
              ml_get(hrow_res["value"])["value"][1][1]);
        ml_close(hrow_res["value"]);
    } else {
        show_err("ml_row_bcast", hrow_res);
    }
    # No handle leak: 200 runs, closing each result, must not hit
    # the 64-live-array budget (a leaked intermediate per op
    # would).
    var ok_count: int = 0;
    var iter: int = 0;
    while (iter < 200) {
        let r: map = plan_run_ml(chain_plan, {"x": ha, "y": hb});
        if (r["ok"]) {
            ok_count = ok_count + 1;
            ml_close(r["value"]);
        }
        iter = iter + 1;
    }
    print("S", "ml_leak_loop_ok", ok_count);
    ml_close(ha); ml_close(hb); ml_close(hrow);

    # ---- views ----
    var base: list = list(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12);
    let whole: map = view_make(base, 0, 3, 4, 4)["value"];
    let block: map = view_slice(whole, 1, 3, 1, 3)["value"];
    print("S", "view_block_00", view_get(block, 0, 0)["value"]);
    print("S", "view_block_11", view_get(block, 1, 1)["value"]);
    view_set(block, 0, 0, 99);
    print("S", "view_shared_base", base[5]);
    print("S", "view_shared_parent", view_get(whole, 1, 1)["value"]);
    let copied: map = view_copy(block)["value"];
    view_set(copied, 0, 0, 7);
    print("S", "view_copy_indep_base", base[5]);
    print("S", "view_copy_value", view_get(copied, 0, 0)["value"]);
    print("S", "view_copy_stride",
          view_shape(copied)["value"]["stride"]);
    var mat: list = view_materialize(block)["value"];
    set(mat[0], 0, 12345);
    print("S", "view_materialize_indep", base[5]);
    show_vec("view_flat", view_flat(block));
    # Offset + stride window (every other row of a 4-wide base).
    let strided: map = view_make(base, 0, 2, 2, 8)["value"];
    show_vec("view_strided_flat", view_flat(strided));
    # from_rows copies the caller's rows.
    var src_rows: list = list(list(1, 2), list(3, 4));
    let from_rows: map = view_from_rows(src_rows)["value"];
    set(src_rows[0], 0, 777);
    print("S", "view_from_rows_indep",
          view_get(from_rows, 0, 0)["value"]);
    let hview: map = view_to_ml(block);
    if (hview["ok"]) {
        print("S", "view_to_ml_10",
              ml_get(hview["value"])["value"][1][0]);
        ml_close(hview["value"]);
    } else {
        show_err("view_to_ml", hview);
    }
    show_err("err_view_stride", view_make(base, 0, 2, 3, 2));
    show_err("err_view_window", view_make(base, 10, 2, 2, 4));
    show_err("err_view_huge_stride",
             view_make(base, 0, 2, 2, 1000000000000));
    show_err("err_view_slice", view_slice(whole, 2, 9, 0, 2));
    show_err("err_view_get_oob", view_get(whole, 3, 0));
    show_err("err_view_set_type", view_set(whole, 0, 0, "x"));
    show_err("err_view_ragged",
             view_from_rows(list(list(1, 2), list(3))));
    var bad_view: map = {"kind": "view", "base": base,
                         "offset": 0, "rows": 3, "cols": 4,
                         "stride": 4, "owner": "me"};
    show_err("err_view_unknown_field", view_validate(bad_view));
    # Base mutated to a non-num: defined error, not a crash.
    set(base, 0, "oops");
    show_err("err_view_base_type", view_get(whole, 0, 0));
    show_err("err_view_flat_type", view_flat(whole));
    set(base, 0, 1);

    # Composition: slice -> flat copy -> fused plan.
    let comp_plan: map = plan_specialize(
        plan_make(list("x"), list(
            {"op": "scale", "a": "x", "k": 10},
            {"op": "shift", "a": "$0", "k": 1}))["value"],
        {"rows": 2, "cols": 2})["value"];
    show_vec("view_then_plan", plan_run_list(comp_plan,
        {"x": view_flat(block)["value"]}));


    # ---- native fused kernel vs boxed executor, exact ----
    # 200x200 = 40000 elements crosses the parallel threshold, so
    # this also covers block partitioning. _plan_exec is the boxed
    # executor (private, same package). The tanh/sigmoid chain
    # must match it to tolerance (native tanh/sigmoid take the
    # pack ml_tanh/ml_sigmoid bits, declared in docs/plan.md);
    # the non-transcendental plan below must match exactly.
    var big_x: list = list();
    var big_y: list = list();
    var bi: int = 0;
    while (bi < 40000) {
        push(big_x, (bi % 97) / 97 * 2 - 1);
        push(big_y, (bi % 89) / 89 - 0.5);
        bi = bi + 1;
    }
    let big_plan: map = plan_specialize(
        plan_make(list("x", "y"), list(
            {"op": "scale", "a": "x", "k": 2},
            {"op": "add", "a": "$0", "b": "y"},
            {"op": "clamp", "a": "$1", "lo": -1, "hi": 1},
            {"op": "tanh", "a": "$2"},
            {"op": "sigmoid", "a": "$3"},
            {"op": "square", "a": "$4"},
            {"op": "scale", "a": "$5", "k": 3},
            {"op": "shift", "a": "$6", "k": -0.5}))["value"],
        {"rows": 200, "cols": 200})["value"];
    let big_native: map = plan_run_list(big_plan,
        {"x": big_x, "y": big_y});
    let big_boxed: map = _plan_exec(big_plan,
        list(big_x, big_y), list(0, 0));
    var mismatch: int = 0;
    var big_sum: num = 0;
    bi = 0;
    while (bi < 40000) {
        if (abs(big_native["value"][bi] -
                big_boxed["value"][bi]) >
            0.000000000001 * (1 + abs(big_boxed["value"][bi]))) {
            mismatch = mismatch + 1;
        }
        big_sum = big_sum + big_native["value"][bi];
        bi = bi + 1;
    }
    print("S", "native_chain_mismatch", mismatch);
    print("S", "native_big_sum", big_sum);
    # Same plan over dense handles: exact against the list result.
    let bhx: int = try_arr_create(200, 200, big_x)["value"];
    let bhy: int = try_arr_create(200, 200, big_y)["value"];
    let big_ml: map = plan_run_ml(big_plan,
        {"x": bhx, "y": bhy});
    var ml_mismatch: int = 0;
    if (big_ml["ok"]) {
        let got_rows: list = ml_get(big_ml["value"])["value"];
        var br: int = 0;
        while (br < 200) {
            var bc: int = 0;
            while (bc < 200) {
                if (got_rows[br][bc] !=
                    big_native["value"][br * 200 + bc]) {
                    ml_mismatch = ml_mismatch + 1;
                }
                bc = bc + 1;
            }
            br = br + 1;
        }
        ml_close(big_ml["value"]);
    } else {
        ml_mismatch = -1;
    }
    print("S", "native_ml_exact_mismatch", ml_mismatch);
    ml_close(bhx); ml_close(bhy);
    # Exact native-vs-boxed on a non-transcendental plan, and
    # native tanh bit-identical to ml_tanh.
    let exact_plan: map = plan_specialize(
        plan_make(list("x", "y"), list(
            {"op": "scale", "a": "x", "k": 2},
            {"op": "add", "a": "$0", "b": "y"},
            {"op": "clamp", "a": "$1", "lo": -1, "hi": 1},
            {"op": "abs", "a": "$2"},
            {"op": "sqrt", "a": "$3"},
            {"op": "square", "a": "$4"},
            {"op": "shift", "a": "y", "k": 2},
            {"op": "div", "a": "$5", "b": "$6"},
            {"op": "min", "a": "$7", "k": 0.25},
            {"op": "max", "a": "$8", "k": 0.01}))["value"],
        {"rows": 200, "cols": 200})["value"];
    let exact_native: map = plan_run_list(exact_plan,
        {"x": big_x, "y": big_y});
    let exact_boxed: map = _plan_exec(exact_plan,
        list(big_x, big_y), list(0, 0));
    var exact_mismatch: int = 0;
    bi = 0;
    while (bi < 40000) {
        if (exact_native["value"][bi] !=
            exact_boxed["value"][bi]) {
            exact_mismatch = exact_mismatch + 1;
        }
        bi = bi + 1;
    }
    print("S", "native_exact_mismatch", exact_mismatch);
    let tanh_plan: map = plan_specialize(
        plan_make(list("x"), list(
            {"op": "tanh", "a": "x"}))["value"],
        {"rows": 200, "cols": 200})["value"];
    let thx: int = try_arr_create(200, 200, big_x)["value"];
    let tanh_ml: map = plan_run_ml(tanh_plan, {"x": thx});
    let tanh_ref: int = ml_tanh(thx)["value"];
    var tanh_mismatch: int = 0;
    if (tanh_ml["ok"]) {
        let trows: list = ml_get(tanh_ml["value"])["value"];
        let rrows: list = ml_get(tanh_ref)["value"];
        var tr: int = 0;
        while (tr < 200) {
            var tc: int = 0;
            while (tc < 200) {
                if (trows[tr][tc] != rrows[tr][tc]) {
                    tanh_mismatch = tanh_mismatch + 1;
                }
                tc = tc + 1;
            }
            tr = tr + 1;
        }
        ml_close(tanh_ml["value"]);
    } else {
        tanh_mismatch = -1;
    }
    print("S", "native_tanh_ml_mismatch", tanh_mismatch);
    ml_close(thx); ml_close(tanh_ref);
    # Error precedence across parallel blocks: the row-major
    # first failure wins, whichever block or kind it is.
    let div_big_plan: map = plan_specialize(
        plan_make(list("x", "y"), list(
            {"op": "div", "a": "x", "b": "y"}))["value"],
        {"rows": 200, "cols": 200})["value"];
    var ones: list = list();
    var dens: list = list();
    bi = 0;
    while (bi < 40000) {
        push(ones, 1);
        push(dens, 1);
        bi = bi + 1;
    }
    set(dens, 30000, 0);
    set(ones, 35000, "no");
    show_err("err_native_div_before_invalid",
             plan_run_list(div_big_plan, {"x": ones, "y": dens}));
    set(ones, 35000, 1);
    set(ones, 100, "no");
    show_err("err_native_invalid_before_div",
             plan_run_list(div_big_plan, {"x": ones, "y": dens}));
    # Defined element errors through the native kernel: pow
    # domain, pow 0^-1, pow overflow, reciprocal of a subnormal
    # scale, exp overflow. Never inf/nan, never a crash.
    let pow_plan: map = plan_specialize(
        plan_make(list("x", "y"), list(
            {"op": "pow", "a": "x", "b": "y"}))["value"],
        {"rows": 1, "cols": 1})["value"];
    show_err("err_native_pow_domain",
             plan_run_list(pow_plan,
                 {"x": list(-8), "y": list(0.3333333333333333)}));
    show_err("err_native_pow_zero_neg",
             plan_run_list(pow_plan,
                 {"x": list(0), "y": list(-1)}));
    show_err("err_native_pow_overflow",
             plan_run_list(pow_plan,
                 {"x": list(10), "y": list(400)}));
    let rec_plan: map = plan_specialize(
        plan_make(list("x"), list(
            {"op": "reciprocal", "a": "x"}))["value"],
        {"rows": 1, "cols": 2})["value"];
    show_err("err_native_reciprocal_tiny",
             plan_run_list(rec_plan, {"x": list(2, 1e-320)}));
    # Const-only plan: zero inputs, both native forms.
    let const_plan: map = plan_specialize(
        plan_make(list(), list(
            {"op": "const", "k": 3.5}))["value"],
        {"rows": 2, "cols": 2})["value"];
    show_vec("native_const_only", plan_run_list(const_plan, map()));
    let const_ml: map = plan_run_ml(const_plan, map());
    if (const_ml["ok"]) {
        print("S", "native_const_ml",
              ml_get(const_ml["value"])["value"][1][1]);
        ml_close(const_ml["value"]);
    } else {
        show_err("native_const_ml", const_ml);
    }
    # Forged internal programs are defined errors, never crashes:
    # slot out of range, unknown op code, clamp lo > hi,
    # truncated program, non-list inputs, forged handle.
    var forged_ok: int = 0;
    let f1: map = try_arr_op("plan1_list",
        list(list(1, 2, 3, 4)),
        list(2, 2, 1, 1, 0, 25, 99, -1, 0, 0), nil);
    if (not f1["ok"] and f1["error"] == "invalid_argument") {
        forged_ok = forged_ok + 1;
    }
    let f2: map = try_arr_op("plan1_list",
        list(list(1, 2, 3, 4)),
        list(2, 2, 1, 1, 0, 99, 0, -1, 0, 0), nil);
    if (not f2["ok"] and f2["error"] == "invalid_argument") {
        forged_ok = forged_ok + 1;
    }
    let f3: map = try_arr_op("plan1_list",
        list(list(1, 2, 3, 4)),
        list(2, 2, 1, 1, 0, 31, 0, -1, 2, 1), nil);
    if (not f3["ok"] and f3["error"] == "invalid_argument") {
        forged_ok = forged_ok + 1;
    }
    let f4: map = try_arr_op("plan1_list",
        list(list(1, 2, 3, 4)), list(2, 2, 1), nil);
    if (not f4["ok"] and f4["error"] == "invalid_argument") {
        forged_ok = forged_ok + 1;
    }
    let f5: map = try_arr_op("plan1_ml",
        list(424242),
        list(2, 2, 1, 1, 0, 25, 0, -1, 0, 0), nil);
    if (f5["ok"] and type(f5["value"]) == "map" and
        f5["value"]["error"] == "invalid_handle") {
        forged_ok = forged_ok + 1;
    }
    let f6: map = try_arr_op("plan1_list",
        list(list(1, 2)),
        list(2, 2, 1, 1, 0, 25, 0, -1, 0, 0), nil);
    if (f6["ok"] and type(f6["value"]) == "map" and
        f6["value"]["error"] == "dimension_mismatch") {
        forged_ok = forged_ok + 1;
    }
    print("S", "forged_program_rejected", forged_ok);

    # Determinism: same plan + inputs, identical output values.
    let det_in: map = {"x": list(0.25, 1, 2, 4, -0.5, -2),
                       "y": list(2, 0.5, -1, 0.25, 4, -0.5)};
    show_vec("det_a", plan_run_list(chain_plan, det_in));
    show_vec("det_b", plan_run_list(chain_plan, det_in));
    return 0;
}
"""


def run_program(env_extra=None):
    program = PROGRAM.replace("__CASES__", generated_cases())
    env = dict(os.environ)
    if env_extra:
        env.update(env_extra)
    with tempfile.TemporaryDirectory() as tmp:
        src = pathlib.Path(tmp) / "plan_case.n3"
        src.write_text(program, encoding="utf-8")
        proc = subprocess.run(
            [sys.executable, str(ROOT / "tools" / "nod3.py"),
             "run", str(src)],
            capture_output=True, text=True, cwd=ROOT, timeout=600,
            env=env)
    if proc.returncode != 0:
        print(proc.stdout)
        print(proc.stderr, file=sys.stderr)
        raise SystemExit(f"NOD3 program failed rc={proc.returncode}")
    vecs, scalars, errors, kernels = {}, {}, {}, {}
    hashes, canons, texts, describes = {}, {}, {}, {}
    elems = {}
    for line in proc.stdout.splitlines():
        parts = line.split()
        if not parts:
            continue
        kind = parts[0]
        if kind == "V":
            elems[parts[1]] = {}
        elif kind == "E":
            elems[parts[1]][int(parts[2])] = float(parts[3])
        elif kind == "S":
            scalars[parts[1]] = float(parts[2])
        elif kind == "X":
            errors[parts[1]] = {
                "error": parts[2],
                "nrepairs": int(parts[3]) if len(parts) > 3 else 0,
                "problems": parts[4].split(",")
                if len(parts) > 4 else [],
                "fields": parts[5].split(",")
                if len(parts) > 5 else [],
                "op_index": int(parts[6]) if len(parts) > 6 else None,
                "element_index": int(parts[7])
                if len(parts) > 7 else None,
            }
        elif kind == "K":
            kernels[parts[1]] = parts[2]
        elif kind == "H":
            hashes[parts[1]] = parts[2]
        elif kind == "C":
            canons[parts[1]] = parts[2]
        elif kind == "T":
            texts[parts[1]] = parts[2]
        elif kind == "D":
            describes.setdefault(parts[1], {})[int(parts[2])] = \
                " ".join(parts[3:])
    for label, by_index in elems.items():
        vecs[label] = [by_index[i] for i in sorted(by_index)]
    return vecs, scalars, errors, kernels, hashes, canons, texts, \
        describes, proc.stdout


def main() -> int:
    vecs, scalars, errors, kernels, hashes, canons, texts, \
        describes, raw = run_program()

    def scalar(label, want, tol=1e-12):
        check(f"scalar {label}",
              label in scalars and close(scalars[label], want, tol),
              f"got {scalars.get(label)} want {want}")

    def err(label, want_error, want_problem=None, op_index=None,
            element_index=None):
        got = errors.get(label, {})
        ok = (got.get("error") == want_error
              and got.get("nrepairs", 0) >= 1)
        if want_problem is not None:
            ok = ok and any(want_problem in p
                            for p in got.get("problems", []))
        if op_index is not None:
            ok = ok and got.get("op_index") == op_index
        if element_index is not None:
            ok = ok and got.get("element_index") == element_index
        check(f"error {label}", ok, f"got {got}")

    scalar("catalog_ops", 22)

    # Differential cases vs direct Python calculation.
    for label, inputs, ops, shape, oracle_inputs in CASES:
        want = oracle(ops, oracle_inputs)
        check(f"plan {label}", vec_close(vecs.get(label), want),
              f"got {vecs.get(label)} want {want}")
    check("kernel vector default",
          kernels.get("chain") == "vector", str(kernels))
    check("kernel row_broadcast",
          kernels.get("row_bcast") == "row_broadcast")
    check("kernel scalar_inputs stays vector",
          kernels.get("scalar_bcast") == "vector")
    check("kernel row+scalar is row_broadcast",
          kernels.get("row_scalar_bcast") == "row_broadcast")

    # Scalar kernel.
    check("kernel scalar", kernels.get("scalar_case") == "scalar")
    scalar("scalar_case", math.tanh(0.5))
    err("err_scalar_on_vector", "kernel_mismatch", "vector")
    check("specialize leaves original unspecialized",
          texts.get("orig_kernel") == "unspecialized")
    check("re-specialize declares new kernel",
          kernels.get("respec") == "vector")

    # Describe / canonical / hash.
    check("hash invariant to input+field order",
          hashes.get("hash_p1") == hashes.get("hash_p2")
          and len(hashes.get("hash_p1", "")) == 64, str(hashes))
    check("hash changes with constant",
          hashes.get("hash_p1") != hashes.get("hash_p3"))
    check("hash changes with specialization",
          hashes.get("hash_p1") != hashes.get("hash_p1_spec"))
    canon = canons.get("canon_p1", "")
    check("hash is sha256 of canonical text",
          hashlib.sha256(canon.encode()).hexdigest()
          == hashes.get("hash_p1"), canon)
    bits01 = struct.pack(">d", 0.1).hex()
    check("canonical carries exact f64 bits of constants",
          f"k={bits01}" in canon, canon)
    check("canonical sorts inputs", "inputs=x,y" in canon, canon)
    desc = [describes.get("describe", {}).get(i, "")
            for i in range(6)]
    check("describe declares kernel/shape/ops/hash",
          desc[0].startswith("plan v1 kernel=vector shape=2x3")
          and desc[1] == "inputs: x, y"
          and desc[2] == "$0 = scale(x, k=0.1)"
          and desc[3] == "$1 = add($0, y)"
          and desc[4] == "output: $1"
          and desc[5] == f"hash: {hashes.get('hash_p1_spec')}",
          str(desc))
    check("plan_make copies caller op maps",
          hashes.get("hash_mut_after")
          == hashes.get("hash_mut_ref"))

    # Validation errors.
    err("err_unknown_op", "plan_invalid", "unknown_op:fft")
    err("err_forward_ref", "plan_invalid", "forward_ref")
    err("err_unknown_input", "plan_invalid", "unknown_input:z")
    err("err_dead_op", "plan_invalid", "dead_op")
    err("err_unused_input", "plan_invalid", "unused_input:y")
    err("err_clamp_range", "plan_invalid", "lo_above_hi")
    err("err_b_and_k", "plan_invalid", "operand_count")
    err("err_unknown_field", "plan_invalid", "unknown_field")
    err("err_bad_name", "plan_invalid", "bad_name")
    err("err_dup_input", "plan_invalid", "duplicate:x")
    err("err_empty_ops", "plan_invalid", "missing_or_empty")
    err("err_not_a_plan", "plan_invalid", "type:list")
    err("err_hand_kernel", "plan_invalid", "kernel_mismatch")
    err("err_shape_no_kernel", "plan_invalid",
        "shape_without_kernel")
    err("err_dtype", "plan_invalid", "unsupported:f32")
    err("err_row_unknown", "plan_invalid", "unknown_input:z")
    err("err_bcast_scalar", "plan_invalid", "broadcast_on_scalar")
    err("err_shape_too_large", "plan_invalid", "array_too_large")
    multi = errors.get("err_multi", {})
    check("validation collects multiple repairs",
          multi.get("error") == "plan_invalid"
          and multi.get("nrepairs", 0) >= 3, str(multi))

    # Run-time errors.
    err("err_unspecialized", "plan_not_specialized",
        "unspecialized")
    err("err_missing_input", "plan_input_mismatch", "missing")
    err("err_extra_input", "plan_input_mismatch", "unknown_input")
    err("err_wrong_length", "dimension_mismatch", "length:3")
    err("err_domain", "domain_error", op_index=1, element_index=2)
    err("err_div_zero", "division_by_zero", op_index=0,
        element_index=1)
    err("err_exp_overflow", "non_finite_result", op_index=0,
        element_index=1)
    scalar("exp_underflow", 0.0)
    err("err_mul_overflow", "non_finite_result", element_index=1)
    err("err_invalid_data", "invalid_data", element_index=2)
    scalar("input_kept", -2)

    # ml handles: same chain as the list differential.
    chain_ops = [o for label, _, o, _, _ in CASES
                 if label == "chain"][0]
    check("ml chain matches oracle",
          vec_close(vecs.get("ml_chain"),
                    oracle(chain_ops, {"x": X, "y": Y})),
          str(vecs.get("ml_chain")))
    scalar("ml_rows", 2)
    scalar("ml_input_kept", -2)
    err("err_ml_shape", "dimension_mismatch", "shape:1x2")
    err("err_ml_handle", "invalid_handle")
    scalar("ml_row_bcast_11", 19.5)
    scalar("ml_leak_loop_ok", 200)

    # Views.
    scalar("view_block_00", 6)
    scalar("view_block_11", 11)
    scalar("view_shared_base", 99)
    scalar("view_shared_parent", 99)
    scalar("view_copy_indep_base", 99)
    scalar("view_copy_value", 7)
    scalar("view_copy_stride", 2)
    scalar("view_materialize_indep", 99)
    check("view_flat", vecs.get("view_flat") == [99, 7, 10, 11],
          str(vecs.get("view_flat")))
    check("view_strided_flat",
          vecs.get("view_strided_flat") == [1, 2, 9, 10],
          str(vecs.get("view_strided_flat")))
    scalar("view_from_rows_indep", 1)
    scalar("view_to_ml_10", 10)
    err("err_view_stride", "view_invalid", "stride_below_cols")
    err("err_view_window", "view_invalid", "out_of_base")
    err("err_view_huge_stride", "view_invalid",
        "missing_or_range")
    err("err_view_slice", "invalid_shape", "out_of_range")
    err("err_view_get_oob", "index_out_of_range")
    err("err_view_set_type", "invalid_data")
    err("err_view_ragged", "view_invalid", "ragged")
    err("err_view_unknown_field", "view_invalid", "unknown_field")
    err("err_view_base_type", "invalid_data")
    err("err_view_flat_type", "invalid_data")
    check("view then plan composition",
          vecs.get("view_then_plan") == [991, 71, 101, 111],
          str(vecs.get("view_then_plan")))

    # Determinism: exact same printed values twice.
    check("determinism repeat identical",
          vecs.get("det_a") is not None
          and vecs.get("det_a") == vecs.get("det_b"))

    # Native fused kernel: exact vs boxed, exact over handles,
    # row-major first error across parallel blocks, defined
    # pow/reciprocal errors, const-only, forged programs.
    scalar("native_chain_mismatch", 0)
    scalar("native_ml_exact_mismatch", 0)
    scalar("native_exact_mismatch", 0)
    scalar("native_tanh_ml_mismatch", 0)
    err("err_native_div_before_invalid", "division_by_zero",
        op_index=0, element_index=30000)
    err("err_native_invalid_before_div", "invalid_data",
        op_index=-1, element_index=100)
    err("err_native_pow_domain", "domain_error", op_index=0,
        element_index=0)
    err("err_native_pow_zero_neg", "division_by_zero",
        op_index=0, element_index=0)
    err("err_native_pow_overflow", "non_finite_result",
        op_index=0, element_index=0)
    err("err_native_reciprocal_tiny", "non_finite_result",
        op_index=0, element_index=1)
    check("native const-only list",
          vecs.get("native_const_only") == [3.5, 3.5, 3.5, 3.5],
          str(vecs.get("native_const_only")))
    scalar("native_const_ml", 3.5)
    scalar("forged_program_rejected", 6)

    # Thread/SIMD determinism: the whole program output (every
    # value, error index and hash) is byte-identical with one
    # thread and SIMD off. The executable is cached, so this is
    # a re-run, not a rebuild.
    _, _, _, _, _, _, _, _, raw_1t = run_program(
        {"NOD3_THREADS": "1", "NOD3_SIMD": "off"})
    check("thread/SIMD determinism byte-identical",
          raw_1t == raw,
          "output differs at NOD3_THREADS=1 NOD3_SIMD=off")

    print(f"\n{CHECKS - len(FAILURES)}/{CHECKS} checks passed")
    if FAILURES:
        print("FAILURES:", ", ".join(FAILURES))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
