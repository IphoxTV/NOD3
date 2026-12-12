# Data (SUPERARE blocco 6): `std/data.n3`

Declarative analytic queries as **data**, two engines. No new
builtins (92 unchanged), no dependency beyond what the packs
already load at runtime.

## 1. Declarative SQL over SQLite

`data_query(db, spec)` builds one parameterized statement from a
spec map and runs it through the SQLite pack (`docs/sqlite.md`):
`from`/`as`, one inner `join {table,as,on_left,on_right}`,
`where` list of `{col,op,value}` (op `= != < <= > >=`, values
**always bound**, never inlined), `group_by`, `select` list of
`{col[,as]}` or `{agg,col,as}` (agg `count sum avg min max`; col
may be `a.b` or `a.b * c.d`), `order_by`, `order_desc`, `limit`.
Identifiers are validated `[A-Za-z_][A-Za-z0-9_]*` (optionally
alias-qualified); anything else returns `invalid_identifier` and
executes nothing. Spec shape is validated too: `order_by` and
`group_by` are **lists** of columns, `order_desc` is a bool,
`limit` an int, `where`/`select` lists of maps, `join` a map
(absent, not nil, when unused); unknown keys (a typo'd `oder_by`)
and wrong-typed values return `invalid_spec` and execute nothing
— never a runtime crash, never silently ignored. Injection is impossible through values (bound)
and through identifiers (validated). Indexes are plain SQL DDL
through `sqlite_exec` (the bench creates `idx_sales_k` /
`idx_sales_amount`). Requires `file_read`+`file_write`
capabilities, like the SQLite pack. Result rows are capped by the
pack at 10000 — analytic queries aggregate in the engine, which
is the point.

## 2. Columnar dataframe over dense arrays

A frame is a dense f64 handle `N x 2 [key, value]` plus a
dimension table `G x 1`. `data_col_seq(n,mul,add,mod)` builds a
deterministic column `(i*mul+add)%mod` (array-pack `seq:` create
mode, exact int64, reproducible in numpy/SQL);
`data_col_frame(key_col, values)` hstacks two `N x 1` columns;
`data_col_join_groupby(frame, dim, threshold)` is one C pass in
the array pack (`join_groupby` op): filter `value >= threshold`,
join `dim[key]`, group by key → `G x 3 [key, count, sum]`.
Keys must be integers in `[0,G)` (`invalid_data` otherwise, input
untouched). No capability: pure compute. General C11 only; PE64
rejects `try_arr_*`/`try_sqlite_*` (declared divergence).

## Measured (local Linux, `bench/superare/blocco68_bench.py data`)

Same dataset everywhere (200,000 sales rows, key=`(i*37)%100`,
amount=`(i*91+13)%1000`, dim rate=`1+(k%7)*0.5`), same query
(filter `amount>=500`, join dim, group by key, count +
sum(amount*rate)), oracle-checked group by group in Python,
per-query median of 15 in-process repeats; cold wall includes
setup + startup + all repeats.

| arm | query median | cold wall |
|---|---|---|
| NOD3 columnar (`join_groupby`) | **0.79 ms** | 0.022 s |
| pandas 2.1.4 merge+filter+groupby | 16.4 ms | 1.24 s |
| NOD3 declarative `data_query` (SQLite) | 106 ms | 1.83 s |
| Python `sqlite3`, same SQL | 108 ms | 1.99 s |

Honest reading: the columnar kernel is ~21x pandas and ~135x
SQLite on this query because it is one pass over dense doubles
with no row materialization — the same reason pandas beats
row-at-a-time SQL here, taken one step further. The declarative
SQLite arm is at parity with Python `sqlite3` (same engine, same
SQL; the win there is the spec-as-data surface and bound values,
not speed). Setup (recursive-CTE insert of 200k rows) dominates
both SQLite cold walls equally. Limits: columnar keys are dense
integers `0..G-1` (dictionary-encode strings first), one join
dimension, aggregates count/sum (avg = sum/count); anything
richer belongs in the SQLite arm.

## 3. Dictionary encoding, full aggregates, sparse join (SUPERARE2 blocco 6)

String categories no longer need hand-encoding:
`data_dict_encode(labels)` is one C hash pass in the array pack
(`try_arr_create` with a string list) returning
`{codes: Nx1 handle, dict: list}` — dense codes `0..G-1` in
first-appearance order (pandas `factorize(sort=False)` semantics),
`dict[code]` is the label. `data_dict_decode(dict, codes_list)`
and `data_dict_codes_list(codes)` round-trip small results.

`data_groupby_agg(frame, dim, threshold)` extends the kernel to
the full aggregate set in the same single pass: `G x 6`
`[key, count, sum, avg, min, max]` over the joined value
`value*dim[key]`, filter `value >= threshold`. An empty group is
all-zero (declared; pandas gives NaN for avg/min/max there).
`data_agg_rows(agg, dict)` returns labelled row maps.

`data_join_lookup(keys, dim)` joins sparse integer keys (any sign,
`|k| <= 2^53`) against an unsorted `M x 2 [key, value]` dimension
through a C open-addressing hash index, preserving key order.
Duplicate dimension keys and missing keys are `invalid_data`
(total inner join, declared — no silent NaN/0 fill).

Measured (`bench/superare/blocco6_bench.py data`, 200,000 rows,
100 string categories, filter+join+groupby count/sum/avg/min/max,
oracle-checked per group; VM shared and noisy, ranges across
runs in `bench/superare/REPORT.md`): the aggregate kernel is
~1 ms against tens of ms for pandas merge+groupby and >100 ms
for indexed SQLite TEXT group-by; dictionary encoding is the
same order as pandas `factorize`; sparse `join_lookup` is ~2 ms
against tens of ms (pandas merge) and >100 ms (SQLite join).
Cold wall favors NOD3 (no interpreter/pandas import). Limits
unchanged: one join dimension in the dense kernel, f64 values,
64 live arrays; richer queries belong in the SQLite arm.
