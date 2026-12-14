#!/usr/bin/env python3
"""Agent-apps integration: the four intent/budget/audit/replay
example apps under examples/apps/ (backup-report, agent-triage,
log-report, drift-monitor), including hostile scenarios.

Every app runs in a scratch directory seeded from its committed
sample data, so the checkout is never written to. Hostile cases
assert the defined failure shape (exit code + fixed error code),
that raw hostile bytes never reach stdout or the report files,
and that a symlink escaping a read root is denied/counted
instead of silently skipped or copied. Expected stdout lines
are the verified outputs quoted in each app's README; JSON
reports are parsed and checked field by field here.

Run: python3 tests/agent_apps_integration.py
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ENV = dict(os.environ, NOD3_HOME=str(ROOT))
APPS = ROOT / "examples/apps"
BACKUP = APPS / "backup-report/backup.n3"
TRIAGE = APPS / "agent-triage/triage.n3"
REPORT = APPS / "log-report/report.n3"
MONITOR = APPS / "drift-monitor/monitor.n3"
PASS = 0


def run(cmd, cwd, timeout=180):
    return subprocess.run(cmd, cwd=cwd, env=ENV, capture_output=True,
                          text=True, timeout=timeout)


def nod3_run(prog, cwd, *args):
    return run([sys.executable, str(ROOT / "tools/nod3.py"), "run",
                str(prog), *args], cwd)


def supervised(prog, work, snap, *args):
    return run([sys.executable, str(ROOT / "tools/nod3_agent.py"),
                "run", "--workdir", str(work), "--snapshot", str(snap),
                str(prog), *args], cwd=ROOT)


def replay(snap):
    return run([sys.executable, str(ROOT / "tools/nod3_agent.py"),
                "replay", str(snap)], cwd=ROOT)


def ok(cond, label, extra=""):
    global PASS
    assert cond, f"{label}: {extra}"
    PASS += 1
    print(f"PASS {label}")


def seed(app_dir, work):
    work.mkdir(parents=True)
    shutil.copytree(APPS / app_dir / "data", work / "data")


def report_checks(tmp):
    work = tmp / "report"
    seed("log-report", work)
    snap = tmp / "report-snap.json"
    proc = supervised(REPORT, work, snap)
    expected = ("status=ok total=10 rejected=0 info=6 warn=2 error=2 "
                "rate_bp=2000 budget_bp=2500 mean_ms=58 max_ms=300 "
                "slowest=db top_error=api epoch=1700000007")
    ok(proc.returncode == 0 and proc.stdout.strip() == expected,
       "report_supervised_run", proc.stdout + proc.stderr)
    doc = json.loads((work / "out/report.json").read_text())
    ok(doc == {"status": "ok", "total": 10, "rejected": 0, "info": 6,
               "warn": 2, "error": 2, "rate_bp": 2000, "budget_bp": 2500,
               "mean_ms": 58, "max_ms": 300, "slowest": "db",
               "top_error": "api", "epoch": 1700000007}
       and (work / "out/report.txt").read_text().splitlines()[0] == expected,
       "report_outputs_verified", json.dumps(doc))
    audit = json.loads(snap.read_text())["audit"]
    ok([e["op"] for e in audit]
       == ["agent_init", "try_read_text", "try_mkdir",
           "try_write_text_atomic", "try_read_text",
           "try_write_text_atomic", "try_read_text"]
       and audit[0]["seed"] == 7 and all(e.get("ok", True) for e in audit),
       "report_audit", json.dumps(audit))
    proc = replay(snap)
    ok(proc.returncode == 0
       and json.loads(proc.stdout)["replay"] == "identical",
       "report_replay_identical", proc.stdout + proc.stderr)

    # Error budget: same data, tighter budget -> report still
    # written, exit 3, status flips.
    proc = nod3_run(REPORT, work, "1000")
    ok(proc.returncode == 3 and "status=over_budget" in proc.stdout
       and "budget_bp=1000" in proc.stdout
       and json.loads((work / "out/report.json").read_text())["status"]
       == "over_budget",
       "report_over_budget_exit3", proc.stdout + proc.stderr)
    proc = nod3_run(REPORT, work, "../etc/passwd")
    ok(proc.returncode == 2
       and proc.stdout.strip() == "error: invalid_budget_bp",
       "report_bad_arg_not_a_path", proc.stdout + proc.stderr)

    # Hostile rows: log injection in the service field, negative
    # and absurd latencies, unknown level, bad timestamp, wrong
    # shape. All counted by fixed reason, none echoed anywhere.
    hostile = tmp / "report_hostile"
    seed("log-report", hostile)
    (hostile / "data/events.csv").write_text(
        "ts,level,service,ms\n"
        "1700000000,INFO,api,10\n"
        '1700000060,ERROR,"evil\nstatus=ok forged",10\n'
        "1700000120,ERROR,api,-5\n"
        "1700000180,ERROR,api,999999999\n"
        "1700000240,CRITICAL,api,10\n"
        "-1,INFO,api,10\n"
        "1700000300,INFO,api\n"
        "1700000360,ERROR,db,20\n")
    proc = nod3_run(REPORT, hostile)
    # 1 error in 2 accepted rows is over the default budget: exit 3.
    ok(proc.returncode == 3
       and "total=2 rejected=6" in proc.stdout
       and "error=1" in proc.stdout
       and "forged" not in proc.stdout
       and "evil" not in proc.stdout,
       "report_hostile_counted_not_echoed", proc.stdout + proc.stderr)
    text = (hostile / "out/report.txt").read_text()
    ok("rejected_bad_shape=1" in text and "rejected_bad_ts=1" in text
       and "rejected_bad_level=1" in text
       and "rejected_bad_service=1" in text
       and "rejected_bad_ms=2" in text and "forged" not in text,
       "report_hostile_reasons", text)

    # Symlink escape: events.csv pointing outside data/ is denied
    # in agent mode and the outside content never leaks.
    if os.name == "posix":
        linked = tmp / "report_linked"
        seed("log-report", linked)
        (tmp / "secret.csv").write_text("TOPSECRET\n")
        (linked / "data/events.csv").unlink()
        (linked / "data/events.csv").symlink_to(tmp / "secret.csv")
        proc = nod3_run(REPORT, linked)
        ok(proc.returncode == 1
           and "error: read:capability_denied" in proc.stdout
           and "TOPSECRET" not in proc.stdout,
           "report_symlink_escape_denied", proc.stdout + proc.stderr)

    # Budget: shrunk ops budget is the defined budget error.
    tiny = tmp / "report_tiny.n3"
    tiny.write_text(REPORT.read_text().replace("ops 5000000", "ops 10"))
    proc = nod3_run(tiny, work)
    ok(proc.returncode == 2 and "budget_exceeded:ops" in proc.stderr,
       "report_budget_exceeded", proc.stdout + proc.stderr)


def monitor_checks(tmp):
    work = tmp / "monitor"
    seed("drift-monitor", work)
    snap = tmp / "monitor-snap.json"
    proc = supervised(MONITOR, work, snap)
    expected = ("status=ok expected=2 ok=2 missing=0 changed=0 extra=0 "
                "extra_unsafe=0 unreadable=0 drift=0 allowed=0 "
                "epoch=1700000011")
    ok(proc.returncode == 0 and proc.stdout.strip() == expected,
       "monitor_supervised_run", proc.stdout + proc.stderr)
    doc = json.loads((work / "out/status.json").read_text())
    ok(doc["status"] == "ok" and doc["ok"] == 2 and doc["drift"] == 0
       and doc["epoch"] == 1700000011,
       "monitor_outputs_verified", json.dumps(doc))
    audit = json.loads(snap.read_text())["audit"]
    ok(audit[0]["op"] == "agent_init" and audit[0]["seed"] == 11
       and all(e.get("ok", True) for e in audit),
       "monitor_audit", json.dumps(audit))
    proc = replay(snap)
    ok(proc.returncode == 0
       and json.loads(proc.stdout)["replay"] == "identical",
       "monitor_replay_identical", proc.stdout + proc.stderr)

    # Drift: one changed, one missing, one extra, plus (POSIX) a
    # symlink escaping the tree, which must surface as unreadable
    # drift with its content never leaking -- not a silent skip.
    drifted = tmp / "monitor_drift"
    seed("drift-monitor", drifted)
    (drifted / "data/tree/a.txt").write_text("tampered\n")
    (drifted / "data/tree/sub/b.txt").unlink()
    (drifted / "data/tree/extra.txt").write_text("surprise\n")
    unreadable = 0
    if os.name == "posix":
        (tmp / "outside.txt").write_text("TOPSECRET\n")
        (drifted / "data/tree/evil.txt").symlink_to(tmp / "outside.txt")
        unreadable = 1
    proc = nod3_run(MONITOR, drifted)
    drift = 3 + unreadable
    ok(proc.returncode == 3 and "status=drift" in proc.stdout
       and "missing=1" in proc.stdout and "changed=1" in proc.stdout
       and "extra=1" in proc.stdout
       and f"unreadable={unreadable}" in proc.stdout
       and f"drift={drift}" in proc.stdout
       and "TOPSECRET" not in proc.stdout,
       "monitor_drift_exit3", proc.stdout + proc.stderr)
    details = (drifted / "out/status.txt").read_text()
    ok("changed a.txt" in details and "missing sub/b.txt" in details
       and "extra extra.txt" in details and "TOPSECRET" not in details
       and (unreadable == 0 or "unreadable evil.txt" in details),
       "monitor_drift_details", details)
    # Tolerated drift: same tree, allowance covering it -> exit 0.
    proc = nod3_run(MONITOR, drifted, str(drift))
    ok(proc.returncode == 0 and "status=ok" in proc.stdout
       and f"allowed={drift}" in proc.stdout,
       "monitor_allowed_drift", proc.stdout + proc.stderr)

    # Invalid manifest fails closed: traversal path, duplicate,
    # malformed hash. Exit 4, no comparison, payload not echoed.
    invalid = tmp / "monitor_invalid"
    seed("drift-monitor", invalid)
    good = hashlib.sha256(b"alpha\n").hexdigest()
    (invalid / "data/expected.csv").write_text(
        "path,sha256,size\n"
        f"a.txt,{good},6\n"
        f"a.txt,{good},6\n"
        f"../secret.txt,{good},6\n"
        "sub/b.txt,NOTAHASH,5\n")
    proc = nod3_run(MONITOR, invalid)
    ok(proc.returncode == 4 and "status=invalid invalid=3" in proc.stdout
       and "secret" not in proc.stdout,
       "monitor_invalid_manifest_fail_closed",
       proc.stdout + proc.stderr)

    tiny = tmp / "monitor_tiny.n3"
    tiny.write_text(MONITOR.read_text().replace("ops 20000000", "ops 10"))
    proc = nod3_run(tiny, work)
    ok(proc.returncode == 2 and "budget_exceeded:ops" in proc.stderr,
       "monitor_budget_exceeded", proc.stdout + proc.stderr)


def hardened_existing_checks(tmp):
    # Triage hostile rows fail closed with a fixed code; the
    # injected id and out-of-range values never reach stdout.
    work = tmp / "triage_hostile"
    seed("agent-triage", work)
    (work / "data/tickets.csv").write_text(
        "id,priority,minutes\n"
        'T-1,3,30\n"evil\nstatus=ok forged",5,10\n')
    proc = nod3_run(TRIAGE, work)
    ok(proc.returncode == 1 and "error: bad_id:2" in proc.stdout
       and "forged" not in proc.stdout
       and not (work / "out/summary.txt").exists(),
       "triage_hostile_id_rejected", proc.stdout + proc.stderr)
    (work / "data/tickets.csv").write_text(
        "id,priority,minutes\nT-1,99,-30\n")
    proc = nod3_run(TRIAGE, work)
    ok(proc.returncode == 1 and "error: out_of_range:1" in proc.stdout,
       "triage_out_of_range_rejected", proc.stdout + proc.stderr)
    (work / "data/tickets.csv").write_text("id,priority,minutes\n")
    proc = nod3_run(TRIAGE, work)
    ok(proc.returncode == 0 and "tickets=0" in proc.stdout
       and "top=none priority=0" in proc.stdout,
       "triage_empty_queue", proc.stdout + proc.stderr)

    # Backup symlink escape: denied by agent mode, reported as a
    # walk error before anything is written -- the outside file
    # is neither copied nor silently skipped under status=ok.
    if os.name == "posix":
        linked = tmp / "backup_linked"
        seed("backup-report", linked)
        (tmp / "outside-backup.txt").write_text("TOPSECRET\n")
        (linked / "data/evil.txt").symlink_to(tmp / "outside-backup.txt")
        proc = nod3_run(BACKUP, linked)
        ok(proc.returncode == 1
           and "error: walk:capability_denied" in proc.stdout
           and "TOPSECRET" not in proc.stdout
           and not (linked / "out/manifest.txt").exists()
           and not (linked / "out/backup/evil.txt").exists(),
           "backup_symlink_escape_denied", proc.stdout + proc.stderr)
        # Control-byte filename: refused before plan/manifest
        # lines can be forged through it.
        forged = tmp / "backup_forged"
        seed("backup-report", forged)
        (forged / "data/bad\nstatus=ok.txt").write_text("x\n")
        proc = nod3_run(BACKUP, forged, "--dry-run")
        ok(proc.returncode == 1
           and "error: walk:unsafe_filename" in proc.stdout
           and proc.stdout.count("status=ok") == 0,
           "backup_unsafe_filename_refused", proc.stdout + proc.stderr)


def main():
    for prog, label in [(BACKUP, "backup_check"), (TRIAGE, "triage_check"),
                        (REPORT, "report_check"),
                        (MONITOR, "monitor_check")]:
        proc = run([sys.executable, str(ROOT / "tools/nod3.py"),
                    "check", str(prog)], cwd=ROOT, timeout=60)
        ok(proc.returncode == 0, label, proc.stdout + proc.stderr)
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        report_checks(tmp)
        monitor_checks(tmp)
        hardened_existing_checks(tmp)
    print(f"agent apps integration: {PASS}/{PASS} PASS")


if __name__ == "__main__":
    main()
