#!/usr/bin/env python3
"""Token-freddo gate for LLM_SPEC_CORE.md.

1. Every std name listed in the CORE idiom/sort/text/list/math/json/csv/
   hash lines must exist as `fn <name>` in the corresponding std file
   (idiom also merges text+list+sort, so its line may name those too).
2. Every builtin named in the Builtins/try_* lines must appear in the
   frontend or general runtime sources.
3. spec_programs/*.n3 (written from the CORE text alone) must run and
   print the expected stdout recorded here.

Run: python3 bench/perf-residui/check_spec.py
"""
from __future__ import annotations
import re, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CORE = (ROOT / "LLM_SPEC_CORE.md").read_text()

EXPECTED = {
    "p_core.n3": "100 6\n",
    "p_traps.n3": "nil false 3.5 1 num\n1 99\n1 2 3 n=3 {ok}\ntrue 42\n8\ntrue x-y he\n0 10\n1 20\na 1\ntrue false true true -2\n",
    "p_idiom.n3": "5 1 a,b\n6 2 b\nb y a z\n3 2\n",
}


def std_fns(*files):
    names = set()
    for f in files:
        names |= set(re.findall(r"^fn (\w+)", (ROOT / "std" / f).read_text(), re.M))
    return names


def expand(text):
    """Expand brace groups: try_{a,b} / {sum,min}_num / parse_{int,num}_or,
    and slash pairs map_list/filter_list. Returns name list."""
    names = []
    for tok in re.split(r"[\s;]+", text):
        tok = tok.strip(".,()")
        if not tok:
            continue
        m = re.match(r"^([a-z0-9_]*)\{([^}]*)\}([a-z0-9_]*)$", tok)
        if m:
            names += [m.group(1) + x + m.group(3)
                      for x in m.group(2).split(",")]
        elif "/" in tok and all(re.fullmatch(r"[a-z_][a-z0-9_]*", x)
                                 for x in tok.split("/")):
            names += tok.split("/")
        elif re.fullmatch(r"[a-z_][a-z0-9_]*", tok):
            names.append(tok)
    return names


def segment(prefix):
    m = re.search(r"(?<![<\w])" + re.escape(prefix), CORE)
    if not m:
        raise SystemExit(f"CORE segment missing: {prefix}")
    rest = CORE[m.end():]
    end = re.search(r"[;\s][a-z]+:| L1:", rest)
    text = rest[:end.start()] if end else rest
    return expand(text.split("(result")[0])


def main():
    fails = []
    # idiom block: names between 'idiom:' and the '(=' note, spanning lines
    m = re.search(r"idiom:(.*?)\n\(fn:", CORE, re.S)
    idiom_names = expand(m.group(1))
    known = std_fns("idiom.n3", "text.n3", "list.n3", "sort.n3")
    for n in idiom_names:
        if n not in known:
            fails.append(f"idiom name not in std: {n}")
    for prefix, files in [("sort:", ["sort.n3"]), ("text:", ["text.n3"]),
                          ("list:", ["list.n3"]), ("math:", ["math.n3"])]:
        known = std_fns(*files)
        for n in segment(prefix):
            if n not in known:
                fails.append(f"{prefix} name not in std: {n}")
    # json/csv/hash line
    for prefix, files in [("json:", ["json.n3"]), ("csv:", ["csv.n3"]),
                          ("hash:", ["hash.n3"])]:
        known = std_fns(*files)
        for n in segment(prefix):
            if n not in known:
                fails.append(f"std name not found: {n} ({files})")
    # builtins + try_*: must appear in frontend/runtime sources
    src = ""
    for f in ["src/nod3_general_frontend.h", "src/nod3_closure_desugar.h",
              "include/nod3_general_runtime.h"]:
        src += (ROOT / f).read_text(errors="ignore")
    m = re.search(r"Builtins\(arity\s+checked\):(.*?)\. args\(\)", CORE, re.S)
    for n in expand(m.group(1)):
        if n not in src:
            fails.append(f"builtin not in sources: {n}")
    m = re.search(r"no throw:(.*?)\. `let x=e\?;`", CORE, re.S)
    for n in expand(m.group(1)):
        if n not in src:
            fails.append(f"try_* not in sources: {n}")
    # spec programs run with expected stdout
    for name, expected in EXPECTED.items():
        p = subprocess.run([sys.executable, "tools/nod3.py", "run",
                            f"bench/perf-residui/spec_programs/{name}"],
                           capture_output=True, text=True, cwd=ROOT, timeout=300)
        if p.returncode != 0 or p.stdout != expected:
            fails.append(f"{name}: rc={p.returncode} stdout={p.stdout!r} "
                         f"expected={expected!r} stderr={p.stderr[:300]}")
        else:
            print(f"ok {name}")
    print(f"CORE chars={len(CORE)} words={len(CORE.split())} "
          f"tok~chars/4={round(len(CORE)/4)}")
    if fails:
        print("FAIL"); [print(" -", f) for f in fails]; return 1
    print("check_spec: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
