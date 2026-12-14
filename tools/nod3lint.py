#!/usr/bin/env python3
"""nod3lint - minimal, conservative linter for NOD3 (maturita2 E).

    python3 tools/nod3lint.py [--json] [--no-check] [--jobs N]
        [--strict-capabilities] <file-or-dir> [...]

Reuses the real compiler (`nod3c --check`, via a synthetic wrapper
root for library modules, which have no main) and adds static rules
the compiler does not have. Every rule is tuned for precision over
recall: when in doubt it stays silent (shadowing, re-exported
imports, unknown types, params). Measured zero findings on the
maturita gestionale corpus; see bench/maturita2/E.md.

Rules (severity):
  CHECK  error    nod3c --check failed (message from the compiler)
  CAP001 error    capabilities declared but a used category is missing
  CAP002 error    native/graphics used with no capabilities declared
                  (legacy full access never covers those)
  CAP003 warning  --strict-capabilities only: effectful builtins used
                  with no capabilities declaration at all
  UNU001 warning  let/var never read in its function
  UNU002 warning  import never used (root programs only: in a library
                  module an import may be re-exported downstream)
  KEY001 warning  map key read that is a near-miss typo of a key
                  defined in the same file (missing key reads as nil)
  QUA001 retired  len(str) is O(1) on both targets since maturita2
                  (stored-length strings General, length word PE64);
                  the rule fired on a premise that no longer holds
  QUA002 warning  slice(s, i, len(s)) tail copy inside a loop, or
                  s = slice(s, ...) re-slicing inside a loop
  QUA003 warning  string accumulation s = s + ... / s += ... in a loop
                  (repair: push parts, join once)
  QUA004 warning  keys(m) rebuilt inside a loop that never mutates m

Output: `file:line:col: CODE severity: message` + `  repair: ...`.
Exit codes: 0 = no findings, 1 = findings, 2 = usage / unreadable
input. Declared limits: file-local analysis (transitive capability
use is caught by --check, not by CAP rules); known-str tracking is
syntactic (annotation / literal / str-returning call), so QUA rules
miss dynamically-typed strings rather than guess.
"""
from __future__ import annotations

import json
import os
import subprocess
import sys
import threading
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from nod3tools_common import (ROOT, Tok, brace_matches,
                              create_temp_sibling, classify_braces,
                              decode_string, fn_spans, tokenize)

# builtin -> capability categories (LLM_SPEC.md, Capabilities)
CAP_BUILTINS: dict[str, tuple[str, ...]] = {}
for _cat, _names in {
    "file_read": "file_exists read_text try_read_text try_list_dir "
                 "try_stat try_cwd try_read_bytes",
    "file_write": "write_text append_text try_write_text "
                  "try_write_text_atomic try_claim_file_lock "
                  "try_mkdir try_remove_dir try_remove_file try_rename "
                  "try_write_bytes",
    "env": "env try_set_env",
    "process": "try_run getpid",
    "stdin": "read_stdin",
    "network": "try_tcp_connect try_tcp_send try_tcp_recv try_tcp_close "
               "try_tcp_listen try_tcp_accept try_tcp_send_bytes "
               "try_tcp_recv_bytes try_poll try_https_request",
    "graphics": "try_gfx_open try_gfx_draw try_gfx_present "
                "try_gfx_close try_gfx_clipboard",
    "thread": "try_thread_spawn try_thread_join try_thread_cancel "
              "try_thread_channel try_thread_send try_thread_recv "
              "try_thread_close",
}.items():
    for _n in _names.split():
        CAP_BUILTINS[_n] = (_cat,)
CAP_BUILTINS["try_gfx_save"] = ("graphics", "file_write")
CAP_BUILTINS["try_sqlite_open"] = ("file_read", "file_write")
CAP_CATEGORIES = ("file_read", "file_write", "env", "process",
                  "stdin", "network", "native", "graphics", "thread")

STR_RETURNING = {
    "str", "join", "slice", "lower", "trim", "replace", "repeat_str",
    "pad_left", "pad_right", "char_at", "join_str", "format_num",
    "format_grouped", "pad_num", "format_percent", "read_text",
    "read_stdin", "env", "type", "path_join", "path_dirname",
    "path_basename", "path_ext", "path_stem", "to_json", "to_csv",
    "format_iso", "base64_encode", "hex_encode", "sha256", "sha1",
}


@dataclass
class Finding:
    file: str
    line: int
    col: int
    code: str
    severity: str
    message: str
    repair: str

    def render(self) -> str:
        return (f"{self.file}:{self.line}:{self.col}: {self.code} "
                f"{self.severity}: {self.message}\n"
                f"  repair: {self.repair}")


# ---------------------------------------------------------------- imports
@dataclass
class Import:
    line: int
    col: int
    target: str          # module name or path as written
    alias: str | None
    end_idx: int         # token index of ';'


def parse_imports(toks: list[Tok]) -> list[Import]:
    imports = []
    i = 0
    while i < len(toks):
        if toks[i].text in ("import", "graph") and i + 1 < len(toks):
            nxt = toks[i + 1]
            if nxt.kind == "string":
                target = decode_string(nxt.text)
            elif nxt.is_ident:
                target = nxt.text
            else:
                i += 1
                continue
            alias = None
            j = i + 2
            if j + 1 < len(toks) and toks[j].text == "as" \
                    and toks[j + 1].is_ident:
                alias = toks[j + 1].text
                j += 2
            while j < len(toks) and toks[j].text != ";":
                j += 1
            imports.append(Import(toks[i].line, toks[i].col, target,
                                  alias, j))
            i = j
        i += 1
    return imports


def resolve_import(source: Path, target: str) -> Path | None:
    if target.startswith("pkg:"):
        return None
    # Mirror the compiler (verified empirically): a short import
    # resolves <importer>/std/<name>.n3 BEFORE $NOD3_HOME/std, and
    # a quoted path is importer-relative with a std/-component
    # fallback to the real std dir. The old order read the wrong
    # module when a project shadowed a std name locally.
    candidates = []
    if "/" in target or target.endswith(".n3"):
        candidates.append(source.parent / target)
        parts = target.split("/")
        if "std" in parts:
            candidates.append(
                ROOT / "std" / "/".join(parts[parts.index("std") + 1:]))
    else:
        candidates += [source.parent / "std" / f"{target}.n3",
                       ROOT / "std" / f"{target}.n3"]
    for c in candidates:
        if c.is_file():
            return c.resolve()
    return None


_PROVIDED_CACHE: dict[Path, set[str]] = {}


def provided_names(path: Path, seen: set[Path] | None = None) -> set[str]:
    """Top-level fn/type names a module provides, transitively."""
    if seen is None and path in _PROVIDED_CACHE:
        return _PROVIDED_CACHE[path]
    top = seen is None
    seen = seen if seen is not None else set()
    if path in seen or len(seen) > 64:
        return set()
    seen.add(path)
    try:
        toks = tokenize(path.read_text(encoding="utf-8", errors="replace"))
    except OSError:
        return set()
    names: set[str] = set()
    depth = 0
    for i, t in enumerate(toks):
        if t.text == "{":
            depth += 1
        elif t.text == "}":
            depth -= 1
        elif depth == 0 and t.text in ("fn", "type") \
                and i + 1 < len(toks) and toks[i + 1].is_ident:
            names.add(toks[i + 1].text)
    for imp in parse_imports(toks):
        sub = resolve_import(path, imp.target)
        if sub is not None and imp.alias is None:
            names |= provided_names(sub, seen)
    if top:
        _PROVIDED_CACHE[path] = names
    return names


def is_root_program(toks: list[Tok]) -> bool:
    """True if the file has fn main or script-mode statements."""
    depth = 0
    i = 0
    while i < len(toks):
        t = toks[i]
        if t.text == "{":
            depth += 1
        elif t.text == "}":
            depth -= 1
        elif depth == 0:
            if t.text == "fn" and i + 1 < len(toks) \
                    and toks[i + 1].text == "main":
                return True
            if t.text in ("let", "var", "if", "while", "for", "return"):
                return True
            if t.is_ident and i + 1 < len(toks) \
                    and toks[i + 1].text in ("(", "=", "+=", "-=", "*=",
                                             "/=", "%=", "[", ".") \
                    and not (i > 0 and toks[i - 1].text
                             in ("fn", "type", "as", "native")):
                return True
        i += 1
    return False


# ------------------------------------------------------------------- check
def run_check(path: Path, toks: list[Tok]) -> Finding | None:
    """nod3c --check; library modules get a synthetic wrapper root."""
    nod3c = ROOT / "build_general" / ("nod3c.exe" if os.name == "nt"
                                      else "nod3c")
    env = {**os.environ, "NOD3_HOME": str(ROOT)}
    if not nod3c.exists():
        proc = subprocess.run(
            [sys.executable, str(ROOT / "tools" / "nod3.py"),
             "check", str(path)],
            capture_output=True, text=True, env=env)
        if proc.returncode == 0:
            return None
        msg = (proc.stderr or proc.stdout).strip().splitlines()
        return Finding(str(path), 1, 1, "CHECK", "error",
                       msg[0] if msg else "check failed",
                       "fix the compiler error above, then re-lint")
    target = path
    wrapper: Path | None = None
    if not is_root_program(toks):
        # O_EXCL temp sibling: --jobs lints concurrently, and a
        # planted symlink at a predictable name must not redirect
        # the wrapper write onto another file.
        wrapper = create_temp_sibling(path.parent, ".nod3lint-")
        try:
            if wrapper is None:
                raise OSError("directory not writable")
            # Escape the filename: a crafted name containing '";'
            # injected arbitrary declarations into the wrapper and
            # made lint check a different (benign) file instead --
            # a false green for the broken library module.
            esc_name = (path.name.replace("\\", "\\\\")
                        .replace('"', '\\"')
                        .replace("\n", "\\n").replace("\r", "\\r")
                        .replace("\t", "\\t"))
            wrapper.write_text(
                f'import "{esc_name}";\n'
                'capabilities file_read ".", file_write ".", env, '
                'process, stdin, network, native, graphics;\n'
                'fn main() { return 0; }\n', encoding="utf-8")
            target = wrapper
        except OSError:
            wrapper = None     # read-only dir: static rules only
    try:
        proc = subprocess.run([str(nod3c), "--check", str(target)],
                              capture_output=True, text=True, env=env)
    finally:
        if wrapper is not None:
            wrapper.unlink(missing_ok=True)
    if proc.returncode == 0:
        return None
    raw = (proc.stderr or proc.stdout).strip()
    line, col, message = 1, 1, raw.splitlines()[0] if raw else "check failed"
    # "[NOD3 General] ERROR path:line:col: msg near 'tok'"
    import re
    m = re.search(r"ERROR\s+(.+?):(\d+):(\d+):\s*(.*)", raw)
    if m:
        line, col, message = int(m.group(2)), int(m.group(3)), m.group(4)
        if wrapper is not None and Path(m.group(1)).name == wrapper.name:
            line, col = 1, 1
            message += " (via library wrapper)"
    return Finding(str(path), line, col, "CHECK", "error", message,
                   "fix the compiler error, then re-lint")


# ------------------------------------------------------------------- rules
def lint_file(path: Path, do_check: bool = True,
              strict_capabilities: bool = False) -> list[Finding]:
    source = path.read_text(encoding="utf-8", errors="replace")
    toks = tokenize(source)
    findings: list[Finding] = []
    fname = str(path)
    if do_check:
        chk = run_check(path, toks)
        if chk is not None:
            findings.append(chk)
    if is_root_program(toks):
        # Capabilities are declared by the root file and cover its
        # imports; linting a library module alone cannot judge them
        # (the root's --check enforces the transitive use).
        findings += rule_capabilities(fname, toks, strict_capabilities)
    findings += rule_unused(fname, path, toks)
    findings += rule_key_typo(fname, toks)
    findings += rule_quadratic(fname, toks)
    findings.sort(key=lambda f: (f.line, f.col, f.code))
    return findings


def rule_capabilities(fname: str, toks: list[Tok],
                      strict: bool) -> list[Finding]:
    declared: set[str] | None = None
    decl_line = 1
    for i, t in enumerate(toks):
        if t.text == "capabilities":
            declared = set()
            decl_line = t.line
            j = i + 1
            while j < len(toks) and toks[j].text != ";":
                if toks[j].text in CAP_CATEGORIES:
                    declared.add(toks[j].text)
                j += 1
            break
    # Names bound locally (let/var/params) per fn span, plus script
    # top level: calling one is not calling the builtin.
    spans = fn_spans(toks)
    bound: list[tuple[int, str, int]] = []  # (scope, name, decl idx)
    for i, t in enumerate(toks):
        if t.text in ("let", "var") and i + 1 < len(toks) \
                and toks[i + 1].is_ident:
            bound.append((_scope_of(spans, i), toks[i + 1].text, i))
        elif t.text == "fn":
            j = i + 1
            if j < len(toks) and toks[j].is_ident:
                j += 1
            if j < len(toks) and toks[j].text == "(":
                depth, expect = 0, True
                while j < len(toks):
                    if toks[j].text == "(":
                        depth += 1
                    elif toks[j].text == ")":
                        depth -= 1
                        if depth == 0:
                            break
                    elif depth == 1 and expect and toks[j].is_ident:
                        bound.append((_scope_of(spans, j), toks[j].text, j))
                        expect = False
                    elif depth == 1 and toks[j].text == ",":
                        expect = True
                    j += 1

    def shadowed(idx: int, name: str) -> bool:
        scope = _scope_of(spans, idx)
        return any(n == name and d < idx and s_ in (scope, -1)
                   for s_, n, d in bound)

    used: dict[str, Tok] = {}      # category -> first use token
    for i, t in enumerate(toks):
        if t.text == "native" and i + 1 < len(toks) \
                and toks[i + 1].text == "fn":
            used.setdefault("native", t)
        if t.is_ident and t.text in CAP_BUILTINS \
                and i + 1 < len(toks) and toks[i + 1].text == "(" \
                and not shadowed(i, t.text):
            for cat in CAP_BUILTINS[t.text]:
                used.setdefault(cat, t)
    findings = []
    if declared is not None:
        for cat, tok in sorted(used.items()):
            if cat not in declared:
                root = ' "."' if cat in ("file_read", "file_write") else ""
                findings.append(Finding(
                    fname, tok.line, tok.col, "CAP001", "error",
                    f"capability '{cat}' used here but not declared",
                    f"add {cat}{root} to the capabilities declaration "
                    f"at line {decl_line}"))
    else:
        for cat in ("native", "graphics", "thread"):
            if cat in used:
                tok = used[cat]
                findings.append(Finding(
                    fname, tok.line, tok.col, "CAP002", "error",
                    f"'{cat}' used with no capabilities declaration "
                    f"(legacy access never covers it)",
                    f"declare capabilities after the imports, "
                    f"including {cat}"))
        if strict and used:
            cats = [c for c in CAP_CATEGORIES if c in used]
            decl = ", ".join(
                c + (' "."' if c in ("file_read", "file_write") else "")
                for c in cats)
            tok = min(used.values(), key=lambda t: t.start)
            findings.append(Finding(
                fname, tok.line, tok.col, "CAP003", "warning",
                "effectful builtins used with no capabilities "
                "declaration (legacy full access)",
                f"declare: capabilities {decl};"))
    return findings


def _scope_of(spans: list[tuple[int, int]], idx: int) -> int:
    """Innermost fn span id containing token idx, else -1 (root)."""
    best, best_size = -1, None
    for sid, (a, b) in enumerate(spans):
        if a < idx < b and (best_size is None or b - a < best_size):
            best, best_size = sid, b - a
    return best


def rule_unused(fname: str, path: Path, toks: list[Tok]) -> list[Finding]:
    findings = []
    spans = fn_spans(toks)
    decl_sites: set[int] = set()
    decls: list[tuple[str, Tok, int, bool, int]] = []  # name, tok, scope, has_call, idx
    for i, t in enumerate(toks):
        if t.text in ("let", "var") and i + 1 < len(toks) \
                and toks[i + 1].is_ident:
            decl_sites.add(i + 1)
            # initializer contains a call? (repair wording only)
            has_call = False
            j, depth = i + 2, 0
            while j < len(toks):
                if toks[j].text in ("(", "[", "{"):
                    depth += 1
                elif toks[j].text in (")", "]", "}"):
                    if depth == 0:
                        break
                    depth -= 1
                elif toks[j].text == ";" and depth == 0:
                    break
                elif toks[j].is_ident and j + 1 < len(toks) \
                        and toks[j + 1].text == "(":
                    has_call = True
                j += 1
            decls.append((toks[i + 1].text, toks[i + 1],
                          _scope_of(spans, i), has_call, i + 1))
        elif t.text == "for":
            j = i + 1
            while j < len(toks) and toks[j].text != "in":
                if toks[j].is_ident:
                    decl_sites.add(j)
                    decls.append((toks[j].text, toks[j],
                                  _scope_of(spans, i), False, j))
                j += 1
    reads: set[tuple[int, str]] = set()   # (scope, name) read somewhere
    read_names: set[str] = set()
    read_pos: list[tuple[int, str]] = []  # (token idx, name)
    for i, t in enumerate(toks):
        if not t.is_ident or i in decl_sites:
            continue
        prev = toks[i - 1] if i > 0 else None
        nxt = toks[i + 1] if i + 1 < len(toks) else None
        if prev is not None and prev.text == ".":
            continue                      # field name
        if prev is not None and prev.text == "->":
            continue                      # return type annotation
        if prev is not None and prev.text == ":" and i > 1 \
                and toks[i - 2].is_ident:
            continue      # annotation `x: T` (map values follow a
                          # string key, so they still count as reads)
        if prev is not None and prev.text in ("fn", "type", "as"):
            continue                      # declaration name / alias
        if nxt is not None and nxt.text == "=":
            continue                      # pure write, not a read
        if nxt is not None and nxt.text == ":" and prev is not None \
                and prev.text in ("{", ",", ";"):
            continue                      # type field name
        reads.add((_scope_of(spans, i), t.text))
        read_names.add(t.text)
        read_pos.append((i, t.text))
    # A name declared more than once in a scope (shadowing in nested
    # blocks) is only flagged if it is never read at all in that
    # scope: precision over recall.
    for name, tok, scope, has_call, decl_idx in decls:
        if name.startswith("_"):
            continue
        if (scope, name) in reads:
            continue
        if scope == -1 and name in read_names:
            continue                      # script var read inside a fn
        # Capture: a read inside a lambda nested in the declaring
        # scope reads this binding (web handlers, task steps).
        # Shadowing may suppress a true positive: precision first.
        lo, hi = spans[scope] if scope >= 0 else (0, len(toks))
        if any(n == name and decl_idx < i < hi for i, n in read_pos):
            continue
        repair = ("remove the binding; keep the call as a statement "
                  "if its effect is needed" if has_call else
                  "remove the declaration, or prefix the name with _ "
                  "if it is intentionally unused")
        findings.append(Finding(
            fname, tok.line, tok.col, "UNU001", "warning",
            f"'{name}' is declared but never read", repair))
    # Unused imports: root programs only (libraries re-export).
    if is_root_program(toks):
        used_names = {t.text for i, t in enumerate(toks)
                      if t.is_ident and i not in decl_sites}
        for imp in parse_imports(toks):
            if imp.alias is not None:
                if imp.alias not in used_names:
                    findings.append(Finding(
                        fname, imp.line, imp.col, "UNU002", "warning",
                        f"import alias '{imp.alias}' is never used",
                        "remove the import"))
                continue
            target = resolve_import(path, imp.target)
            if target is None:
                continue                  # pkg:/unresolvable: stay silent
            names = provided_names(target)
            if names and not (names & used_names):
                findings.append(Finding(
                    fname, imp.line, imp.col, "UNU002", "warning",
                    f"import \"{imp.target}\" provides "
                    f"{len(names)} names, none used in this file",
                    "remove the import"))
    return findings


def _edit1(a: str, b: str) -> bool:
    """True if a and b differ by one edit or one transposition."""
    if a == b:
        return False
    la, lb = len(a), len(b)
    if abs(la - lb) > 1:
        return False
    if la == lb:
        diff = [i for i in range(la) if a[i] != b[i]]
        if len(diff) == 1:
            return True
        if len(diff) == 2:
            i, j = diff
            return j == i + 1 and a[i] == b[j] and a[j] == b[i]
        return False
    if la > lb:
        a, b, la, lb = b, a, lb, la
    i = j = 0
    skipped = False
    while i < la and j < lb:
        if a[i] == b[j]:
            i += 1
            j += 1
        elif not skipped:
            skipped = True
            j += 1
        else:
            return False
    return True


def rule_key_typo(fname: str, toks: list[Tok]) -> list[Finding]:
    defined: set[str] = set()
    reads: list[tuple[str, Tok]] = []
    for i, t in enumerate(toks):
        if t.kind != "string":
            continue
        key = decode_string(t.text)
        prev = toks[i - 1] if i > 0 else None
        nxt = toks[i + 1] if i + 1 < len(toks) else None
        prev2 = toks[i - 2] if i > 1 else None
        if nxt is not None and nxt.text == ":":
            defined.add(key)                      # map literal key
        elif prev is not None and prev.text == "[" \
                and nxt is not None and nxt.text == "]":
            after = toks[i + 2] if i + 2 < len(toks) else None
            if after is not None and after.text in ("=", "+=", "-=",
                                                    "*=", "/=", "%="):
                defined.add(key)                  # m["k"] = v
            else:
                reads.append((key, t))            # m["k"]
        elif prev is not None and prev.text == "," and prev2 is not None \
                and prev2.is_ident:
            # set(m, "k", v) defines; get/has(m, "k") reads. The call
            # name is two tokens before the map argument at best;
            # scan back to the enclosing '('.
            j, depth, call = i - 1, 0, None
            while j >= 0:
                if toks[j].text in (")", "]", "}"):
                    depth += 1
                elif toks[j].text in ("(", "[", "{"):
                    if depth == 0:
                        if toks[j].text == "(" and j > 0 \
                                and toks[j - 1].is_ident:
                            call = toks[j - 1].text
                        break
                    depth -= 1
                j -= 1
            if call == "set":
                defined.add(key)
            elif call in ("get", "has"):
                reads.append((key, t))
    # Only keys defined in this file are candidates. Adding the
    # result-map schema (ok/value/error) was measured to false-fire
    # on legitimate nested keys (web_app.n3 reads ["errors"] next to
    # ["error"]); a pure plural difference is likewise legitimate.
    candidates = set(defined)
    read_counts: dict[str, int] = {}
    for key, _ in reads:
        read_counts[key] = read_counts.get(key, 0) + 1
    findings = []
    for key, tok in reads:
        if key in defined or read_counts[key] != 1 or len(key) < 3:
            continue
        near = sorted(c for c in candidates
                      if c != key and _edit1(key, c)
                      and key != c + "s" and c != key + "s")
        if near:
            findings.append(Finding(
                fname, tok.line, tok.col, "KEY001", "warning",
                f"map key \"{key}\" is never defined in this file; "
                f"missing keys read as nil",
                f"did you mean \"{near[0]}\"?"))
    return findings


def _known_str_vars(toks: list[Tok],
                    spans: list[tuple[int, int]]) -> set[tuple[int, str]]:
    """(scope, name) pairs syntactically known to hold a str.

    Scope-aware so a `s: str` parameter in one function does not
    make every `s` in the file a string. A name also seen with a
    non-str annotation/literal in the same scope is dropped:
    precision over recall."""
    str_scopes: set[tuple[int, str]] = set()
    other_scopes: set[tuple[int, str]] = set()
    # parameter annotations belong to the fn body scope that follows
    span_by_open = {a: sid for sid, (a, b) in enumerate(spans)}
    param_scope: dict[int, int] = {}
    for i, t in enumerate(toks):
        if t.text != "fn":
            continue
        j = i + 1
        if j < len(toks) and toks[j].is_ident:
            j += 1
        if j >= len(toks) or toks[j].text != "(":
            continue
        depth, k = 0, j
        while k < len(toks):
            if toks[k].text == "(":
                depth += 1
            elif toks[k].text == ")":
                depth -= 1
                if depth == 0:
                    break
            k += 1
        body = k + 1
        if body + 1 < len(toks) and toks[body].text == "->":
            body += 2
        if body < len(toks) and toks[body].text == "{" \
                and body in span_by_open:
            for p in range(j, k):
                param_scope[p] = span_by_open[body]
    for i, t in enumerate(toks):
        if not t.is_ident:
            continue
        scope = param_scope.get(i, _scope_of(spans, i))
        if i + 2 < len(toks) and toks[i + 1].text == ":" \
                and toks[i + 2].is_ident or (
                i + 2 < len(toks) and toks[i + 1].text == ":"
                and toks[i + 2].text in ("str", "int", "num", "bool",
                                         "list", "map", "fn", "nil",
                                         "any")):
            if toks[i + 2].text == "str":
                str_scopes.add((scope, t.text))
            else:
                other_scopes.add((scope, t.text))
        if i + 2 < len(toks) and toks[i + 1].text == "=":
            rhs = toks[i + 2]
            if rhs.kind == "string" or (
                    rhs.is_ident and rhs.text in STR_RETURNING
                    and i + 3 < len(toks) and toks[i + 3].text == "("):
                str_scopes.add((scope, t.text))
            elif rhs.text in ("[", "{") or rhs.kind == "number" \
                    or rhs.text in ("true", "false", "nil"):
                other_scopes.add((scope, t.text))
    return str_scopes - other_scopes


def rule_quadratic(fname: str, toks: list[Tok]) -> list[Finding]:
    """Known quadratic patterns, high precision only.

    len(str)/slice copy O(n) bytes (runtime strings carry no stored
    length), so the pattern is only flagged when the loop actually
    iterates over that same string (while i < len(s), for c in
    chars(s)): len(short_arg) inside an unrelated loop is bounded
    and stays silent. String accumulation is flagged in the same
    per-character loops; building a report line per row is common
    and bounded by the row count, so it is not flagged."""
    findings = []
    match = brace_matches(toks)
    kinds = classify_braces(toks)
    spans = fn_spans(toks)
    known_str = _known_str_vars(toks, spans)

    def is_str(idx: int, name: str) -> bool:
        return (_scope_of(spans, idx), name) in known_str \
            or (-1, name) in known_str

    # Loop spans: (kind, header_start, body_open, body_close)
    loops: list[tuple[str, int, int, int]] = []
    for i, t in enumerate(toks):
        if t.text not in ("while", "for"):
            continue
        j, depth = i + 1, 0
        while j < len(toks):
            if toks[j].text in ("(", "["):
                depth += 1
            elif toks[j].text in (")", "]"):
                depth -= 1
            elif toks[j].text == "{" and depth == 0 \
                    and kinds.get(j) == "block":
                if j in match:
                    loops.append((t.text, i, j, match[j]))
                break
            elif toks[j].text == ";" and depth == 0:
                break
            j += 1
    if not loops:
        return findings

    def containing(idx: int):
        return [lp for lp in loops if lp[1] <= idx <= lp[3]]

    def header_mentions(lp, name: str) -> bool:
        return any(toks[k].text == name for k in range(lp[1], lp[2]))

    def assigned_in_loop(name: str) -> bool:
        for _kind, _a, b, c in loops:
            for k in range(b, c):
                if toks[k].text == name and k + 1 < len(toks) \
                        and toks[k + 1].text in ("=", "+=", "-=", "*=",
                                                 "/=", "%=") \
                        and not (k > 0 and toks[k - 1].text == "."):
                    return True
        return False

    for i, t in enumerate(toks):
        if not t.is_ident or i + 1 >= len(toks) or toks[i + 1].text != "(":
            continue
        arg = toks[i + 2] if i + 2 < len(toks) else None
        if arg is None or not arg.is_ident:
            continue
        lps = containing(i)
        if not lps:
            continue
        if t.text == "slice" and any(lp[2] <= i for lp in lps):
            reslice = i >= 2 and toks[i - 1].text == "=" \
                and toks[i - 2].text == arg.text
            tail = False
            j, depth, commas = i + 2, 0, 0
            while j < len(toks):
                if toks[j].text in ("(", "[", "{"):
                    depth += 1
                elif toks[j].text in (")", "]", "}"):
                    if depth == 0:
                        break
                    depth -= 1
                elif toks[j].text == "," and depth == 0:
                    commas += 1
                    if commas == 2 and j + 4 < len(toks) \
                            and toks[j + 1].text == "len" \
                            and toks[j + 2].text == "(" \
                            and toks[j + 3].text == arg.text \
                            and toks[j + 4].text == ")":
                        tail = True
                j += 1
            if reslice or (tail and any(header_mentions(lp, arg.text)
                                        for lp in lps)):
                findings.append(Finding(
                    fname, t.line, t.col, "QUA002", "warning",
                    f"slice({arg.text}, ...) inside a loop copies "
                    f"the tail every iteration: quadratic",
                    "keep an index into the string and slice once, "
                    "or iterate chars(...)"))
        elif t.text == "keys" and any(lp[2] <= i for lp in lps) \
                and not assigned_in_loop(arg.text):
            mutated = any(
                toks[k].text == "set" and k + 2 < len(toks)
                and toks[k + 2].text == arg.text
                for _kind, _a, b, c in loops for k in range(b, c))
            if not mutated:
                findings.append(Finding(
                    fname, t.line, t.col, "QUA004", "warning",
                    f"keys({arg.text}) rebuilt inside a loop that "
                    f"never mutates {arg.text}",
                    f"cache it before the loop: "
                    f"let ks = keys({arg.text});"))
    # Per-character string accumulation: s = s + ... / s += ... in a
    # loop whose header scans a string (len(...) / chars(...)).
    for i, t in enumerate(toks):
        if not t.is_ident or not is_str(i, t.text):
            continue
        if i > 0 and toks[i - 1].text == ".":
            continue
        lps = [lp for lp in containing(i) if lp[2] <= i and any(
            toks[k].text in ("len", "chars")
            for k in range(lp[1], lp[2]))]
        if not lps:
            continue
        nxt = toks[i + 1] if i + 1 < len(toks) else None
        if nxt is not None and nxt.text == "+=":
            findings.append(Finding(
                fname, t.line, t.col, "QUA003", "warning",
                f"string accumulation '{t.text} +=' in a "
                f"per-character loop copies the whole string every "
                f"iteration: quadratic",
                "push parts into a list and join(parts, \"\") once"))
        elif nxt is not None and nxt.text == "=" and i + 3 < len(toks) \
                and toks[i + 2].text == t.text and toks[i + 3].text == "+":
            findings.append(Finding(
                fname, t.line, t.col, "QUA003", "warning",
                f"string accumulation '{t.text} = {t.text} + ...' "
                f"in a per-character loop copies the whole string "
                f"every iteration: quadratic",
                "push parts into a list and join(parts, \"\") once"))
    return findings


def main(argv: list[str]) -> int:
    args = argv[1:]
    as_json = do_check = strict = False
    do_check = True
    jobs = 1
    paths: list[Path] = []
    i = 0
    while i < len(args):
        a = args[i]
        i += 1
        if a == "--json":
            as_json = True
        elif a == "--no-check":
            do_check = False
        elif a in ("--jobs", "-j"):
            if i >= len(args):
                print("nod3lint: --jobs needs a count", file=sys.stderr)
                return 2
            try:
                jobs = int(args[i])
            except ValueError:
                print(f"nod3lint: invalid --jobs {args[i]!r}",
                      file=sys.stderr)
                return 2
            i += 1
            if jobs < 1 or jobs > 64:
                print("nod3lint: --jobs must be in 1..64",
                      file=sys.stderr)
                return 2
        elif a == "--strict-capabilities":
            strict = True
        elif a in ("--help", "-h"):
            print(__doc__.strip())
            return 0
        elif a.startswith("-"):
            print(f"nod3lint: unknown option {a!r}", file=sys.stderr)
            return 2
        else:
            paths.append(Path(a))
    if not paths:
        print("nod3lint: no input files (try --help)", file=sys.stderr)
        return 2
    files: list[Path] = []
    for p in paths:
        if p.is_dir():
            files += sorted(p.rglob("*.n3"))
        elif p.is_file():
            files.append(p)
        else:
            print(f"nod3lint: not found: {p}", file=sys.stderr)
            return 2
    if not files:
        print("nod3lint: no .n3 files found", file=sys.stderr)
        return 2
    # --jobs>1: files lint concurrently (the --check subprocess
    # dominates); findings stay in file order, byte-identical to
    # the sequential run.
    all_findings: list[Finding] = []
    try:
        if jobs > 1 and len(files) > 1:
            from concurrent.futures import ThreadPoolExecutor
            with ThreadPoolExecutor(max_workers=jobs) as pool:
                per_file = list(pool.map(
                    lambda f: lint_file(f, do_check, strict), files))
            for findings in per_file:
                all_findings += findings
        else:
            for f in files:
                all_findings += lint_file(f, do_check, strict)
    except OSError as e:
        print(f"nod3lint: cannot read {e.filename}: {e.strerror}",
              file=sys.stderr)
        return 2
    if as_json:
        print(json.dumps([f.__dict__ for f in all_findings], indent=1))
    else:
        for f in all_findings:
            print(f.render())
        print(f"nod3lint: {len(all_findings)} finding(s) in "
              f"{len(files)} file(s)", file=sys.stderr)
    return 1 if all_findings else 0


if __name__ == "__main__":
    try:
        raise SystemExit(main(sys.argv))
    except KeyboardInterrupt:
        raise SystemExit(130)
