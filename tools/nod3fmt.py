#!/usr/bin/env python3
"""Canonical formatter + doc extractor for NOD3 (idee batch).

The NOD3-native idea: formatting is a PROCESS property, not language
surface. One canonical layout means LLM output diffs cleanly, examples
in docs are machine-checked, and --check stays the only gate.
Usage: nod3fmt.py file.n3 [--write] | nod3fmt.py --docs file.n3
"""
import re, sys

TOKEN = re.compile(r'''
    (?P<ws>\s+)
  | (?P<comment>\#[^\n]*|//[^\n]*)
  | (?P<string>"(?:\\.|[^"\\])*")
  | (?P<number>\d+(?:\.\d+)?(?:[eE][+-]?\d+)?|\.\d+)
  | (?P<ident>[A-Za-z_][A-Za-z0-9_]*)
  | (?P<op>==|!=|<=|>=|&&|\|\||->|[{}()\[\];,:.=<>+\-*/%!])
''', re.X)

def tokens(src):
    out, pos = [], 0
    while pos < len(src):
        m = TOKEN.match(src, pos)
        if not m:
            raise ValueError(f"unformattable byte at {pos}: {src[pos]!r}")
        pos = m.end()
        if m.lastgroup != 'ws':
            out.append((m.lastgroup, m.group()))
    return out

def format_src(src):
    toks = tokens(src)
    lines, cur, depth = [], '', 0
    def flush():
        nonlocal cur
        if cur.strip():
            lines.append('    ' * depth + cur.strip())
        cur = ''
    prev = ''
    for kind, val in toks:
        if kind == 'comment':
            flush(); lines.append('    ' * depth + val); prev = ''; continue
        if val == '}':
            flush(); depth = max(0, depth - 1); cur = '}'; prev = val; continue
        if val == '{':
            cur = (cur.rstrip() + ' {') if cur.strip() else '{'
            flush(); depth += 1; prev = val; continue
        if val == ';':
            cur = cur.rstrip() + ';'; flush(); prev = val; continue
        if val in (')', ']', ',', ':', '.'):
            cur = cur.rstrip() + val + (' ' if val in ',:' else ''); prev = val; continue
        if val in ('(', '['):
            cur = cur.rstrip() + val; prev = val; continue
        # word-like or operator
        if cur and not cur.endswith((' ', '(', '[', '.')):
            cur += ' '
        cur += val + ' '
        prev = val
    flush()
    return '\n'.join(lines) + '\n'

def docs(src):
    """Extract leading # comment block + signature per fn."""
    out, pending = [], []
    for line in src.splitlines():
        s = line.strip()
        if s.startswith('#'):
            pending.append(s[1:].strip())
        elif s.startswith('fn '):
            sig = s.split('{')[0].strip()
            out.append((sig, ' '.join(p for p in pending if p)))
            pending = []
        elif s:
            pending = []
    return out

if __name__ == '__main__':
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    src = open(args[0]).read()
    if '--docs' in sys.argv:
        for sig, doc in docs(src):
            print(f"- `{sig}`" + (f" — {doc}" if doc else ''))
    else:
        formatted = format_src(src)
        if '--write' in sys.argv:
            open(args[0], 'w').write(formatted)
        else:
            sys.stdout.write(formatted)
