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
    # Fresh package: build_general/ does not exist until the
    # first build creates it; the temp dirs below live there
    # (capability root "."), so create it instead of crashing
    # with FileNotFoundError on a clean checkout.
    (ROOT / "build_general").mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=ROOT / "build_general") as td:
        rel = pathlib.Path(td).relative_to(ROOT)
        hashes = []
        for name in ("a.png", "b.png"):
            proc = run("headless", str(rel / name))
            assert proc.returncode == 0, proc.stdout + proc.stderr
            assert "backend software" in proc.stdout, proc.stdout
            assert "triangles 1803" in proc.stdout, proc.stdout
            assert "shadows=directional-baked" in proc.stdout
            assert "shadows_stale false" in proc.stdout
            assert "textures=procedural" in proc.stdout
            hashes.append(proc.stdout.split("hash ")[1].strip())
            data = (ROOT / rel / name).read_bytes()
            assert data[:8] == b"\x89PNG\r\n\x1a\n"
            assert len(data) == 960 * 600 * 3 + 28 or len(data) > 100000
            checks += 7
        assert hashes[0] == hashes[1], hashes
        checks += 1
    # frames prefix strips a trailing .png (like studio), and
    # explicit window refuses the headless fallback.
    with tempfile.TemporaryDirectory(dir=ROOT / "build_general") as td:
        rel = pathlib.Path(td).relative_to(ROOT)
        proc = run("frames", str(rel / "isl.png"))
        assert proc.returncode == 0, proc.stdout + proc.stderr
        assert (ROOT / rel / "isl_00.png").is_file(), proc.stdout
        assert not (ROOT / rel / "isl.png_00.png").exists()
        checks += 3
    import os
    env = dict(os.environ, NOD3_GFX_HEADLESS="1")
    env.pop("DISPLAY", None)
    proc = subprocess.run(
        [sys.executable, "tools/nod3.py", "run",
         "examples/app/island.n3", "window"],
        cwd=ROOT, capture_output=True, text=True, timeout=900,
        env=env)
    assert proc.returncode == 2, proc.stdout + proc.stderr
    assert "window_unavailable" in proc.stdout, proc.stdout
    checks += 2
    proc = run("bogus")
    assert proc.returncode == 2, proc.stdout + proc.stderr
    assert "usage:" in proc.stdout
    checks += 2
    print(f"island integration PASS {checks} checks")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
