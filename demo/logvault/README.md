# logvault — serious-project demo (blocco 5)

A real, useful tool written in NOD3, with a Python equivalent that
produces **byte-identical stdout, exit codes, report JSON, backup
files and manifest** on every tested scenario. It exists to answer
"can NOD3 carry a serious project, and at what cost vs Python?"
with measurements instead of adjectives.

Log format, one event per line:
`2026-12-12T10:00:00 LEVEL service message...`
(LEVEL ∈ DEBUG/INFO/WARN/ERROR; anything else counts as malformed.)

## Guided walkthrough (verified 2026-12-13, clean copy, Linux/GCC)

Run from the repository root. The sample is copied to `/tmp` first
so the walkthrough writes nothing into the repo. The build compiles
the std import graph (cli+json+fs+hash+web) with the C compiler:
seconds of CPU, but wall time on a throttled shared VM was ~65 s
here; the resulting exe is 585,400 bytes and starts in ~1.4 ms.

```sh
python3 tools/nod3.py build demo/logvault/logvault.n3 -o /tmp/logvault
cp -r demo/logvault/sample /tmp/lv-sample   # or any dir with logs/
cd /tmp/lv-sample
/tmp/logvault scan
# files=2 lines=10 malformed=1
# levels DEBUG=1 INFO=3 WARN=1 ERROR=4
# services api=5,worker=4
# window 2026-12-12T08:59:00..2026-12-12T09:07:00
# error_rate_permille=400
# top_errors:
#   2 db timeout
#   2 disk full
# report out/report.json
/tmp/logvault backup            # copied=2 skipped=0 files=2
/tmp/logvault backup            # copied=0 skipped=2 files=2 (incremental)
/tmp/logvault verify            # ok=2 bad=0
/tmp/logvault report            # same summary as scan, from out/report.json
/tmp/logvault --help            # generated from the same spec tables
/tmp/logvault scan --dir ../logs
# error scan_failed:capability_denied   (exit 1: declared roots refuse it)
```

HTTP serve (`/`, `/api/report`, `/health`); `--max N` serves a
finite number of requests and exits, which makes it smoke-testable:

```sh
/tmp/logvault serve --port 8765 --max 3 &
curl -s http://127.0.0.1:8765/health      # ok
curl -s http://127.0.0.1:8765/api/report  # the report JSON, one line
curl -s -o /dev/null -w '%{http_code}\n' http://127.0.0.1:8765/   # 200
# server then prints: listening 8765 / served=3 errors=0, exit 0
```

Without `--max` it serves until killed (single-threaded, no TLS).

- **CLI is declarative**: `std/cli` `cli_main` + `cli_spec` tables
  drive parsing, typed options, defaults, minimums, help text and
  error codes (`unknown_option:--x`, `invalid_value:--top`, …) from
  one declaration per command. Python mirrors the tables by hand to
  match byte for byte.
- **Data is native JSON**: `std/json` `parse_json` (native parser)
  and `write_json_atomic`; the report is a stable, diffable file.
- **Web is `std/web`**: routes, escaped HTML summary, JSON API,
  health endpoint; `--max N` serves a finite number of requests
  (used by the tests, handy for smoke checks).
- **Sandbox is one line**: `capabilities file_read ".",
  file_write ".", network;` — a `--dir ../logs` or
  `--in /etc/passwd` is `capability_denied` with zero path-checking
  code in the app. The Python equivalent hand-rolls the same guard.
- **Agent variant** (`logvault_agent.n3`, +1,150 bytes over the
  shared `core.n3`): same scan, declared `intent agent` budgets,
  `file_read "data", file_write "out"` only, seeded clock, audit
  log via `tools/nod3_agent.py`. A symlink inside `data/` pointing
  outside is denied and the secret never reaches the report
  (tested). No Python equivalent is offered for this variant:
  expressing it in Python means building the sandbox yourself.

## Files

| File | Role |
|---|---|
| `core.n3` | scan/backup/verify logic shared by CLI and agent |
| `logvault.n3` | CLI tables + web routes + capability declaration |
| `logvault_agent.n3` | intent/capabilities variant over the same core |
| `logvault.py` | Python equivalent (identical outputs) |
| `test_logvault.py` | scenario tests, both implementations + agent |
| `bench.py` / `bench-results.json` | reproducible measurements |
| `sample/logs/` | 2 files, 10 lines, 1 malformed, for trying it |

## Tests

`python3 demo/logvault/test_logvault.py` — 19 checks, all passing
2026-12-12 and re-verified 2026-12-13 from a clean copy (19 `ok`
lines + `ALL PASS`; ~2 min wall on the throttled shared VM because
it builds both the CLI and agent variants): help/unknown/invalid-option transcripts, scan+backup+
verify+report, dry-run writes nothing, traversal denied, missing
inputs, tampered `.bak` detected, real HTTP serve (status and body
identical; 404 body exempt as implementation-defined), agent run
under budgets with audit, agent symlink-escape denial. Every
scenario asserts identical stdout/exit **and** identical file trees
between the NOD3 exe and Python.

## Measured (2026-12-12, shared 1.5-CPU VM, `bench.py`, medians)

Corpus: 20 files × 2,000 lines = 40,000 lines, 1,877,670 bytes,
deterministic. Report and manifest byte-identical on the corpus.

| Measure | NOD3 exe | Python | Ratio |
|---|---|---|---|
| scan 40k lines | 0.39 s | 0.13 s | 3.0× slower |
| backup (first, hashes 1.88 MB) | 0.0086 s | 0.43 s | ~50× faster |
| backup unchanged (re-hash sources) | 0.0082 s | 0.39 s | ~48× faster |
| startup (`report`, median of 21) | 1.4 ms | 87 ms | ~62× faster |
| startup (`--help`) | 1.3 ms | 90 ms | ~69× faster |
| binary / interpreter size | 585,400 B exe | 8,020,928 B python3 + script | — |
| source size | 11,895 B (core+CLI/web) | 14,142 B | 0.84× |
| source tokens est. (bytes/4) | ~2,974 | ~3,536 | 0.84× |
| `--check` | 0.82 s | — | import graph dominates |
| full build (codegen + gcc -O2) | 16.8 s wall | — | shared-VM wall time |

Traversal probe: both refuse `--dir ../logs` with
`error scan_failed:capability_denied`, exit 1 — declarative in
NOD3, hand-rolled guard in Python.

## Honest limits (found by building this, not hidden by it)

- **Checksum was the bottleneck; it is native now.** Hash-native
  (2026-12-12) put FNV-1a/SHA-1/SHA-256 behind an internal
  primitive on both backends: backup went from 8.51 s (13.7×
  slower than Python's byte loop) to 0.0086 s (~50× faster than
  that loop) on this corpus, manifest byte-identical. Backup
  still skips re-hashing `.bak` files (manifest match +
  existence); full re-hash is `verify`'s job. See
  `bench/hash_native/REPORT.md`.
- **Scan is 3.0× slower than Python** on 40k lines: per-line
  `words()`/`lines()` interpreted helpers dominate. Native
  `split` exists; the app keeps whitespace-tolerant parsing and
  pays for it. Declared, not optimized away for the benchmark.
- **Build/check are slow on this VM** (16.8 s / 0.82 s wall,
  throttled shared CPU): the import graph pulled in by
  idiom+json+fs+hash+cli+web dominates. Startup of the result is 1.4 ms;
  the cost is paid by the developer, not the user.
- **Source-size win is partly an artifact**: the Python file
  mirrors NOD3's CLI tables/help/error codes to be byte-identical;
  an idiomatic argparse version would be shorter and would not
  match. The fair claim is narrower: declarative CLI + capabilities
  + agent variant cost fewer bytes than hand-mirroring them.
- One `cli_main` literal with all five spec tables inline hit
  "expression needs too many temporaries"; specs are functions
  returning tables instead. A real ergonomic limit of large
  literals, worked around in ~15 lines.
- `app` is a reserved word; the web handle is `webapp`. Minor,
  but a fresh author will hit it.
- Single-threaded serve, no TLS, no log rotation/compression, no
  recursive scan, files ≤4 MiB each (runtime read cap), ASCII-ish
  text assumed (Python decodes UTF-8 with replacement; NOD3 works
  on bytes). This is a demo of a serious shape, not a product.
- Timings are wall-clock on a throttled shared VM; ratios are
  indicative, absolute numbers will differ on a quiet machine.
  Reproduce with `python3 demo/logvault/bench.py` — note it
  **rewrites `bench-results.json`** with the new measurements, and
  on a throttled VM the rebuild alone can take over a minute of
  wall clock (the 2026-12-13 walkthrough build took ~65 s wall,
  vs 16.8 s recorded above: same code, different VM load).
