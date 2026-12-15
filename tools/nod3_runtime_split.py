#!/usr/bin/env python3
"""Runtime split-TU transformer: declarations header + implementation TU.

The General runtime ships as one header (include/nod3_general_runtime.h)
plus capability pack headers, all `static`, included in every generated
program TU. That makes every program compile re-optimise the whole
runtime (the PCH in tools/nod3.py only skips parsing). This module
derives, mechanically from those canonical headers, the two halves of
a split translation unit:

  * a declarations-only header (include/nod3_general_runtime_decls.h,
    checked in): system includes, macros, types, prototypes for every
    non-inline runtime/pack function, `extern` declarations for every
    runtime state variable (TLS included), and the bodies of the
    `static inline` / N3G_HOT helpers only. Those helpers are the hot
    per-statement surface; keeping them inline in the program TU is
    what preserves plain-mode speed, and they operate on the extern
    state, so there is exactly one copy of every piece of runtime
    state (allocator, GC, thread slots, gfx/sqlite tables, ...),
    owned by the runtime object.
  * an implementation TU (generated into the build cache by
    tools/nod3.py, never checked in): the same headers inlined in
    pack order with top-level `static` removed from function/variable
    definitions, so one cached runtime object per pack combination +
    compiler + flags links against every program TU. Macro-generated
    internal definitions (array SIMD clones) stay `static` inside the
    implementation TU: only it calls them.

Semantics are the plain single-TU semantics: same code, same state,
same pack defines selecting the same conditional sections in both
halves. Anything the transformer cannot classify with certainty
(unknown top-level macro invocation, unbalanced braces, a
`static inline` body with a function-local `static` that would split
state across TUs) raises SplitError and the caller falls back to the
plain compile; it never guesses.

Regenerate the checked-in declarations header after editing any
runtime/pack header:

    python3 tools/nod3_runtime_split.py --write

tests/check_consistency.py regenerates in memory and fails on drift.
"""
from __future__ import annotations

import bisect
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DECLS_NAME = "nod3_general_runtime_decls.h"
# Top-level macro invocations that generate internal-only definitions
# (array kernels, WASI thread stubs): kept in the implementation TU,
# dropped from declarations (the program TU never names them; the
# builtin dispatch inside the runtime object does).
INVOCATION_MACROS = {"N3G_ARR_BIN", "N3G_ARR_SCAL", "N3G_ARR_WRAP",
                     "N3G_THREAD_UNAVAILABLE1", "N3G_THREAD_UNAVAILABLE2",
                     "N3G_THREAD_UNAVAILABLE3"}
# Attribute macros prefixing a definition on the next line(s).
PREFIX_MACROS = {"N3G_ARR_TARGET", "N3G_ARR_TARGET_NOFMA"}


class SplitError(Exception):
    pass


# One token scan blanks comments/strings/chars. The regex form
# is byte-identical to a char-by-char scan (verified against the
# previous implementation on every header plus fuzzed edge
# cases: unterminated block comment/string/char, backslash at
# EOF, backslash-newline inside a string, quotes inside
# comments) and ~5-9x faster: generate() runs on every cold
# split build, where the old Python char loops over ~640 KB of
# headers cost ~0.7 s serial before the parallel TU compiles.
_TOKEN_RE = re.compile(r"""
    /\*.*?(?:\*/|\Z)          # block comment (unterminated: EOF)
  | //[^\n]*                  # line comment
  | "(?:\\[\s\S]|\\\Z|[^"\\\n])*(?:"|\Z|(?=\n))
  | '(?:\\[\s\S]|\\\Z|[^'\\\n])*(?:'|\Z|(?=\n))
""", re.VERBOSE | re.DOTALL)
_NON_NEWLINE_RE = re.compile(r"[^\n]")


def _blank(match: "re.Match[str]") -> str:
    return _NON_NEWLINE_RE.sub(" ", match.group())


def _mask(text: str) -> str:
    """Blank comments/strings/chars, preserving length and newlines,
    so structural scans never see braces inside literals."""
    return _TOKEN_RE.sub(_blank, text)


def _clean_comments(text: str) -> str:
    """Blank comments only (strings kept), preserving newlines.
    Comments between chunks are dropped with the gaps; a comment
    starting inside a directive/chunk must not leak its continuation
    lines into the output as code."""
    return _TOKEN_RE.sub(
        lambda m: _blank(m) if m.group().startswith("/") else m.group(),
        text)


def _chunks(text: str, where: str, masked: str | None = None):
    """Yield (kind, start, end) top-level chunks of one header.
    kind is 'directive' or 'code'. Conditional branches inside a
    chunk may open/close braces asymmetrically (the thread worker's
    Win32/POSIX signatures, `if (x) {` in both branches): brace and
    paren depth reset to the #if snapshot at #else/#elif."""
    m = _mask(text) if masked is None else masked
    n = len(text)
    i = 0
    while i < n:
        while i < n and m[i] in " \t\r\n":
            i += 1
        if i >= n:
            break
        start = i
        line_start = m.rfind("\n", 0, i) + 1
        if m[i] == "#" and m[line_start:i].strip() == "":
            j = i
            while True:
                e = m.find("\n", j)
                if e < 0:
                    e = n
                if e > j and m[e - 1] == "\\" and e < n:
                    j = e + 1
                    continue
                break
            yield ("directive", start, e)
            i = e
            continue
        depth = paren = 0
        saw_brace = False
        cond_stack: list[tuple[int, int]] = []
        j = i
        while j < n:
            c = m[j]
            if c == "#" and (j == 0 or m[j - 1] == "\n"):
                e = m.find("\n", j)
                if e < 0:
                    e = n
                directive = m[j:e].strip()
                # Skip macro-definition continuations too: their
                # braces are macro body, not code structure.
                while e > j and m[e - 1] == "\\" and e < n:
                    e2 = m.find("\n", e + 1)
                    e = n if e2 < 0 else e2
                word = (directive[1:].lstrip().split(None, 1)[0]
                        if len(directive) > 1 else "")
                if word in ("if", "ifdef", "ifndef"):
                    cond_stack.append((depth, paren))
                elif word in ("else", "elif") and cond_stack:
                    depth, paren = cond_stack[-1]
                elif word == "endif" and cond_stack:
                    cond_stack.pop()
                j = e
                continue
            if c == "{":
                depth += 1
                saw_brace = True
            elif c == "}":
                depth -= 1
                if depth < 0:
                    raise SplitError(f"{where}: unbalanced '}}' at "
                                     f"line {text.count(chr(10), 0, j) + 1}")
                if depth == 0 and saw_brace:
                    # A function definition ends at '}'. Type
                    # definitions (typedef/struct/enum/union, incl.
                    # `static struct {...} table[N];`) and brace
                    # initializers continue to the ';'.
                    head = m[start:j]
                    first_brace = head.find("{")
                    if re.match(r"\s*(typedef|struct|enum|union)\b", head) \
                            or re.match(r"\s*static\s+(struct|enum|union)\b",
                                        head) \
                            or (first_brace > 0
                                and "=" in head[:first_brace]):
                        pass  # keep scanning to ';' at depth 0
                    else:
                        j += 1
                        break
            elif c == "(":
                paren += 1
            elif c == ")":
                paren -= 1
            elif c == ";" and depth == 0 and paren == 0:
                j += 1
                break
            elif c == "\n" and depth == 0 and paren == 0 and not saw_brace:
                seg = m[start:j].strip()
                mm = re.match(r"^([A-Z][A-Z0-9_]*)\s*\(", seg)
                if mm and seg.endswith(")") and "=" not in seg:
                    if mm.group(1) in INVOCATION_MACROS:
                        break
                    if mm.group(1) not in PREFIX_MACROS:
                        raise SplitError(
                            f"{where}: unknown top-level macro invocation "
                            f"{mm.group(1)} (line "
                            f"{text.count(chr(10), 0, start) + 1}); "
                            "classify it in nod3_runtime_split.py or "
                            "the split falls back to plain")
            j += 1
        else:
            raise SplitError(f"{where}: unterminated chunk at line "
                             f"{text.count(chr(10), 0, start) + 1}: "
                             f"{m[start:start + 80]!r}")
        yield ("code", start, j)
        i = j


def _strip_static(masked: str, orig: str, all_: bool = False) -> str:
    """Blank standalone `static` token(s); positions align between
    the masked scan text and the output text."""
    out = list(orig)
    for mm in re.finditer(r"\bstatic\b", masked):
        for k in range(mm.start(), mm.end()):
            out[k] = " "
        if not all_:
            break
    return "".join(out)


def _split_declarators(masked: str, orig: str):
    parts = []
    depth = paren = brack = 0
    last = 0
    for i, c in enumerate(masked):
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
        elif c == "(":
            paren += 1
        elif c == ")":
            paren -= 1
        elif c == "[":
            brack += 1
        elif c == "]":
            brack -= 1
        elif c == "," and depth == 0 and paren == 0 and brack == 0:
            parts.append((masked[last:i], orig[last:i]))
            last = i + 1
    parts.append((masked[last:], orig[last:]))
    return parts


def _cut_initializer(masked: str, orig: str) -> str:
    depth = paren = brack = 0
    for i, c in enumerate(masked):
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
        elif c == "(":
            paren += 1
        elif c == ")":
            paren -= 1
        elif c == "[":
            brack += 1
        elif c == "]":
            brack -= 1
        elif c == "=" and depth == 0 and paren == 0 and brack == 0:
            return orig[:i].rstrip()
    return orig.rstrip()


class _Gen:
    def __init__(self, include_dir: Path):
        self.include_dir = include_dir
        self.decl: list[str] = []
        self.impl: list[str] = []
        self.stats: dict[str, int] = {}

    def _count(self, kind: str):
        self.stats[kind] = self.stats.get(kind, 0) + 1

    def _emit_impl(self, path: Path, line: int, text: str):
        # #line back to the canonical header: a runtime-object
        # compile error must name the real source, not the cache TU.
        self.impl.append(f'#line {line} "{path.name}"\n{text}')

    def transform_file(self, path: Path):
        text = _clean_comments(path.read_text(encoding="utf-8"))
        masked_all = _mask(text)
        # Chunk line numbers by bisect: text.count("\n", 0, s) per
        # chunk rescanned the file prefix ~1200 times per generate.
        newlines = [m.start() for m in re.finditer("\n", text)]
        items = list(_chunks(text, path.name, masked_all))
        # Include guard of this file: dropped in both halves (the
        # declarations header carries its own; the implementation is
        # a .c). Only the exact first #ifndef/#define pair + the
        # file's last #endif.
        guard = set()
        dirs = [(s, e) for k, s, e in items if k == "directive"]
        if len(dirs) >= 2:
            d0 = masked_all[dirs[0][0]:dirs[0][1]].strip()
            d1 = masked_all[dirs[1][0]:dirs[1][1]].strip()
            g = re.match(r"#ifndef\s+(\w+)$", d0)
            if g and re.match(r"#define\s+" + g.group(1) + r"$", d1):
                guard = {dirs[0], dirs[1], dirs[-1]}
        for kind, s, e in items:
            orig = text[s:e]
            masked = masked_all[s:e]
            stripped = masked.strip()
            line = bisect.bisect_left(newlines, s) + 1
            if kind == "directive":
                if (s, e) in guard:
                    continue
                inc = re.match(r'#include\s+"(nod3_[a-z0-9_]+\.h)"',
                               orig.strip())
                if inc:
                    # Pack/font headers inline at their include point,
                    # inside the same conditional section, so pack
                    # defines select identical code in both halves.
                    self.transform_file(self.include_dir / inc.group(1))
                    continue
                if re.match(r"#define\s+N3G_COLD(_NORETURN)?\b", stripped):
                    # Cold functions are external in the split: the
                    # macro must not carry `static` into prototypes
                    # or definitions. N3G_HOT keeps `static inline`.
                    orig = _strip_static(masked, orig)
                self.decl.append(orig)
                self._emit_impl(path, line, orig)
                self._count("directive")
                continue
            first = re.match(r"([A-Za-z_][A-Za-z0-9_]*)", stripped)
            word = first.group(1) if first else ""
            mm = re.match(r"^([A-Z][A-Z0-9_]*)\s*\(", stripped)
            if mm and mm.group(1) in INVOCATION_MACROS \
                    and "{" not in masked and ";" not in masked:
                self._emit_impl(path, line, orig)
                self._count("invocation")
                continue
            if word == "_Static_assert":
                self.decl.append(orig)
                self._emit_impl(path, line, orig)
                self._count("static-assert")
                continue
            # Anonymous-struct state table: give it a tag so the
            # extern declaration and the definition name the same
            # type in both TUs.
            if re.match(r"static\s+struct\s*\{", stripped) \
                    and stripped.endswith(";"):
                close = masked.rfind("}")
                vm = re.search(r"([A-Za-z_][A-Za-z0-9_]*)",
                               masked[close + 1:])
                tag = "n3g_anon_" + (vm.group(1) if vm else "state")
                sm = re.search(r"\bstruct\b", masked)
                tagged = orig[:sm.end()] + " " + tag + orig[sm.end():]
                tagged_m = masked[:sm.end()] + " " + tag + masked[sm.end():]
                body_m = tagged_m.rstrip()[:-1]
                body_o = tagged.rstrip()[:-1]
                self.decl.append(
                    "extern " + _strip_static(
                        body_m, _cut_initializer(body_m, body_o)) + ";")
                self._emit_impl(path, line,
                                _strip_static(body_m, body_o) + ";")
                self._count("anon-var")
                continue
            if word in ("typedef", "struct", "enum", "union"):
                self.decl.append(orig)
                self._emit_impl(path, line, orig)
                self._count("type")
                continue
            # Function definition? First '{' at paren depth 0 with a
            # parameter list before it and no '=' (brace initializer).
            brace = None
            paren = 0
            for i, c in enumerate(masked):
                if c == "(":
                    paren += 1
                elif c == ")":
                    paren -= 1
                elif c == "{" and paren == 0:
                    brace = i
                    break
                elif c == ";" and paren == 0:
                    break
            if brace is not None and "=" not in masked[:brace] \
                    and "(" in masked[:brace]:
                sig_m, sig_o = masked[:brace], orig[:brace]
                if "N3G_ARR_INLINE" in sig_m:
                    # Array-pack kernels: internal to the runtime
                    # object (only its dispatch calls them). Keeping
                    # their prototypes in declarations only produced
                    # -Wunused-function warnings in every program TU
                    # using the array pack.
                    self._emit_impl(path, line, orig)
                    self._count("arr-inline-internal")
                    continue
                inline = bool(re.search(
                    r"\bstatic\s+inline\b|\bN3G_HOT\b|__forceinline",
                    sig_m))
                if inline:
                    if re.search(r"\bstatic\b", masked[brace:]):
                        raise SplitError(
                            f"{path.name}:{line}: static inline body "
                            "with a function-local static would split "
                            "state across TUs; move the state to a "
                            "top-level variable or make it non-inline")
                    self.decl.append(orig)
                    self._emit_impl(path, line, orig)
                    self._count("inline")
                else:
                    sig = _strip_static(sig_m, sig_o, all_=True).rstrip()
                    # Conditional signature (thread worker): trailing
                    # directive lines stay after the prototype ';'.
                    lines = sig.split("\n")
                    tail = []
                    while lines and lines[-1].lstrip().startswith("#"):
                        tail.insert(0, lines.pop())
                    self.decl.append(
                        "\n".join(lines).rstrip() + ";"
                        + ("\n" + "\n".join(tail) if tail else ""))
                    self._emit_impl(
                        path, line,
                        _strip_static(sig_m, sig_o, all_=True)
                        + orig[brace:])
                    self._count("func")
                continue
            if stripped.endswith(";"):
                body_m = masked.rstrip()[:-1]
                body_o = orig.rstrip()[:-1]
                if "(" in body_m and "=" not in body_m \
                        and not re.search(r"\(\s*\*", body_m) \
                        and re.search(r"\)\s*$", body_m.strip()):
                    # Existing prototype (forward declaration).
                    self.decl.append(_strip_static(body_m, body_o) + ";")
                    self._emit_impl(path, line,
                                    _strip_static(body_m, body_o) + ";")
                    self._count("proto")
                    continue
                # State variable(s): extern in declarations (single
                # instance in the runtime object, TLS included),
                # definition without `static` in the implementation.
                parts = _split_declarators(body_m, body_o)
                decl_parts = [_cut_initializer(pm, po) for pm, po in parts]
                self.decl.append(
                    "extern " + _strip_static(body_m,
                                              ",".join(decl_parts)) + ";")
                self._emit_impl(path, line,
                                _strip_static(body_m, body_o) + ";")
                self._count("var")
                continue
            raise SplitError(f"{path.name}:{line}: unclassified "
                             f"top-level chunk: {stripped[:90]!r}")


DECLS_BANNER = """\
/* GENERATED by tools/nod3_runtime_split.py -- do not edit by hand.
 * Declarations-only half of the General runtime split TU: types,
 * macros, prototypes and extern state for nod3_general_runtime.h and
 * the capability pack headers, plus the static inline / N3G_HOT hot
 * helpers. The definitions live once in the cached runtime object
 * tools/nod3.py builds from the canonical headers; program TUs
 * include this header instead of re-optimising the whole runtime.
 * Regenerate after editing any runtime/pack header:
 *     python3 tools/nod3_runtime_split.py --write
 * tests/check_consistency.py fails if this file drifts. */
#ifndef NOD3_GENERAL_RUNTIME_DECLS_H
#define NOD3_GENERAL_RUNTIME_DECLS_H
"""

IMPL_BANNER = """\
/* GENERATED by tools/nod3_runtime_split.py -- do not edit.
 * Implementation half of the General runtime split TU: the canonical
 * runtime/pack headers inlined with top-level `static` removed, so
 * this one TU owns every piece of runtime state. Compiled once per
 * pack combination + compiler + flags into the cached runtime object
 * tools/nod3.py links against program TUs. */
"""


def generate(include_dir: Path | None = None):
    """(declarations header text, implementation TU text, stats).
    Raises SplitError on anything unclassifiable."""
    include_dir = include_dir or (ROOT / "include")
    gen = _Gen(include_dir)
    gen.transform_file(include_dir / "nod3_general_runtime.h")
    decl = DECLS_BANNER + "\n".join(gen.decl) + "\n#endif\n"
    impl = IMPL_BANNER + "\n".join(gen.impl) + "\n"
    return decl, impl, gen.stats


def main(argv: list[str]) -> int:
    include_dir = ROOT / "include"
    decl, impl, stats = generate(include_dir)
    if "--write" in argv:
        (include_dir / DECLS_NAME).write_text(decl, encoding="utf-8")
        print(f"wrote include/{DECLS_NAME} ({len(decl)} bytes, {stats})")
        return 0
    if "--check" in argv:
        current = (include_dir / DECLS_NAME).read_text(encoding="utf-8") \
            if (include_dir / DECLS_NAME).exists() else ""
        if current != decl:
            print(f"include/{DECLS_NAME} is stale; regenerate with "
                  "python3 tools/nod3_runtime_split.py --write",
                  file=sys.stderr)
            return 1
        print(f"include/{DECLS_NAME} up to date ({stats})")
        return 0
    print(f"decl {len(decl)} bytes, impl {len(impl)} bytes, {stats}")
    print("use --write to regenerate the checked-in declarations header")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
