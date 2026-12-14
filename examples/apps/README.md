# Example apps

Small, complete programs that show NOD3 composing into things
a person would actually run. The desktop app lives in
`examples/app/`; the rest live here. Four of them are
unsupervised agent programs on the same contract — declared
intent, default-deny minimum permissions, hard budgets, seed
determinism, audit log and byte-identical replay under the
supervising runner (`tools/nod3_agent.py`, model in
`docs/agent.md`) — each doing a different real job.

| App | Shape | Proves |
|---|---|---|
| [`../app/`](../app/README.md) — Ledger | Desktop GUI + SQLite + threads + audio, one native executable | Composition: language, std packs and compiler add up to a real app, headlessly checkable. |
| [`backup-report/`](backup-report/README.md) | Agent CLI/automation | Spec-driven CLI, minimum file capabilities, a cooperative lock, verified copies with retry, deterministic manifest/report; symlink escapes and control-byte filenames refused before anything is written. |
| [`agent-triage/`](agent-triage/README.md) | Unsupervised agent program | Declared intent, default-deny permissions, hard budgets, seed determinism, audit log and byte-identical replay; hostile ticket rows fail closed. |
| [`log-report/`](log-report/README.md) | Reporting agent | Error-budget verdict (exit 3 when over), verified txt+JSON reports, hostile log rows counted by fixed reason and never echoed. |
| [`drift-monitor/`](drift-monitor/README.md) | Monitoring agent | Tree-vs-manifest drift (missing/changed/extra/unreadable) with exit-code alerting; an invalid manifest fails closed instead of being trusted. |

Each app has its own README with the exact command and verified
output, committed sample input under `data/`, and integration
coverage (`tests/app_ledger_integration.py` for the Ledger,
`tests/apps_integration.py` for backup/triage,
`tests/agent_apps_integration.py` for all four agent apps
including hostile scenarios). Outputs go to `out/` next to each
app and are not committed.
