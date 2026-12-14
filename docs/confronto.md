# NOD3 vs Python — one task, measured

One real task, both programs written idiomatically against their
standard libraries, same input, byte-identical output, measured
interleaved in one session. No other claim is made from this page:
one task, one machine, one Python, one NOD3 backend (see
*Boundary* below). Reproduce with
`python3 bench/confronto/run.py` (writes
`bench/confronto/results.json`; datasets and the NOD3 binary are
generated, then deleted unless `--keep`).

## The task

Read a sales CSV (`id,date,category,amount_cents,quantity,status`),
keep `status == "paid"`, aggregate per category (orders,
revenue_cents, units, max_cents), print a report sorted by revenue
descending then category ascending, a `TOTAL` line, and a one-line
JSON summary. Money is integer cents in both programs, so no float
formatting is being compared. Canonical sources:
[`bench/confronto/task.n3`](../bench/confronto/task.n3) and
[`bench/confronto/task.py`](../bench/confronto/task.py) — copied
verbatim below.

<table>
<tr><th>NOD3 — task.n3 (56 lines, 2,029 B)</th><th>Python — task.py (47 lines, 1,545 B)</th></tr>
<tr valign="top"><td><pre># Sales CSV -&gt; per-category report + JSON summary line.
# Usage: task &lt;sales.csv&gt;
# Columns: id,date,category,amount_cents,quantity,status
# Only status == &quot;paid&quot; rows count. Money stays in integer cents.
import &quot;std/csv.n3&quot;;
import &quot;std/json.n3&quot;;
import &quot;std/idiom.n3&quot;;
capabilities file_read &quot;.&quot;;

fn main() -&gt; int {
    let text = try_read_text(args()[0]);
    if (not text[&quot;ok&quot;]) { print(&quot;error&quot;, text[&quot;error&quot;]); return 1; }
    # Streaming cursor (std/csv.n3): one row at a time, like
    # Python&#x27;s csv.reader -- the whole table is never retained.
    var cur = csv_cursor(text[&quot;value&quot;]);
    var agg = map();  # category -&gt; [orders, revenue, units, max]
    var i: int = 0;
    while (true) {
        let row = csv_next(cur);
        if (row == nil) { break; }
        i += 1;
        if (i == 1 or row[5] != &quot;paid&quot;) { continue; }
        let cents: int = parse_int_or(row[3], 0);
        if (not has(agg, row[2])) { agg[row[2]] = list(0, 0, 0, 0); }
        var a = agg[row[2]];
        a[0] += 1;
        a[1] += cents;
        a[2] += parse_int_or(row[4], 0);
        if (cents &gt; a[3]) { a[3] = cents; }
    }
    if (csv_failed(cur)) { print(&quot;error&quot;, &quot;invalid_csv&quot;); return 1; }
    let ranked = sort_with(keys(agg), fn(x, y) {
        if (agg[x][1] != agg[y][1]) {
            if (agg[x][1] &gt; agg[y][1]) { return -1; }
            return 1;
        }
        return cmp_str(x, y);
    });
    var total = list(0, 0, 0, 0);
    for category in ranked {
        let a = agg[category];
        print(f&quot;{category}|{a[0]}|{a[1]}|{a[2]}|{a[3]}|{floor(a[1] / a[0])}&quot;);
        total[0] += a[0];
        total[1] += a[1];
        total[2] += a[2];
        if (a[3] &gt; total[3]) { total[3] = a[3]; }
    }
    print(f&quot;TOTAL|{total[0]}|{total[1]}|{total[2]}|{total[3]}|{floor(total[1] / total[0])}&quot;);
    var summary = map();
    summary[&quot;categories&quot;] = len(ranked);
    summary[&quot;orders&quot;] = total[0];
    summary[&quot;revenue_cents&quot;] = total[1];
    summary[&quot;top&quot;] = ranked[0];
    print(to_json(summary)[&quot;value&quot;]);
    return 0;
}</pre></td><td><pre>#!/usr/bin/env python3
&quot;&quot;&quot;Sales CSV -&gt; per-category report + JSON summary line.

Usage: task.py &lt;sales.csv&gt;
Columns: id,date,category,amount_cents,quantity,status
Only status == &quot;paid&quot; rows count. Money stays in integer cents.
&quot;&quot;&quot;
import csv
import json
import sys
from collections import defaultdict


def main() -&gt; int:
    agg = defaultdict(lambda: [0, 0, 0, 0])  # orders, revenue, units, max
    with open(sys.argv[1], newline=&quot;&quot;, encoding=&quot;utf-8&quot;) as f:
        rows = csv.reader(f)
        next(rows)  # header
        for _id, _date, category, amount, quantity, status in rows:
            if status != &quot;paid&quot;:
                continue
            cents = int(amount)
            a = agg[category]
            a[0] += 1
            a[1] += cents
            a[2] += int(quantity)
            if cents &gt; a[3]:
                a[3] = cents
    ranked = sorted(agg.items(), key=lambda kv: (-kv[1][1], kv[0]))
    total = [0, 0, 0, 0]
    for category, (orders, revenue, units, peak) in ranked:
        print(f&quot;{category}|{orders}|{revenue}|{units}|{peak}|{revenue // orders}&quot;)
        total[0] += orders
        total[1] += revenue
        total[2] += units
        total[3] = max(total[3], peak)
    orders, revenue, units, peak = total
    print(f&quot;TOTAL|{orders}|{revenue}|{units}|{peak}|{revenue // orders}&quot;)
    print(json.dumps(
        {&quot;categories&quot;: len(ranked), &quot;orders&quot;: orders,
         &quot;revenue_cents&quot;: revenue, &quot;top&quot;: ranked[0][0]},
        separators=(&quot;,&quot;, &quot;:&quot;)))
    return 0


if __name__ == &quot;__main__&quot;:
    sys.exit(main())</pre></td></tr>
</table>

What differs in the code, before any timing: both stream rows —
Python through the C-accelerated `csv` module over the open file,
NOD3 through the `std/csv.n3` streaming cursor
(`csv_cursor`/`csv_next`/`csv_failed`, native row parser) over the
whole text read into memory first, so NOD3 holds the 3 MB text but
only one parsed row at a time. (An earlier version of this page
measured `parse_csv` materialising every row: Python was then
3.3–4.1× faster at ~77 MiB RSS; the cursor is the fix, and
`parse_csv` remains for whole-table use.) Python errors are
exceptions (here: uncaught, so a traceback); NOD3 errors are values
the program checks. NOD3 declares `capabilities file_read ".";` in
source — broad, because the path arrives via argv, but a narrower
root would be enforced by the compiled program; `task.py` can read
anything the process can read.

## Data

Generated deterministically by `run.py` (seed 20261214), 80,000
rows, 12 categories, ~85% `paid`:

- **quoted** (3,061,024 B): one category is `home, garden`, so the
  CSV contains quoted fields, as real exports do.
- **plain** (3,040,747 B): the same rows with that category renamed
  `home garden`; no field needs quoting.
- **small** (390 B): header + first 10 rows of *quoted* — this is
  the startup-dominated case, same programs, same code path.

## Results (measured 2026-12-14 UTC, this session)

Fresh process per run, interleaved with alternating order
(AB, BA, …), 2 warmup rounds discarded, 15 rounds per big dataset
and 25 for *small*. Wall time; peak RSS from `wait4` rusage via a
fresh helper per run. Output verified byte-identical on every
dataset (SHA-256 in `results.json`). Environment: Linux x86_64
(glibc 2.39), Python 3.12.3, GCC 13.3, NOD3 2.3.0-rc.7-dev
(general C11 backend, `-O2`), shared VM under load
(load average 7.2/5.0/3.3 at start, 4 vCPU visible) — absolute times
are inflated by contention; the interleaving is what makes the
comparison usable, and minima are shown alongside medians.

| dataset | NOD3 median (min) | Python median (min) | ratio (median) | peak RSS NOD3 | peak RSS Python |
|---|---|---|---|---|---|
| quoted (80,000 rows) | 194 ms (116) | 379 ms (287) | NOD3 1.9× faster | 11.2 MiB | 11.2 MiB |
| plain (80,000 rows) | 201 ms (126) | 379 ms (296) | NOD3 1.9× faster | 11.3 MiB | 11.2 MiB |
| small (10 rows) | 3 ms (2) | 104 ms (81) | NOD3 42× faster | 11.2 MiB | 11.2 MiB |

Build/deploy, measured in the same run: compiling `task.n3`
(`tools/nod3.py build --no-cache`, `nod3c` already built) took
11.1 s on the same loaded VM and produced a 153,888 B standalone executable needing
only the system C library. `task.py` needs no build and is
1,545 B, but needs a Python 3 interpreter installed wherever it
runs. RSS note: this sandbox reports a ~11.2 MiB floor even for
`/bin/true`, so no RSS row here can discriminate below that floor;
what it does show is the parsed-table retention is gone (the same
task through `parse_csv` peaked at 77.9/76.5 MiB on this page's
previous measurement).

## Reading the numbers (attribution)

- **NOD3 is faster on the 80k-row file, quoted or not.** Both
  sides now stream one row at a time through a C row parser
  (Python's `csv` module; NOD3's native `__csv_next` behind the
  std cursor, same grammar as `parse_csv`). What remains is the
  aggregation loop: compiled NOD3 with native `parse_int_or` and
  map/list operations against interpreted Python bytecode with
  C `int()` — and the compiled loop wins this shape. Before the
  cursor existed, NOD3 materialised all 80,000 rows through an
  in-language parser and lost by 3.3–4.1× at ~77 MiB; the API
  shape, not the language label, was the term that mattered.
- **NOD3 starts far faster.** On *small* the whole run is
  single-digit milliseconds; Python pays interpreter startup
  before the first row. For many tiny invocations (CLI glue,
  hooks, per-file tools) that is the term that matters; for one
  big file it is noise.
- **Memory follows the API shape, not the language label:**
  streaming reader vs materialised rows. The cursor changed the
  RSS row; the size ceiling below is now the whole-text read,
  not the parsed table.

## Declared limits

NOD3, on this task:

- `try_read_text` caps a single read at 4 MiB (`TARGETS.md`), so a
  sales file only ~35% larger than *quoted* cannot be read this
  way at all; the cursor streams rows over in-memory text, it does
  not stream the file itself. Heap budget is 64 MiB. Python
  streams files of any size here.
- No pandas-equivalent, small standard
  library and ecosystem; errors-as-values means checking every
  result by hand, as the source shows.
- Building needs a C11 compiler once per program (and Python 3
  for the `tools/nod3.py` runner, not for the produced binary).
- 2.3.0-rc.7-dev is a release candidate licensed under
  **Apache-2.0** (`LICENSE`/`NOTICE`) with no public release yet
  (README, *Status*); publishing is the maintainer's decision. Python is
  PSF-licensed, everywhere, with decades of libraries.

Python, on this task:

- Interpreter startup on every invocation (the *small* row), and
  an interpreter must be installed and version-matched wherever
  the script runs; the standard library has no standalone-binary
  deployment.
- No capability declaration: the script runs with the full
  authority of the process.
- The speed above is partly the C `csv` module's, not the
  language's; a pure-Python parser or a different task shape
  (tight numeric loops, many small invocations) moves the ratio.
  Nothing here measures that.

## Boundary

Synthetic data, 12 categories (sorting is trivial), integer cents
(no float formatting), tiny output (594 B; printing is not the
bottleneck), warm page cache, single thread, no pandas/NumPy/PyPy,
no NOD3 PE64/macOS/Windows measurement, one shared and loaded VM.
Ratios from medians of interleaved runs on that VM; rerun
`bench/confronto/run.py` on a quiet machine before quoting
absolute times. Earlier bench numbers elsewhere in this
repository were not reused here — everything above was measured
in the session that produced `results.json`.
