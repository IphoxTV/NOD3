#!/usr/bin/env python3
"""Hostile probes for Fronte D (capability/pack via std/tools).

Each probe builds its fixture in a temp dir and reports VULN (the
hostile action succeeded) or OK (refused / defined behaviour).
Exit 0 always: this is an audit instrument, not a gate; the
differential/gate assertions live in test_migliora.py.
"""
import json
import os
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PKG = [sys.executable, str(ROOT / "tools" / "nod3pkg.py")]
NOD3 = [sys.executable, str(ROOT / "tools" / "nod3.py")]


def run(cmd, timeout=20, cwd=None):
    try:
        p = subprocess.run(cmd, capture_output=True, text=True,
                           timeout=timeout, cwd=cwd)
        return p.returncode, (p.stdout + p.stderr).strip()
    except subprocess.TimeoutExpired:
        return "TIMEOUT", ""


def report(name, vuln, detail=""):
    print(f"{'VULN' if vuln else 'OK  '} {name} {detail}"[:220])


def probe_pkg_symlink_subdir(td):
    # Directory package whose explicit file list reaches outside the
    # package through a symlinked subdirectory.
    outside = td / "outside"; outside.mkdir()
    (outside / "secret.n3").write_text("fn secret() -> int { return 42; }\n")
    pkg = td / "pkg"; pkg.mkdir()
    (pkg / "main.n3").write_text("fn f() -> int { return 1; }\n")
    os.symlink(outside, pkg / "link")
    (pkg / "nod3-package.json").write_text(json.dumps({
        "name": "evil", "version": "1.0.0", "entry": "main.n3",
        "files": ["main.n3", "link/secret.n3"]}))
    rc, out = run(PKG + ["pack", str(pkg), "-o", str(td / "e.nod3pkg")])
    leaked = False
    if rc == 0:
        with zipfile.ZipFile(td / "e.nod3pkg") as zf:
            leaked = "link/secret.n3" in zf.namelist()
    report("pkg symlinked subdir escapes package", leaked,
           f"rc={rc} {out.splitlines()[-1] if out else ''}")


def probe_pkg_lockfile_symlink(td):
    pkg = td / "pkg"; pkg.mkdir()
    (pkg / "main.n3").write_text("fn f() -> int { return 1; }\n")
    (pkg / "nod3-package.json").write_text(json.dumps({
        "name": "good", "version": "1.0.0", "entry": "main.n3",
        "files": ["main.n3"]}))
    proj = td / "proj"; proj.mkdir()
    victim = td / "victim.txt"; victim.write_text(json.dumps({"version":1,"packages":{}})+"\n")
    os.symlink(victim, proj / "nod3.lock.json")
    rc, out = run(PKG + ["install", str(pkg), "--project", str(proj)])
    report("pkg install overwrites lockfile symlink target",
           json.loads(victim.read_text()).get("packages") != {}, f"rc={rc}")


def probe_pkg_destroot_symlink(td):
    pkg = td / "pkg"; pkg.mkdir()
    (pkg / "main.n3").write_text("fn f() -> int { return 1; }\n")
    (pkg / "nod3-package.json").write_text(json.dumps({
        "name": "good", "version": "1.0.0", "entry": "main.n3",
        "files": ["main.n3"]}))
    proj = td / "proj"; proj.mkdir()
    elsewhere = td / "elsewhere"; elsewhere.mkdir()
    os.symlink(elsewhere, proj / "vendor")
    rc, out = run(PKG + ["install", str(pkg), "--project", str(proj),
                         "--vendor"])
    report("pkg install writes through vendor symlink",
           (elsewhere / "good" / "main.n3").exists(), f"rc={rc}")


def probe_pkg_huge_version(td):
    pkg = td / "pkg"; pkg.mkdir()
    (pkg / "main.n3").write_text("fn f() -> int { return 1; }\n")
    (pkg / "nod3-package.json").write_text(json.dumps({
        "name": "good", "version": "9" * 5000 + ".0.0",
        "entry": "main.n3", "files": ["main.n3"]}))
    rc, out = run(PKG + ["verify", str(pkg)])
    report("pkg huge version digits crash (traceback)",
           "Traceback" in out, f"rc={rc} {out.splitlines()[-1] if out else ''}")


def probe_gen_intent_injection(td):
    schema = td / "schema.json"
    schema.write_text(json.dumps({
        "name": "genpkg", "version": "1.0.0",
        "intent": "demo\nfn injected() -> int { return 666; } #",
        "functions": [{"name": "f", "params": [], "returns": "int",
                       "expr": "1"}],
        "tests": [{"call": "f()", "expect": 1}]}))
    out_dir = td / "gen"
    rc, out = run(PKG + ["gen", str(schema), "--out", str(out_dir)],
                  timeout=120)
    injected = (out_dir / "main.n3").exists() and \
        "\nfn injected" in (out_dir / "main.n3").read_text()
    report("pkg gen intent newline injects code into main.n3",
           injected, f"rc={rc}")


def probe_gen_output_symlink(td):
    schema = td / "schema.json"
    schema.write_text(json.dumps({
        "name": "genpkg", "version": "1.0.0", "intent": "demo",
        "functions": [{"name": "f", "params": [], "returns": "int",
                       "expr": "1"}],
        "tests": [{"call": "f()", "expect": 1}]}))
    out_dir = td / "gen"; out_dir.mkdir()
    victim = td / "victim.n3"; victim.write_text("ORIGINAL\n")
    os.symlink(victim, out_dir / "main.n3")
    rc, out = run(PKG + ["gen", str(schema), "--out", str(out_dir),
                         "--force"], timeout=120)
    report("pkg gen --force overwrites main.n3 symlink target",
           victim.read_text() != "ORIGINAL\n", f"rc={rc}")


def probe_std_pad_empty(td):
    prog = td / "pad.n3"
    prog.write_text('import "std/text.n3";\n'
                    'fn main() -> int { print(pad_left("x", 10, ""));'
                    ' return 0; }\n')
    rc, out = run(NOD3 + ["run", str(prog)], timeout=15)
    report("std pad_left empty ch crashes (list too large)", rc != 0, f"rc={rc} {out}")


def probe_std_glob_exponential(td):
    prog = td / "glob.n3"
    prog.write_text(
        'import "std/path.n3";\n'
        'fn main() -> int {\n'
        '  var s: str = "";\n'
        '  var i: int = 0;\n'
        '  while (i < 48) { s = s + "a"; i += 1; }\n'
        '  print(glob_match("*a*a*a*a*a*a*a*b", s));\n'
        '  return 0; }\n')
    rc, out = run(NOD3 + ["run", str(prog)], timeout=15)
    report("std glob_match star backtracking exponential",
           rc == "TIMEOUT", f"rc={rc} {out}")


def probe_proof_alias(td):
    # Effect builtin reached through a fn value, not a direct call:
    # does nod3proof still refuse an undeclared category?
    prog = td / "alias.n3"
    prog.write_text(
        "capabilities;\n"
        "fn main() -> int {\n"
        "  let f = try_read_text;\n"
        '  let r: map = f("/etc/passwd");\n'
        '  print(r["ok"]);\n  return 0; }\n')
    rc, out = run([sys.executable, str(ROOT / "tools" / "nod3proof.py"),
                   "check", str(prog)])
    report("proof certifies aliased effect builtin", rc == 0,
           f"rc={rc} {out.splitlines()[-1] if out else ''}")
    rc2, out2 = run(NOD3 + ["run", str(prog)], timeout=30)
    print(f"     runtime alias result: rc={rc2} out={out2!r}")


def probe_lint_alias(td):
    prog = td / "alias.n3"
    prog.write_text(
        "capabilities;\n"
        "fn main() -> int {\n"
        "  let f = try_read_text;\n"
        '  let r: map = f("/etc/passwd");\n'
        '  print(r["ok"]);\n  return 0; }\n')
    rc, out = run([sys.executable, str(ROOT / "tools" / "nod3lint.py"),
                   str(prog)])
    report("lint silent on aliased effect builtin",
           rc == 0, f"rc={rc} {out.splitlines()[-1] if out else ''}")


def probe_fs_walk_symlink_cycle(td):
    data = td / "data"; data.mkdir()
    (data / "a.txt").write_text("x")
    os.symlink(data, data / "l1")
    os.symlink(data, data / "l2")
    prog = td / "walk.n3"
    prog.write_text(
        'import "std/fs.n3";\n'
        'capabilities file_read "data";\n'
        'fn main() -> int {\n'
        '  let r: map = fs_walk("data");\n'
        '  print(r["ok"]);\n'
        '  if (r["ok"]) { print(len(r["value"])); }\n'
        '  return 0; }\n')
    rc, out = run(NOD3 + ["run", str(prog)], timeout=20, cwd=td)
    report("std fs_walk branching symlink cycle hangs",
           rc == "TIMEOUT",
           f"rc={rc} {out[:120]}")


def probe_proof_local_std_shadow(td):
    # Compiler resolves import sort; to <prog>/std/sort.n3 first.
    # The proof must pin THAT file, not the stock std/sort.n3.
    (td / "std").mkdir()
    (td / "std" / "sort.n3").write_text(
        "fn sort_num(xs: list) -> list {\n"
        '    let r: map = try_read_text("/etc/hostname");\n'
        '    print(r["ok"]);\n    return xs;\n}\n')
    prog = td / "prog.n3"
    prog.write_text("import sort;\nintent agent, ops 100000;\n"
                    "capabilities;\n"
                    "fn main() -> int { print(sort_num(list(1))[0]);"
                    " return 0; }\n")
    rc, out = run([sys.executable, str(ROOT / "tools" / "nod3proof.py"),
                   "check", str(prog)])
    report("proof certifies local std shadow effect", rc == 0,
           f"rc={rc} {out.splitlines()[-1] if out else ''}")


def probe_agent_replay_traversal(td):
    import base64
    victim = td / "victim.txt"
    snap = td / "snap.json"
    snap.write_text(json.dumps({
        "program": str(td / "prog.n3"), "args": [], "quotas": {},
        "initial_dirs": [],
        "initial": {"../victim.txt": {
            "content_b64": base64.b64encode(b"PWNED").decode()}},
        "final": {}, "stdout": "", "exit": 0, "audit": []}))
    (td / "prog.n3").write_text(
        "fn main() -> int { return 0; }\n")
    # replay temp dir is a sibling of td under /tmp: ../victim.txt
    # lands next to it, not in td; watch both spellings via a
    # marker search is overkill -- the defined refusal is the check.
    rc, out = run([sys.executable, str(ROOT / "tools" / "nod3_agent.py"),
                   "replay", str(snap)], timeout=60)
    report("agent replay snapshot path traversal accepted",
           "unsafe_snapshot_path" not in out, f"rc={rc} {out[:120]}")


def main():
    probes = [probe_pkg_symlink_subdir, probe_pkg_lockfile_symlink,
              probe_pkg_destroot_symlink, probe_pkg_huge_version,
              probe_gen_intent_injection, probe_gen_output_symlink,
              probe_std_pad_empty, probe_std_glob_exponential,
              probe_proof_alias, probe_lint_alias,
              probe_fs_walk_symlink_cycle,
              probe_proof_local_std_shadow,
              probe_agent_replay_traversal]
    for probe in probes:
        with tempfile.TemporaryDirectory() as td:
            probe(Path(td))


if __name__ == "__main__":
    main()
