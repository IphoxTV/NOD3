#!/usr/bin/env python3
"""Build a signed registry containing the bundled libs/ packages.

    python3 libs/make_registry.py --registry /srv/nod3-reg \
        --key /srv/nod3-reg.key [--signing ed25519|hmac]

Creates the registry if needed (key created if absent, never inside
the registry directory), publishes textkit/statkit/datekit/tablekit
in dependency order, and verifies the result. Re-running is
idempotent for identical content; publishing changed content under
the same version is refused by the registry (bump the version).

Then serve it on the LAN and install from another machine:

    python3 tools/nod3pkg.py registry serve --registry /srv/nod3-reg \
        --key /srv/nod3-reg.key.pub --host 0.0.0.0 --token SECRET
    python3 tools/nod3pkg.py registry install tablekit \
        --registry http://<host>:8765 --key nod3-reg.key.pub \
        --token SECRET --project ./myapp
"""
from __future__ import annotations

import argparse
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
LIBS = ROOT / "libs"
PKG = ROOT / "tools" / "nod3pkg.py"
ORDER = ["textkit", "statkit", "datekit", "tablekit"]


def run(*args: str) -> None:
    proc = subprocess.run([sys.executable, str(PKG), *args],
                          text=True, capture_output=True)
    sys.stdout.write(proc.stdout)
    sys.stderr.write(proc.stderr)
    if proc.returncode != 0:
        raise SystemExit(proc.returncode)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--registry", required=True)
    ap.add_argument("--key", required=True)
    ap.add_argument("--signing", choices=("ed25519", "hmac"),
                    default="ed25519",
                    help="key type when creating a key (default "
                         "ed25519: verifiers need only the .pub)")
    args = ap.parse_args()
    registry = pathlib.Path(args.registry)
    if not (registry / "index.json").exists():
        run("registry", "init", str(registry), "--key", args.key,
            "--signing", args.signing, "--name", "nod3-libs")
    for name in ORDER:
        run("registry", "add", str(LIBS / name),
            "--registry", str(registry), "--key", args.key)
    verify_key = args.key
    pub = pathlib.Path(args.key + ".pub")
    if pub.exists():
        verify_key = str(pub)
    run("registry", "verify", "--registry", str(registry),
        "--key", verify_key)
    print(f"registry ready: {registry} "
          f"({', '.join(ORDER)}); serve with: "
          f"python3 tools/nod3pkg.py registry serve "
          f"--registry {registry} --key {verify_key} "
          f"--host 0.0.0.0 --token SECRET")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
