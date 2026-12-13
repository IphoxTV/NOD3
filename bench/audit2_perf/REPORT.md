# Audit2 — fresh performance audit vs Python / Node / C / sqlite3 CLI

Date: 2026-12-13. Machine: shared VM, 4 cores, other agents running
in parallel the whole time. Load average (1 min) ranged 0.8–4.9
across sessions; every figure below states its session. Absolute
times are therefore indicative; the attributions that matter are
(1) within-workload interleaved ratios and (2) before/after A/B of
the same binary shape in one session. Go/Rust/Lua/Java are not
installed on this VM: no numbers for them, by declaration.

Versions: Python 3.12.3, Node v24.22.1, GCC 13.3.0, sqlite3 CLI
3.45.1. NOD3 General backend, `tools/nod3.py build` defaults
(gcc -O2 on the generated C).

## Method and boundaries

11 fresh workloads (not the existing bench shapes), each program
takes its size from argv (no constant folding), stdout must be
byte-identical across languages (verified every run), 7 reps
interleaved round-robin with rotating order, median wall time
**startup included**, median peak RSS via a tiny C launcher
(`rss_launch.c`, wait4; a fork from the Python runner would inherit
its RSS into ru_maxrss). Sources: `nod3/ py/ js/ c/` here; runner:
`run_audit.py` (builds/inputs only under `--work`, default
/tmp/audit2-build; `--repo` selects the std under test).

Idiomatic per language, declared per workload in the sources.
Notable asymmetries, all declared in code comments: Python
`sort_closure` uses a tuple key (no comparator calls), Python
sqlite uses `executemany`, Node fetch pools connections while
urllib/std-http open one per request, Node CSV is hand split/join
(no stdlib CSV; input is unquoted, NOD3 `parse_csv` pays for the
full RFC subset), the sqlite3 CLI parses a generated SQL script
(size baked in), C exists only where its stdlib has the shape
(upper/sort/tree/hello; no C JSON/CSV/map numbers invented).
Construction of the input data inside the program is included
where the source says so; json_parse/csv read a runner-generated
file (read included for everyone).

## Baseline (before fixes) — median ms, startup included

Session load 1.94 → 0.76. `results_before.json`.

| workload | NOD3 | Python | Node | C / sqlite3 CLI |
|---|---:|---:|---:|---:|
| startup hello (31 reps) | 2.7 | 105.2 | 412.0 | 2.6 |
| upper 1.1 MB | 289.3 | 95.6 | 301.3 | 3.5 |
| words_count 1.2 MB log | 395.0 | 119.8 | 502.4 | — |
| map_mixed 100k inc + sweep | 306.3 | 298.0 | 492.1 | — |
| rows_filter_sort 30k | 189.0 | 197.9 | 373.7 | — |
| json_parse 20k rec / ~0.9 MB | 30.3 | 120.0 | 375.8 | — |
| json_write 20k rec | 580.9 | 212.6 | 385.3 | — |
| csv_roundtrip 30k rows | 496.9 | 200.9 | 588.7 | — |
| sort_closure 50k, 2-key cmp | 893.2 | 265.2 | 273.5 | 22.7 |
| tree_closure depth 17 (262k nodes) | 670.2 | 1097.6 | 320.0 | 12.4 |
| sqlite_groupby 20k inserts | 87.8 | 105.3 | 251.1 | 101.2 (CLI) |
| http_client 200 GET loopback | 208.8 | 516.4 | 696.7 | — |

Peak RSS (same session): startup NOD3 1.4 MiB, C 1.3, Python 10.0,
Node 61.0. Workloads: NOD3 3–48 MiB (tree 47.6, json_write 33.3),
Python 12–40, Node 63–95, C 2.3–9.6. Exe sizes: NOD3 hello
26,184 B (C hello 15,960 B), hello with idiom+json+csv imported
but unused also 26,184 B (dead std eliminated; startup 3.6 ms),
rows_filter_sort (idiom) 128,776 B, http_client 161,296 B.

Strengths, honestly: startup ≈ C and 39×/155× under Python/Node
in that session; json_parse (native parser) 4×/12× under
Python/Node; sqlite and http_client fastest of the set; RSS and
exe size in C's league, far under Python/Node.

Worst true weaknesses (ratio and root cause, §below):
sort_closure (3.3× Python/Node total, ~40× C), tree_closure
(2.1× Node, 54× C), json_write (2.7× Python), csv (2.5× Python),
words_count (3.3× Python), upper (3× Python total, 83× C — most
of Python's 95.6 ms is its own startup, so the net gap is worse).

## Fixes applied in std/ (semantics identical, differential-tested)

`test_audit2.py`: 47 lines vs Python/reference computations
(upper chunk boundaries + UTF-8, words short/long/all-whitespace,
count/group with mixed key types, get_or/inc_key/add_key incl.
stored-nil error preserved, parse_int_or forms, CSV plain/CRLF/
bare-CR/quoted/error/blank cases, JSON repeated keys/escapes/
deep/unsupported). PASS before and after the last words change.

1. `std/idiom.n3` `words()`: long inputs normalise tab/LF/CR to
   space and `split()` in C instead of one slice per byte; trimmed
   + no double space returns the split pieces directly.
2. `std/idiom.n3` `count_by`/`group_count`/`group_by`/`group_sum`/
   `index_by`: no `str(x)` when x is already a string — the runtime
   `n3g_text` copies+interns a string input on every call.
   `inc_key`/`add_key`/`get_or`: get+set on the hot path instead
   of has+get+set; stored nil still errors/returns exactly as
   before. `parse_int_or`: try clean form before paying `trim()`.
3. `std/csv.n3` `parse_csv`: quote-free input (CRLF normalised,
   bare CR or any quote falls back to the full parser) splits
   rows/fields in C instead of one slice per byte.
4. `std/text.n3` `upper()`: 32 KiB chunks bound the split-piece
   lists each of the 26 replace passes materialises on long input
   (per-byte transform; a–z never occur inside UTF-8 sequences).
5. `std/json.n3` `to_json`: per-call escaped-key cache (record
   lists repeat keys; escaping is a per-byte validation scan;
   only successes cached, unsupported keys error identically).
   `std/bytes.n3` `type_code`: common kinds checked first.

A/B, same session, 9 interleaved reps, load ≈1.9, output identical
(`ab_results.json`). Controls (untouched paths) moved −1…−2%, so
the noise band is a few percent:

| workload | before ms | after ms | ratio |
|---|---:|---:|---:|
| words_count | 148.6 | 54.8 | 0.37 |
| json_write | 189.5 | 120.1 | 0.63 |
| csv_roundtrip | 178.5 | 123.7 | 0.69 |
| upper | 79.1 | 66.5 | 0.84 |
| map_mixed | 82.7 | 76.8 | 0.93 |
| rows_filter_sort | 62.8 | 63.1 | 1.00 (no claim) |
| json_parse (control) | 14.8 | 14.5 | 0.98 |
| sort_closure (control) | 389.6 | 386.2 | 0.99 |

After-session full run (`results_after.json`, load 2.07 → 4.92,
absolute times inflated, ratios interleaved): words_count now
0.92× Python total (was 3.3×), map_mixed 1.02×, rows 0.97×,
upper still 2.8× Python total, json_write 3.0×, csv 1.7×,
sort_closure 4.3×, tree 0.62× Python / 1.6× Node.

## Residual weaknesses, ordered by impact

These need src/runtime (not this front's property): diagnosis and
proposed patch shape only, nothing applied.

### 1. Closure call cost (sort, tree, every callback API)

Measured: tree walk with a closure visit costs +336 ms over the
plain recursive walk for 262,143 calls ≈ 1.28 µs/call; sort with
a constant comparator already costs +230 ms over construction
for ~780k comparisons (merge + call), each map lookup in the
comparator adds ~0.1–0.2 µs. Generated C shows why: every fn-value
call allocates an argument list (`n3g_b_list(2,...)`), then
`__fn_dispatch` does `n3g_enter_at` + roots registration + typed
checks + fn_id/env extraction + a switch. Python/Node closures
are direct calls. Proposed: store fn pointer+env in the value and
emit arity-specialised call sites (0/1/2 args, no argument list),
inline the dispatch switch at the call site when the callee set is
known, skip enter/roots for leaf closures that cannot trigger GC.
Mirror on PE64 IR79. This is the single largest lever: it taxes
sort_with, map/filter_list, group_by, tree walks, task/event APIs.

### 2. Interpreted std where neighbours have native code

`to_json` (+150 ms over construction for 20k records; per-byte
escape validation in `json_escape`), `upper` (26 C passes vs one
native pass; C total 2.6–3.5 ms), `parse_int_or` in a CSV sum
loop (+82 ms for 30k calls ≈ 2.7 µs each: fn call + result-map
allocation per call), `to_csv` (4 `contains` scans per cell).
Precedent exists: `__json_parse` and `__hash` internal primitives.
Proposed, in impact order: `__json_write`, `__upper` (mirror of
`n3g_b_lower`, ~15 lines in the runtime plus frontend/IR79
lowering; or a public `upper` builtin next to `lower`, a spec
decision), `__parse_int_or(s, fallback)` or result-map pooling.
Each needs the usual four-surface treatment; none is std-only.

### 3. Compile time is gcc re-optimising the runtime header

Baseline session, medians of 3, `--no-cache`: nod3 hello 803 ms,
hello_std 897 ms, rows (idiom) 3,411 ms; gcc -O2 hello.c 58 ms,
py_compile 60 ms, node --check 90 ms (last two produce no native
exe — declared non-equivalent). Breakdown (load ≈0.8–2.0):
nod3c frontend 49 ms, gcc -O2 on the 945 B generated hello.c
882 ms because it includes the 193,826 B runtime header; rows
generated C is 206,161 B (whole idiom graph, no tree-shaking of
the import). gcc -O1 on hello: 535 ms (−39%), exe 22,072 B vs
26,184 B, and sort_closure -O1 vs -O2 was 782.9 vs 794.0 ms
(one workload, noise-level). Proposed: ship/build the runtime
once as an object/archive (or PCH) and link it, declarations-only
header for generated code; and/or default -O1 with -O2 opt-in,
validated on more workloads first. Tools/src territory.

### 4. List-node allocation and RSS on tree shapes

Build alone: ~312 ms and 47.6 MiB peak for 262k three-element
lists (C struct tree: 12.4 ms total, 9.6 MiB; Python lists
40.2 MiB). Records exist as the nominal alternative; list literals
in recursive structures pay header+capacity+GC marking per node.
Proposed: small-list inline storage / exact-capacity literal
allocation audit in the runtime; measure before/after on this
workload. Lower priority than 1–3: Python is in the same RSS
league here, Node is worse.

### 5. Map literal-key access in hot comparators

`p["grp"]` compiles to `n3g_str("grp")` (pointer-cache hit) +
hash find, ~4 lookups per comparison in a two-key comparator.
Proposed: literal-key inline cache (entry index validated by a
map shape/version counter) in codegen+runtime. Subsumed partly
by 1 if comparator calls get cheap; still taxes rows/group code.

## Gate

All in a /tmp copy with the fixed std, nothing built in the repo:
differential `test_audit2.py` PASS (47 lines);
`tests/general_regression.py` PASS (100 checks);
`tests/parity/run_parity.py` General 74/74 PASS, native IR79
74 SKIPPED (Linux, declared — SKIPPED is not PASS; the new std
helpers `upper_chunk`/`csv_parse_plain` and literals still need
the Windows/IR79 arm to prove literal-budget safety);
`tests/check_consistency.py` PASS.

## Reproduce

```sh
python3 bench/audit2_perf/run_audit.py --repo /path/to/nod3-copy \
    --reps 7 --startup-reps 31 --compile
python3 bench/audit2_perf/test_audit2.py --repo /path/to/nod3-copy
```
