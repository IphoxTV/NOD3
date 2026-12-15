#!/usr/bin/env python3
"""Blocco B preview-package gate (2026-12-14, local only).

Checks the five deliverables as a user would meet them:
1. proposed preview version, untagged/not final, consistent across
   CMakeLists.txt, src/nod3c.c, README, CHANGELOG, STABILITY;
2. public stability contract tiers + not-promised list;
3. usable local registry ecosystem: bootstrap in a temp dir
   (signed registry from libs/, install with transitive deps,
   lockfile graph hashes, verify, consumer run);
4. simulated issue maintenance: environment reproduction recorded,
   draft reply present and marked not sent;
5. product audit ranked weak points + README/doc drift fixes;
plus the Blocco B manifest hashes matching the tree.

Usage: python3 tests/blocco_b_preview_integration.py
Exit 0 iff every check passes. No network, no GitHub.
"""
from __future__ import annotations

import hashlib
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FAILURES: list[str] = []
CHECKS = 0


def check(name: str, ok: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    print(f"{'PASS' if ok else 'FAIL'} {name}"
          + (f" -- {detail}" if detail and not ok else ""))
    if not ok:
        FAILURES.append(name)


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8", errors="replace")


def main() -> int:
    # 1. Proposed preview version consistency.
    cmake = re.search(r'set\(NOD3_VERSION "([^"]+)"\)',
                      read("CMakeLists.txt"))
    version = cmake.group(1) if cmake else ""
    check("version string found in CMakeLists", bool(version))
    check("version is a -dev preview string, not final",
          version.endswith("-dev") and "rc" in version, version)
    for rel in ("src/nod3c.c", "README.md", "CHANGELOG.md",
                "docs/STABILITY.md", "docs/preview-proposal.md"):
        check(f"version {version} cited in {rel}",
              version in read(rel))
    stability = read("docs/STABILITY.md")
    proposal = read("docs/preview-proposal.md")
    for phrase in ("untagged", "not final", "not a 1.0",
                   "maintainer"):
        check(f"preview proposal states {phrase!r}",
              phrase in proposal or phrase in stability)
    check("no tag/final claim in proposal",
          "tag created" not in proposal
          and "final version:" not in proposal.lower())

    # 2. Stability contract.
    for phrase in ("Tier 1", "Tier 2", "Tier 3", "not frozen",
                   "Deprecation", "explicitly not promised",
                   "No public/central package registry",
                   "legacy full access", "Apache-2.0"):
        check(f"docs/STABILITY.md covers {phrase!r}", phrase in stability)

    # 3. Local registry ecosystem, end to end in a temp dir.
    with tempfile.TemporaryDirectory(prefix="nod3_blocco_b_") as tmp:
        work = Path(tmp) / "work"
        proc = subprocess.run(
            [sys.executable,
             str(ROOT / "examples" / "local-registry" / "bootstrap.py"),
             "--work", str(work)],
            text=True, capture_output=True, timeout=600)
        out = proc.stdout + proc.stderr
        check("local registry bootstrap exit 0",
              proc.returncode == 0, out[-2000:])
        for line in ("latency n=5 mean=3.00", "2026-12-13 6",
                     "hello-registry", "lockfile packages:"):
            check(f"bootstrap output has {line!r}", line in out)
        lock_path = work / "consumer" / "nod3.lock.json"
        lock = json.loads(lock_path.read_text()) if lock_path.is_file() else {}
        check("lockfile has 4 packages with graph hashes",
              sorted(lock.get("packages", {})) ==
              ["datekit", "statkit", "tablekit", "textkit"]
              and all(len(v.get("graph_hash", "")) == 64
                      for v in lock["packages"].values()))
        check("signing key stays in work dir, pub key present",
              (work / "registry.key").is_file()
              and Path(str(work / "registry.key") + ".pub").is_file())
        check("no generated .local state in repo example",
              not (ROOT / "examples" / "local-registry" / ".local"
                   / "registry.key").exists())

    # 4. Simulated issue maintenance.
    issue = read("docs/maintenance/issue-simulation-2026-12-14.md")
    for phrase in ("simulated", "not sent", "error too_large",
                   "4,194,320", "exit: 1", "Draft reply",
                   "declared-limit", "SECURITY.md"):
        check(f"issue simulation covers {phrase!r}", phrase in issue)

    # 5. Product audit + drift fixes.
    audit = read("docs/product-audit-2026-12-14.md")
    ranked = re.findall(r"^### \d+\. ", audit, re.M)
    check("audit ranks at least 8 weak points", len(ranked) >= 8,
          str(len(ranked)))
    for phrase in ("Distribution", "Ecosystem", "Data-scale",
                   "Platform evidence", "Documentation drift",
                   "Next measurable step"):
        check(f"audit covers {phrase!r}", phrase in audit)
    readme = read("README.md")
    check("README CSV claim updated (1.9x, ceiling stated)",
          "1.9× faster" in readme and "error too_large" in readme
          and "Python is 3.3–4.1× faster and uses far less"
          not in readme)
    check("README links stability/preview/audit/local-registry",
          all(s in readme for s in ("docs/STABILITY.md",
              "docs/preview-proposal.md",
              "docs/product-audit-2026-12-14.md",
              "examples/local-registry/")))
    check("hash re-verification drift fixed",
          "does not re-verify" not in read("docs/TARGETS.md")
          and "does not re-verify" not in read("docs/RELEASE_GATE.md"))
    check("COVERAGE ML/desktop drift fixed",
          "PE64 rejects `try_arr_*`" not in read("docs/COVERAGE.md")
          and "app-state clipboard" not in read("docs/COVERAGE.md"))

    # Manifest hashes match the tree.
    manifest_path = ROOT / "bench" / "blocco_b_preview" / "MANIFEST.json"
    check("manifest exists", manifest_path.is_file())
    if manifest_path.is_file():
        manifest = json.loads(manifest_path.read_text())
        check("manifest records preview version + no push",
              manifest.get("version") == version
              and manifest.get("pushed") is False
              and manifest.get("tagged") is False)
        bad = []
        for rel, digest in manifest.get("files", {}).items():
            path = ROOT / rel
            actual = (hashlib.sha256(path.read_bytes()).hexdigest()
                      if path.is_file() else "missing")
            if actual != digest:
                bad.append(rel)
        check(f"manifest hashes match ({len(manifest.get('files', {}))} files)",
              not bad, ", ".join(bad))

    print(f"\n{CHECKS - len(FAILURES)}/{CHECKS} checks passed")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    raise SystemExit(main())
