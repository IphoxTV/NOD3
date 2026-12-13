#!/usr/bin/env python3
"""Measure the install/prebuilt machinery (fronte E) on this machine.

    python3 bench/sistema_install/measure.py [--json]

Runs, in unique temp dirs: cmake configure/build/install into a
spaced prefix, make install into a spaced prefix, CPack ZIP/TGZ/
TXZ, and tools/nod3_release.py build (twice, for determinism) +
verify. Prints sizes/times; writes nothing into the repo.
Windows build.bat is not measurable here (no MSVC): CI runs
tests/install_layout.py, which exercises it there.
"""
from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def timed(cmd: list[str], cwd: Path) -> tuple[float, subprocess.CompletedProcess]:
    t0 = time.monotonic()
    proc = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    return round(time.monotonic() - t0, 2), proc


def tree_stats(prefix: Path) -> dict:
    files = [p for p in prefix.rglob("*") if p.is_file()]
    return {"files": len(files),
            "bytes": sum(p.stat().st_size for p in files)}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    out: dict = {}
    with tempfile.TemporaryDirectory(prefix="nod3-sistema-install-") as tmp:
        tmp_path = Path(tmp)
        build = tmp_path / "build"
        prefix = tmp_path / "cmake prefix (spazi)"
        secs, proc = timed(["cmake", "-S", str(ROOT), "-B", str(build),
                            "-DCMAKE_BUILD_TYPE=Release"], tmp_path)
        out["cmake_configure_s"] = secs
        assert proc.returncode == 0, proc.stderr[-500:]
        secs, proc = timed(["cmake", "--build", str(build)], tmp_path)
        out["cmake_build_s"] = secs
        assert proc.returncode == 0, proc.stderr[-500:]
        secs, proc = timed(["cmake", "--install", str(build),
                            "--prefix", str(prefix)], tmp_path)
        out["cmake_install_s"] = secs
        assert proc.returncode == 0, proc.stderr[-500:]
        out["prefix"] = tree_stats(prefix)
        out["nod3c_bytes"] = (prefix / "lib/nod3/bin/nod3c").stat().st_size
        for gen in ("ZIP", "TGZ", "TXZ"):
            secs, proc = timed(
                ["cpack", "--config", str(build / "CPackConfig.cmake"),
                 "-G", gen, "-B", str(tmp_path / f"cpack-{gen}")], tmp_path)
            archives = list((tmp_path / f"cpack-{gen}").glob("nod3-*"))
            out[f"cpack_{gen.lower()}"] = {
                "seconds": secs, "ok": proc.returncode == 0,
                "bytes": archives[0].stat().st_size if archives else None,
                "name": archives[0].name if archives else None}
        make_prefix = tmp_path / "make prefix (spazi)"
        secs, proc = timed(["make", "install", f"PREFIX={make_prefix}"], ROOT)
        out["make_install_s"] = secs
        out["make_ok"] = proc.returncode == 0
        bundles = []
        for i in (1, 2):
            secs, proc = timed(
                [sys.executable, str(ROOT / "tools/nod3_release.py"),
                 "build", "--out", str(tmp_path / f"dist{i}"), "--json"],
                tmp_path)
            info = json.loads(proc.stdout)
            bundles.append(info)
            out[f"bundle_build{i}"] = {"seconds": secs,
                                       "bytes": info["size_bytes"],
                                       "files": info["files"],
                                       "sha256": info["sha256"]}
        out["bundle_deterministic"] = bundles[0]["sha256"] == bundles[1]["sha256"]
        secs, proc = timed(
            [sys.executable, str(ROOT / "tools/nod3_release.py"),
             "verify", bundles[0]["bundle"], "--json"], tmp_path)
        info = json.loads(proc.stdout)
        out["bundle_verify"] = {"seconds": secs, "ok": info["ok"],
                                "logvault_seconds":
                                    info.get("logvault_seconds")}
    if args.json:
        print(json.dumps(out, indent=2, sort_keys=True))
    else:
        for key, value in out.items():
            print(f"{key}: {value}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
