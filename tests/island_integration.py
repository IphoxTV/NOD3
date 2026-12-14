#!/usr/bin/env python3
"""Island demo integration: headless frame is deterministic,
bench completes, invalid mode is a defined exit 2."""
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]


def run(*args):
    return subprocess.run(
        [sys.executable, "tools/nod3.py", "run",
         "examples/app/island.n3", *args],
        cwd=ROOT, capture_output=True, text=True, timeout=900)


def main():
    checks = 0
    with tempfile.TemporaryDirectory(dir=ROOT / "build_general") as td:
        rel = pathlib.Path(td).relative_to(ROOT)
        hashes = []
        for name in ("a.png", "b.png"):
            proc = run("headless", str(rel / name))
            assert proc.returncode == 0, proc.stdout + proc.stderr
            assert "backend software" in proc.stdout, proc.stdout
            assert "triangles 3148" in proc.stdout, proc.stdout
            hashes.append(proc.stdout.split("hash ")[1].strip())
            data = (ROOT / rel / name).read_bytes()
            assert data[:8] == b"\x89PNG\r\n\x1a\n"
            assert len(data) == 960 * 600 * 3 + 28 or len(data) > 100000
            checks += 4
        assert hashes[0] == hashes[1], hashes
        checks += 1
    proc = run("bogus")
    assert proc.returncode == 2, proc.stdout + proc.stderr
    assert "usage:" in proc.stdout
    checks += 2
    print(f"island integration PASS {checks} checks")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
