# tablekit 1.0.0

ASCII tables + one-line numeric summaries. Depends on `textkit`
and `statkit` (installing tablekit pulls both from the registry).

```nod3
import "pkg:tablekit";
print(tb_render(["name", "n"], [["alpha", "3"], ["beta-long", "12"]]));
// +-----------+----+
// |   name    | n  |
// +-----------+----+
// | alpha     | 3  |
// | beta-long | 12 |
// +-----------+----+
tb_summary("latency", [1, 2, 3, 4, 5])
// "latency n=5 mean=3.00 median=3.00 min=1.00 max=5.00 stdev=1.41"
```

Test: install into a project first (see `../README.md`), then run
the installed `test.n3` from that project.
