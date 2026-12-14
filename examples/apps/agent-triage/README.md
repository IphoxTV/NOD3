# agent-triage — an unsupervised agent program in NOD3

`triage.n3` summarises a ticket queue (`data/tickets.csv`:
`id,priority,minutes`) and writes `out/summary.txt`. The point is
not the summary; it is that the program declares, up front, what
it may touch and what it may spend, and a supervising runner can
prove afterwards exactly what it did. It is one of the agent
apps in `examples/apps/` (backup, triage, log reporting, drift
monitoring), next to the desktop Ledger in `examples/app/`.

The declaration is the contract:

```nod3
intent agent, time_ms 5000, ops 2000000, memory_kb 16384, output_bytes 4096, seed 42;
capabilities file_read "data", file_write "out";
```

- **Permissions (default deny)**: read only under `data/`, write
  only under `out/`. No network, process, environment or stdin —
  in agent mode those are refused at compile time, not merely
  unused. A dynamic path outside the roots is denied at runtime
  with `capability_denied` (try the probe below).
- **Budgets (hard)**: 5 s, 2,000,000 ops, 16 MiB managed heap,
  4 KiB of stdout. Exceeding one is a defined runtime error
  (`budget_exceeded:<name>` with a machine-readable `repair:{...}`
  suffix, exit 2), never a hang or silent truncation.
- **Hostile rows fail closed**: the header must match exactly,
  ids must match `[A-Za-z0-9_-]{1,64}`, priority must be 1..5
  and minutes 0..100000 (at most 100,000 rows). A violation is
  a fixed error code with the row number only
  (`error: bad_id:2`, `error: out_of_range:1`), exit 1, no
  summary written — raw field bytes never reach stdout and
  nonsense values never enter the totals. An empty queue
  reports `tickets=0 ... top=none priority=0`.
- **Seed = deterministic replay surface**: `seed 42` fixes the
  virtual clock, so `now_epoch()` is always `1700000042` and the
  same input produces the same stdout, summary file and audit
  trail on every run.

## Run it under the supervising runner (audit + replay)

From the repository root, with a scratch workdir holding the
committed sample input:

```sh
mkdir -p /tmp/agent-triage-demo
cp -r examples/apps/agent-triage/data /tmp/agent-triage-demo/
python3 tools/nod3_agent.py run --workdir /tmp/agent-triage-demo \
    --snapshot /tmp/agent-triage-snap.json \
    examples/apps/agent-triage/triage.n3
python3 tools/nod3_agent.py replay /tmp/agent-triage-snap.json
```

Verified output (2026-12-14, reference checkout; the
`agent run:` line goes to stderr):

```text
status=ok tickets=4 urgent=2 minutes=100 top=T-2 priority=5 epoch=1700000042
agent run: exit=0 audit_events=4 snapshot=/tmp/agent-triage-snap.json
{"replay": "identical", "exit": 0, "audit_events": 4}
```

The snapshot records the initial files, stdout, exit code, the
OS quotas derived from the intent, final file hashes, and the
audit log — one JSON event per effect, which the program itself
cannot name or disable:

```json
{"seq": 0, "op": "agent_init", "time_ms": 5000, "ops": 2000000, "memory_kb": 16384, "output_bytes": 4096, "seed": 42}
{"seq": 1, "op": "try_read_text", "target": "data/tickets.csv", "ok": true}
{"seq": 2, "op": "try_mkdir", "target": "out", "ok": true}
{"seq": 3, "op": "try_write_text_atomic", "target": "out/summary.txt", "ok": true}
```

`replay` recreates the initial tree in a fresh directory, reruns
under the recorded quotas with a scrubbed environment, and
reports `identical` or a defined divergence. `out/summary.txt`
contains the same summary line as stdout (without `status=ok`).

## Probe the permission boundary

An optional argument is treated as a path to attempt reading;
only the verdict is printed, never the content:

```sh
cd examples/apps/agent-triage
python3 ../../../tools/nod3.py run triage.n3 ../secret.txt
```

```text
probe=denied path=../secret.txt error=capability_denied
```

Under the supervising runner that denied attempt is also an
audit event. A path inside `data/` prints `probe=allowed`.

## Boundaries

Audit records effects attempted through builtins; it is not an
OS-level trace (see `docs/agent.md` for the full model, including
symlink resolution on POSIX and the PE64 profile). The runner
builds the program first without quotas, then executes it under
POSIX rlimits derived from the intent with only `NOD3_AUDIT_FILE`
in its environment. Project status from the top-level README
applies unchanged: release candidate, Apache-2.0 licensed, no
public release yet.

Covered by `tests/apps_integration.py` (supervised run + audit
shape, replay identical, probe denied, seed determinism, and a
shrunk-ops variant proving the budget error) and
`tests/agent_apps_integration.py` (hostile id and out-of-range
rows rejected, empty queue).
