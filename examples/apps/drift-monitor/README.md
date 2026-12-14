# drift-monitor — an unsupervised monitoring agent in NOD3

`monitor.n3` compares a directory tree (`data/tree/`) against
an expected manifest (`data/expected.csv`: `path,sha256,size`)
and writes `out/status.txt` plus `out/status.json`, re-reading
both to verify the bytes on disk before claiming success. The
optional argument is how much drift is tolerated (0..1000,
default 0): drift beyond it still writes the report and exits
3, so a scheduler alerts on the code alone. It is one of the
agent apps in `examples/apps/` (alongside backup, triage and
log reporting), all built on the same contract:

```nod3
intent agent, time_ms 10000, ops 20000000, memory_kb 32768, output_bytes 4096, seed 11;
capabilities file_read "data", file_read "out", file_write "out";
```

- **Permissions (default deny)**: read only `data/` and `out/`
  (the verification re-read), write only `out/`. No network,
  process, environment or stdin — refused at compile time in
  agent mode.
- **Budgets (hard)**: 10 s, 20,000,000 ops, 32 MiB managed
  heap, 4 KiB of stdout. Exceeding one is
  `budget_exceeded:<name>` with a machine-readable
  `repair:{...}` suffix, exit 2.
- **Seed = deterministic replay surface**: `seed 11` fixes the
  virtual clock (`now_epoch()` is always `1700000011`), so the
  same tree produces the same stdout, status files and audit
  trail on every run.
- **The manifest is untrusted input**: paths must be safe
  relative paths (no `..`, no absolute paths, no backslashes or
  control bytes), hashes 64 lowercase hex digits, sizes
  0..4194304, no duplicates. Any invalid row fails closed —
  exit 4, `status=invalid`, no comparison reported — instead of
  monitoring against a manifest that may have been tampered
  with. Hostile bytes are counted, never echoed.
- **Nothing is silently skipped**: a tree entry that cannot be
  stat'ed (for example a symlink escaping the read root, denied
  in agent mode) is counted as `unreadable` drift, and a file
  whose name is not a safe path is counted as `extra_unsafe`
  without printing the name. Detail lines (`missing`,
  `changed`, `extra`, `unreadable`) are sorted and capped at
  1000; the summary counts are always exact.

## Run it under the supervising runner (audit + replay)

From the repository root, with a scratch workdir holding the
committed sample input:

```sh
mkdir -p /tmp/drift-monitor-demo
cp -r examples/apps/drift-monitor/data /tmp/drift-monitor-demo/
python3 tools/nod3_agent.py run --workdir /tmp/drift-monitor-demo \
    --snapshot /tmp/drift-monitor-snap.json \
    examples/apps/drift-monitor/monitor.n3
python3 tools/nod3_agent.py replay /tmp/drift-monitor-snap.json
```

Verified output (2026-12-14, reference checkout; the
`agent run:` line goes to stderr):

```text
status=ok expected=2 ok=2 missing=0 changed=0 extra=0 extra_unsafe=0 unreadable=0 drift=0 allowed=0 epoch=1700000011
agent run: exit=0 audit_events=14 snapshot=/tmp/drift-monitor-snap.json
{"replay": "identical", "exit": 0, "audit_events": 14}
```

Change a file under `data/tree/`, delete one, or add one, and
the same run reports `status=drift` with exact
`missing`/`changed`/`extra` counts, sorted detail lines in
`out/status.txt`, and exit code 3 (pass an allowance argument
to tolerate a known amount of drift).

## Exit codes and errors

| Code | Meaning |
|---|---|
| 0 | Status written and verified, drift within allowance. |
| 1 | Input/CSV/header/walk failure or a write/verify failure. |
| 2 | Bad argument (`error: invalid_allowed_drift`, `error: unexpected_argument`) or a hard budget exceeded. |
| 3 | Status written and verified, drift beyond allowance. |
| 4 | Manifest invalid (`status=invalid invalid=<n>`); fail closed, no comparison. |

## Boundaries

Text files only: contents are read through `try_read_text`
(4 MiB cap, NUL bytes rejected — declared in the manifest size
bound), so this monitors documents and data files, not
arbitrary binaries. The walk is capped at 100,000 entries and
32 levels. Audit records effects attempted through builtins;
it is not an OS-level trace (see `docs/agent.md`). Project
status from the top-level README applies unchanged: release
candidate, no license file and no public release yet.

Covered by `tests/agent_apps_integration.py` (supervised run +
audit shape, replay identical, changed/missing/extra/symlink
drift with details, tolerated drift, invalid manifest failing
closed, shrunk-ops budget error).
