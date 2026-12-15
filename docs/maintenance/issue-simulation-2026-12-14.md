# Issue maintenance simulation — 2026-12-14 (not a real issue)

Purpose: rehearse maintainer triage before any public preview —
reproduce in this environment first, classify against the declared
contract, draft a reply. **The issue below is simulated, the reply
is a draft, and nothing was sent.** Public replies and any GitHub
action need the maintainer's approval; there is no public issue
tracker action in this exercise.

## Simulated issue (as a user might file it)

> **Title:** CSV report fails on my 4 MB sales file (`error too_large`), Python version works
>
> I ran the comparison task from `docs/confronto.md` on a real
> export, a bit over 4 MB, about 120k rows:
>
> ```sh
> python3 tools/nod3.py run task.n3 big.csv
> # error too_large   (exit 1)
> ```
>
> The Python equivalent processes the same file fine. The docs say
> NOD3 streams CSV rows now, so I expected file size not to matter.
> Is this a bug? Version `2.3.0-rc.7-dev`, Linux.

## Environment test (actually run here, 2026-12-14)

Environment: Linux 7.0.0-56-generic x86_64, Python 3.12.3,
GCC 13.3.0, `nod3c --version` =
`NOD3 2.3.0-rc.7-dev (general C11; numerical core experimental)`,
General C11 backend, shared VM.

Reproduction, deterministic generated input (header
`id,date,category,amount_cents,quantity,status`, `paid` rows,
grown just past the cap):

```text
big.csv  4,194,320 bytes  119,594 data rows
$ python3 tools/nod3.py run task.n3 big.csv
error too_large
exit: 1

$ python3 tools/nod3.py run task.n3 small.csv   # header + 10 rows
books|10|12340|20|1234|1234
TOTAL|10|12340|20|1234|1234
{"categories":1,"orders":10,"revenue_cents":12340,"top":"books"}
exit: 0

$ python3 bench/confronto/task.py big.csv       # Python equivalent
books|119594|147578996|239188|1234|1234
TOTAL|119594|147578996|239188|1234|1234
{"categories":1,"orders":119594,"revenue_cents":147578996,"top":"books"}
exit: 0
```

Verdict: **reproduced exactly as reported.** Not a crash, not a
wrong result: a defined error (`too_large`, exit 1) at a declared
ceiling.

## Classification against the contract

- `try_read_text` caps a single read at 4 MiB (`docs/TARGETS.md`
  ceilings; `docs/confronto.md`, *Declared limits*). The streaming
  CSV cursor (`csv_cursor`/`csv_next`) streams **rows over
  in-memory text**; it does not stream the file itself. Both facts
  are documented, but the report shows the wording invites the
  wrong expectation — that part is a documentation bug, ours.
- Severity: product weakness, not a correctness/security bug.
  Ranked in `docs/product-audit-2026-12-14.md` (data-scale
  ceilings). Labels if this were real: `declared-limit`,
  `docs`, `data-scale`. Not `bug:crash`, not security (no
  capability escape; the read was refused by size, inside the
  declared root).
- Fix options, in order of honesty: (1) sharpen the wording
  wherever "streaming CSV" appears so the 4 MiB whole-text ceiling
  travels with the claim; (2) a real file-streaming reader is a
  language/runtime change (chunked reads under capability roots,
  both backends, parity corpus) — a maintainer-scoped milestone,
  not a patch promised in a reply; (3) raising the cap alone only
  moves the wall and pressures the 64 MiB heap budget.
- Workaround today: split the export into ≤4 MiB chunks (the task
  is per-category aggregation, so partial reports merge), or keep
  that one job in Python. No silent truncation exists to warn
  about: the program fails loudly, which is the designed behaviour.

## Draft reply (not sent)

> Thanks for the precise report — reproduced here on
> `2.3.0-rc.7-dev` (Linux, General backend): a 4,194,320-byte CSV
> gives `error too_large`, exit 1, while the same task on a small
> file and the Python equivalent on the big file both succeed.
>
> This is a declared ceiling, not a crash: `try_read_text` caps a
> single read at 4 MiB (`docs/TARGETS.md`), and the CSV cursor streams
> rows over the text already in memory — it does not stream the
> file itself. You're right that "streaming" in the comparison
> page invites the opposite expectation; that's a docs bug on us,
> and we'll make the ceiling travel with the claim.
>
> A true file-streaming reader is the real fix, but it's a
> runtime change on both backends, so I won't promise it in this
> thread. Until then: split the export into ≤4 MiB chunks (the
> per-category totals merge), or keep this job in Python — the
> comparison page exists so that choice is informed, not tribal.
> The failure is loud by design; nothing was truncated silently.
>
> Keeping this open as `declared-limit`/`docs` until the wording
> fix lands; the streaming-reader question is tracked in the
> product audit, not closed by this reply.

## Maintenance notes from the rehearsal

- Reproduce first, in the reporter's shape (same task, generated
  input just past the boundary), before classifying. The small-file
  control and the Python control are what turn "fails" into
  "fails exactly at the declared cap".
- Quote the ceiling from `docs/TARGETS.md`, not from memory; if the
  docs invited the misunderstanding, say so plainly.
- Never promise a milestone in an issue reply; name the tracked
  document instead. Never close a declared-limit report as
  "works as intended" without the workaround and the docs fix.
- Security-shaped reports never get this treatment in public:
  private channel per `SECURITY.md`.
