# log-report — an unsupervised reporting agent in NOD3

`report.n3` aggregates an event log (`data/events.csv`:
`ts,level,service,ms`) and writes `out/report.txt` plus
`out/report.json`, re-reading both and comparing them byte for
byte before claiming success. The optional argument is the
error budget in basis points (0..10000, default 2500 = 25%):
when the observed error rate exceeds it, the report is still
written and the exit code is 3, so a scheduler can alert on the
code alone. It is one of the agent apps in `examples/apps/`
(alongside backup, triage and drift monitoring), all built on
the same contract:

```nod3
intent agent, time_ms 5000, ops 5000000, memory_kb 16384, output_bytes 4096, seed 7;
capabilities file_read "data", file_read "out", file_write "out";
```

- **Permissions (default deny)**: read only `data/` and `out/`
  (the verification re-read), write only `out/`. No network,
  process, environment or stdin — refused at compile time in
  agent mode. A symlink inside `data/` pointing outside it is
  denied at runtime with `capability_denied`.
- **Budgets (hard)**: 5 s, 5,000,000 ops, 16 MiB managed heap,
  4 KiB of stdout. Exceeding one is `budget_exceeded:<name>`
  with a machine-readable `repair:{...}` suffix, exit 2.
- **Seed = deterministic replay surface**: `seed 7` fixes the
  virtual clock (`now_epoch()` is always `1700000007`), so the
  same input produces the same stdout, report files and audit
  trail on every run.
- **Hostile rows are counted, never echoed**: wrong shape,
  out-of-range timestamp/latency, unknown level or a service
  name outside `[a-z0-9_-]{1,64}` increments a fixed reason
  counter (`rejected_bad_shape`, `rejected_bad_ts`,
  `rejected_bad_level`, `rejected_bad_service`,
  `rejected_bad_ms` in `report.txt`). Raw field bytes —
  newlines, quotes, log-injection payloads — cannot reach
  stdout or the report. At most 100,000 rows and 1,000 distinct
  services; beyond that, a defined error.

## Run it under the supervising runner (audit + replay)

From the repository root, with a scratch workdir holding the
committed sample input:

```sh
mkdir -p /tmp/log-report-demo
cp -r examples/apps/log-report/data /tmp/log-report-demo/
python3 tools/nod3_agent.py run --workdir /tmp/log-report-demo \
    --snapshot /tmp/log-report-snap.json \
    examples/apps/log-report/report.n3
python3 tools/nod3_agent.py replay /tmp/log-report-snap.json
```

Verified output (2026-12-14, reference checkout; the
`agent run:` line goes to stderr):

```text
status=ok total=10 rejected=0 info=6 warn=2 error=2 rate_bp=2000 budget_bp=2500 mean_ms=58 max_ms=300 slowest=db top_error=api epoch=1700000007
agent run: exit=0 audit_events=7 snapshot=/tmp/log-report-snap.json
{"replay": "identical", "exit": 0, "audit_events": 7}
```

`out/report.json` carries the same fields as JSON. Ties are
deterministic: `slowest` and `top_error` break towards the
alphabetically first service. A tighter budget flips the
verdict without changing the aggregation:

```sh
cd examples/apps/log-report
python3 ../../../tools/nod3.py run report.n3 1000   # exit 3
```

```text
status=over_budget total=10 rejected=0 info=6 warn=2 error=2 rate_bp=2000 budget_bp=1000 mean_ms=58 max_ms=300 slowest=db top_error=api epoch=1700000007
```

## Exit codes and errors

| Code | Meaning |
|---|---|
| 0 | Report written and verified, error rate within budget. |
| 1 | Input/CSV/header failure (`error: read:capability_denied`, `error: bad_header`, `error: too_many_rows`, `error: too_many_services`) or a write/verify failure. |
| 2 | Bad argument (`error: invalid_budget_bp`, `error: unexpected_argument`) or a hard budget exceeded. |
| 3 | Report written and verified, error rate over budget. |

## Boundaries

Aggregation is exact integer arithmetic (basis points, floored
mean); there are no percentiles — the input is materialised as
a CSV table, bounded by the row cap and the memory budget.
Audit records effects attempted through builtins; it is not an
OS-level trace (see `docs/agent.md`). Project status from the
top-level README applies unchanged: release candidate, no
license file and no public release yet.

Covered by `tests/agent_apps_integration.py` (supervised run +
audit shape, replay identical, JSON fields, over-budget exit,
hostile rows counted not echoed, symlink escape denied,
shrunk-ops budget error).
