# Plans and views: `std/plan.n3`

Declarative fused elementwise computation and shared slicing
views, as **data**. Mini-spec L1: this file plus the header of
`std/plan.n3`; evidence is `tests/plan_integration.py`
(differential vs direct Python calculation for every op, all
three kernels, ml handles, views, errors; native kernel exact
vs the boxed executor at parallel size, forged-program and
thread/SIMD determinism checks) and `bench/plan/REPORT.md`
(interleaved benchmark vs the boxed executor, the boxed `num_*`
chain, the native `ml_*` chain, and numpy).

```nod3
import "std/plan.n3";
fn main() -> int {
    let made: map = plan_make(list("x", "y"), list(
        {"op": "scale", "a": "x", "k": 2},
        {"op": "add", "a": "$0", "b": "y"},
        {"op": "clamp", "a": "$1", "lo": -1, "hi": 1},
        {"op": "tanh", "a": "$2"}));
    let spec: map = plan_specialize(made["value"],
        {"rows": 2, "cols": 3, "row_inputs": list("y")});
    print(plan_describe(spec["value"])["value"]);
    let ran: map = plan_run_list(spec["value"],
        {"x": list(0, 0.5, -0.5, 1, -1, 2),
         "y": list(0.1, 0.2, 0.3)});
    print(ran["value"][0]);
    return 0;
}
```

Importing `std/plan.n3` also imports `std/ml.n3`, `std/hash.n3`
and `std/sort.n3` (relative imports inside `std/`, same
convention as `std/fs.n3`). No capability declaration: pure
computation, no I/O, no dependency. `std/numeric.n3` and
`std/ml.n3` are **not modified** by this package; it sits beside
them. The one native piece is the marked PLAN SECTION appended
at the tail of `include/nod3_pack_array.h`; no existing pack
kernel or op is modified.

## Why a plan, in one paragraph

Broadcasting languages fuse an elementwise expression into one
pass by compiler magic: the expression is syntax, specialization
is dispatch, and neither the fused program nor the chosen method
is a value you can print, hash, store, diff, or reject before
running. Here the fused program **is** a value: a map of ops you
can validate (with repairs), describe, hash canonically,
specialize for a declared shape/type, and only then execute in
one pass with no intermediate arrays. The specialization choice
is written into the plan data by `plan_specialize`; the executor
follows the declared kernel and refuses mismatches instead of
silently re-dispatching. That is the whole trick, and it needs
no JIT, no multiple dispatch, and no new core language.

## The plan data model

```text
{"kind": "plan", "version": 1,
 "inputs": ["x", "y"],
 "ops": [{"op": "scale", "a": "x", "k": 2},
         {"op": "add", "a": "$0", "b": "y"},
         {"op": "tanh", "a": "$1"}],
 "kernel": "unspecialized"}            # until plan_specialize
```

- Ops are SSA over **one element**: `a`/`b` name an input or
  `"$i"`, the result of an earlier op. The last op is the
  output. Forward references are a validation error.
- Op catalog (`plan_catalog()` returns it as data):
  binary `add sub mul div pow min max` (operand `b` a reference
  **or** `k` a constant, exactly one), scalar `scale shift`
  (`a`, `k`), unary `square sqrt exp log log10 tanh sigmoid
  abs neg reciprocal relu` (`a`), `clamp` (`a`, `lo`, `hi`,
  `lo <= hi`), `const` (`k`).
- Limits: at most 16 inputs, 256 ops. Input names match
  `[A-Za-z_][A-Za-z0-9_]*` (never confusable with `"$i"`).
- Dead code is an error, not a no-op: an input nobody reads or
  an intermediate op nobody references fails validation with a
  repair. In a declarative program that is almost always a
  wiring mistake, and it is cheaper to say so before running.
- `plan_make(inputs, ops)` validates and returns the
  **normalized** plan: inputs sorted (references are by name, so
  declaration order is not semantic), ops copied field by field.
  Mutating the caller's op maps afterwards changes nothing.
  `plan_validate(plan)` does the same for a hand-written plan
  map and rejects unknown fields everywhere.

## Validation and repairs

Every public function returns
`{ok, value, error, repairs}` where `repairs` is a list of
`{field, problem, repair}` (the `std/schema.n3` convention),
empty on success. Validation collects **every** problem it can
find — unknown op, forward reference, unknown input, dead op,
unused input, `lo > hi`, both `b` and `k`, unknown field, bad
or duplicate input name, hand-written kernel inconsistent with
the shape, unsupported dtype, broadcast on a 1×1 shape, shape
over the pack cap — each with a repair an LLM or a human can
apply without guessing. The error name for all of these is
`plan_invalid`; the repairs carry the specifics.

## Specialization: declared, before execution

`plan_specialize(plan, shape)` returns a **new** plan (the
original stays unspecialized) with `shape` and `kernel` written
into it:

```text
shape = {"rows": R, "cols": C, "dtype": "f64",
         "row_inputs": [...], "scalar_inputs": [...]}
```

`dtype` defaults to `"f64"` and is written explicitly; any
other dtype is a validation error (only f64 exists — convert
first, stated plainly). Kernel choice is a pure function of the
shape, in one place in the source:

| shape | kernel |
|---|---|
| `rows*cols == 1` | `scalar` |
| some `row_inputs` | `row_broadcast` |
| otherwise | `vector` |

`scalar_inputs` (length-1 / 1×1 inputs) broadcast under any
kernel and do not change the choice. Re-specializing is allowed
and explicit: the new shape/kernel replace the old in the
returned data. A hand-written plan whose `kernel` disagrees
with its `shape` fails validation — you re-run
`plan_specialize`, you do not edit the kernel field.

Execution refuses, with named errors and repairs, rather than
adapting silently:

- unspecialized plan → `plan_not_specialized`
- `plan_run_scalar` on a non-scalar kernel → `kernel_mismatch`
- input map missing/extra names → `plan_input_mismatch`
- wrong length / handle shape for the declared shape →
  `dimension_mismatch`

## Execution: one pass, no intermediate arrays

- `plan_run_list(plan, inputs)` — flat row-major lists in
  (full inputs `rows*cols`, row inputs `cols`, scalar inputs
  `1`), new flat list out. Any specialized kernel.
- `plan_run_scalar(plan, inputs)` — name → num in, num out.
  Scalar kernel only.
- `plan_run_ml(plan, inputs)` — name → ml handle in
  (`rows×cols`, row inputs `1×cols`, scalar inputs `1×1`), one
  new handle out (caller closes it). Inputs are never mutated
  or closed, and on error no handle is created. A 200-iteration
  run loop in the test proves no intermediate handle leaks
  against the 64-live-array budget.

The pass itself is a **native fused kernel** in the array pack:
the marked PLAN SECTION at the tail of
`include/nod3_pack_array.h`. It executes the whole op DAG in
one pass over dense f64 buffers, op by op over cache-sized
blocks with one scratch buffer per register slot —
`plan_run_ml` reads the input handles' buffers directly (no
boxed extraction, exactly one result handle), `plan_run_list`
converts the boxed list elements in the same pass and writes
the output list directly. No intermediate array, list, row
list, or handle is created for any op, however long the chain;
the only intermediates are the block scratch buffers in cache.
Each op is a tight loop: add/sub/mul/scale/shift/relu/tanh/
sigmoid reuse the pack kernels (SIMD clones included), the
rest are IEEE-exact loops the compiler may vectorize, and
exp/log/log10/pow/sqrt stay scalar libm. There is **no new public builtin**: `std/plan.n3`
encodes the validated plan once per run as a flat program list
(`[rows, cols, n_in, n_ops, kind per input, per op: code,
aslot, bslot, k, hi]`) and calls the existing `try_arr_op`
builtin with the internal op names `plan1_ml` / `plan1_list`;
the pack tail section interposes on `n3g_try_arr_op` for the
runtime dispatch and forwards every other op to the original
function unchanged. The pack re-validates the program (shape,
op codes, operand slots, finite constants, clamp range) before
touching an element, because any program can call `try_arr_op`
with a forged list: that is the defined error
`invalid_argument`, never a crash. Element errors come back
as a detail map carrying `op_index` / `element_index` /
`input_index`, and `std/plan.n3` rebuilds exactly the named
error and repairs the boxed executor produces.

Where the backend has no plan section — the PE64 pack blob,
the `array_unavailable` stub, or a thread worker (pack
builtins are refused there by design) — the internal op is
refused with a defined error and execution falls back to the
boxed single-pass executor in `std/plan.n3` (`_plan_exec`:
predecoded parallel code/slot/constant lists, one reused
register list, inline checked dispatch per op). The scalar
kernel always runs boxed (one element), and `plan_run_list`
outputs past the 1,000,000-element language list cap stay
boxed so behavior there is unchanged. Same semantics and
errors on every path; output bits are the same too except
tanh/sigmoid (below). Only speed differs otherwise, and
`bench/plan/` measures both.

Parallelism is the pack's: disjoint contiguous element blocks
through `n3g_arr_run`, parallel from 16,384 elements. Every
output element is computed by the identical expression
whatever the thread count, scheduling, or SIMD level: pack
kernels are bit-identical across their clones by the pack
contract, and the manual loops are IEEE-exact per lane. The
test re-runs its whole program at `NOD3_THREADS=1` /
`NOD3_SIMD=off` and requires byte-identical output.

### Element errors and determinism

Checked arithmetic, same contract as `std/numeric.n3`: never
inf/nan. `division_by_zero`, `domain_error` (sqrt/log/pow),
`non_finite_result` (overflow, checked before the arithmetic),
`invalid_data` (non-num or non-finite element) — each with
`op_index`, `element_index`, `row`, `col` and a repair,
stopping at the first failing element in row-major order. In
the native kernel each op computes its block and a scalar
rescan with the boxed pre-checks runs only when a result is
non-finite or exactly `DBL_MAX` — the only place plain IEEE
arithmetic and the pre-checks can disagree — so overflow,
domain, and div0 errors, boundary cases included, are the
boxed ones. Each input/op records its first failing element
and the reported error is the minimum (element, op) over all
of them and all blocks, at any thread count: an op error on
element *i* beats `invalid_data` on element *i+1*, and
`invalid_data` on element *i* beats its own ops — the boxed
precedence, tested across parallel blocks. No partial output
is returned; inputs are never mutated, including on failure.
`tanh`/`sigmoid` in the native kernel are the pack kernels,
so their bits are the `ml_tanh`/`ml_sigmoid` bits (expm
polynomial, within the pack's measured ulp bound of libm)
rather than the boxed executor's libm-`exp` formula — the
same two tanh variants `std/numeric.n3`'s native delegate and
the boxed loop already had, declared here instead of hidden.
Every other op is bit-identical to the boxed executor on the
same platform/libm; `exp` underflow below −745.2 is exactly
0. Same plan + same inputs = same bits every run, thread
count, and SIMD level (elementwise ops have no reduction
order to declare; the test asserts exact repeat and
byte-identical cross-setting equality, exact native-vs-boxed
equality on a non-transcendental plan, and tolerance equality
on the tanh/sigmoid chain).

## Inspectability: describe and canonical hash

`plan_describe(plan)` renders the normalized plan
deterministically:

```text
plan v1 kernel=row_broadcast shape=2x3 dtype=f64 row_inputs=y scalar_inputs=
inputs: x, y
$0 = scale(x, k=2)
$1 = add($0, y)
output: $1
hash: <sha256 hex>
```

`plan_canonical(plan)` is the exact canonical text form and
`plan_hash(plan)` is its SHA-256 hex (via `std/hash.n3`).
Canonical means: map field order, input declaration order, and
`1` vs `1.0` cannot change it; any semantic change — op,
operand, constant, kernel, shape — does. Constants are encoded
as their exact IEEE-754 bits (16 hex digits, −0 normalized to
0), so two constants that print alike at `%.15g` still hash
differently. Specializing a plan changes its hash: the hash
identifies the declared computation **including** its kernel,
which is what an audit or a cache key wants.

Note: `std/canon.n3` is not used. At the time of writing it
does not compile standalone (`canon_hash_bytes` calls `hash_k`,
removed from `std/hash.n3` by the hash-native refactor), and
this package only adds new files, so the canonical form is
defined here instead of depending on a broken import.

## Views: shared slicing as data

```text
{"kind": "view", "base": flat_list, "offset": int,
 "rows": int, "cols": int, "stride": int}
```

Element `(r, c)` is `base[offset + r*stride + c]`.
`view_make(base, offset, rows, cols, stride)`,
`view_from_rows(rows)`, `view_slice(view, r0, r1, c0, c1)`
(half-open, no clamping, no negative indices),
`view_get`/`view_set`, `view_shape`, `view_flat`,
`view_materialize` (row lists), `view_copy`, `view_to_ml`,
`view_validate`.

Ownership rules — the whole contract:

- `view_make` and `view_slice` **share** the base list.
  `view_set` writes through: the base list and every view over
  it see the change. This is the point of a view, and it is
  stated here instead of being a surprise.
- `view_copy`, `view_flat`, `view_materialize`, `view_to_ml`
  **copy**: later writes through any view do not touch the
  copy, and vice versa. `view_from_rows` copies the caller's
  rows; the view's own base is reachable as `view["base"]`.
- A view owns nothing and closes nothing. Growing the base with
  `push` does not change the window. Replacing base elements is
  visible through the view; a non-num replacement is
  `invalid_data` on access, never a crash (window element types
  are checked on access precisely because the base is shared
  and mutable — a check at `view_make` would prove nothing).
- `stride >= cols`, so rows of one view never overlap each
  other. There is no column step: the data model has one
  stride, so a strided-column selection is `view_materialize`
  plus a new view — stated plainly instead of faked with a
  second hidden stride.

Errors: `view_invalid` (structure, with repairs),
`invalid_shape` (slice window), `index_out_of_range` (get/set),
`invalid_data` (non-num element or value).

Composition is explicit: `view_flat` (a copy) feeds
`plan_run_list`; `view_to_ml` feeds `plan_run_ml`. There is no
hidden materialization inside the executor.

## Honest boundaries

- Elementwise only. No matmul, reduction, scan, or stencil in a
  plan; those stay in `std/ml.n3` / `std/numeric.n3`. A plan is
  a DAG of scalar ops per element, not a general program: no
  conditionals, no data-dependent control flow (`min`/`max`/
  `clamp`/`relu` are the selection ops).
- The native kernel interprets the op sequence over blocks,
  it does not generate code per plan: one tight loop per op
  per block (pack SIMD kernels where they exist, scalar libm
  for exp/log/pow), parallel across blocks. Against numpy's
  per-op vectorized temporaries that wins or loses by
  workload shape and size — `bench/plan/REPORT.md` measures
  the fused native kernel, the boxed executor, the `num_*`
  and `ml_*` chains, and numpy interleaved and says where
  each stands, including the per-run validation/encoding
  overhead that dominates at small sizes. What the plan buys
  at any size is one pass, no intermediates, and a
  computation you can inspect, validate, and hash before it
  runs.
- The internal `plan1_ml` / `plan1_list` op names are not a
  public API: they exist so `std/plan.n3` can reach the pack
  kernel without a new builtin or a frontend change. Calling
  them directly with a forged program is a defined error, and
  their wire format may change with the plan version.
- 2D shapes, f64 only, pack caps apply (`rows*cols <=
  4194304`; list inputs additionally bounded by the language
  list cap). No sparse, no complex, no autograd, no GPU.
- Specialization is declarative and pre-execution, not
  compiler code generation: the kernel is chosen from declared
  shape/type data and recorded in the plan, and the native
  fused kernel interprets that declared layout (full / row /
  scalar inputs) — it does not generate code per plan, and it
  never re-decides the kernel from the data.
