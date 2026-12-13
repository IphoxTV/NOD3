# Example apps

Three small, complete programs that show NOD3 composing into
things a person would actually run. The desktop app lives in
`examples/app/`; the other two live here.

| App | Shape | Proves |
|---|---|---|
| [`../app/`](../app/README.md) — Ledger | Desktop GUI + SQLite + threads + audio, one native executable | Composition: language, std packs and compiler add up to a real app, headlessly checkable. |
| [`backup-report/`](backup-report/README.md) | CLI/automation | Spec-driven CLI, minimum file capabilities, a cooperative lock, verified copies with retry, deterministic manifest/report. |
| [`agent-triage/`](agent-triage/README.md) | Unsupervised agent program | Declared intent, default-deny permissions, hard budgets, seed determinism, audit log and byte-identical replay under the supervising runner. |

Each app has its own README with the exact command and verified
output, committed sample input under `data/`, and integration
coverage (`tests/app_ledger_integration.py` for the Ledger,
`tests/apps_integration.py` for the two apps here). Outputs go to
`out/` next to each app and are not committed.
