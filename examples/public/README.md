# NOD3 guided examples

Four small programs, one per zone. Every command and output below was
verified by running it from a clean copy of the repository (Linux,
Python 3.12, 2026-12-13). Run from the repository root; the first run
builds the compiler itself (see the top-level README for timings).
Requirements: a C11 compiler and Python 3. No network, no packages.

## 1. CLI — `01_cli.n3`

Counts lines/bytes of a file. The program declares
`capabilities file_read ".";` — it may only read under the current
directory, and the refusal is mechanical, not hand-checked:

```sh
python3 tools/nod3.py run examples/public/01_cli.n3 examples/public/data/sales.csv
# file examples/public/data/sales.csv
# lines 4
# bytes 40

python3 tools/nod3.py run examples/public/01_cli.n3 /etc/hostname
# error capability_denied        (exit code 1)
```

## 2. Data — `02_data.n3`

Parses `data/sales.csv`, aggregates, emits JSON. Errors are values
(`["ok"]` / `["error"]` maps), never exceptions:

```sh
python3 tools/nod3.py run examples/public/02_data.n3
# {"count":3,"total":405,"best":"carla"}
```

## 3. Web — `03_web.n3`

Two routes (text + JSON) on `std/web.n3`. The second argument caps
the number of requests served (`0` = forever), so the guide run
terminates on its own. Declared limit: no TLS server — put a reverse
proxy in front for HTTPS (see `docs/COVERAGE.md`).

```sh
python3 tools/nod3.py run examples/public/03_web.n3 18099 2 &
curl http://127.0.0.1:18099/          # hello from nod3
curl http://127.0.0.1:18099/api/ping  # {"pong":true}
# server then prints: listening 18099 / served 2, and exits
```

## 4. Agent — `04_agent.n3`

An unsupervised automation under declared intent and budgets
(`intent agent, time_ms 5000, ops 2000000, ...`): it may read only
`examples/public/data`, write only `examples/public`, no network.
A literal path outside the roots is refused at compile time; a path
arriving via argv is refused at run time:

```sh
python3 tools/nod3.py run examples/public/04_agent.n3 /etc/hostname
# wrote examples/public/agent-report.txt total=405
#
# outside-root read ok: false capability_denied
```

(The blank line is the report's trailing newline inside the print.)
It writes `examples/public/agent-report.txt` containing `total=405`.
Audit/replay and the full agent contract: `docs/agent.md`; a larger
agent variant of a real tool: `demo/logvault/logvault_agent.n3`.

## Where next

- Serious demo with a byte-identical Python equivalent and measured
  comparison: `demo/logvault/README.md`.
- The whole language in one short spec: `LLM_SPEC_CORE.md`
  (4,343 bytes), full spec `LLM_SPEC.md` (14,700 bytes).
- What is covered, partial, or not covered, zone by zone:
  `docs/COVERAGE.md`. Ceilings and backend divergences: `docs/TARGETS.md`.
