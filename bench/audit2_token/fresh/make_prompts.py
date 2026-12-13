#!/usr/bin/env python3
"""Generate fresh-context prompts + seal for audit2_token/fresh.

NOD3 prompt = instruction + LLM_SPEC_CORE.md verbatim + task last
(byte-identical prefix across tasks: prompt-cacheable). Python
prompt = same statement, no spec (assumed known; declared
asymmetry). Fixtures/expected live only in tasks.json.
Seal (MANIFEST.sha256) proves 'unchanged since sealing', not
'never seen': keep tasks.json away from the model under test."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SPEC = ROOT / "LLM_SPEC_CORE.md"

NOD3_HEADER = """Write a complete NOD3 General program for the task at the end.
Reply with only the program source, no explanation. It is checked
with `nod3c --check`, compiled to C11 and run in a fresh working
directory; stdout and exit code must match the task exactly. Use
only what the specification below lists; do not invent builtins
or library functions.

=== NOD3 SPECIFICATION L0 (complete core) ===
{spec}"""

PYTHON_HEADER = """Write a complete Python 3 program (standard library only) that
solves the task below. Reply with only the program source code, no
explanation. The program is run with python3 in a fresh working
directory; stdout and exit code must match the task exactly.

=== TASK ===
{statement}
"""


def main() -> int:
    tasks = json.loads((HERE / "tasks.json").read_text())["tasks"]
    spec = SPEC.read_text()
    prompts = HERE / "prompts"
    prompts.mkdir(exist_ok=True)
    entries: list[tuple[str, bytes]] = [
        ("tasks.json", (HERE / "tasks.json").read_bytes()),
        ("../../../LLM_SPEC_CORE.md", SPEC.read_bytes()),
    ]
    for task in tasks:
        text = (NOD3_HEADER.format(spec=spec)
                + f"\n=== TASK ===\n{task['statement']}\n\n")
        name = f"{task['id']}.nod3.txt"
        (prompts / name).write_text(text)
        entries.append((f"prompts/{name}", text.encode()))
        text = PYTHON_HEADER.format(statement=task["statement"]) + "\n"
        name = f"{task['id']}.python.txt"
        (prompts / name).write_text(text)
        entries.append((f"prompts/{name}", text.encode()))
    manifest = "".join(
        f"{hashlib.sha256(data).hexdigest()}  {name}\n"
        for name, data in sorted(entries))
    (HERE / "MANIFEST.sha256").write_text(manifest)
    print(f"{len(tasks)} tasks, {len(tasks) * 2} prompts, "
          f"L0 spec {len(spec.encode())} bytes, seal written")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
