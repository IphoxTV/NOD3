#!/usr/bin/env python3
"""Canonical formatter + doc extractor for NOD3 (idee batch).

The NOD3-native idea: formatting is a PROCESS property, not language
surface. One canonical layout means LLM output diffs cleanly, examples
in docs are machine-checked, and --check stays the only gate.
Usage:
    nod3fmt.py file.n3              # print canonical form to stdout
    nod3fmt.py file.n3 --write      # rewrite in place
    nod3fmt.py file.n3 --check      # exit 1 if not canonical (CI gate)
    nod3fmt.py file.n3 --diff       # like --check, plus unified diff
    nod3fmt.py --docs file.n3       # extract fn docs
    nod3fmt.py - [--check]          # read stdin
    nod3fmt.py --help | --version

One file prints to stdout. Several files are accepted with an
explicit mode (--check/--diff/--write/--docs, blocco C: one
process for a whole corpus instead of one Python startup per
file); every file is processed and the exit code aggregates.
Unknown flags are usage errors (rc 2), never silently ignored.
Errors are one clean line on stderr, no Python traceback.
"""
import difflib, re, sys

USAGE = __doc__.strip().split('Usage:\n', 1)[1]

TOKEN = re.compile(r'''
    (?P<ws>\s+)
  | (?P<comment>\#[^\n]*|//[^\n]*)
  | (?P<string>f?"(?:\\.|[^"\\])*")
  | (?P<number>0[xX][0-9A-Fa-f]+|\d+(?:\.\d+)?(?:[eE][+-]?\d+)?|\.\d+)
  | (?P<ident>[A-Za-z_][A-Za-z0-9_]*)
  | (?P<op>==|!=|<=|>=|&&|\|\||->|\+=|-=|\*=|/=|%=|[{}()\[\];,:.=<>+\-*/%!?])
''', re.X)

def fstring_end(src, pos):
    """End index of the f-string at pos, or -1. Brace-aware:
    {expr} may contain strings (m["k"]) and nested f-strings."""
    i = pos + 2
    while i < len(src):
        c = src[i]
        if c == '"':
            return i + 1
        if c == '\n':
            return -1
        if c == '\\':
            i += 2
            continue
        if c == '{':
            if src[i + 1:i + 2] == '{':
                i += 2
                continue
            depth, i = 1, i + 1
            while i < len(src) and depth:
                if src[i:i + 2] == 'f"':
                    end = fstring_end(src, i)
                    if end < 0:
                        return -1
                    i = end
                    continue
                if src[i] == '"':
                    i += 1
                    while i < len(src) and src[i] != '"':
                        if src[i] == '\\':
                            i += 1
                        i += 1
                    if i >= len(src):
                        return -1
                    i += 1
                    continue
                if src[i] == '{':
                    depth += 1
                elif src[i] == '}':
                    depth -= 1
                    if not depth:
                        break
                i += 1
            if depth:
                return -1
            i += 1
            continue
        if c == '}' and src[i + 1:i + 2] == '}':
            i += 2
            continue
        i += 1
    return -1

def tokens(src):
    out, pos = [], 0
    while pos < len(src):
        if src[pos:pos + 2] == 'f"':
            end = fstring_end(src, pos)
            if end > 0:
                out.append(('string', src[pos:end]))
                pos = end
                continue
        m = TOKEN.match(src, pos)
        if not m:
            line = src.count('\n', 0, pos) + 1
            col = pos - src.rfind('\n', 0, pos)
            raise ValueError(
                f"unformattable character {src[pos]!r} at {line}:{col}")
        pos = m.end()
        if m.lastgroup != 'ws':
            out.append((m.lastgroup, m.group()))
    return out

def format_src(src):
    # The compiler accepts a UTF-8 BOM; the canonical form has none.
    if src.startswith("\ufeff"):
        src = src[1:]
    # cur is a parts list joined only at flush: appending token
    # by token to a string (and rstrip-ing it per token) is
    # quadratic on one long statement, e.g. a huge list literal
    # on one line. Output is byte-identical to the string form.
    toks = tokens(src)
    lines, cur, depth = [], [], 0
    def flush():
        nonlocal cur
        text = ''.join(cur).strip()
        if text:
            lines.append('    ' * depth + text)
        cur = []
    def trim_end():
        while cur and not cur[-1].strip():
            cur.pop()
        if cur:
            cur[-1] = cur[-1].rstrip()
    for kind, val in toks:
        if kind == 'comment':
            flush(); lines.append('    ' * depth + val); continue
        if val == '}':
            flush(); depth = max(0, depth - 1); cur = ['}']; continue
        if val == '{':
            trim_end()
            cur.append(' {' if cur else '{')
            flush(); depth += 1; continue
        if val == ';':
            trim_end(); cur.append(';'); flush(); continue
        if val in (')', ']', ',', ':', '.'):
            trim_end(); cur.append(val + (' ' if val in ',:' else ''))
            continue
        if val in ('(', '['):
            trim_end(); cur.append(val); continue
        # word-like or operator
        if cur and cur[-1] and cur[-1][-1] not in (' ', '(', '[', '.'):
            cur.append(' ')
        cur.append(val + ' ')
    flush()
    return '\n'.join(lines) + '\n'

def docs(src):
    """Extract leading # comment block + signature per fn."""
    if src.startswith("\ufeff"):
        src = src[1:]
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

def _one_file(name, mode, header):
    """Process one file; header prefixes --docs output when
    several files are given. Returns the per-file exit code."""
    try:
        src = sys.stdin.read() if name == '-' else open(name).read()
    except OSError as e:
        print(f"nod3fmt: cannot read {name}: {e.strerror or e}",
              file=sys.stderr)
        return 2
    except UnicodeDecodeError as e:
        print(f"nod3fmt: {name} is not valid UTF-8: {e}", file=sys.stderr)
        return 2
    if mode == '--docs':
        if header:
            print(f"## {name}")
        for sig, doc in docs(src):
            print(f"- `{sig}`" + (f" — {doc}" if doc else ''))
        return 0
    try:
        formatted = format_src(src)
    except ValueError as e:
        print(f"nod3fmt: {name}: {e}", file=sys.stderr)
        return 2
    if mode in ('--check', '--diff'):
        if formatted == src:
            return 0
        label = '<stdin>' if name == '-' else name
        if mode == '--diff':
            sys.stdout.writelines(difflib.unified_diff(
                src.splitlines(keepends=True),
                formatted.splitlines(keepends=True),
                fromfile=label, tofile=label + ' (canonical)'))
        print(f"nod3fmt: would reformat {label}", file=sys.stderr)
        return 1
    if mode == '--write':
        try:
            with open(name, 'w') as fh:
                fh.write(formatted)
        except OSError as e:
            print(f"nod3fmt: cannot write {name}: {e.strerror or e}",
                  file=sys.stderr)
            return 2
        return 0
    sys.stdout.write(formatted)
    return 0


def main(argv):
    """argv without program name. Returns exit code:
    0 ok/canonical, 1 --check/--diff found changes in some file,
    2 usage/IO/format error. Several files need an explicit mode
    and are all processed (blocco C); one file may print."""
    modes = ('--write', '--check', '--diff', '--docs')
    files, mode = [], None
    for a in argv:
        if a in ('--help', '-h'):
            if len(argv) != 1:
                print(f"nod3fmt: unexpected extra argument with {a}",
                      file=sys.stderr)
                return 2
            print("usage:\n" + USAGE)
            return 0
        if a == '--version':
            if len(argv) != 1:
                print("nod3fmt: unexpected extra argument with --version",
                      file=sys.stderr)
                return 2
            print("nod3fmt (bundled with NOD3; "
                  "'nod3.py --version' for the compiler version)")
            return 0
        if a in modes:
            if mode is not None:
                print(f"nod3fmt: {mode} and {a} are mutually exclusive",
                      file=sys.stderr)
                return 2
            mode = a
        elif a.startswith('-') and a != '-':
            print(f"nod3fmt: unknown option {a!r}\nusage:\n{USAGE}",
                  file=sys.stderr)
            return 2
        else:
            files.append(a)
    if not files:
        print(f"nod3fmt: no file given\nusage:\n{USAGE}",
              file=sys.stderr)
        return 2
    if len(files) > 1 and mode is None:
        print(f"nod3fmt: {len(files)} files need an explicit mode "
              f"(--check/--diff/--write/--docs); printing several "
              f"files to stdout would concatenate them silently\n"
              f"usage:\n{USAGE}", file=sys.stderr)
        return 2
    if mode == '--write' and '-' in files:
        print("nod3fmt: --write cannot be used with stdin ('-')",
              file=sys.stderr)
        return 2
    if files.count('-') > 1:
        print("nod3fmt: stdin ('-') can be read only once",
              file=sys.stderr)
        return 2
    rc = 0
    for name in files:
        one = _one_file(name, mode, header=len(files) > 1)
        # Aggregate: an error (2) dominates a reformat (1).
        rc = max(rc, one)
    return rc


if __name__ == '__main__':
    try:
        raise SystemExit(main(sys.argv[1:]))
    except KeyboardInterrupt:
        print("nod3fmt: interrupted", file=sys.stderr)
        raise SystemExit(130)
    except BrokenPipeError:
        raise SystemExit(1)
