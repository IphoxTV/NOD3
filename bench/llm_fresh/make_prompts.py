#!/usr/bin/env python3
"""Generate fresh-context prompts + seal manifest for llm_fresh.

Prompt-cache-friendly fixed order: instruction > L0 core spec
(LLM_SPEC_CORE.md, verbatim) > L1 domain mini-spec(s) selected by
deterministic keywords in the task statement (docs/spec/*.md,
at most 2) > task statement last. Nothing per-task appears before
the task, so every NOD3 prompt shares one byte-identical prefix
(instruction+L0) and same-domain prompts share more. The Python
prompt carries the same statement and no spec (assumed known;
declared asymmetry, README.md). Fixtures/expected outputs live
only in tasks.json and never enter a prompt.

Also writes MANIFEST.sha256 sealing tasks.json, L0, every L1
mini-spec and every generated prompt, so any post-hoc edit is
detectable (score.py verifies). Sealing proves 'unchanged since
sealing', not 'never seen': keep tasks.json away from the model.
"""
from __future__ import annotations

import hashlib
import json
import re
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
SPEC = ROOT / "LLM_SPEC_CORE.md"
MINIS = ROOT / "docs" / "spec"

# Deterministic domain selection from the statement alone (the
# same words a human would use to pick a mini-spec; no fixture or
# expected-output knowledge). Core-covered topics (json/csv/hash/
# idiom/sort/args/stdin/files) deliberately select nothing.
DOMAIN_KEYWORDS = [
    ("agent", r"capabilit|sandbox|\bagent\b|native fn|graph module"),
    ("cli-fs", r"cli_parse|cli_spec|command-line option|glob|"
               r"directory tree|walk (the|a) director"),
    ("data", r"regex|base64|\bhex\b|schema valid|datetime|"
             r"iso[- ]8601|template_render"),
    ("net-web", r"https?://|\bhttp\b|\bhttps\b|tcp|socket|"
                r"web server|websocket"),
    ("db", r"sqlite|\bsql\b|database table"),
    ("gfx", r"graphics|draw(ing)? (a|the) window|headless.*draw|"
            r"\bwav\b|audio tone"),
    ("ml", r"ml_|machine learning|k-?means|linear regression|"
           r"dense (array|matrix)"),
    ("task", r"event loop|channel_send|run_tasks|task scheduler|"
             r"heartbeat watch"),
]


def select_domains(statement: str) -> list[str]:
    low = statement.lower()
    picked = [name for name, pat in DOMAIN_KEYWORDS
              if re.search(pat, low)]
    return picked[:2]


NOD3_HEADER = """Write a complete NOD3 General program for the task at the end.
Reply with only the program source, no explanation. It is checked
with `nod3c --check`, compiled to C11 and run in a fresh working
directory; stdout and exit code must match the task exactly. Use
only what the specification below lists; do not invent builtins
or library functions.

=== NOD3 SPECIFICATION L0 (complete core) ===
{spec}"""

NOD3_DOMAIN = """
=== NOD3 DOMAIN SPECIFICATION L1: {name} ===
{mini}"""

NOD3_TASK = """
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


def nod3_prompt(spec: str, statement: str) -> tuple[str, list[str]]:
    domains = select_domains(statement)
    text = NOD3_HEADER.format(spec=spec)
    for name in domains:
        mini = (MINIS / f"{name}.md").read_text()
        text += NOD3_DOMAIN.format(name=name, mini=mini)
    return text + NOD3_TASK.format(statement=statement) + "\n", domains


def main() -> int:
    tasks = json.loads((HERE / "tasks.json").read_text())["tasks"]
    spec = SPEC.read_text()
    prompts = HERE / "prompts"
    prompts.mkdir(exist_ok=True)
    entries: list[tuple[str, bytes]] = [
        ("tasks.json", (HERE / "tasks.json").read_bytes()),
        ("../../LLM_SPEC_CORE.md", SPEC.read_bytes()),
    ]
    for mini in sorted(MINIS.glob("*.md")):
        entries.append((f"../../docs/spec/{mini.name}",
                        mini.read_bytes()))
    for task in tasks:
        text, domains = nod3_prompt(spec, task["statement"])
        name = f"{task['id']}.nod3.txt"
        (prompts / name).write_text(text)
        entries.append((f"prompts/{name}", text.encode()))
        if domains:
            print(f"{task['id']}: L1 {','.join(domains)}")
        text = PYTHON_HEADER.format(
            statement=task["statement"]) + "\n"
        name = f"{task['id']}.python.txt"
        (prompts / name).write_text(text)
        entries.append((f"prompts/{name}", text.encode()))
    manifest = "".join(f"{sha256(data)}  {name}\n"
                       for name, data in sorted(entries))
    (HERE / "MANIFEST.sha256").write_text(manifest)
    print(f"{len(tasks)} tasks, {len(tasks) * 2} prompts, "
          f"L0 spec {len(spec.encode())} bytes, seal written")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
