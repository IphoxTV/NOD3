#!/usr/bin/env python3
"""Example-apps integration: examples/apps/backup-report (CLI/
automation with lock + retry) and examples/apps/agent-triage
(agent permissions/budgets/audit/replay), end to end.

Both apps run in scratch directories seeded from their committed
sample data, so the checkout is never written to. Expected stdout
lines are the verified outputs quoted in each app's README; file
contents and manifest hashes are recomputed independently here.

Run: python3 tests/apps_integration.py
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
BACKUP = ROOT / "examples/apps/backup-report/backup.n3"
TRIAGE = ROOT / "examples/apps/agent-triage/triage.n3"
PASS = 0


def run(cmd, cwd, timeout=120):
    return subprocess.run(cmd, cwd=cwd, env=ENV, capture_output=True,
                          text=True, timeout=timeout)


def nod3_run(prog, cwd, *args):
    return run([sys.executable, str(ROOT / "tools/nod3.py"), "run",
                str(prog), *args], cwd)


def ok(cond, label, extra=""):
    global PASS
    assert cond, f"{label}: {extra}"
    PASS += 1
    print(f"PASS {label}")


def seed(app_dir, work):
    shutil.copytree(ROOT / "examples/apps" / app_dir / "data",
                    work / "data")


def backup_checks(tmp):
    work = tmp / "backup"
    work.mkdir()
    seed("backup-report", work)

    proc = nod3_run(BACKUP, work, "--dry-run")
    ok(proc.returncode == 0
       and proc.stdout.splitlines()[-1]
       == "status=dry-run files=3 bytes=60 dest=out/backup"
       and proc.stdout.count("plan ") == 3
       and not (work / "out").exists(),
       "backup_dry_run", proc.stdout + proc.stderr)

    proc = nod3_run(BACKUP, work)
    ok(proc.returncode == 0 and proc.stdout.strip()
       == "status=ok files=3 bytes=60 attempts=4 dest=out/backup "
          "manifest=out/manifest.txt",
       "backup_run", proc.stdout + proc.stderr)

    # Destination mirrors the source byte for byte; the manifest is
    # sorted and every hash/size recomputes from the source bytes.
    manifest = (work / "out/manifest.txt").read_text()
    lines = manifest.splitlines()
    rels = [line.split("  ")[2] for line in lines]
    ok(rels == sorted(rels) == ["notes.txt", "sub/ledger.csv",
                                 "sub/readme.txt"],
       "backup_manifest_sorted", manifest)
    for line in lines:
        digest, size, rel = line.split("  ")
        data = (work / "data" / rel).read_bytes()
        assert digest == hashlib.sha256(data).hexdigest(), rel
        assert int(size) == len(data), rel
        assert (work / "out/backup" / rel).read_bytes() == data, rel
    ok(True, "backup_manifest_hashes")

    proc = nod3_run(BACKUP, work)
    ok(proc.returncode == 0
       and "status=ok files=3 bytes=60 attempts=4" in proc.stdout
       and (work / "out/manifest.txt").read_text() == manifest,
       "backup_rerun_deterministic", proc.stdout + proc.stderr)

    proc = nod3_run(BACKUP, work, "--help")
    ok(proc.returncode == 0 and "Usage: backup [options]" in proc.stdout
       and "--dry-run" in proc.stdout,
       "backup_help", proc.stdout + proc.stderr)
    for args, label, needle in [
            (("--bogus",), "backup_unknown_option",
             "error: unknown_option:--bogus"),
            (("--source", "../etc"), "backup_source_outside",
             "error: source_outside_data:../etc"),
            (("--dest", "data/copy"), "backup_dest_outside",
             "error: dest_outside_out:data/copy"),
            (("--retries", "0"), "backup_retries_minimum",
             "error: invalid_value:--retries")]:
        proc = nod3_run(BACKUP, work, *args)
        ok(proc.returncode == 2 and needle in proc.stdout,
           label, proc.stdout + proc.stderr)

    # Lock contention: hold the cooperative lock from Python (the
    # same flock the runtime takes on POSIX) and the run must fail
    # fast with exit 3 and write no manifest.
    if os.name == "posix":
        import fcntl
        locked = tmp / "backup_locked"
        locked.mkdir()
        seed("backup-report", locked)
        (locked / "out").mkdir()
        with open(locked / "out/.backup.lock", "w+") as handle:
            fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
            proc = nod3_run(BACKUP, locked)
        ok(proc.returncode == 3 and "error: lock_busy" in proc.stdout
           and not (locked / "out/manifest.txt").exists(),
           "backup_lock_busy", proc.stdout + proc.stderr)
    else:
        print("skip backup_lock_busy: flock probe is POSIX-only")

    # Retry exhaustion: a file where the destination subdirectory
    # must go makes that copy fail on every attempt.
    blocked = tmp / "backup_blocked"
    blocked.mkdir()
    seed("backup-report", blocked)
    (blocked / "out/backup").mkdir(parents=True)
    (blocked / "out/backup/sub").write_text("blocker\n")
    proc = nod3_run(BACKUP, blocked, "--retries", "2")
    ok(proc.returncode == 1
       and "error: copy:sub/ledger.csv:exists attempts=3" in proc.stdout,
       "backup_retry_exhausted", proc.stdout + proc.stderr)


def agent_checks(tmp):
    work = tmp / "agent"
    work.mkdir()
    seed("agent-triage", work)
    snap = tmp / "snap.json"
    proc = run([sys.executable, str(ROOT / "tools/nod3_agent.py"),
                "run", "--workdir", str(work), "--snapshot", str(snap),
                str(TRIAGE)], cwd=ROOT)
    expected = ("status=ok tickets=4 urgent=2 minutes=100 top=T-2 "
                "priority=5 epoch=1700000042")
    ok(proc.returncode == 0 and proc.stdout.strip() == expected,
       "agent_supervised_run", proc.stdout + proc.stderr)
    summary = (work / "out/summary.txt").read_text()
    ok(summary == expected[len("status=ok "):] + "\n",
       "agent_summary_file", summary)

    snapshot = json.loads(snap.read_text())
    audit = snapshot["audit"]
    ok([event["op"] for event in audit]
       == ["agent_init", "try_read_text", "try_mkdir",
           "try_write_text_atomic"]
       and audit[0]["seed"] == 42 and audit[0]["ops"] == 2000000
       and audit[1]["target"] == "data/tickets.csv"
       and all(event.get("ok", True) for event in audit),
       "agent_audit", json.dumps(audit))

    proc = run([sys.executable, str(ROOT / "tools/nod3_agent.py"),
                "replay", str(snap)], cwd=ROOT)
    replay = json.loads(proc.stdout)
    ok(proc.returncode == 0 and replay["replay"] == "identical"
       and replay["audit_events"] == 4,
       "agent_replay_identical", proc.stdout + proc.stderr)

    # Permission boundary: a probe outside the read root is denied
    # and the file content never reaches stdout.
    (tmp / "secret.txt").write_text("TOPSECRET\n")
    proc = nod3_run(TRIAGE, work, "../secret.txt")
    ok(proc.returncode == 0
       and proc.stdout.strip()
       == "probe=denied path=../secret.txt error=capability_denied"
       and "TOPSECRET" not in proc.stdout,
       "agent_probe_denied", proc.stdout + proc.stderr)

    # Seed determinism: direct runs are byte-identical, epoch fixed.
    outs = []
    for _ in range(2):
        proc = nod3_run(TRIAGE, work)
        assert proc.returncode == 0, proc.stdout + proc.stderr
        outs.append(proc.stdout)
    ok(outs[0] == outs[1] and "epoch=1700000042" in outs[0],
       "agent_seed_determinism", str(outs))

    # Budget: the same program with a shrunk ops budget fails with
    # the defined budget error instead of running on.
    tiny = tmp / "triage_tiny.n3"
    tiny.write_text(TRIAGE.read_text().replace("ops 2000000", "ops 10"))
    proc = nod3_run(tiny, work)
    ok(proc.returncode == 2 and "budget_exceeded:ops" in proc.stderr,
       "agent_budget_exceeded", proc.stdout + proc.stderr)


def main():
    for prog, label in [(BACKUP, "backup_check"), (TRIAGE, "agent_check")]:
        proc = run([sys.executable, str(ROOT / "tools/nod3.py"),
                    "check", str(prog)], cwd=ROOT, timeout=60)
        ok(proc.returncode == 0, label, proc.stdout + proc.stderr)
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        backup_checks(tmp)
        agent_checks(tmp)
    print(f"apps integration: {PASS}/{PASS} PASS")


if __name__ == "__main__":
    main()
