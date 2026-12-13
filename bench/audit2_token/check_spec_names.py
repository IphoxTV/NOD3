#!/usr/bin/env python3
"""Gate: every snake_case name in L0/L1 specs must be a real builtin
(src gp_builtins) or a real std fn definition; core std-module lines
must list only names reachable through that import (transitive).
Read-only. Exit 1 on drift. Run from anywhere:
  python3 bench/audit2_token/check_spec_names.py"""
import re, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]

fe = (ROOT / "src/nod3_general_frontend.h").read_text()
m = re.search(r"gp_builtins\[\]=\{(.*?)\};", fe, re.S)
builtins = set(re.findall(r'"([a-z][a-z0-9_]*)"', m.group(1)))

mods = {}
for p in sorted((ROOT / "std").glob("*.n3")):
    t = p.read_text(errors="replace")
    mods[p.stem] = {
        "fns": re.findall(r"^fn ([a-z][a-z0-9_]*)\(", t, re.M),
        "imports": [Path(x).stem for x in
                    re.findall(r'^import "([^"]+)\.n3";', t, re.M)],
    }

def reachable(mod, seen=None):
    seen = seen or set()
    if mod in seen or mod not in mods:
        return set()
    seen.add(mod)
    out = set(mods[mod]["fns"])
    for i in mods[mod]["imports"]:
        out |= reachable(i, seen)
    return out

all_std = set()
for mod in mods:
    all_std |= set(mods[mod]["fns"])

# Tokens that are not API names: file names, error codes, keywords,
# capability categories, result keys, spec prose. Each must be
# justified; anything else unknown is drift.
NON_API = {
    "file_read", "file_write",          # capability categories
    "capability_denied", "invalid_path", "invalid_handle",
    "invalid_spec", "invalid_json", "invalid_csv", "invalid_value",
    "invalid_env", "invalid_argv", "missing_option", "unknown_option",
    "too_deep", "too_large", "unsupported_byte", "binary_unsupported",
    "regex_limit", "not_found", "sqlite_not_authorized",
    "network_unsupported", "process_unsupported", "lock_unsupported",
    "proofs_ok", "order_by", "group_by", "order_desc", "where_value",
    "is_dir", "output_bytes", "memory_kb", "time_ms", "file_exists",
    "t_ms", "timeout_ms", "delay_ms", "elapsed_ms", "interval_ms",
    "max_ms", "min_size",            # parameter names in signatures
    "llm_fresh", "test_spec_levels", "task_debug",  # paths/modules
    "load_extension",                # SQL keyword, denied by name
}

fail = []
specs = ["LLM_SPEC_CORE.md"] + [f"docs/spec/{p.name}" for p in
                                sorted((ROOT / "docs/spec").glob("*.md"))]
for rel in specs:
    names = set(re.findall(r"\b[a-z][a-z0-9]*_[a-z0-9_]+\b",
                           (ROOT / rel).read_text()))
    unknown = sorted(n for n in names
                     if n not in builtins and n not in all_std
                     and n not in NON_API)
    print(f"{'FAIL' if unknown else 'PASS'} {rel}: {len(names)} "
          f"snake names, unknown={unknown}")
    if unknown:
        fail.append(rel)

core = (ROOT / "LLM_SPEC_CORE.md").read_text()
for line in core.splitlines():
    mm = re.match(r"^(idiom|sort|text|list|math|json|csv|hash):(.*)$", line)
    if mm:
        mod, rest = mm.groups()
        listed = [x for x in re.findall(r"\b[a-z][a-z0-9_]*\b", rest)
                  if "_" in x]
        bad = [x for x in listed if x not in reachable(mod)]
        print(f"{'FAIL' if bad else 'PASS'} core {mod}: listed="
              f"{len(listed)} not-reachable={bad}")
        if bad:
            fail.append(f"core:{mod}")

block = core.split("idiom:", 1)[1].split("\nsort:", 1)[0]
listed = [x for x in re.findall(r"\b[a-z][a-z0-9_]*\b", block)
          if "_" in x and not x.endswith("_")]
bad = [x for x in listed if x not in reachable("idiom")]
print(f"{'FAIL' if bad else 'PASS'} core idiom block: listed="
      f"{len(listed)} not-reachable={bad}")
if bad:
    fail.append("core:idiom-block")

print(f"builtins={len(builtins)} std-fns={len(all_std)} "
      f"idiom-reachable={len(reachable('idiom'))}")
print("FAIL spec-names gate" if fail else "PASS spec-names gate")
raise SystemExit(1 if fail else 0)
