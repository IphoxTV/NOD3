#!/usr/bin/env python3
"""SUPERARE blocco 3: ecosystem end-to-end, measured + hostile cases.

One session, offline: schema/intent -> generated package (module +
mini-spec + tests, compiler-verified) -> signed registry (hash
graph) -> install into a consumer project -> consumer imports
pkg: and runs. Then hostile mutations, each must be refused:
tampered installed module (compiler), tampered module + re-hashed
manifest (lockfile anchor), tampered registry index, tampered
registry archive, wrong key, generated package whose tests fail.

    python bench/superare/ecosystem_bench.py
"""
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PKG = [sys.executable, str(ROOT / "tools" / "nod3pkg.py")]
NOD3 = [sys.executable, str(ROOT / "tools" / "nod3.py")]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
checks = []


def run(cmd, expect=0):
    proc = subprocess.run(cmd, capture_output=True, text=True,
                          env=ENV, timeout=180)
    if expect is not None and proc.returncode != expect:
        raise AssertionError(
            f"{cmd} -> {proc.returncode} (want {expect})\n"
            f"{proc.stdout}{proc.stderr}")
    return proc


def check(name, cond, detail=""):
    checks.append((name, bool(cond)))
    print(f"{'PASS' if cond else 'FAIL'} {name} {detail}")
    if not cond:
        raise AssertionError(name)


BASE_SCHEMA = {
    "name": "temp-units", "version": "1.0.0",
    "intent": "convert temperatures between Celsius and Fahrenheit",
    "functions": [
        {"name": "c_to_f", "params": [["c", "num"]], "returns": "num",
         "expr": "c * 9 / 5 + 32", "doc": "Celsius to Fahrenheit"},
        {"name": "f_to_c", "params": [["f", "num"]], "returns": "num",
         "expr": "(f - 32) * 5 / 9", "doc": "Fahrenheit to Celsius"},
    ],
    "tests": [{"call": "c_to_f(100)", "expect": 212},
              {"call": "c_to_f(0)", "expect": 32},
              {"call": "f_to_c(212)", "expect": 100}],
}
DEP_SCHEMA = {
    "name": "temp-label", "version": "0.2.0",
    "intent": "human label for a Celsius temperature, via temp-units",
    "dependencies": {"temp-units": "^1.0.0"},
    "functions": [
        {"name": "label_c", "params": [["c", "num"]], "returns": "str",
         "body": "if (c >= 30) { return \"hot \" + str(c_to_f(c)); }\n"
                 "return \"mild \" + str(c_to_f(c));",
         "doc": "hot/mild plus Fahrenheit"},
    ],
    "tests": [{"call": "label_c(100)", "expect": "hot 212"},
              {"call": "label_c(0)", "expect": "mild 32"}],
}


def main():
    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = Path(tmp_name)
        registry, key = tmp / "registry", tmp / "registry.key"
        consumer = tmp / "consumer"
        consumer.mkdir()
        commands = 0
        start = time.perf_counter()
        run(PKG + ["registry-keygen", "--key", str(key)]); commands += 1
        schema_bytes = 0
        for schema in (BASE_SCHEMA, DEP_SCHEMA):
            schema_path = tmp / f"{schema['name']}.schema.json"
            schema_path.write_text(json.dumps(schema, indent=1))
            schema_bytes += schema_path.stat().st_size
            extra = (["--project", str(consumer)]
                     if schema is DEP_SCHEMA else [])
            proc = run(PKG + ["gen", str(schema_path),
                              "--out", str(tmp / schema["name"]),
                              "--registry", str(registry),
                              "--key", str(key)] + extra)
            commands += 1
            print(proc.stdout.strip())
        (consumer / "main.n3").write_text(
            'import "pkg:temp-label";\n'
            "fn main() -> int { print(label_c(100)); return 0; }\n")
        proc = run(NOD3 + ["run", str(consumer / "main.n3")])
        commands += 1
        elapsed = time.perf_counter() - start
        spec_bytes = sum((tmp / n / "SPEC.md").stat().st_size
                         for n in ("temp-units", "temp-label"))
        check("consumer runs generated package",
              "hot 212" in proc.stdout, proc.stdout.strip())
        lock = json.loads((consumer / "nod3.lock.json").read_text())
        check("lockfile pins graph hashes",
              all(len(v.get("graph_hash", "")) == 64
                  for v in lock["packages"].values()),
              str(sorted(lock["packages"])))
        run(PKG + ["registry-verify", "--registry", str(registry),
                   "--key", str(key)])
        print(f"end-to-end: {elapsed:.2f}s, {commands} commands, "
              f"schema {schema_bytes} B (~{schema_bytes // 4} tok est), "
              f"mini-specs {spec_bytes} B total, 2 packages "
              f"(1 with dependency), consumer included")

        installed = (consumer / ".nod3/packages/temp-label/main.n3")
        original = installed.read_bytes()
        # Hostile 1: tamper installed module -> compiler refuses.
        installed.write_bytes(original + b"// tampered\n")
        proc = run(NOD3 + ["check", str(consumer / "main.n3")],
                   expect=None)
        check("hostile: tampered module refused at compile time",
              proc.returncode != 0 and "hash mismatch" in
              proc.stdout + proc.stderr)
        # Hostile 2: tamper + re-hash the manifest -> lockfile anchor.
        manifest_path = installed.parent / "nod3-package.json"
        manifest = json.loads(manifest_path.read_text())
        manifest["files"]["main.n3"] = hashlib.sha256(
            installed.read_bytes()).hexdigest()
        manifest_path.write_text(json.dumps(manifest, indent=2))
        proc = run(NOD3 + ["check", str(consumer / "main.n3")],
                   expect=None)
        check("hostile: re-hashed manifest still refused (lockfile)",
              proc.returncode != 0 and "hash mismatch" in
              proc.stdout + proc.stderr)
        installed.write_bytes(original)
        manifest["files"]["main.n3"] = hashlib.sha256(
            original).hexdigest()
        manifest_path.write_text(json.dumps(manifest, indent=2))
        run(NOD3 + ["check", str(consumer / "main.n3")])

        # Hostile 3/4/5: registry index, archive, wrong key.
        index_path = registry / "index.json"
        index_bytes = index_path.read_bytes()
        index = json.loads(index_bytes)
        index["packages"]["temp-units"]["1.0.0"]["files"]["main.n3"] = \
            "0" * 64
        index_path.write_text(json.dumps(index, indent=2))
        proc = run(PKG + ["install", "--registry", str(registry),
                          "--key", str(key), "--project",
                          str(tmp / "victim")], expect=None)
        check("hostile: tampered registry index refused",
              proc.returncode != 0 and "signature" in
              proc.stdout + proc.stderr)
        index_path.write_bytes(index_bytes)
        archive = registry / "temp-units-1.0.0.nod3pkg"
        archive_bytes = archive.read_bytes()
        archive.write_bytes(archive_bytes[:-8] + b"tampered")
        proc = run(PKG + ["registry-verify", "--registry",
                          str(registry), "--key", str(key)],
                   expect=None)
        check("hostile: tampered registry archive refused",
              proc.returncode != 0)
        archive.write_bytes(archive_bytes)
        wrong = tmp / "wrong.key"
        run(PKG + ["registry-keygen", "--key", str(wrong)])
        proc = run(PKG + ["registry-verify", "--registry",
                          str(registry), "--key", str(wrong)],
                   expect=None)
        check("hostile: wrong key refused", proc.returncode != 0)

        # Hostile 6: generated package whose tests fail never publishes.
        bad = dict(BASE_SCHEMA, name="bad-pkg", version="9.9.9",
                   tests=[{"call": "c_to_f(100)", "expect": 999}])
        bad_path = tmp / "bad.schema.json"
        bad_path.write_text(json.dumps(bad))
        proc = run(PKG + ["gen", str(bad_path), "--out",
                          str(tmp / "bad-pkg"), "--registry",
                          str(registry), "--key", str(key)],
                   expect=None)
        check("hostile: failing generated tests refused, not published",
              proc.returncode != 0 and
              not (registry / "bad-pkg-9.9.9.nod3pkg").exists())
    passed = sum(1 for _, ok in checks if ok)
    print(f"ecosystem: {passed}/{len(checks)} PASS")
    return 0 if passed == len(checks) else 1


if __name__ == "__main__":
    raise SystemExit(main())
