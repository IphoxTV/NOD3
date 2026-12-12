#!/usr/bin/env python3
"""Generate fresh-context prompts + seal manifest for llm_fresh.

One prompt file per task per language. The NOD3 prompt contains ONLY
the diet spec (LLM_SPEC_CORE.md, verbatim) plus the task statement;
the Python prompt contains the same statement and no spec (the model
is assumed to know Python 3 stdlib -- that asymmetry is the point of
the comparison and is declared in README.md). Fixtures and expected
outputs live only in tasks.json and never enter a prompt.

Also writes MANIFEST.sha256 sealing tasks.json, the spec, this
script's prompt template inputs and every generated prompt, so any
post-hoc edit to a task or prompt is detectable (score.py verifies).
Sealing proves 'unchanged since sealing', not 'never seen': keep
tasks.json away from the model under test.
"""
from __future__ import annotations

import hashlib
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
SPEC = ROOT / "LLM_SPEC_CORE.md"

NOD3_HEADER = """Write a complete NOD3 General program that solves the task below.
Reply with only the program source code, no explanation. The program
is checked with `nod3c --check`, compiled to C11 and run in a fresh
working directory; stdout and exit code must match the task exactly.
Everything you may use is in the language specification that follows;
do not invent builtins or library functions that are not listed there.

=== NOD3 SPECIFICATION (complete) ===
{spec}
=== TASK ===
{statement}
"""

PYTHON_HEADER = """Write a complete Python 3 program (standard library only) that
solves the task below. Reply with only the program source code, no
explanation. The program is run with python3 in a fresh working
directory; stdout and exit code must match the task exactly.

=== TASK ===
{statement}
"""


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def main() -> int:
    tasks = json.loads((HERE / "tasks.json").read_text())["tasks"]
    spec = SPEC.read_text()
    prompts = HERE / "prompts"
    prompts.mkdir(exist_ok=True)
    entries: list[tuple[str, bytes]] = [
        ("tasks.json", (HERE / "tasks.json").read_bytes()),
        ("../../LLM_SPEC_CORE.md", SPEC.read_bytes()),
    ]
    for task in tasks:
        for lang, template in (("nod3", NOD3_HEADER),
                               ("python", PYTHON_HEADER)):
            text = template.format(spec=spec,
                                   statement=task["statement"]) + "\n"
            name = f"{task['id']}.{lang}.txt"
            (prompts / name).write_text(text)
            entries.append((f"prompts/{name}", text.encode()))
    manifest = "".join(f"{sha256(data)}  {name}\n"
                       for name, data in sorted(entries))
    (HERE / "MANIFEST.sha256").write_text(manifest)
    print(f"{len(tasks)} tasks, {len(entries) - 2} prompts, "
          f"spec {len(spec.encode())} bytes, seal written")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
