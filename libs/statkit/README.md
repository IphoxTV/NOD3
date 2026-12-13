# statkit 1.0.0

Descriptive statistics over lists of numbers, pure NOD3.

```nod3
import "pkg:statkit";
sk_mean([1, 2, 3, 4, 5])["value"]        // 3
sk_median([4, 1, 3, 2])["value"]         // 2.5
sk_percentile([1, 2, 3, 4, 5], 90)["value"]  // 4.6 (linear interp)
sk_stdev([1, 2, 3, 4, 5])["value"]       // 1.4142... (population)
sk_moving_average([1, 2, 3, 4, 5], 3)["value"]  // [1, 1.5, 2, 3, 4]
sk_histogram([0, 1, 2, 3], 2)["value"]   // [2, 2]
```

Fallible functions return `{"ok", "value", "error"}`; empty input is
`error == "empty_list"`, never a silent 0. Input is never mutated.
Median/percentile sort a copy with insertion sort (O(n^2)): right
for report-size lists; large arrays belong to `std/ml`.
Test: `python3 tools/nod3.py run libs/statkit/test.n3`.
