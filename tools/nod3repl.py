#!/usr/bin/env python3
"""nod3repl - interactive REPL for NOD3 (maturita2 E).

    python3 tools/nod3repl.py [--timeout SEC] [--strict]

There is no interpreter to embed: each chunk is evaluated by
incremental compilation. The session (imports + capabilities +
fn/type declarations + statements) is reassembled, compiled with
the real toolchain (tools/nod3.py build_program fast path:
clang -O0 + runtime PCH when available, automatic fallback)
and run;
only the stdout produced by the new chunk is shown (the replayed
history prefix is diffed away). A chunk that fails to compile or
exits non-zero is rolled back: it never enters the session, so the
next chunk sees the state as if it had not been typed. External
side effects of a rolled-back chunk (files written before the
error) cannot be undone and are the declared limit of replay;
likewise a history chunk that prints nondeterministically
(time, pid, file contents) makes the prefix diff fail, which is
reported instead of silently duplicating output.

Input: expressions are shown with a value formatter (strings
quoted, lists/maps recursive, depth/element capped); statements
run as-is; `let/var`, assignment to a plain name also show the
value; `import`, `capabilities`, `fn name`, `type` chunks extend
the session; multi-line chunks accumulate until brackets balance.
Meta commands: :help :vars :show :reset :quit.
`return`/`break`/`continue`/`intent` chunks are defined errors.
Prompts appear only on a tty; piped stdin is a scripted session.
Exit codes: 0 = clean EOF/:quit, 1 = --strict and some chunk
errored, 2 = usage. Each eval costs one C compile of the session
(measured in bench/maturita2/E.md): this is a correctness-first
REPL, not a fast one.
"""
from __future__ import annotations

import contextlib
import math
import io
import os
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from nod3tools_common import (SHOW_PRELUDE,
                              create_temp_sibling, tokenize)
import nod3 as runner

META_HELP = """commands:
  :help    this help
  :vars    names bound by let/var in the session
  :show    print the assembled session source
  :reset   forget the whole session
  :quit    exit (EOF also exits)
anything else is NOD3: expression (shown), statement, let/var,
import, capabilities, fn name(...) {...}, type Name {...}"""


class Session:
    def __init__(self, timeout: float):
        self.timeout = timeout
        self.imports: list[str] = []
        self.capabilities: str | None = None
        self.decls: list[str] = []
        self.statements: list[str] = []
        self.last_stdout = ""
        self.errors = 0
        # Session file lives in the cwd so relative imports resolve
        # the way the user typed them. O_EXCL + unguessable name:
        # a planted symlink must not redirect session writes.
        self.path = create_temp_sibling(Path.cwd(), ".nod3repl-") \
            or Path.cwd() / f".nod3repl-{os.getpid()}.n3"

    def assemble(self, extra_decl: str | None = None,
                 extra_stmt: str | None = None) -> tuple[str, int]:
        """(source, 1-based line where the extra chunk starts)."""
        parts: list[str] = []
        parts += self.imports
        if self.capabilities:
            parts.append(self.capabilities)
        parts.append(SHOW_PRELUDE)
        parts += self.decls
        if extra_decl:
            parts.append(extra_decl)
        parts += self.statements
        chunk_line = sum(p.count("\n") + 1 for p in parts) + 1
        if extra_stmt:
            parts.append(extra_stmt)
        return "\n".join(parts) + "\n", chunk_line

    def evaluate(self, chunk: str) -> str | None:
        """Run one chunk; return output to show, or None on error
        (error already printed to stderr)."""
        kind, code, show_name = classify(chunk)
        if kind == "error":
            print(f"error: {code}", file=sys.stderr)
            self.errors += 1
            return None
        if kind == "decl" and code.lstrip().startswith(("import", "graph")):
            # validate in final position (imports must stay on top)
            self.imports.append(code)
            source, chunk_line = self.assemble(
                extra_stmt="_nod3_show(nil);")
            ok, out = self._run(source, chunk_line)
            if not ok:
                self.imports.pop()
                return None
            return out
        extra_decl = code if kind == "decl" else None
        extra_stmt = code if kind == "stmt" else None
        if kind == "capabilities":
            # validate by assembling with the new declaration
            old = self.capabilities
            self.capabilities = code
            source, chunk_line = self.assemble(
                extra_stmt="_nod3_show(nil);")
            ok, out = self._run(source, chunk_line)
            if not ok:
                self.capabilities = old
                return None
            return out
        source, chunk_line = self.assemble(extra_decl, extra_stmt)
        ok, out = self._run(source, chunk_line)
        if not ok:
            return None
        # commit only after a clean compile+run
        if kind == "decl":
            self.decls.append(code)
        else:
            self.statements.append(code)
        return out

    def _run(self, source: str, chunk_line: int) -> tuple[bool, str]:
        try:
            self.path.write_text(source, encoding="utf-8")
        except OSError as e:
            print(f"error: cannot write session file: {e}",
                  file=sys.stderr)
            self.errors += 1
            return False, ""
        err = io.StringIO()
        try:
            with contextlib.redirect_stderr(err):
                rc, program, _ = runner.build_program(
                    self.path, fast=True)
        except OSError as e:
            print(f"error: cannot build session: {e}", file=sys.stderr)
            self.errors += 1
            return False, ""
        if rc != 0 or program is None:
            print("error: " + remap(err.getvalue().strip(),
                                    self.path, chunk_line),
                  file=sys.stderr)
            self.errors += 1
            return False, ""
        try:
            proc = subprocess.run([str(program)], capture_output=True,
                                  text=True, timeout=self.timeout)
        except subprocess.TimeoutExpired:
            print(f"error: timeout after {self.timeout:g}s "
                  f"(chunk rolled back)", file=sys.stderr)
            self.errors += 1
            return False, ""
        if proc.returncode != 0:
            detail = (proc.stderr or "").strip()
            print(f"error: exit {proc.returncode}"
                  + (f": {detail}" if detail else "")
                  + " (chunk rolled back)", file=sys.stderr)
            self.errors += 1
            return False, ""
        out = proc.stdout or ""
        if out.startswith(self.last_stdout):
            shown = out[len(self.last_stdout):]
        else:
            print("note: replayed history printed different output "
                  "(nondeterministic chunk?); showing full output",
                  file=sys.stderr)
            shown = out
        self.last_stdout = out
        return True, shown

    def vars(self) -> list[str]:
        names = []
        for stmt in self.statements:
            m = re.match(r"\s*(?:let|var)\s+([A-Za-z_][A-Za-z0-9_]*)",
                         stmt)
            if m and m.group(1) not in names:
                names.append(m.group(1))
        return names

    def reset(self) -> None:
        self.imports, self.decls, self.statements = [], [], []
        self.capabilities = None
        self.last_stdout = ""

    def close(self) -> None:
        self.path.unlink(missing_ok=True)


def remap(message: str, session_path: Path, chunk_line: int) -> str:
    """Map compiler file:line back to <repl>:line-in-chunk."""
    def sub(m: re.Match) -> str:
        line = int(m.group(1))
        if line >= chunk_line:
            return f"<repl>:{line - chunk_line + 1}:{m.group(2)}:"
        return f"<session>:{line}:{m.group(2)}:"
    message = re.sub(re.escape(str(session_path)) + r":(\d+):(\d+):",
                     sub, message)
    message = message.replace("[NOD3 General] ERROR ", "")
    message = message.replace("[NOD3 General] ", "")
    return message or "compile failed"


def classify(chunk: str) -> tuple[str, str, str | None]:
    """(kind, code-to-append, show-name) for one chunk."""
    text = chunk.strip()
    toks = tokenize(text)
    if not toks:
        return "error", "empty chunk", None
    first = toks[0].text
    if first in ("return", "break", "continue"):
        return "error", f"'{first}' has no meaning in the REPL", None
    if first == "intent":
        return "error", "intent/agent mode is not available in the REPL", None
    if first == "capabilities":
        return "capabilities", ensure_semi(text), None
    if first in ("import", "graph", "type", "native"):
        return "decl", ensure_semi(text) if first != "type" else text, None
    if first == "fn" and len(toks) > 1 and toks[1].is_ident:
        if toks[1].text == "main":
            return "error", ("fn main would take over the session; "
                             "type statements instead"), None
        return "decl", text, None
    if first in ("let", "var"):
        name = toks[1].text if len(toks) > 1 else None
        code = ensure_semi(text)
        if name:
            code += f"\nprint(_nod3_show({name}));"
        return "stmt", code, name
    if first in ("if", "while", "for", "{"):
        return "stmt", text, None
    # plain assignment x = e / x += e : run, then show x
    if toks[0].is_ident and len(toks) > 1 and toks[1].text in (
            "=", "+=", "-=", "*=", "/=", "%="):
        code = ensure_semi(text)
        code += f"\nprint(_nod3_show({toks[0].text}));"
        return "stmt", code, toks[0].text
    if toks[0].is_ident and len(toks) > 1 and toks[1].text in ("[", "."):
        return "stmt", ensure_semi(text), None   # a[i] = v / r.f = v
    if first == "print":
        return "stmt", ensure_semi(text), None
    # otherwise: expression, shown through the formatter
    expr = text[:-1].rstrip() if text.endswith(";") else text
    return "stmt", f"print(_nod3_show(({expr})));", None


def ensure_semi(text: str) -> str:
    return text if text.rstrip().endswith((";", "}")) else text + ";"


def balanced(text: str) -> bool:
    depth = {"(": 0, "[": 0, "{": 0}
    pairs = {")": "(", "]": "[", "}": "{"}
    for t in tokenize(text):
        if t.text in depth:
            depth[t.text] += 1
        elif t.text in pairs:
            depth[pairs[t.text]] -= 1
    return all(v <= 0 for v in depth.values())


def main(argv: list[str]) -> int:
    args = argv[1:]
    timeout, strict = 5.0, False
    i = 0
    while i < len(args):
        a = args[i]
        if a == "--timeout" and i + 1 < len(args):
            try:
                timeout = float(args[i + 1])
            except ValueError:
                print(f"nod3repl: invalid --timeout {args[i+1]!r}",
                      file=sys.stderr)
                return 2
            if not math.isfinite(timeout) or timeout <= 0:
                print("nod3repl: --timeout must be > 0", file=sys.stderr)
                return 2
            i += 2
        elif a == "--strict":
            strict = True
            i += 1
        elif a in ("--help", "-h"):
            print(__doc__.strip())
            return 0
        else:
            print(f"nod3repl: unknown argument {a!r}", file=sys.stderr)
            return 2
    session = Session(timeout)
    tty = sys.stdin.isatty()
    if tty:
        print("NOD3 REPL (incremental compilation; :help for commands)")
    pending = ""
    try:
        while True:
            if tty:
                sys.stdout.write("...> " if pending else "nod3> ")
                sys.stdout.flush()
            try:
                line = sys.stdin.readline()
            except KeyboardInterrupt:
                print()
                break
            if line == "":
                break                      # EOF
            if not pending and line.strip().startswith(":"):
                cmd = line.strip()
                if cmd in (":quit", ":exit", ":q"):
                    break
                elif cmd == ":help":
                    print(META_HELP)
                elif cmd == ":vars":
                    names = session.vars()
                    print(", ".join(names) if names else "(no variables)")
                elif cmd == ":show":
                    print(session.assemble()[0], end="")
                elif cmd == ":reset":
                    session.reset()
                    print("(session reset)")
                else:
                    print(f"error: unknown command {cmd!r} (:help)",
                          file=sys.stderr)
                    session.errors += 1
                continue
            pending = f"{pending}\n{line}" if pending else line
            if not balanced(pending):
                continue
            chunk, pending = pending.strip(), ""
            if not chunk:
                continue
            out = session.evaluate(chunk)
            if out:
                sys.stdout.write(out)
                if not out.endswith("\n"):
                    sys.stdout.write("\n")
    finally:
        session.close()
    return 1 if strict and session.errors else 0


if __name__ == "__main__":
    try:
        raise SystemExit(main(sys.argv))
    except KeyboardInterrupt:
        raise SystemExit(130)
