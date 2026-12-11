# NOD3 standard library (`std/`)

Modules written in NOD3 itself, importable with the normal import syntax.
They stay inside the declared General/IR79 subset (`TARGETS.md`): at most
4 parameters per function. Lists are never mutated
by these functions: sort/reverse return new lists.

> The older `core_math.n3` and `physics_kinematics.n3` in this folder are
> **not** part of this library: they are graph-DSL (v2.2) files, used via
> the `graph "..." as g;` bridge, not via `import`.

## Importing

Import paths are relative to the importing file and cannot contain `../`,
but `std/...` imports fall back to `$NOD3_HOME/std/...` and to `std/`,
`../std/`, `../../std/`, `../../../std/` from the working directory, so
programs in subdirectories can import the standard library:

```nod3
import "std/sort.n3";              // plain: names merged
import "std/text.n3" as Text;      // qualified: Text.trim(...)
```

Demo (repo root): `python3 tools/nod3.py run std_demo.n3`

Note the native ceilings when importing several modules at once: IR79
allows 32 functions total (including `main`) and 32 string-literal slots
by default. All four modules together define 26 functions, so a program
importing everything plus a small `main` still fits; a program with many
of its own functions should import only the modules it needs.

## Modules

### `sort.n3` — sorting (insertion sort, O(n²), stable, returns a copy)

| Function | Signature | Notes |
|---|---|---|
| `sort_num` | `(list) -> list` | ascending, elements must be `num` |
| `sort_num_desc` | `(list) -> list` | descending |
| `sort_str` | `(list) -> list` | ascending byte order, elements must be `str` |
| `is_sorted_num` | `(list) -> bool` | empty/singleton: `true` |

### `text.n3` — strings (bytes; ASCII structure, UTF-8 passes through)

| Function | Signature | Notes |
|---|---|---|
| `is_space` | `(str) -> bool` | space, tab, LF, CR |
| `trim` | `(str) -> str` | strips those bytes at both ends |
| `starts_with` | `(str, str) -> bool` | |
| `ends_with` | `(str, str) -> bool` | |
| `replace` | `(str, str, str) -> str` | all non-overlapping occurrences; empty `from` = unchanged |
| `repeat_str` | `(str, int) -> str` | `n <= 0` gives `""` |
| `pad_left` | `(str, int, str) -> str` | pad char: use a 1-byte string |
| `pad_right` | `(str, int, str) -> str` | pad char: use a 1-byte string |

### `list.n3` — list helpers, including map/filter over `fn` values

| Function | Signature | Notes |
|---|---|---|
| `sum_num` | `(list) -> num` | empty: `0` |
| `average_num` | `(list) -> num` | empty: `0` |
| `min_num` | `(list) -> any` | empty: `nil` |
| `max_num` | `(list) -> any` | empty: `nil` |
| `contains_value` | `(list, any) -> bool` | `==`: scalars by value, collections by identity |
| `count_value` | `(list, any) -> int` | same equality |
| `reverse_list` | `(list) -> list` | new list, input untouched |
| `map_list` | `(list, fn) -> list` | new list of `f(element)` |
| `filter_list` | `(list, fn) -> list` | elements where `f(element)` is true |

### `math.n3` — numeric helpers

| Function | Signature | Notes |
|---|---|---|
| `clamp` | `(num, num, num) -> num` | assumes `lo <= hi` |
| `sign` | `(num) -> int` | `-1`, `0`, `1` |
| `pow_int` | `(num, int) -> num` | negative exponent: reciprocal |
| `gcd` | `(int, int) -> int` | always `>= 0`; `gcd(0,0) = 0` |
| `lcm` | `(int, int) -> int` | `>= 0`; `0` if either operand is `0` |

## Tests

- `std_demo.n3` (repo root) exercises every function and prints
  deterministic output.
- `std/parity_list_case.n3` is the `std_list_map_filter` parity case
  (map/filter with capturing lambdas on both backends).
- `std/parity_sort_case.n3` is the `std_sort` case in the General/IR79
  parity corpus (`tests/parity/manifest.json`); it lives here because
  imports cannot use `../` to reach `std/` from `tests/parity/cases/`.
  The Windows CI job therefore compiles and runs `std/sort.n3` on the
  native PE64 backend too.
