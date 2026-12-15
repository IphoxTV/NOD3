#!/usr/bin/env python3
"""Regenerate bench/blocco_b_preview/MANIFEST.json (Blocco B).

Hashes every file created or touched by the Blocco B preview
package and records the targeted-gate outcomes from gates.json
(written by the operator after running the gates; absent = the
manifest says "pending" rather than inventing a result).

    python3 bench/blocco_b_preview/make_manifest.py
"""
from __future__ import annotations

import hashlib
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent

FILES = [
    "STABILITY.md",
    "docs/preview-proposal.md",
    "docs/product-audit-2026-12-14.md",
    "docs/maintenance/issue-simulation-2026-12-14.md",
    "examples/local-registry/README.md",
    "examples/local-registry/main.n3",
    "examples/local-registry/bootstrap.py",
    "tests/blocco_b_preview_integration.py",
    "bench/blocco_b_preview/make_manifest.py",
    "README.md",
    "CHANGELOG.md",
    "RELEASE_GATE.md",
    "TARGETS.md",
    "COVERAGE.md",
    "PACKAGES.md",
    "CONTRIBUTING.md",
    "docs/public-package.md",
    ".gitignore",
]


def main() -> int:
    cmake = (ROOT / "CMakeLists.txt").read_text()
    version = re.search(r'set\(NOD3_VERSION "([^"]+)"\)', cmake).group(1)
    gates_path = HERE / "gates.json"
    gates = (json.loads(gates_path.read_text())
             if gates_path.is_file() else {"status": "pending"})
    manifest = {
        "block": "Blocco B — preview package",
        "date": "2026-12-14",
        "version": version,
        "version_state": "preview proposal, untagged, not final",
        "tagged": False,
        "pushed": False,
        "github_action": "none",
        "deliverables": {
            "preview_version": "docs/preview-proposal.md",
            "stability_contract": "STABILITY.md",
            "local_registry_ecosystem": "examples/local-registry/",
            "issue_maintenance_simulation":
                "docs/maintenance/issue-simulation-2026-12-14.md",
            "product_audit": "docs/product-audit-2026-12-14.md",
        },
        "gates": gates,
        "files": {
            rel: hashlib.sha256((ROOT / rel).read_bytes()).hexdigest()
            for rel in FILES
        },
    }
    out = HERE / "MANIFEST.json"
    out.write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"wrote {out} ({len(FILES)} files, version {version})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
