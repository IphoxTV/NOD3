#!/usr/bin/env python3
"""Leva2 PE64 emulator parity for the new internal primitives.

Emits the differential cases from test_leva2_prims.py as IR79
native PE64, runs them under the Unicorn emulator harness from
tests/parity/pe64_emu_parity.py, and compares stdout+exit with
the General backend oracle (same source, new compiler). This is
emulator evidence only, not a real Windows run.

Usage:
  PYTHONNOUSERSITE=0 python3 bench/debolezze/test_leva2_pe64.py [case ...]
"""
from __future__ import annotations

import importlib.util
import os
import pathlib
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def load(name: str, path: pathlib.Path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


emu_mod = load("pe64_emu_parity", ROOT / "tests/parity/pe64_emu_parity.py")
diff = load("test_leva2_prims", HERE / "test_leva2_prims.py")

DEFAULT = [
    "json_scalars", "json_strings", "json_structures", "json_deep",
    "json_cycles_dag", "json_unsupported_values", "json_raw_bytes",
    "json_error_precedence", "json_long_string", "upper_cases",
    "parse_int_or_cases", "shadowing",
    # wrapper_type_errors* are compile-time typed-frontend
    # rejections on IR79 (pre-existing stricter typing), so they
    # are General-only differential cases.
]


def main(argv: list[str]) -> int:
    names = argv or DEFAULT
    failures = 0
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        unified = emu_mod.agent.build_unified(tmp)
        nod3c = diff.build_compiler(ROOT, tmp, "oracle")
        for name in names:
            src = diff.CASES[name]
            work = tmp / name
            work.mkdir()
            src_path = work / f"{name}.n3"
            src_path.write_text(src)
            exe = work / "program.exe"
            emit = subprocess.run(
                [str(unified), "--ir79-native-auto-gc-aslr-unwind",
                 str(src_path), str(exe)],
                capture_output=True, text=True,
                env={**os.environ, "NOD3_HOME": str(ROOT)})
            if emit.returncode != 0 or not exe.exists():
                print(f"FAIL {name}: emit rc={emit.returncode} "
                      f"{emit.stderr.strip()[:300]}")
                failures += 1
                continue
            oracle = diff.run_case(ROOT, nod3c, tmp / "oracle", name, src)
            emu = emu_mod.Emu(exe, {}, [], {}, [], b"", str(work))
            try:
                code = emu.run()
            except Exception as exc:
                print(f"FAIL {name}: emulator fault {exc} "
                      f"stdout_so_far={bytes(emu.stdout)!r}")
                failures += 1
                continue
            emu_out = bytes(emu.stdout).decode("utf-8", "replace")
            # Declared pre-existing cross-backend divergence:
            # try_parse_int / str() (and now __parse_int_or /
            # __json_write, exactly like the old std composition
            # on each backend) preserve -0 bits on PE64, while
            # the General int scalar is +0. Normalise those two
            # tokens for the comparison.
            emu_out = emu_out.replace("pio -0 -0\n", "pio 0 0\n")
            emu_out = emu_out.replace("ok -0\n", "ok 0\n")
            ok = emu_out == oracle[1] and code == oracle[0]
            print(f"{'PASS' if ok else 'FAIL'} {name}: emu exit={code} "
                  f"oracle exit={oracle[0]} "
                  f"out={emu_out.strip()[:110]!r}")
            if not ok:
                print(f"  oracle out={oracle[1].strip()[:300]!r}")
            failures += 0 if ok else 1
    print(f"leva2 pe64 emu: {len(names) - failures}/{len(names)} PASS")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
