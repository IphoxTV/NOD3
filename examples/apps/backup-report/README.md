# backup-report — CLI/automation app in NOD3

`backup.n3` is a small, real automation program: it copies every
file under `data/` (recursively, relative paths preserved) into
`out/backup/`, verifies each copy by re-reading it and comparing
SHA-256 hashes, and writes a sorted manifest to `out/manifest.txt`.
It is one of the agent apps in `examples/apps/` (backup,
triage, log reporting, drift monitoring), all on the same
declared-intent contract, next to the desktop Ledger in
`examples/app/`.

What it demonstrates, concretely:

- **Spec-driven CLI** (`std/cli.n3`): one option table drives
  parsing, typed values, defaults, minimums and `--help`.
- **Declared intent + minimum capabilities**:
  `intent agent, time_ms 60000, ops 100000000, memory_kb 65536,
  output_bytes 1048576, seed 1` with `file_read "data"`,
  `file_read "out"` (verification re-reads), `file_write "out"`.
  No process, environment, network or stdin. `--source` must
  stay under `data/` and `--dest` under `out/`; anything else
  is refused before any file is touched. Hard budgets bound
  the run, and under the supervising runner
  (`tools/nod3_agent.py`) every effect lands in the audit log
  and the run replays byte for byte.
- **Hostile trees fail before writing**: agent mode resolves
  symlinks, so a link inside `data/` pointing outside it is
  `capability_denied`; the walk reports that as
  `error: walk:capability_denied` (exit 1, nothing written)
  instead of silently skipping the file and reporting success
  on an incomplete backup. Filenames with control bytes are
  refused as `error: walk:unsafe_filename`, so they cannot
  inject fake lines into the plan or the manifest.
- **Lock**: a cooperative file lock (`out/.backup.lock`, held
  until exit) makes a second concurrent run fail fast with
  `error: lock_busy` and exit code 3 instead of interleaving
  writes.
- **Retry**: each copy (and the manifest write) is retried up to
  `--retries` attempts with a short backoff; the report counts
  the attempts actually used, so a clean run is deterministic.
- **Deterministic output**: files are walked in sorted order and
  the manifest is sorted, so the same input tree always produces
  the same stdout and the same `out/manifest.txt`.

## Run it

From the repository root (the declared roots `data`/`out` are
cwd-relative, so run from the app directory; the sample input in
`data/` is committed, `out/` is created):

```sh
cd examples/apps/backup-report
python3 ../../../tools/nod3.py run backup.n3 --dry-run
python3 ../../../tools/nod3.py run backup.n3
```

Verified output (2026-12-14, reference checkout):

```text
plan notes.txt 11 e49c81e2d2f84e259d40e2fb8192f3bcd198b355184845d76d8f58807d0d78ee
plan sub/ledger.csv 20 31e26370225c0855b0966f4eb7b0820feaa07d086f131723c6362801ec880413
plan sub/readme.txt 29 4d790d0d70394601a82aa1abf63344643cf57ffe2c74dc5df7530dd87c7b4311
status=dry-run files=3 bytes=60 dest=out/backup
status=ok files=3 bytes=60 attempts=4 dest=out/backup manifest=out/manifest.txt
```

`attempts=4` is three verified copies plus the manifest write,
each succeeding on the first attempt. `out/manifest.txt` then
contains one `<sha256>  <bytes>  <relative path>` line per file,
in sorted order, and `out/backup/` mirrors `data/` byte for byte.

## Options

```text
Usage: backup [options]
  --source <value>  directory to back up (under data/)
  --dest <value>   backup directory (under out/)
  --retries <value>  attempts per file, manifest included
  --dry-run        print the plan, write nothing
```

Defaults: `--source data --dest out/backup --retries 3`.
`--dry-run` takes no lock and writes nothing.

## Exit codes and errors

| Code | Meaning |
|---|---|
| 0 | Backup (or dry-run plan) completed. |
| 1 | A read/copy/manifest step failed after all retries, e.g. `error: copy:sub/ledger.csv:exists attempts=3` when `out/backup/sub` is a file blocking the directory. |
| 2 | Bad command line: `error: unknown_option:--bogus`, `error: invalid_value:--retries` (below the minimum of 1), `error: source_outside_data:../etc`. |
| 3 | Another run holds the lock: `error: lock_busy`. |

## Boundaries

Text files only: copies go through `try_read_text` /
`try_write_text_atomic` (read cap 4 MiB, NUL bytes rejected), so
this backs up documents and data files, not arbitrary binaries.
The lock is cooperative and held until process exit; there is no
release call. The walk is capped at 1,000,000 entries and 32
levels; the declared budgets are generous but finite, so a tree
beyond them is a defined `budget_exceeded` error, not a hang. Project status from the top-level README applies unchanged:
release candidate, Apache-2.0 licensed, no public release yet.

Covered by `tests/apps_integration.py` (dry-run, real copy +
manifest hashes, rerun determinism, lock contention, retry
exhaustion, CLI errors) and `tests/agent_apps_integration.py`
(symlink escape denied before writing, control-byte filename
refused).
