# Agent mode — programs written by a model, run unsupervised

The question this answers: what happens when a program is written by
an LLM and must run with nobody watching? NOD3's answer is declared
intent + default deny + hard budgets + audit/replay + mechanical
repair. None of it grows the core language: one declaration, no new
builtins.

## Declare intent

```nod3
import "std/csv.n3";
intent agent, time_ms 5000, ops 2000000, memory_kb 16384,
       output_bytes 4096, seed 42, host "127.0.0.1";
capabilities file_read "data", file_write "out", network;
fn main() -> int { ... }
```

- `intent agent;` alone is valid. Defaults: time_ms 10000,
  ops 10000000, memory_kb 32768, output_bytes 262144, no seed,
  no host allowlist.
- Clauses: `time_ms` 1..3600000, `ops` 1..2e9 (statement-boundary
  ticks), `memory_kb` 256..65536 (managed heap), `output_bytes`
  0..16MiB (stdout via print), `seed` (virtual clock, below),
  `host "name"` repeatable up to 8 (literal TCP/HTTPS hosts must be
  declared).
- Intent is root-file, top-level, at most once, after imports.

## Default deny

With `intent agent`, legacy full access does not apply: a
`capabilities` declaration is required (`capabilities;` = nothing);
`native`/`graphics`/`process` are refused (`try_run` would escape
every root, budget and the audit surface through a child);
rootless `file_read`/`file_write` are refused (agent file access
must name its roots); `network` requires at least one `host`
clause. Undeclared categories are compile-time errors, and literal
file paths outside declared roots or literal hosts outside the
allowlist are compile-time `intent violation` errors. Dynamic
paths hit the runtime root check (`capability_denied`), which in
agent mode also resolves symlinks (POSIX): a symlink inside a root
pointing outside it is denied for read and write. Dynamic hosts
(built at runtime) are checked against the allowlist in
`try_tcp_connect`/`try_tcp_listen`/`try_https_request`. Every
refusal carries a machine-readable `repair:{...}` suffix.

## Budgets (hard, defined)

Exceeding ops/time/memory/output is runtime exit 2 with
`budget_exceeded:<name> repair:{"action":"raise_budget",...}` —
never a hang, never silent truncation. `sleep_ms` past the deadline
is refused before sleeping. Non-agent programs pay one branch in
the statement tick and in the allocator; core benchmarks unchanged.

## Seed = deterministic replay surface

With `seed N`: `now_epoch()` is fixed (`1700000000 + N mod 1e6`) and
`monotonic()` derives from the ops counter. Same inputs, same
outputs, same audit.

## Audit and replay (supervising runner)

```sh
python tools/nod3_agent.py run --workdir DIR --snapshot snap.json prog.n3 -- args
python tools/nod3_agent.py replay snap.json
python tools/nod3_agent.py repair prog.n3 --out fixed.n3
```

When the runner sets `NOD3_AUDIT_FILE`, the runtime appends one JSON
line per effect builtin (`seq, op, target, ok, error`); the program
cannot name or disable it. No effect builtin starts after the
time deadline. `run` builds first (compiler, no quotas), then
executes under OS quotas derived from the intent (POSIX rlimits:
CPU seconds, address space = managed budget + runtime headroom,
file size, open files, no core dumps) with a scrubbed environment
(only `NOD3_AUDIT_FILE` plus explicit `--env KEY=VALUE`) and a
wall-clock timeout; `--cpu-seconds/--memory-mb/--file-mb/
--wall-seconds` override. It snapshots initial files, stdout,
exit, audit, quotas and final hashes; `replay` recreates the tree,
reruns under the recorded quotas, and reports identical or a
defined divergence (TCP chunk boundaries are normalized:
transport nondeterminism is not program divergence). External
services are the caller's fixture, passed the same args.

## Mechanical repair

Every `--check` error carries a machine-readable `repair:{...}`
suffix: sites with a mechanical fix or a specific hint embed it,
all other diagnostics get a generic `hint` suffix from `gp_fail`
itself, so the loop can always classify the failure.
`tools/nod3_agent.py repair` applies mechanical repairs in a loop
(add_capability — creating the declaration for legacy
graphics/thread/native programs — add_declaration,
add_capability_root, remove_capability, add_intent_host,
replace_call, replace_token, insert_before, make_mutable, write;
edits are comment/string-masked and scoped by the error's
line:col, byte columns converted for multibyte text) for up to
64 rounds with cycle detection, until check passes. Hint-only
errors, path traversal (`move_path_under_root`), dynamic hosts
(no allowlist entry is invented; a literal host already written
in the call is transcribed) and contradictions (agent + thread)
are reported with a machine-readable status (`hint_only`,
`not_applicable`, `cycle_detected`), never guessed. Measured:
4 injected intent errors repaired in 4 rounds, zero human edits
(`bench/agent/results.json`); common LLM alias errors
(sort/append/length/null/missing-semicolon/immutable-let) repaired
6/8 in 1 round each, 2 hints reported (`bench/superare/repair_cases.py`,
report in `bench/superare/REPORT.md`); multi-error chains
(capability + alias + immutable let, intent + root + host,
15 alias sites, string/comment traps, unicode columns) repaired
to green in `tests/repair_proof_real_integration.py` (69 checks
with the proof cases below).

## Boundaries, declared

- Budgets/audit/virtual clock run on General and, since SUPERARE2
  blocco 4, on the native PE64 IR79 profile
  (`--ir79-native-auto-gc-aslr-unwind`): ops ticks at identical
  statement boundaries, QPC deadline checked every 1024 ops and
  before every effect, allocator-charged memory budget, whole-print
  output charge, audit JSON appended to the supervisor's
  `NOD3_AUDIT_FILE` (opened once at init in append mode; the
  program cannot name or disable the register, including by
  rewriting the variable in its own environment), seed clock,
  dynamic host allowlist, and `budget_exceeded` errors identical
  to General including trace positions (blocco C: PE64 frames
  carry `(file:line)` and the frames-total line; only the
  wall-clock line at a time-budget crossing can differ, as it
  can between two General runs). Every other unified profile still
  **refuses** agent programs with a defined error instead of
  silently dropping budgets/audit (no silent downgrade).
  Compile-time intent/capability enforcement is the shared
  frontend, identical on both backends. Evidence:
  `tests/superare2_pe64_agent_integration.py` runs IR79 executables
  under Unicorn (dirty 0xAA stack, virtual FS/env/clock) and
  asserts byte-identical stdout/exit/audit/files/stderr against
  General for budget/audit/hostile cases (time-budget cases
  normalize only the crossing line number). Executing a
  PE on real Windows is still unverified: emulator evidence is
  not a Windows PASS.
- PE64 residual divergences, declared: a frame whose source
  file exceeds the 32-file/255-byte trace table prints name-only
  (General's fallback shape); anchored capability roots
  (`"./data"`) are a defined compile-time rejection naming the
  divergence (blocco C; previously a silent runtime deny), but
  only when a path check for that root is actually emitted;
  root check lexical (no
  symlink resolution, as on Windows General); charged memory bytes
  are backend accounting so the exact budget crossing can differ;
  audit path over 4095 bytes means no audit file; QPC failure
  disables the time budget; General-only packs
  (https/poll/gfx/sqlite/tcp_bytes) rejected by name; non-budget
  runtime errors are a silent exit 2 (General prints message and
  trace).
- Symlink resolution in the root check is POSIX; on Windows the
  agent root check is lexical (declared).
- Ops ticks are statement boundaries, not instructions: one huge
  builtin call is bounded by its own caps and the time budget check
  at the next tick; `try_run`/TCP carry their own mandatory timeouts.
- Audit records effects attempted through builtins with outcomes;
  it is not an OS-level trace. Native code is refused precisely
  because it would escape this surface.
- Complete agent apps live in `examples/apps/` (backup-report,
  agent-triage, log-report, drift-monitor): real jobs on this
  contract with minimum permissions, verified outputs and
  hostile-input handling, covered by
  `tests/agent_apps_integration.py` (supervised run, audit
  shape, replay identical, symlink escape, injection-shaped
  rows, invalid manifest, shrunk-budget errors) plus
  `tests/apps_integration.py` for backup/triage.
- The demo (`examples/general/agent_report.n3`) was written in a
  Muse session from the spec + this file, declared honestly; the
  independent fresh-context LLM benchmark is still owed.
