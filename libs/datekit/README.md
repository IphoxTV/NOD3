# datekit 1.0.0

Proleptic Gregorian civil dates, pure NOD3, no clock/time zones.
A date is `[year, month, day]`; weekday is 0=Monday..6=Sunday.

```nod3
import "pkg:datekit";
dk_days_from_civil(2000, 1, 1)     // 10957 (days since 1970-01-01)
dk_civil_from_days(0)              // [1970, 1, 1]
dk_weekday(2026, 12, 13)           // 6 (Sunday)
dk_add_days(2026, 12, 31, 1)       // [2027, 1, 1]
dk_diff_days([2026, 1, 1], [2027, 1, 1])  // 365
dk_format(2026, 1, 5)              // "2026-01-05"
dk_parse("2026-02-30")["ok"]       // false (not a real date)
```

Exact integer arithmetic (Hinnant's civil algorithms), round-trip
tested across leap/century boundaries.
Test: `python3 tools/nod3.py run libs/datekit/test.n3`.
