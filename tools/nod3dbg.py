#!/usr/bin/env python3
"""nod3dbg - record/replay line debugger for NOD3 (maturita2 E).

    python3 tools/nod3dbg.py prog.n3 [--break LINE] [--hit N]
        [--watch EXPR ...] [--steps K] [--trace] [--replay]
        [--timeout SEC] [--json] [-- prog-args...]

The task debugger (std/task_debug.n3) steps cooperative tasks;
this generalises replay debugging to any program. The root source
is instrumented in a temporary copy (same directory, so relative
imports resolve): a hit marker call is inserted inline at every
statement start, preserving original line numbers. The program
runs once (twice with --replay) and the driver reconstructs, from
the marker stream: the clean program stdout, the statement trace,
breakpoint stops with watch-expression values evaluated at the
breakpoint line, and the K statement steps after a selected hit.
--replay runs the instrumented program twice and verifies stdout,
stderr, trace and exit code are identical (deterministic replay,
like task_debug_replay but for whole programs); divergence is a
defined result, not a hang.

A plain --break/--watch run instruments only the break line
(no per-statement marker cost; statements_executed is null in
--json); --trace/--steps/--replay instrument every statement.
Declared limits: batch, not interactive (breakpoints/watches are
chosen before the run; there is no live stdin channel in the
language to pause on); only the root file is instrumented,
imported modules run uninstrumented; watch expressions must be in
scope at the breakpoint line or compilation fails with the
compiler's error; a program printing the marker prefix
@@NOD3DBG@@ itself would confuse the stream. Full-trace overhead
is one print per executed statement; breakpoint-only runs pay
only the break-line prints.

Exit codes: 0 = ran clean (and replay identical / breakpoint hit),
program exit code propagated when non-zero, 2 = usage or compile
error, 3 = replay divergence, 4 = breakpoint line not
instrumentable or never hit.
"""
from __future__ import annotations

import contextlib
import io
import json
import math
import os
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from nod3tools_common import (SHOW_PRELUDE, brace_matches,
                              create_temp_sibling,
                              classify_braces, tokenize)
import nod3 as runner

MARKER = "@@NOD3DBG@@"
# Marker prints take the line as a separate print argument
# (print space-separates): no string concat / str() allocation
# per executed statement (blocco C; marker stream format is
# byte-identical to the concat form).
PRELUDE = SHOW_PRELUDE + f'''
fn _nod3dbg_hit(line) {{ print("{MARKER} hit", line); }}
fn _nod3dbg_break(line, vals) {{
    print("{MARKER} break", line);
    for v in vals {{ print("{MARKER} watch", _nod3_show(v)); }}
}}
'''
DECL_STARTERS = {"fn", "type", "import", "graph", "capabilities",
                 "native", "intent", "else"}


def instrument(source: str, break_line: int | None,
               watches: list[str],
               break_only: bool = False) -> tuple[str, set[int], int]:
    """Return (instrumented source, instrumentable lines,
    prelude line count inserted). Hit calls are inserted inline so
    original line numbers survive in compiler errors."""
    toks = tokenize(source)
    kinds = classify_braces(toks)
    match = brace_matches(toks)
    # Prelude goes after top-level import/capabilities/intent/graph
    # declarations (they must stay on top), before everything else.
    insert_at = 0
    depth = 0
    i = 0
    while i < len(toks):
        t = toks[i]
        if t.text == "{":
            depth += 1
        elif t.text == "}":
            depth -= 1
        elif depth == 0 and t.text in ("import", "capabilities",
                                       "intent", "graph"):
            j = i
            while j < len(toks) and toks[j].text != ";":
                j += 1
            if j < len(toks):
                insert_at = toks[j].end
                i = j
        i += 1
    # Type declaration spans: no hits inside.
    type_spans = [(i, match[i]) for i, k in kinds.items()
                  if k == "type" and i in match]

    def in_type(idx: int) -> bool:
        return any(a <= idx <= b for a, b in type_spans)

    insertions: list[tuple[int, str]] = []   # (offset, code)
    hit_lines: set[int] = set()

    def add_hit(offset: int, line: int) -> None:
        if break_only and line != break_line:
            # Still record instrumentability (nearest-line error),
            # but emit no marker: a plain --break/--watch run pays
            # no per-statement print at all.
            hit_lines.add(line)
            return
        if line == break_line:
            vals = ", ".join(f"({w})" for w in watches)
            code = f" _nod3dbg_break({line}, list({vals}));"
        else:
            code = f" _nod3dbg_hit({line});"
        insertions.append((offset, code))
        hit_lines.add(line)

    def stmt_start(idx: int) -> bool:
        if idx >= len(toks) or in_type(idx):
            return False
        t = toks[idx]
        return t.text not in DECL_STARTERS and t.text != "}"

    # First statement of a script (right after the prelude point).
    first = next((k for k, t in enumerate(toks)
                  if t.start >= insert_at), None)
    if first is not None and stmt_start(first) \
            and toks[first].text != "{":
        add_hit(insert_at, toks[first].line)
    for idx, t in enumerate(toks):
        if t.start < insert_at or in_type(idx):
            continue
        nxt = idx + 1
        if t.text == "{" and kinds.get(idx) == "block":
            if stmt_start(nxt):
                add_hit(t.end, toks[nxt].line)
        elif t.text == ";":
            if stmt_start(nxt):
                add_hit(t.end, toks[nxt].line)
        elif t.text == "}" and kinds.get(match.get(idx, -1)) == "block":
            if stmt_start(nxt) and toks[nxt].text != ";":
                add_hit(t.end, toks[nxt].line)
    out = source
    for offset, code in sorted(insertions, reverse=True):
        out = out[:offset] + code + out[offset:]
    prelude = "\n" + PRELUDE + "\n"
    out = out[:insert_at] + prelude + out[insert_at:]
    return out, hit_lines, prelude.count("\n")


def run_once(instrumented: Path, prog_args: list[str],
             timeout: float) -> tuple[int, str, str, list, list] | None:
    """(rc, clean_stdout, stderr, trace_lines, break_stops) or None
    on compile error (already reported)."""
    err = io.StringIO()
    with contextlib.redirect_stderr(err):
        rc, program, _ = runner.build_program(instrumented, fast=True)
    if rc != 0 or program is None:
        msg = err.getvalue().strip()
        msg = msg.replace("[NOD3 General] ERROR ", "")
        print(f"nod3dbg: compile failed: {msg}", file=sys.stderr)
        return None
    try:
        proc = subprocess.run([str(program), *prog_args],
                              capture_output=True, text=True,
                              timeout=timeout)
        rc, stdout, stderr = proc.returncode, proc.stdout, proc.stderr
    except subprocess.TimeoutExpired as e:
        rc = 124
        stdout = (e.stdout or b"").decode(errors="replace") \
            if isinstance(e.stdout, bytes) else (e.stdout or "")
        stderr = f"nod3dbg: timeout after {timeout:g}s (killed)"
    clean, trace, stops = [], [], []
    current: list[str] | None = None
    for line in (stdout or "").splitlines(keepends=True):
        stripped = line.rstrip("\n")
        if stripped.startswith(MARKER + " hit "):
            trace.append(int(stripped.rsplit(" ", 1)[1]))
            current = None
        elif stripped.startswith(MARKER + " break "):
            ln = int(stripped.rsplit(" ", 1)[1])
            trace.append(ln)
            current = []
            stops.append((ln, current))
        elif stripped.startswith(MARKER + " watch ") \
                and current is not None:
            current.append(stripped[len(MARKER) + 7:])
        else:
            clean.append(line)
            current = None
    return rc, "".join(clean), stderr or "", trace, stops


def main(argv: list[str]) -> int:
    args = argv[1:]
    prog_args: list[str] = []
    if "--" in args:
        cut = args.index("--")
        prog_args, args = args[cut + 1:], args[:cut]
    source_path: Path | None = None
    break_line: int | None = None
    hit_n: int | None = None
    watches: list[str] = []
    steps = 0
    trace_flag = replay = as_json = False
    timeout = 30.0
    i = 0
    while i < len(args):
        a = args[i]
        def need() -> str | None:
            nonlocal i
            if i + 1 >= len(args):
                print(f"nod3dbg: {a} needs a value", file=sys.stderr)
                return None
            i += 1
            return args[i]
        if a == "--break":
            v = need()
            if v is None or not v.isdigit():
                print("nod3dbg: --break needs a line number",
                      file=sys.stderr)
                return 2
            break_line = int(v)
        elif a == "--hit":
            v = need()
            if v is None or not v.isdigit() or int(v) < 1:
                print("nod3dbg: --hit needs N >= 1", file=sys.stderr)
                return 2
            hit_n = int(v)
        elif a == "--watch":
            v = need()
            if v is None:
                return 2
            watches.append(v)
        elif a == "--steps":
            v = need()
            if v is None or not v.isdigit():
                print("nod3dbg: --steps needs K >= 0", file=sys.stderr)
                return 2
            steps = int(v)
        elif a == "--timeout":
            v = need()
            try:
                timeout = float(v) if v else 0
            except ValueError:
                timeout = 0
            if not math.isfinite(timeout) or timeout <= 0:
                print("nod3dbg: --timeout must be > 0", file=sys.stderr)
                return 2
        elif a == "--trace":
            trace_flag = True
        elif a == "--replay":
            replay = True
        elif a == "--json":
            as_json = True
        elif a in ("--help", "-h"):
            print(__doc__.strip())
            return 0
        elif a.startswith("-"):
            print(f"nod3dbg: unknown option {a!r}", file=sys.stderr)
            return 2
        elif source_path is None:
            source_path = Path(a)
        else:
            print(f"nod3dbg: unexpected extra argument {a!r} "
                  f"(program args go after --)", file=sys.stderr)
            return 2
        i += 1
    if source_path is None:
        print("nod3dbg: no program given (try --help)", file=sys.stderr)
        return 2
    if not source_path.is_file():
        print(f"nod3dbg: not found: {source_path}", file=sys.stderr)
        return 2
    if watches and break_line is None:
        print("nod3dbg: --watch needs --break LINE", file=sys.stderr)
        return 2
    if (hit_n is not None or steps) and break_line is None:
        print("nod3dbg: --hit/--steps need --break LINE",
              file=sys.stderr)
        return 2
    source = source_path.read_text(encoding="utf-8", errors="replace")
    _toks = tokenize(source)
    _defined = {_toks[i + 1].text for i, t in enumerate(_toks)
                if t.text == "fn" and i + 1 < len(_toks)}
    _clash = _defined & {"_nod3_show", "_nod3_show_d", "_nod3dbg_hit",
                         "_nod3dbg_break"}
    if _clash:
        print(f"nod3dbg: program defines {sorted(_clash)}, which the "
              "debugger prelude also defines; rename it to debug",
              file=sys.stderr)
        return 2
    if any(t.text == "intent" for t in _toks):
        print("nod3dbg: note: intent agent budgets also count the "
              "instrumentation prints; a tight output_bytes/ops "
              "budget can trip under the debugger", file=sys.stderr)
    # Full trace instrumentation only when the trace is actually
    # consumed (--trace, --steps, --replay compare). A plain
    # breakpoint run instruments just the break line.
    break_only = (break_line is not None and not trace_flag
                  and not steps and not replay)
    instrumented_src, hit_lines, _ = instrument(
        source, break_line, watches, break_only=break_only)
    if break_line is not None and break_line not in hit_lines:
        near = sorted(hit_lines,
                      key=lambda ln: abs(ln - break_line))[:5]
        print(f"nod3dbg: line {break_line} is not a statement start "
              f"in {source_path} (nearest instrumentable lines: "
              f"{', '.join(map(str, sorted(near)))})",
              file=sys.stderr)
        return 4
    tmp = create_temp_sibling(source_path.parent, ".nod3dbg-")
    if tmp is None:
        print("nod3dbg: cannot create temp file next to "
              f"{source_path} (directory not writable?)",
              file=sys.stderr)
        return 2
    try:
        tmp.write_text(instrumented_src, encoding="utf-8")
        first = run_once(tmp, prog_args, timeout)
        if first is None:
            return 2
        rc, clean, stderr, trace, stops = first
        replay_info = None
        if replay:
            second = run_once(tmp, prog_args, timeout)
            if second is None:
                return 2
            identical = (second[0] == rc and second[1] == clean
                         and second[2] == stderr
                         and second[3] == trace)
            replay_info = {"identical": identical}
            if not identical:
                for k, (x, y) in enumerate(zip(trace, second[3])):
                    if x != y:
                        replay_info["first_trace_divergence"] = k
                        break
                replay_info["stdout_identical"] = second[1] == clean
    finally:
        tmp.unlink(missing_ok=True)
    selected = None
    if break_line is not None:
        if hit_n is not None:
            if hit_n <= len(stops):
                selected = stops[hit_n - 1]
        elif stops:
            selected = stops[0]
    result = {
        "program": str(source_path), "exit": rc, "stdout": clean,
        "stderr": stderr,
        "statements_executed": None if break_only else len(trace),
        "break_line": break_line, "break_hits": len(stops),
        "stops": [{"line": ln, "watches": dict(zip(watches, vals))}
                  for ln, vals in stops],
        "trace": trace if trace_flag else None,
        "replay": replay_info,
    }
    if selected is not None and steps:
        # trace index of the selected hit: count break hits in trace
        seen, pos = 0, None
        for k, ln in enumerate(trace):
            if ln == break_line:
                seen += 1
                if seen == (hit_n or 1):
                    pos = k
                    break
        result["steps_after_break"] = \
            trace[pos + 1:pos + 1 + steps] if pos is not None else []
    if as_json:
        print(json.dumps(result, indent=1))
    else:
        sys.stdout.write(clean)
        if stderr:
            sys.stderr.write(stderr if stderr.endswith("\n")
                             else stderr + "\n")
        if break_only:
            print(f"nod3dbg: exit {rc} (breakpoint-only "
                  f"instrumentation; --trace for statement count)",
                  file=sys.stderr)
        else:
            print(f"nod3dbg: exit {rc}, {len(trace)} statements executed",
                  file=sys.stderr)
        if trace_flag:
            shown = trace[:1000]
            print("trace: " + " ".join(map(str, shown))
                  + (" ..." if len(trace) > 1000 else ""),
                  file=sys.stderr)
        for n, (ln, vals) in enumerate(stops, 1):
            if hit_n is not None and n != hit_n:
                continue
            watch_txt = ", ".join(f"{w} = {v}"
                                  for w, v in zip(watches, vals))
            print(f"break {source_path}:{ln} hit {n}/{len(stops)}"
                  + (f"  {watch_txt}" if watch_txt else ""),
                  file=sys.stderr)
        if "steps_after_break" in result:
            print("steps: " + " ".join(
                map(str, result["steps_after_break"])), file=sys.stderr)
        if replay_info is not None:
            print("replay: " + ("identical" if replay_info["identical"]
                                else f"DIVERGENT {replay_info}"),
                  file=sys.stderr)
    if replay_info is not None and not replay_info["identical"]:
        return 3
    if break_line is not None and not stops and rc == 0:
        print(f"nod3dbg: breakpoint line {break_line} never hit",
              file=sys.stderr)
        return 4
    if hit_n is not None and hit_n > len(stops) and rc == 0:
        print(f"nod3dbg: breakpoint hit {hit_n} requested, "
              f"only {len(stops)} hit(s)", file=sys.stderr)
        return 4
    return rc


if __name__ == "__main__":
    try:
        raise SystemExit(main(sys.argv))
    except KeyboardInterrupt:
        raise SystemExit(130)
