#!/usr/bin/env python3
"""One-command local registry ecosystem, end to end, offline.

    python3 examples/local-registry/bootstrap.py [--work DIR] [--serve]

What it does, with no network and no account:

1. Builds a signed registry from the bundled ``libs/`` packages
   (textkit, statkit, datekit, tablekit) via ``libs/make_registry.py``.
   The signing key is generated locally under ``<work>/`` and never
   leaves it; nothing binary and no key is committed to the repo.
2. Searches the registry (signature verified) and installs
   ``tablekit`` + ``datekit`` into a consumer project, resolving the
   transitive ``textkit``/``statkit`` dependencies and writing
   ``nod3.lock.json`` with graph hashes.
3. Verifies the registry and the installed project, then compiles
   and runs the consumer (``main.n3`` next to this script), which
   imports the installed packages with ``import "pkg:..."``.

Default work directory: ``examples/local-registry/.local/``
(generated state: registry, key, consumer project, cache; safe to
delete). Re-running is idempotent. ``--serve`` additionally prints
the exact read-only HTTP serve/install commands for a LAN instead
of starting a server.

This is the whole ecosystem story today: a registry you own,
signed with your key, served read-only if you choose. There is no
public/central registry; see docs/PACKAGES.md and docs/STABILITY.md.
"""
from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PKG = ROOT / "tools" / "nod3pkg.py"
EXPECTED_LINES = (
    "latency n=5 mean=3.00",
    "2026-12-13 6",
    "hello-registry",
)


def run(cmd: list[str], cwd: Path | None = None) -> subprocess.CompletedProcess:
    print("+", " ".join(cmd))
    proc = subprocess.run(cmd, cwd=cwd, text=True, capture_output=True)
    sys.stdout.write(proc.stdout)
    sys.stderr.write(proc.stderr)
    if proc.returncode != 0:
        raise SystemExit(f"bootstrap: command failed ({proc.returncode}): "
                         + " ".join(cmd))
    return proc


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--work", default=str(HERE / ".local"),
                    help="generated-state directory "
                         "(default: examples/local-registry/.local)")
    ap.add_argument("--serve", action="store_true",
                    help="print LAN serve/install commands at the end")
    args = ap.parse_args()

    work = Path(args.work).resolve()
    registry = work / "registry"
    key = work / "registry.key"
    pub = Path(str(key) + ".pub")
    project = work / "consumer"
    cache = work / "cache"
    work.mkdir(parents=True, exist_ok=True)
    project.mkdir(parents=True, exist_ok=True)

    # 1. Signed registry from the bundled libraries.
    run([sys.executable, str(ROOT / "libs" / "make_registry.py"),
         "--registry", str(registry), "--key", str(key)])
    if not pub.is_file():
        raise SystemExit("bootstrap: public key was not written")

    # 2. Search + install with transitive dependencies.
    run([sys.executable, str(PKG), "registry", "search",
         "--registry", str(registry), "--key", str(pub)])
    run([sys.executable, str(PKG), "registry", "install",
         "tablekit", "datekit",
         "--registry", str(registry), "--key", str(pub),
         "--project", str(project), "--cache", str(cache)])

    lock = json.loads((project / "nod3.lock.json").read_text())
    names = sorted(lock["packages"])
    if names != ["datekit", "statkit", "tablekit", "textkit"]:
        raise SystemExit(f"bootstrap: unexpected lockfile packages {names}")
    if not all(len(v["graph_hash"]) == 64
               for v in lock["packages"].values()):
        raise SystemExit("bootstrap: lockfile graph hash missing/short")
    print("lockfile packages:", ", ".join(names))

    # 3. Verify registry + installed tree, then run the consumer.
    run([sys.executable, str(PKG), "registry", "verify",
         "--registry", str(registry), "--key", str(pub)])
    run([sys.executable, str(PKG), "verify", "--project", str(project)])
    shutil.copy(HERE / "main.n3", project / "main.n3")
    proc = run([sys.executable, str(ROOT / "tools" / "nod3.py"),
                "run", str(project / "main.n3")], cwd=project)
    for line in EXPECTED_LINES:
        if line not in proc.stdout:
            raise SystemExit(f"bootstrap: consumer output missing {line!r}")

    print(f"local registry ready: {registry}")
    print(f"consumer project:     {project}")
    print(f"public key (share out of band): {pub}")
    if args.serve:
        print("\nServe read-only on your LAN (choose your own token):")
        print(f"  python3 tools/nod3pkg.py registry serve "
              f"--registry {registry} --key {pub} "
              f"--host 0.0.0.0 --token SECRET")
        print("Install from another machine (copy the .pub first, "
              "compare `registry fingerprint`):")
        print("  python3 tools/nod3pkg.py registry install tablekit "
              "--registry http://<host>:8765 --key registry.key.pub "
              "--token SECRET --project ./myapp")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
