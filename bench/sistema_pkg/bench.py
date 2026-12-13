#!/usr/bin/env python3
"""Fronte D bench: signed offline registry, measured end to end.

publish -> install -> run on examples/packages (consumer prints
"ciao registro!"), plus: cold vs warm-cache install, registry
search, mirror export/import, HMAC vs Ed25519 verify, and a
synthetic backtracking resolution. Every step is checked; timings
are wall-clock of the real CLI subprocesses (Python startup
included - that is what a user pays).

    python3 bench/sistema_pkg/bench.py
"""
from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PKG = [sys.executable, str(ROOT / "tools" / "nod3pkg.py")]
NOD3 = [sys.executable, str(ROOT / "tools" / "nod3.py")]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
rows: list[tuple[str, float, str]] = []


def timed(name: str, cmd, expect_out: str = "") -> subprocess.CompletedProcess:
    start = time.perf_counter()
    proc = subprocess.run([str(c) for c in cmd], capture_output=True,
                          text=True, env=ENV, timeout=300)
    elapsed = time.perf_counter() - start
    if proc.returncode != 0:
        raise AssertionError(
            f"{name} failed rc={proc.returncode}\n"
            f"{proc.stdout}{proc.stderr}")
    if expect_out and expect_out not in proc.stdout:
        raise AssertionError(
            f"{name}: expected {expect_out!r} in {proc.stdout!r}")
    rows.append((name, elapsed, proc.stdout.strip().splitlines()[-1]
                 if proc.stdout.strip() else ""))
    return proc


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="nod3_sistema_pkg_") as tmp:
        base = Path(tmp)
        reg, key = base / "reg", base / "reg.key"
        consumer = base / "consumer"
        shutil.copytree(ROOT / "examples/packages/consumer", consumer)
        cache = base / "cache"

        t0 = time.perf_counter()
        timed("registry init (ed25519)",
              PKG + ["registry", "init", reg, "--key", key,
                     "--signing", "ed25519"])
        timed("publish demo-lib",
              PKG + ["registry", "add",
                     ROOT / "examples/packages/demo-lib",
                     "--registry", reg, "--key", key])
        timed("publish demo-app (dep)",
              PKG + ["registry", "add",
                     ROOT / "examples/packages/demo-app",
                     "--registry", reg, "--key", key])
        timed("install cold (public key)",
              PKG + ["registry", "install", "demo-app",
                     "--registry", reg, "--key", str(key) + ".pub",
                     "--project", consumer, "--cache", cache])
        timed("run consumer",
              NOD3 + ["run", consumer / "main.n3"],
              expect_out="ciao registro!")
        publish_install_run = time.perf_counter() - t0
        rows.append(("TOTAL publish->install->run",
                     publish_install_run, "ciao registro!"))

        consumer2 = base / "consumer2"
        shutil.copytree(ROOT / "examples/packages/consumer",
                        consumer2)
        timed("install warm cache",
              PKG + ["registry", "install", "demo-app",
                     "--registry", reg, "--key", str(key) + ".pub",
                     "--project", consumer2, "--cache", cache])
        timed("install --locked",
              PKG + ["install", "--locked", "--registry", reg,
                     "--key", str(key) + ".pub",
                     "--project", consumer2, "--cache", cache])
        timed("registry search",
              PKG + ["registry", "search", "demo",
                     "--registry", reg, "--key", str(key) + ".pub"])
        timed("registry verify (ed25519)",
              PKG + ["registry", "verify", "--registry", reg,
                     "--key", str(key) + ".pub"])
        bundle = base / "mirror.nod3reg"
        timed("mirror export",
              PKG + ["registry", "export", "--registry", reg,
                     "--key", str(key) + ".pub", "-o", bundle])
        timed("mirror import",
              PKG + ["registry", "import", bundle, "--registry",
                     base / "reg2", "--key", str(key) + ".pub"])

        # HMAC comparison on the same content.
        hreg, hkey = base / "hreg", base / "hreg.key"
        timed("registry init (hmac)",
              PKG + ["registry", "init", hreg, "--key", hkey])
        for pkg_name in ("demo-lib", "demo-app"):
            timed(f"publish {pkg_name} (hmac)",
                  PKG + ["registry", "add",
                         ROOT / f"examples/packages/{pkg_name}",
                         "--registry", hreg, "--key", hkey])
        timed("registry verify (hmac)",
              PKG + ["registry", "verify", "--registry", hreg,
                     "--key", hkey])

        # Synthetic backtracking: 24 packages, each highest version
        # demands core ^2 while the root pins core ^1, so every
        # package must downgrade. Unit-level (no subprocess).
        sys.path.insert(0, str(ROOT / "tools"))
        import nod3pkg  # noqa: E402
        pool_dir = base / "pool"
        pool_dir.mkdir()

        def make(name, version, deps):
            src = pool_dir / f"{name}-{version}"
            src.mkdir()
            (src / "nod3-package.json").write_text(json.dumps({
                "name": name, "version": version, "entry": "main.n3",
                "dependencies": deps, "files": ["main.n3"]}))
            (src / "main.n3").write_text(
                "fn f() -> int { return 0; }\n")
            return nod3pkg.Package(src)

        pool = [make("bt-core", "1.0.0", {}),
                make("bt-core", "2.0.0", {})]
        root_deps = {"bt-core": "^1.0.0"}
        for i in range(24):
            pool.append(make(f"bt-p{i}", "1.2.0",
                             {"bt-core": "^2.0.0"}))
            pool.append(make(f"bt-p{i}", "1.1.0",
                             {"bt-core": "^1.0.0"}))
            root_deps[f"bt-p{i}"] = "^1.0.0"
        start = time.perf_counter()
        chosen = nod3pkg.resolve([], root_deps, pool)
        elapsed = time.perf_counter() - start
        assert all(chosen[f"bt-p{i}"].version == "1.1.0"
                   for i in range(24))
        rows.append(("resolve backtracking 24 pkgs (unit)",
                     elapsed, "all downgraded to 1.1.0"))

    width = max(len(name) for name, _, _ in rows)
    print(f"{'step':<{width}}  seconds")
    for name, elapsed, note in rows:
        print(f"{name:<{width}}  {elapsed:7.3f}  {note[:60]}")
    print(json.dumps({"bench": "sistema_pkg",
                      "seconds": {n: round(e, 3)
                                  for n, e, _ in rows}}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
