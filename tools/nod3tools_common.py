#!/usr/bin/env python3
"""Shared bits for the maturita2 tools (nod3lint / nod3repl / nod3dbg).

Deliberately small: a NOD3 tokenizer with offsets, brace matching,
brace classification (block vs map literal vs type), and the value
formatter prelude (written in NOD3) shared by REPL and debugger.
No parser: the compiler (nod3c --check) stays the authority on
validity; these tools only do conservative static analysis and
source instrumentation on top of tokens.
"""
from __future__ import annotations

import os
import re
import secrets
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def create_temp_sibling(directory: Path, prefix: str,
                        suffix: str = ".n3") -> Path | None:
    """Create a fresh empty temp file inside `directory` (so relative
    imports resolve) with an unguessable name and O_EXCL: a planted
    symlink at a predictable .nod3*-<pid> name must never redirect
    a tool's temp write onto a victim file. None when the directory
    is not writable."""
    for _ in range(16):
        candidate = directory / \
            f"{prefix}{secrets.token_hex(8)}{suffix}"
        try:
            fd = os.open(candidate,
                         os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
        except FileExistsError:
            continue
        except OSError:
            return None
        os.close(fd)
        return candidate
    return None

KEYWORDS = {
    "fn", "let", "var", "if", "else", "while", "return", "true",
    "false", "nil", "and", "or", "not", "break", "continue", "for",
    "type", "capabilities", "native", "intent", "port", "prove",
    "seek", "clock", "in", "app", "void", "import", "graph", "as",
}

_TOKEN_RE = re.compile(r"""
      (?P<ws>[ \t\r\n]+)
    | (?P<comment>\#[^\n]*|//[^\n]*)
    | (?P<string>"(?:\\.|[^"\\\n])*")
    | (?P<number>0[xX][0-9A-Fa-f]+|(?:[0-9]+\.[0-9]*|\.[0-9]+|[0-9]+)(?:[eE][+-]?[0-9]+)?)
    | (?P<ident>[A-Za-z_][A-Za-z0-9_]*)
    | (?P<symbol>==|!=|<=|>=|&&|\|\||\+=|-=|\*=|/=|%=|->|.)
    """, re.VERBOSE)


@dataclass
class Tok:
    kind: str          # ident | string | number | symbol
    text: str
    line: int          # 1-based
    col: int           # 1-based
    start: int         # char offset
    end: int

    @property
    def is_ident(self) -> bool:
        return self.kind == "ident" and self.text not in KEYWORDS


def decode_string(raw: str) -> str:
    """Decode a NOD3 string literal token (quotes included)."""
    body = raw[1:-1]
    out = []
    i = 0
    while i < len(body):
        c = body[i]
        if c == "\\" and i + 1 < len(body):
            nxt = body[i + 1]
            out.append({"n": "\n", "r": "\r", "t": "\t",
                        "\\": "\\", '"': '"'}.get(nxt, nxt))
            i += 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


def _fstring_end(source: str, pos: int) -> int:
    """End index of the f-string at pos, or -1 (brace-aware:
    {expr} may hold strings and nested f-strings)."""
    i = pos + 2
    while i < len(source):
        c = source[i]
        if c == '"':
            return i + 1
        if c == "\n":
            return -1
        if c == "\\":
            i += 2
            continue
        if c == "{":
            if source[i + 1:i + 2] == "{":
                i += 2
                continue
            depth, i = 1, i + 1
            while i < len(source) and depth:
                if source[i:i + 2] == 'f"':
                    end = _fstring_end(source, i)
                    if end < 0:
                        return -1
                    i = end
                    continue
                if source[i] == '"':
                    i += 1
                    while i < len(source) and source[i] != '"':
                        if source[i] == "\\":
                            i += 1
                        i += 1
                    if i >= len(source):
                        return -1
                    i += 1
                    continue
                if source[i] == "{":
                    depth += 1
                elif source[i] == "}":
                    depth -= 1
                    if not depth:
                        break
                i += 1
            if depth:
                return -1
            i += 1
            continue
        i += 1
    return -1


def tokenize(source: str, _base: int = 0, _line: int = 1,
             _line_start: int = 0) -> list[Tok]:
    """Tokens with offsets. An f-string f"a {e} b" is emitted as
    its desugaring ("a " + str(e) + " b") so lint/repl/dbg see
    the interpolated identifiers and balanced braces; offsets
    point into the original source (part tokens span their
    literal part). A malformed f-string falls back to plain
    tokenization and the compiler reports the error."""
    toks: list[Tok] = []
    if source.startswith("\ufeff"):
        source = source[1:]
        _base += 1
    line = _line
    line_start = _line_start
    pos = 0

    def emit(kind: str, text: str, start: int, end: int) -> None:
        toks.append(Tok(kind, text, line,
                        _base + start - line_start + 1,
                        _base + start, _base + end))

    while pos < len(source):
        if source[pos:pos + 2] == 'f"' and _fstring_end(source, pos) > 0:
            end = _fstring_end(source, pos)
            emit("symbol", "(", pos, pos + 1)
            need_plus = False
            emitted = False
            part = []
            part_start = pos + 2
            i = pos + 2

            def flush_part(upto: int) -> None:
                nonlocal need_plus, emitted, part
                if part:
                    if need_plus:
                        emit("symbol", "+", upto, upto)
                    emit("string", '"' + "".join(part) + '"',
                         part_start, upto)
                    need_plus = True
                    emitted = True
                    part = []

            while i < end - 1:
                c = source[i]
                if c == "\\":
                    nxt = source[i + 1]
                    part.append(nxt if nxt in "{}" else c + nxt)
                    i += 2
                    continue
                if c == "{" and source[i + 1] == "{":
                    part.append("{")
                    i += 2
                    continue
                if c == "}" and source[i + 1] == "}":
                    part.append("}")
                    i += 2
                    continue
                if c == "{":
                    flush_part(i)
                    # matching close brace (scan already validated)
                    depth, j = 1, i + 1
                    while depth:
                        if source[j:j + 2] == 'f"':
                            j = _fstring_end(source, j)
                            continue
                        if source[j] == '"':
                            j += 1
                            while source[j] != '"':
                                if source[j] == "\\":
                                    j += 1
                                j += 1
                            j += 1
                            continue
                        if source[j] == "{":
                            depth += 1
                        elif source[j] == "}":
                            depth -= 1
                            if not depth:
                                break
                        j += 1
                    if need_plus:
                        emit("symbol", "+", i, i)
                    emit("ident", "str", i, i)
                    emit("symbol", "(", i, i)
                    toks.extend(tokenize(source[i + 1:j],
                                         _base + i + 1, line,
                                         line_start))
                    emit("symbol", ")", j, j + 1)
                    need_plus = True
                    emitted = True
                    i = j + 1
                    part_start = i
                    continue
                part.append(c)
                i += 1
            flush_part(end - 1)
            if not emitted:
                emit("string", '""', pos, end)
            emit("symbol", ")", end - 1, end)
            pos = end
            continue
        m = _TOKEN_RE.match(source, pos)
        if not m:  # cannot happen: symbol alternative matches any char
            pos += 1
            continue
        text = m.group()
        kind = m.lastgroup
        if kind not in ("ws", "comment"):
            emit(kind, text, m.start(), m.end())
        if "\n" in text:
            line += text.count("\n")
            line_start = _base + m.start() + text.rfind("\n") + 1
        pos = m.end()
    return toks


def brace_matches(toks: list[Tok]) -> dict[int, int]:
    """Map token index of '{' -> matching '}' index and vice versa."""
    match: dict[int, int] = {}
    stack: list[int] = []
    for i, t in enumerate(toks):
        if t.text == "{":
            stack.append(i)
        elif t.text == "}" and stack:
            j = stack.pop()
            match[j] = i
            match[i] = j
    return match


def classify_braces(toks: list[Tok]) -> dict[int, str]:
    """Classify each '{' token index: 'block' | 'map' | 'type'.

    Heuristics, in order: a map literal starts with a string key and
    ':' (or is in expression position); a type body follows
    `type Name`; everything else that opens a statement region
    (after ')', 'else', a for-header, '-> T', ';', '{', '}', start)
    is a block. Ambiguous empty '{}' in statement position is a
    block, in expression position a map.
    """
    kinds: dict[int, str] = {}
    for i, t in enumerate(toks):
        if t.text != "{":
            continue
        prev = toks[i - 1] if i > 0 else None
        prev2 = toks[i - 2] if i > 1 else None
        nxt = toks[i + 1] if i + 1 < len(toks) else None
        nxt2 = toks[i + 2] if i + 2 < len(toks) else None
        if (nxt is not None and nxt.kind == "string"
                and nxt2 is not None and nxt2.text == ":"):
            kinds[i] = "map"
        elif prev is not None and prev.is_ident and prev2 is not None \
                and prev2.text == "type":
            kinds[i] = "type"
        elif prev is None or prev.text in (")", "else", ";", "{", "}"):
            kinds[i] = "block"
        elif prev.text in ("=", "(", ",", "[", ":", "return", "in",
                           "==", "!=", "<", ">", "<=", ">=", "+", "-",
                           "*", "/", "%", "and", "or", "not", "!",
                           "+=", "-=", "*=", "/=", "%="):
            kinds[i] = "map"
        elif prev.is_ident and prev2 is not None and prev2.text == "->":
            kinds[i] = "block"          # fn f() -> T { ... }
        elif prev.is_ident or prev.kind in ("string", "number") \
                or prev.text == "]":
            kinds[i] = "block"          # for x in xs { / for k, v in m {
        else:
            kinds[i] = "block"
    return kinds


def fn_spans(toks: list[Tok]) -> list[tuple[int, int]]:
    """(open_brace_idx, close_brace_idx) for every fn/lambda body."""
    match = brace_matches(toks)
    spans = []
    for i, t in enumerate(toks):
        if t.text != "fn":
            continue
        # skip optional name, params (...), optional -> type
        j = i + 1
        if j < len(toks) and toks[j].is_ident:
            j += 1
        if j >= len(toks) or toks[j].text != "(":
            continue
        depth = 0
        while j < len(toks):
            if toks[j].text == "(":
                depth += 1
            elif toks[j].text == ")":
                depth -= 1
                if depth == 0:
                    j += 1
                    break
            j += 1
        if j + 1 < len(toks) and toks[j].text == "->":
            j += 2
        if j < len(toks) and toks[j].text == "{" and j in match:
            spans.append((j, match[j]))
    return spans


# Value formatter written in NOD3, injected by REPL/debugger.
# Depth-capped, element-capped, strings quoted with escapes.
SHOW_PRELUDE = r'''
fn _nod3_show_d(v, d) {
    let t = type(v);
    if (t == "nil") { return "nil"; }
    if (t == "bool") { if (v) { return "true"; } return "false"; }
    if (t == "num") { return str(v); }
    if (t == "str") {
        var s = join(split(v, "\\"), "\\\\");
        s = join(split(s, "\""), "\\\"");
        s = join(split(s, "\n"), "\\n");
        s = join(split(s, "\t"), "\\t");
        s = join(split(s, "\r"), "\\r");
        return "\"" + s + "\"";
    }
    if (t == "fn") { return "<fn>"; }
    if (t == "list") {
        if (d >= 3) { return "[...]"; }
        var parts = [];
        var i = 0;
        while (i < len(v) and i < 20) {
            push(parts, _nod3_show_d(v[i], d + 1));
            i += 1;
        }
        if (len(v) > 20) { push(parts, "..."); }
        return "[" + join(parts, ", ") + "]";
    }
    if (t == "map") {
        if (d >= 3) { return "{...}"; }
        var parts = [];
        var ks = keys(v);
        var i = 0;
        while (i < len(ks) and i < 20) {
            push(parts, _nod3_show_d(ks[i], d + 1) + ": "
                 + _nod3_show_d(v[ks[i]], d + 1));
            i += 1;
        }
        if (len(ks) > 20) { push(parts, "..."); }
        return "{" + join(parts, ", ") + "}";
    }
    return "<" + t + ">";
}
fn _nod3_show(v) { return _nod3_show_d(v, 0); }
'''.strip("\n")
