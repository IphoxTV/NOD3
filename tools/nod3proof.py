#!/usr/bin/env python3
"""nod3proof -- emitted proof + independent verifier for a declared
subset of NOD3 agent/capability programs (Leva 4). External tool:
zero language surface, no compiler change.

    python3 tools/nod3proof.py emit   prog.n3 [-o proof.json]
    python3 tools/nod3proof.py verify prog.n3 proof.json
    python3 tools/nod3proof.py check  prog.n3     # emit+verify, summary
    # capped program whose termination is not provable: certify
    # permissions/budget with termination="unproven" stated in
    # the claim (default emit/check refuse instead):
    python3 tools/nod3proof.py check --allow-unproven-termination prog.n3
    python3 tools/nod3proof.py verify --require-termination prog.n3 proof.json

WHAT IS PROVEN (subset "nod3proof-subset/2", see docs/leve-proof.md):
static analysis of the root source plus every transitively imported
module (each pinned by SHA-256 in the proof):
  * a capabilities declaration is present (legacy full access is
    OUTSIDE the subset and gets no proof); every REACHABLE effect
    builtin call site needs a declared category, mirroring
    gp_cap_required() in src/nod3_capabilities.h exactly.
    Reachability mirrors the compiler's gp_d_cap_reachability():
    roots are main plus top-level statements of every scanned file
    (imported top-level code runs), closed over name references
    (a fn named as a value counts); with no main and no root
    script every fn is reachable (library). Effects, loops and
    recursion in unreachable fns are not claimed -- the compiler
    renames dead capability calls and they cannot execute. A
    builtin name shadowed by a local/param/for binding in scope
    is that binding, not the builtin (the compiler's local_call
    rule), so it is not an effect; a use before the binding, after
    its block, or in another fn still is;
  * intent agent, when present, is well-formed (clauses, ranges,
    defaults, host allowlist) and coherent: capabilities required,
    native/graphics/process/thread refused, rooted file access, network
    requires a host clause -- the gp_agent_validate() rules;
  * literal (or literal-concatenated) file paths sit under a declared
    root of the right kind; literal TCP/HTTPS hosts are in the
    allowlist (agent mode). Dynamic paths/hosts are recorded as
    "dynamic": the proof claims only that the runtime root/allowlist
    check wraps them, never their value;
  * every reachable loop is either statically bounded by a declared
    syntactic pattern (counter while / for over a list the body
    cannot grow) or covered by the intent ops budget (hard exit,
    not successful completion); reachable named-fn recursion
    likewise. No budget + unbounded loop/recursion = no proof.

WHAT IS NOT PROVEN: this is not general formal verification. It does
not prove the program compiles (pair with `nod3c --check`), computes
anything correct, respects dynamic path/host values beyond the
runtime checks it names, or that budgets are enforced -- budget and
dynamic-target enforcement is the runtime's contract (docs/agent.md),
re-stated here as a declared trust boundary. The digest is
tamper-evidence, not a signature: anyone can emit a proof; safety
comes from the verifier recomputing every rule from the source.

INDEPENDENCE: the emitter (section E) and the verifier (section V)
share no analysis code: separate lexers, duplicated category/builtin
tables, separate declaration/effect/loop/recursion derivations. The
verifier trusts nothing in the proof: it re-reads the source and
imports, recomputes the whole claim, and requires exact equality.
tests/leve_proof_integration.py asserts the verifier section calls
no emitter function.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
SCHEMA = "nod3proof/1"
SUBSET = "nod3proof-subset/2"
RULES = [
    "capabilities-declared", "effect-categories-declared",
    "intent-wellformed", "agent-coherence", "literal-paths-under-roots",
    "literal-hosts-allowlisted", "dynamic-targets-named",
    "loops-bounded-or-budgeted", "recursion-bounded-or-budgeted",
    "imports-pinned-by-hash", "no-native-graph-escape",
    "reachable-effects-loops-recursion",
]


class Reject(Exception):
    """Program/proof outside the subset or violating a rule."""

    def __init__(self, rule: str, detail: str):
        super().__init__(f"{rule}: {detail}")
        self.rule = rule
        self.detail = detail


def _canonical(obj) -> bytes:
    return json.dumps(obj, sort_keys=True, separators=(",", ":"),
                      ensure_ascii=False).encode("utf-8")


def _digest(source_sha: str, claim: dict) -> str:
    return hashlib.sha256(_canonical(
        {"schema": SCHEMA, "source_sha256": source_sha,
         "claim": claim})).hexdigest()


# =====================================================================
# SECTION E -- EMITTER (own lexer, own tables, own derivations)
# =====================================================================
# Category table mirroring gp_cap_required() in src/nod3_capabilities.h.
E_EFFECTS = {}
for _n in ("read_text", "try_read_text", "try_read_bytes", "file_exists",
           "try_list_dir", "try_stat", "try_cwd"):
    E_EFFECTS[_n] = ("file_read",)
for _n in ("write_text", "append_text", "try_write_text",
           "try_write_text_atomic", "try_claim_file_lock",
           "try_write_bytes", "try_mkdir", "try_remove_dir",
           "try_remove_file", "try_rename"):
    E_EFFECTS[_n] = ("file_write",)
E_EFFECTS.update({
    "env": ("env",), "try_set_env": ("env",),
    "try_run": ("process",), "getpid": ("process",),
    "read_stdin": ("stdin",),
    "try_sqlite_open": ("file_read", "file_write"),
    "try_gfx_save": ("file_write", "graphics"),
})
for _n in ("try_tcp_connect", "try_tcp_send", "try_tcp_recv",
           "try_tcp_close", "try_tcp_listen", "try_tcp_accept",
           "try_tcp_send_bytes", "try_tcp_recv_bytes", "try_poll",
           "try_https_request"):
    E_EFFECTS[_n] = ("network",)
for _n in ("try_gfx_open", "try_gfx_draw", "try_gfx_present",
           "try_gfx_close", "try_gfx_clipboard"):
    E_EFFECTS[_n] = ("graphics",)
for _n in ("try_thread_spawn", "try_thread_join", "try_thread_cancel",
           "try_thread_channel", "try_thread_send", "try_thread_recv",
           "try_thread_close"):
    E_EFFECTS[_n] = ("thread",)
# Path-argument positions (kind, arg indexes); try_cwd has none.
E_PATH_ARGS = {n: ("file_read", (0,)) for n in
               ("read_text", "try_read_text", "try_read_bytes",
                "file_exists", "try_list_dir", "try_stat")}
E_PATH_ARGS.update({n: ("file_write", (0,)) for n in
                    ("write_text", "append_text", "try_write_text",
                     "try_write_text_atomic", "try_claim_file_lock",
                     "try_write_bytes", "try_mkdir", "try_remove_dir",
                     "try_remove_file", "try_sqlite_open")})
E_PATH_ARGS["try_rename"] = ("file_write", (0, 1))
E_PATH_ARGS["try_gfx_save"] = ("file_write", (1,))
E_HOST_ARGS = {"try_tcp_connect": 0, "try_tcp_listen": 0,
               "try_https_request": 1}
E_BUILTINS = frozenset(
    "print str type list map push get set len has assert read_text "
    "write_text try_read_text try_write_text split join lower contains "
    "slice keys range sqrt abs floor ceil args file_exists env "
    "append_text read_stdin gc memory_used try_parse_int __json_parse __json_write __upper __parse_int_or __csv_next __raster_shaded __hash __sort_keyed __strlist_op "
    "try_write_text_atomic try_claim_file_lock try_list_dir try_mkdir "
    "try_remove_dir try_remove_file try_rename try_stat try_set_env "
    "try_cwd now_epoch monotonic sleep_ms getpid try_run exit "
    "try_tcp_connect try_tcp_send try_tcp_recv try_tcp_close "
    "try_read_bytes try_write_bytes try_tcp_listen try_tcp_accept "
    "sin cos tan asin acos atan atan2 sinh cosh tanh log log10 exp pow "
    "try_poll try_https_request try_sqlite_available try_sqlite_open "
    "try_sqlite_exec try_sqlite_query try_sqlite_close try_gfx_open "
    "try_gfx_draw try_gfx_present try_gfx_save try_gfx_close "
    "try_gfx_clipboard "
    "try_arr_create try_arr_op try_arr_stats try_arr_shape try_arr_get "
    "try_arr_close try_tcp_send_bytes try_tcp_recv_bytes "
    "try_thread_spawn try_thread_join try_thread_cancel "
    "try_thread_channel try_thread_send try_thread_recv "
    "try_thread_close".split())
E_CAPS = ("file_read", "file_write", "env", "process", "network",
          "stdin", "native", "graphics", "thread")
E_KEYWORDS = frozenset(
    "fn let var if else while return true false nil and or not break "
    "continue for type in capabilities native intent import as".split())
E_ESCAPE_OUTSIDE = ("graph", "port", "prove", "seek", "clock", "app")


class ETok:
    __slots__ = ("kind", "val", "line")

    def __init__(self, kind, val, line):
        self.kind, self.val, self.line = kind, val, line

    def __repr__(self):
        return f"<{self.kind}:{self.val}@{self.line}>"


def e_fstring(text, i, line, label):
    """Tokens for the f-string at text[i] (f"...") and the index past
    it. Audit fresco: interpolation is code -- an effect call inside
    f"{read_text(...)}" must be seen by the effect scan, not hidden
    inside a string token. Literal parts become str tokens, each
    interpolation is parenthesised, parts joined with '+', so a
    literal-only f-string folds like a plain literal and an
    interpolated one is dynamic."""
    n, j, parts, cur = len(text), i + 2, [], []
    esc = {"n": "\n", "r": "\r", "t": "\t", "\\": "\\", '"': '"',
           "{": "{", "}": "}"}
    while True:
        if j >= n or text[j] == "\n":
            raise Reject("lex", f"{label}:{line}: unterminated f-string")
        c = text[j]
        if c == '"':
            j += 1
            break
        if c == "\\":
            e = text[j + 1] if j + 1 < n else ""
            if e not in esc:
                raise Reject("lex",
                             f"{label}:{line}: unsupported escape")
            cur.append(esc[e]); j += 2; continue
        if c == "{" and text[j + 1:j + 2] == "{":
            cur.append("{"); j += 2; continue
        if c == "}" and text[j + 1:j + 2] == "}":
            cur.append("}"); j += 2; continue
        if c == "{":
            if cur:
                parts.append(("str", "".join(cur))); cur = []
            depth, k = 1, j + 1
            while k < n and depth:
                if text[k:k + 2] == 'f"':
                    _t, k = e_fstring(text, k, line, label)
                    continue
                if text[k] == '"':
                    k += 1
                    while k < n and text[k] not in '"\n':
                        k += 2 if text[k] == "\\" else 1
                    k += 1
                    continue
                if text[k] == "{":
                    depth += 1
                elif text[k] == "}":
                    depth -= 1
                    if not depth:
                        break
                k += 1
            if depth:
                raise Reject("lex",
                             f"{label}:{line}: unterminated f-string")
            parts.append(("expr", text[j + 1:k]))
            j = k + 1
            continue
        cur.append(c); j += 1
    if cur or not parts:
        parts.append(("str", "".join(cur)))
    if len(parts) == 1 and parts[0][0] == "str":
        return [ETok("str", parts[0][1], line)], j
    toks = [ETok("pun", "(", line)]
    for idx, (kind, val) in enumerate(parts):
        if idx:
            toks.append(ETok("pun", "+", line))
        if kind == "str":
            toks.append(ETok("str", val, line))
        else:
            toks.append(ETok("pun", "(", line))
            for t in e_lex(val, label):
                t.line = line
                toks.append(t)
            toks.append(ETok("pun", ")", line))
    toks.append(ETok("pun", ")", line))
    return toks, j


def e_lex(text: str, label: str) -> list:
    if text.startswith("\ufeff"):
        text = text[1:]
    toks, i, line, n = [], 0, 1, len(text)
    two = ("->", "==", "!=", "<=", ">=", "+=", "-=", "*=", "/=", "%=",
           "&&", "||")
    while i < n:
        c = text[i]
        if c == "\n":
            line += 1; i += 1; continue
        if c in " \t\r":
            i += 1; continue
        if c == "#" or text.startswith("//", i):
            while i < n and text[i] != "\n":
                i += 1
            continue
        if c == "f" and text[i + 1:i + 2] == '"':
            ftoks, i = e_fstring(text, i, line, label)
            toks.extend(ftoks)
            continue
        if c == '"':
            j, out = i + 1, []
            while True:
                if j >= n or text[j] == "\n":
                    raise Reject("lex", f"{label}:{line}: unterminated string")
                if text[j] == '"':
                    break
                if text[j] == "\\":
                    esc = text[j + 1] if j + 1 < n else ""
                    table = {"n": "\n", "r": "\r", "t": "\t",
                             "\\": "\\", '"': '"'}
                    if esc not in table:
                        raise Reject("lex",
                                     f"{label}:{line}: unsupported escape")
                    out.append(table[esc]); j += 2; continue
                out.append(text[j]); j += 1
            toks.append(ETok("str", "".join(out), line)); i = j + 1; continue
        if c.isascii() and (c.isalpha() or c == "_"):
            j = i
            while j < n and text[j].isascii() and \
                    (text[j].isalnum() or text[j] == "_"):
                j += 1
            toks.append(ETok("id", text[i:j], line)); i = j; continue
        if c.isdigit():
            j = i
            if text[i:i + 2] in ("0x", "0X"):
                j = i + 2
                while j < n and text[j] in "0123456789abcdefABCDEF":
                    j += 1
                toks.append(ETok("num", text[i:j], line)); i = j; continue
            while j < n and (text[j].isdigit() or text[j] == "."):
                j += 1
            if j < n and text[j] in "eE":
                j += 1
                if j < n and text[j] in "+-":
                    j += 1
                while j < n and text[j].isdigit():
                    j += 1
            toks.append(ETok("num", text[i:j], line)); i = j; continue
        if text[i:i + 2] in two:
            toks.append(ETok("pun", text[i:i + 2], line)); i += 2; continue
        if c in "(){}[];,.:=<>+-*/%!":
            toks.append(ETok("pun", c, line)); i += 1; continue
        raise Reject("lex", f"{label}:{line}: character {c!r} outside subset")
    return toks


def e_match(toks, i, label):
    """Index of the closer matching the opener at i."""
    pairs = {"(": ")", "{": "}", "[": "]"}
    opener, closer, depth = toks[i].val, pairs[toks[i].val], 0
    for j in range(i, len(toks)):
        if toks[j].kind == "pun" and toks[j].val == opener:
            depth += 1
        elif toks[j].kind == "pun" and toks[j].val == closer:
            depth -= 1
            if depth == 0:
                return j
    raise Reject("lex", f"{label}:{toks[i].line}: unbalanced {opener}")


def e_split_args(toks, open_i, label):
    """Token ranges of call arguments; open_i indexes '('."""
    close = e_match(toks, open_i, label)
    args, depth, start = [], 0, open_i + 1
    for j in range(open_i + 1, close):
        v = toks[j].val
        if toks[j].kind == "pun" and v in "([{":
            depth += 1
        elif toks[j].kind == "pun" and v in ")]}":
            depth -= 1
        elif toks[j].kind == "pun" and v == "," and depth == 0:
            args.append((start, j)); start = j + 1
    if start < close:
        args.append((start, close))
    elif args:
        args.append((start, close))
    return args, close


def e_literal_str(toks, a, b):
    """Folded value if tokens[a:b] is a string literal or a concat of
    string literals (optionally parenthesised), else None."""
    while b - a >= 2 and toks[a].kind == "pun" and toks[a].val == "(" and \
            toks[b - 1].kind == "pun" and toks[b - 1].val == ")":
        # only strip if the parens wrap the whole range
        depth, wraps = 0, True
        for j in range(a, b):
            if toks[j].kind == "pun" and toks[j].val == "(":
                depth += 1
            elif toks[j].kind == "pun" and toks[j].val == ")":
                depth -= 1
                if depth == 0 and j != b - 1:
                    wraps = False
        if not wraps:
            break
        a += 1; b -= 1
    parts, expect_str = [], True
    for j in range(a, b):
        if expect_str:
            if toks[j].kind != "str":
                return None
            parts.append(toks[j].val); expect_str = False
        else:
            if toks[j].val != "+":
                return None
            expect_str = True
    if expect_str or not parts:
        return None
    return "".join(parts)


def e_root_ok(root: str) -> bool:
    if not (1 <= len(root) <= 200):
        return False
    if root[0] in "/\\" or ":" in root or "\\" in root or "//" in root:
        return False
    if len(root) > 1 and root.endswith("/"):
        return False
    if any(not (ch.isalnum() or ch in "/_.-") for ch in root):
        return False
    if root != "." and any(part in (".", "..")
                           for part in root.split("/")):
        return False
    return True


def e_path_under(path: str, roots) -> bool:
    if not path or path[0] in "/\\" or ":" in path or "\\" in path:
        return False
    if ".." in path.split("/"):
        return False
    return any(root == "." or path == root or
               path.startswith(root + "/") for root in roots)


def e_resolve_import(spec, importing_dir, std_root, label, line):
    """Subset imports: `import name;`, `import "std/name.n3";`,
    relative `"sub/name.n3"`. pkg:/../absolute are outside."""
    if spec.startswith("pkg:") or ".." in spec.split("/") or \
            spec.startswith("/") or "\\" in spec or ":" in spec:
        raise Reject("imports-pinned-by-hash",
                     f"{label}:{line}: import {spec!r} outside subset")
    # Mirror the compiler exactly (verified empirically): a short
    # import resolves <importer>/std/<name>.n3 BEFORE the real std
    # dir, so a project-local std/ shadow is the file that will
    # compile and the file this proof must pin. The old order
    # certified the stock module while the compiler built the
    # shadow (effects=0 for a shadow calling try_read_text).
    # Quoted paths are importer-relative, with a std/-component
    # fallback to the real std dir; no ROOT/spec or basename
    # fallback exists in the compiler.
    candidates = []
    if "/" not in spec and not spec.endswith(".n3"):
        candidates.append(importing_dir / "std" / (spec + ".n3"))
        candidates.append(std_root / (spec + ".n3"))
    else:
        candidates.append(importing_dir / spec)
        parts = spec.split("/")
        if "std" in parts:
            candidates.append(
                std_root / "/".join(parts[parts.index("std") + 1:]))
    for cand in candidates:
        if cand.is_file():
            return cand.resolve()
    raise Reject("imports-pinned-by-hash",
                 f"{label}:{line}: import {spec!r} not found")


def e_load(source: pathlib.Path, std_root: pathlib.Path):
    """Root + transitive imports. Returns (files, import_records);
    files = [(label, path, bytes, toks)], root first."""
    files, records, seen = [], [], {}
    queue = [(source.resolve(), source.name, None)]
    while queue:
        path, label, spec = queue.pop(0)
        if path in seen:
            continue
        seen[path] = label
        data = path.read_bytes()
        try:
            text = data.decode("utf-8")
        except UnicodeDecodeError:
            raise Reject("lex", f"{label}: source is not UTF-8")
        toks = e_lex(text, label)
        files.append((label, path, data, toks))
        if spec is not None:
            try:
                resolved = str(path.relative_to(ROOT))
            except ValueError:
                resolved = path.name
            records.append({"spec": spec, "resolved": resolved,
                            "sha256": hashlib.sha256(data).hexdigest(),
                            "bytes": len(data)})
        # imports of this file (top level only)
        depth = 0
        for i, t in enumerate(toks):
            if t.kind == "pun" and t.val == "{":
                depth += 1
            elif t.kind == "pun" and t.val == "}":
                depth -= 1
            elif t.kind == "id" and t.val == "import":
                if depth != 0:
                    raise Reject("imports-pinned-by-hash",
                                 f"{label}:{t.line}: import not top-level")
                if i + 1 >= len(toks):
                    raise Reject("imports-pinned-by-hash",
                                 f"{label}:{t.line}: dangling import")
                nxt = toks[i + 1]
                if nxt.kind == "str":
                    ispec = nxt.val
                elif nxt.kind == "id":
                    ispec = nxt.val
                else:
                    raise Reject("imports-pinned-by-hash",
                                 f"{label}:{t.line}: bad import form")
                target = e_resolve_import(ispec, path.parent, std_root,
                                          label, t.line)
                try:
                    tlabel = str(target.relative_to(ROOT))
                except ValueError:
                    tlabel = target.name
                queue.append((target, tlabel, ispec))
    records.sort(key=lambda r: (r["resolved"], r["spec"]))
    # dedupe identical resolved+spec (import-once spellings)
    dedup = []
    for r in records:
        if r not in dedup:
            dedup.append(r)
    return files, dedup


def e_parse_decls(toks, label):
    """intent + capabilities of the ROOT file. Returns
    (intent|None, caps|None) where caps = {declared, roots, rootless}."""
    intent, caps = None, None
    depth, seen_code = 0, False
    i = 0
    while i < len(toks):
        t = toks[i]
        if t.kind == "pun" and t.val == "{":
            depth += 1; i += 1; continue
        if t.kind == "pun" and t.val == "}":
            depth -= 1; i += 1; continue
        if depth == 0 and t.kind == "id" and t.val in ("intent",
                                                       "capabilities"):
            if seen_code:
                raise Reject("intent-wellformed",
                             f"{label}:{t.line}: {t.val} after code "
                             "(subset: declarations first)")
            if t.val == "intent":
                if intent is not None:
                    raise Reject("intent-wellformed",
                                 f"{label}:{t.line}: duplicate intent")
                intent, i = e_parse_intent(toks, i, label)
            else:
                if caps is not None:
                    raise Reject("capabilities-declared",
                                 f"{label}:{t.line}: duplicate capabilities")
                caps, i = e_parse_caps(toks, i, label)
            continue
        if depth == 0 and t.kind == "id" and t.val == "import":
            # skip to ';'
            while i < len(toks) and not (toks[i].kind == "pun" and toks[i].val == ";"):
                i += 1
            i += 1; continue
        if depth == 0:
            seen_code = True
        i += 1
    if depth != 0:
        raise Reject("lex", f"{label}: unbalanced braces")
    return intent, caps


def e_host_ok(host):
    """Hostname or IP literal only: "*" is not a wildcard in the
    runtime allowlist (exact match), so accepting it would prove a
    host clause that can never match anything."""
    if host.startswith((".", "-")) or host.endswith((".", "-")):
        return False
    if ".." in host or "//" in host:
        return False
    return all(ch.isascii() and (ch.isalnum() or ch in "._-:")
               for ch in host)


def e_parse_intent(toks, i, label):
    line = toks[i].line
    j = i + 1
    if j >= len(toks) or toks[j].val != "agent":
        raise Reject("intent-wellformed",
                     f"{label}:{line}: expected 'intent agent'")
    j += 1
    intent = {"time_ms": 10000, "ops": 10000000, "memory_kb": 32768,
              "output_bytes": 262144, "seed": None, "hosts": []}
    ranges = {"time_ms": (1, 3600000), "ops": (1, 2000000000),
              "memory_kb": (256, 65536), "output_bytes": (0, 16777216),
              "seed": (0, 9007199254740991)}
    seen = set()
    while j < len(toks) and toks[j].val == ",":
        j += 1
        if j >= len(toks) or toks[j].kind != "id":
            raise Reject("intent-wellformed",
                         f"{label}:{line}: expected intent clause")
        clause = toks[j].val; j += 1
        if clause == "host":
            if len(intent["hosts"]) >= 8:
                raise Reject("intent-wellformed",
                             f"{label}:{line}: too many hosts (max 8)")
            if j >= len(toks) or toks[j].kind != "str" or \
                    not (1 <= len(toks[j].val) <= 125) or \
                    not e_host_ok(toks[j].val):
                raise Reject("intent-wellformed",
                             f"{label}:{line}: host must be a hostname/IP "
                             "literal (no wildcard, scheme or port)")
            if toks[j].val in intent["hosts"]:
                raise Reject("intent-wellformed",
                             f"{label}:{line}: duplicate host")
            intent["hosts"].append(toks[j].val); j += 1
        elif clause in ranges and clause not in seen:
            seen.add(clause)
            if j >= len(toks) or toks[j].kind != "num":
                raise Reject("intent-wellformed",
                             f"{label}:{line}: {clause} needs a number")
            raw = toks[j].val; j += 1
            try:
                val = float(raw)
            except ValueError:
                val = -1
            lo, hi = ranges[clause]
            if val != int(val) or not (lo <= val <= hi):
                raise Reject("intent-wellformed",
                             f"{label}:{line}: {clause} must be an "
                             f"integer in {lo}..{hi}")
            intent[clause] = int(val)
        else:
            raise Reject("intent-wellformed",
                         f"{label}:{line}: unknown/duplicate clause "
                         f"{clause!r}")
    if j >= len(toks) or toks[j].val != ";":
        raise Reject("intent-wellformed",
                     f"{label}:{line}: expected ';' after intent")
    return intent, j + 1


def e_parse_caps(toks, i, label):
    line = toks[i].line
    j = i + 1
    declared, rootless = [], []
    roots = {"file_read": [], "file_write": []}
    if j < len(toks) and toks[j].val == ";":
        return ({"declared": [], "roots": roots, "rootless": []}, j + 1)
    while True:
        if j >= len(toks) or toks[j].kind != "id" or \
                toks[j].val not in E_CAPS:
            raise Reject("capabilities-declared",
                         f"{label}:{line}: unknown capability")
        cap = toks[j].val; j += 1
        if j < len(toks) and toks[j].kind == "str":
            root = toks[j].val; j += 1
            if cap not in roots:
                raise Reject("capabilities-declared",
                             f"{label}:{line}: only file_read/file_write "
                             "take a root")
            if cap in rootless:
                raise Reject("capabilities-declared",
                             f"{label}:{line}: {cap} with and without roots")
            if not e_root_ok(root):
                raise Reject("capabilities-declared",
                             f"{label}:{line}: bad root {root!r}")
            if root in roots[cap]:
                raise Reject("capabilities-declared",
                             f"{label}:{line}: duplicate root {root!r}")
            if len(roots[cap]) >= 8:
                raise Reject("capabilities-declared",
                             f"{label}:{line}: too many roots (max 8)")
            roots[cap].append(root)
        else:
            if cap in rootless or (cap in roots and roots[cap]):
                raise Reject("capabilities-declared",
                             f"{label}:{line}: duplicate/mixed {cap}")
            rootless.append(cap)
        if cap not in declared:
            declared.append(cap)
        if j < len(toks) and toks[j].val == ",":
            j += 1; continue
        if j < len(toks) and toks[j].val == ";":
            j += 1; break
        raise Reject("capabilities-declared",
                     f"{label}:{line}: expected ',' or ';'")
    return ({"declared": sorted(declared), "roots": roots,
             "rootless": sorted(rootless)}, j)


def e_collect_defs(files):
    """Named fn + record type names, variable names, fn bodies."""
    fns, types, variables, bodies = set(), set(), set(), {}
    lambdas = []  # (label, body_a, body_b, toks, decl_a, file_idx)
    for file_idx, (label, _path, _data, toks) in enumerate(files):
        for i, t in enumerate(toks):
            if t.kind != "id":
                continue
            if t.val == "fn" and i + 1 < len(toks) and \
                    toks[i + 1].kind == "id":
                name = toks[i + 1].val
                fns.add(name)
                # body: first '{' after the parameter list
                k = i + 2
                while k < len(toks) and not (toks[k].kind == "pun" and toks[k].val in ("{", ";")):
                    k += 1
                if k < len(toks) and toks[k].kind == "pun" and toks[k].val == "{":
                    bodies.setdefault(name, []).append(
                        (label, k + 1, e_match(toks, k, label), toks,
                         i, file_idx))
            elif t.val == "fn" and i + 1 < len(toks) and \
                    toks[i + 1].kind == "pun" and toks[i + 1].val == "(":
                k = e_match(toks, i + 1, label) + 1
                while k < len(toks) and not (toks[k].kind == "pun" and toks[k].val in ("{", ";")):
                    k += 1
                if k < len(toks) and toks[k].kind == "pun" and toks[k].val == "{":
                    lambdas.append((label, k + 1,
                                    e_match(toks, k, label), toks,
                                    i, file_idx))
            elif t.val == "type" and i + 1 < len(toks) and \
                    toks[i + 1].kind == "id":
                types.add(toks[i + 1].val)
            elif t.val in ("let", "var", "for") and i + 1 < len(toks) and \
                    toks[i + 1].kind == "id":
                variables.add(toks[i + 1].val)
    # parameters of named fns / lambdas are callable variables too
    for label, _path, _data, toks in files:
        for i, t in enumerate(toks):
            if t.kind == "id" and t.val == "fn":
                k = i + 1
                if k < len(toks) and toks[k].kind == "id":
                    k += 1
                if k < len(toks) and toks[k].kind == "pun" and toks[k].val == "(":
                    close = e_match(toks, k, label)
                    expect = True
                    for j in range(k + 1, close):
                        if expect and toks[j].kind == "id":
                            variables.add(toks[j].val); expect = False
                        elif toks[j].kind == "pun" and toks[j].val == ",":
                            expect = True
    return fns, types, variables, bodies, lambdas


def e_reachable(files, bodies):
    """Reachable token regions + reachable fn names.

    Roots: top-level tokens of every file (outside named-fn and
    type declarations; imported top-level code executes) plus
    main's body. Closure: any identifier in a reachable region
    naming a fn marks every same-named body reachable (fn-as-value
    included; namespace/field coincidences over-approximate, which
    is the safe direction). No main and no root script = library:
    every fn reachable, as in the compiler."""
    regions = []
    for file_idx, (label, _path, _data, toks) in enumerate(files):
        inside = set()
        for spans in bodies.values():
            for _l, a, b, _t, decl_a, fi in spans:
                if fi == file_idx:
                    inside.update(range(decl_a, b + 1))
        for i, t in enumerate(toks):
            if t.kind == "id" and t.val == "type" and \
                    i + 2 < len(toks) and toks[i + 2].val == "{":
                inside.update(range(i, e_match(toks, i + 2, label) + 1))
        regions.append(set(range(len(toks))) - inside)
    # root script: a top-level root token outside import/intent/
    # capabilities statements
    script = False
    toks = files[0][3]
    i = 0
    while i < len(toks):
        if i not in regions[0] or toks[i].val == ";":
            i += 1
            continue
        if toks[i].kind == "id" and toks[i].val in (
                "import", "intent", "capabilities"):
            while i < len(toks) and toks[i].val != ";":
                i += 1
            i += 1
            continue
        script = True
        break
    reachable = set()
    if "main" in bodies:
        reachable.add("main")
    elif not script:
        reachable = set(bodies)
    changed = True
    while changed:
        changed = False
        for name in list(reachable):
            for _l, a, b, _t, _d, fi in bodies.get(name, ()):
                before = len(regions[fi])
                regions[fi].update(range(a, b))
                changed = changed or len(regions[fi]) != before
        for fi, (_l, _p, _d, toks) in enumerate(files):
            for i in regions[fi]:
                t = toks[i]
                if t.kind == "id" and t.val in bodies and \
                        t.val not in reachable and \
                        (i == 0 or toks[i - 1].val != "fn"):
                    reachable.add(t.val)
                    changed = True
    return regions, reachable


def e_shadowed(files):
    """Per file, indexes of identifier tokens that denote a local
    binding shadowing a builtin name (binding name itself plus
    uses in its scope), mirroring the compiler: builtin names are
    shadowable by locals/params/for only. A use before the
    declaration statement ends, after the enclosing block, or in
    another fn is NOT shadowed. Inside the initializer only a
    nested lambda body sees the binding (it runs later); a direct
    initializer use (`let f = try_read_text;`) is the builtin."""
    out = []
    for label, _path, _data, toks in files:
        # enclosing brace block (open, close) per token
        block = [(0, len(toks))] * len(toks)
        stack = []
        for i, t in enumerate(toks):
            if t.kind == "pun" and t.val == "{":
                stack.append(i)
            elif t.kind == "pun" and t.val == "}" and stack:
                open_i = stack.pop()
                for j in range(open_i, i + 1):
                    if block[j] == (0, len(toks)) or \
                            block[j][0] < open_i:
                        block[j] = (open_i, i)
        bindings = {}  # name -> [(scope_a, scope_b, eff, init_a, init_b)]
        shadowed = set()
        lambda_bodies = []
        for i, t in enumerate(toks):
            if t.kind != "id":
                continue
            if t.val == "fn":
                k = i + 1
                if k < len(toks) and toks[k].kind == "id":
                    k += 1
                if k < len(toks) and toks[k].val == "(":
                    close = e_match(toks, k, label)
                    params, expect = [], True
                    for j in range(k + 1, close):
                        if expect and toks[j].kind == "id":
                            params.append(j); expect = False
                        elif toks[j].val == ",":
                            expect = True
                    body = close + 1
                    while body < len(toks) and \
                            toks[body].val not in ("{", ";"):
                        body += 1
                    if body < len(toks) and toks[body].val == "{":
                        body_b = e_match(toks, body, label)
                        if toks[i + 1].val == "(":
                            lambda_bodies.append((body + 1, body_b))
                        for j in params:
                            shadowed.add(j)
                            bindings.setdefault(toks[j].val, []).append(
                                (body + 1, body_b, body + 1, -1, -1))
            elif t.val in ("let", "var") and i + 1 < len(toks) and \
                    toks[i + 1].kind == "id":
                depth, end = 0, len(toks)
                for j in range(i + 2, len(toks)):
                    if toks[j].kind == "pun" and toks[j].val in "([{":
                        depth += 1
                    elif toks[j].kind == "pun" and toks[j].val in ")]}":
                        if depth == 0:
                            end = j; break
                        depth -= 1
                    elif toks[j].val == ";" and depth == 0:
                        end = j; break
                open_i, close_i = block[i]
                scope = (open_i + 1, close_i) if open_i or \
                    (toks and toks[0].val == "{") else (0, len(toks))
                if block[i] == (0, len(toks)):
                    scope = (0, len(toks))
                shadowed.add(i + 1)
                bindings.setdefault(toks[i + 1].val, []).append(
                    (scope[0], scope[1], i + 2, i + 2, end))
            elif t.val == "for" and i + 1 < len(toks) and \
                    toks[i + 1].kind == "id":
                names = [i + 1]
                if i + 3 < len(toks) and toks[i + 2].val == "," and \
                        toks[i + 3].kind == "id":
                    names.append(i + 3)
                depth, body = 0, -1
                for j in range(i + 2, len(toks)):
                    if toks[j].kind == "pun" and toks[j].val in "([":
                        depth += 1
                    elif toks[j].kind == "pun" and toks[j].val in ")]":
                        depth -= 1
                    elif toks[j].val == "{" and depth == 0:
                        body = j; break
                    elif toks[j].val == ";" and depth == 0:
                        break
                if body >= 0:
                    body_b = e_match(toks, body, label)
                    for j in names:
                        shadowed.add(j)
                        bindings.setdefault(toks[j].val, []).append(
                            (body + 1, body_b, body + 1, -1, -1))
        for i, t in enumerate(toks):
            if t.kind != "id" or i in shadowed:
                continue
            for scope_a, scope_b, eff, init_a, init_b in \
                    bindings.get(t.val, ()):
                if not (scope_a <= i < scope_b and i >= eff):
                    continue
                if init_a <= i < init_b and not any(
                        a <= i < b for a, b in lambda_bodies):
                    continue
                # declaration statement must have ended, unless the
                # use sits in a lambda body inside the initializer
                if init_b >= 0 and i < init_b and not any(
                        a <= i < b for a, b in lambda_bodies):
                    continue
                if init_b >= 0 and init_a <= i and i <= init_b and \
                        not any(a <= i < b for a, b in lambda_bodies):
                    continue
                shadowed.add(i)
                break
        out.append(shadowed)
    return out


def e_effects(files, caps, intent, fns, types, variables, regions,
              shadowed):
    declared = set(caps["declared"])
    effects = []
    for file_idx, (label, _path, _data, toks) in enumerate(files):
        for i, t in enumerate(toks):
            if t.kind != "id":
                continue
            if t.val in E_ESCAPE_OUTSIDE or t.val == "__cap_check":
                raise Reject("no-native-graph-escape",
                             f"{label}:{t.line}: {t.val} outside subset")
            if t.val == "native":
                raise Reject("no-native-graph-escape",
                             f"{label}:{t.line}: native declaration "
                             "outside subset (escape surface)")
            if i not in regions[file_idx] or i in shadowed[file_idx]:
                continue  # unreachable fn body / shadowed builtin
            prev = toks[i - 1].val if i else ""
            nxt = toks[i + 1].val if i + 1 < len(toks) else ""
            if prev == ".":
                continue
            if t.val in E_EFFECTS:
                if prev == "fn" or nxt != "(":
                    raise Reject("effect-categories-declared",
                                 f"{label}:{t.line}: effect builtin "
                                 f"{t.val} not called directly "
                                 "(aliasing outside subset)")
                cats = E_EFFECTS[t.val]
                missing = [c for c in cats if c not in declared]
                if missing:
                    raise Reject("effect-categories-declared",
                                 f"{label}:{t.line}: {t.val} requires "
                                 f"{','.join(missing)} (not declared)")
                args, _close = e_split_args(toks, i + 1, label)
                targets = []
                if t.val in E_PATH_ARGS:
                    kind, indexes = E_PATH_ARGS[t.val]
                    for idx in indexes:
                        if idx >= len(args):
                            raise Reject("literal-paths-under-roots",
                                         f"{label}:{t.line}: {t.val} "
                                         "missing path argument")
                        a, b = args[idx]
                        lit = e_literal_str(toks, a, b)
                        if lit is None:
                            targets.append({"kind": "dynamic_path",
                                            "capability": kind})
                        else:
                            if caps["roots"][kind] and not \
                                    e_path_under(lit, caps["roots"][kind]):
                                raise Reject(
                                    "literal-paths-under-roots",
                                    f"{label}:{t.line}: literal path "
                                    f"{lit!r} outside {kind} roots "
                                    f"{caps['roots'][kind]}")
                            if not caps["roots"][kind] and \
                                    not e_path_under(lit, ["."]):
                                raise Reject(
                                    "literal-paths-under-roots",
                                    f"{label}:{t.line}: literal path "
                                    f"{lit!r} is absolute/traversing")
                            targets.append({"kind": "literal_path",
                                            "capability": kind,
                                            "value": lit})
                if t.val in E_HOST_ARGS:
                    idx = E_HOST_ARGS[t.val]
                    if idx >= len(args):
                        raise Reject("literal-hosts-allowlisted",
                                     f"{label}:{t.line}: {t.val} "
                                     "missing host argument")
                    a, b = args[idx]
                    lit = e_literal_str(toks, a, b)
                    if lit is None:
                        targets.append({"kind": "dynamic_host"})
                    else:
                        if intent is not None and \
                                lit not in intent["hosts"]:
                            raise Reject(
                                "literal-hosts-allowlisted",
                                f"{label}:{t.line}: literal host "
                                f"{lit!r} not in allowlist "
                                f"{intent['hosts']}")
                        targets.append({"kind": "literal_host",
                                        "value": lit})
                effects.append({"file": label, "line": t.line,
                                "builtin": t.val,
                                "categories": sorted(cats),
                                "targets": targets})
            elif nxt == "(" and prev != "fn" and \
                    t.val not in E_BUILTINS and t.val not in E_KEYWORDS \
                    and t.val not in fns and t.val not in types:
                raise Reject("effect-categories-declared",
                             f"{label}:{t.line}: unknown callee "
                             f"{t.val!r} (outside subset: cannot "
                             "account for its effects)")
    effects.sort(key=lambda e: (e["file"], e["line"], e["builtin"],
                                json.dumps(e["targets"], sort_keys=True)))
    return effects


def e_assigned_in(toks, a, b):
    """Names assigned / redeclared / for-bound in toks[a:b]."""
    names = set()
    for j in range(a, b):
        t = toks[j]
        if t.kind != "id":
            continue
        prev = toks[j - 1].val if j else ""
        nxt = toks[j + 1].val if j + 1 < b else ""
        if prev in ("let", "var", "for"):
            names.add(t.val)
        elif nxt in ("=", "+=", "-=", "*=", "/=", "%=") and prev != ".":
            names.add(t.val)
    return names


def e_top_statements(toks, a, b):
    """Token ranges of top-level statements in a block body."""
    stmts, depth, start = [], 0, a
    for j in range(a, b):
        v = toks[j].val
        if toks[j].kind == "pun" and v in "([{":
            depth += 1
        elif toks[j].kind == "pun" and v in ")]}":
            depth -= 1
            if depth == 0 and v == "}" and start < j + 1 and \
                    (j + 1 >= b or toks[j + 1].val not in
                     ("else", ";", ")", "]", ",", ".")):
                # block statement ends here (if/for/while body);
                # without this the counter step after an if block
                # merged into the if statement and was not seen
                stmts.append((start, j + 1)); start = j + 1
        elif toks[j].kind == "pun" and v == ";" and depth == 0:
            stmts.append((start, j)); start = j + 1
    if start < b:
        stmts.append((start, b))
    return [(s, e) for s, e in stmts if s < e]


def e_aliases(toks, names):
    """Names that may alias a bound collection: direct assignments
    x = y / let x = y anywhere in the file (over-approximate
    across scopes, the safe direction), closed transitively."""
    alias = set(names)
    changed = True
    while changed:
        changed = False
        for j in range(len(toks) - 2):
            # x = y, and typed declarations var x: list = y
            rhs = None
            if toks[j].kind == "id" and toks[j + 1].val == "=":
                rhs = j + 2
            elif toks[j].val in ("let", "var") and \
                    toks[j + 1].kind == "id":
                for k in range(j + 2, min(j + 6, len(toks) - 1)):
                    if toks[k].val == "=":
                        rhs = k + 1
                        break
                    if toks[k].val == ";":
                        break
                if rhs is not None:
                    if toks[rhs].kind == "id" and \
                            toks[rhs].val in alias and \
                            toks[j + 1].val not in alias:
                        alias.add(toks[j + 1].val)
                        changed = True
                    continue
            if rhs is not None and toks[rhs].kind == "id" and \
                    toks[rhs].val in alias and \
                    toks[j].val not in alias:
                alias.add(toks[j].val)
                changed = True
    return alias


def e_callable_call(toks, a, b, fns, variables, shadowed=(),
                    pass_names=(), global_names=()):
    """A call in toks[a:b] that could move a loop counter/bound.

    Variable/lambda/index/member/parenthesised callees may capture
    the counter or bound collection through an alias, so any such
    call declasses. A named user fn cannot capture caller locals:
    it declasses only if the bound collection (or an alias) is
    passed to it, if counter/bound names are top-level globals it
    could assign/grow, or if the body creates a lambda (which
    could capture and be handed over). Unshadowed builtin calls
    are not callable calls -- a local named `len` in some other
    fn must not declass every len() in the program; a builtin
    shadowed at the call site is a variable callee."""
    alias = e_aliases(toks, pass_names) if pass_names else set()
    has_lambda = any(toks[j].val == "fn" and j + 1 < b and
                     toks[j + 1].val == "(" for j in range(a, b))
    for j in range(a, b):
        t = toks[j]
        nxt = toks[j + 1].val if j + 1 < b else ""
        prev = toks[j - 1].val if j else ""
        if t.val in ("]", ")") and nxt == "(":
            return True
        if t.val == "." and j + 2 < b and toks[j + 1].kind == "id" \
                and toks[j + 2].val == "(":
            return True
        if t.kind != "id" or nxt != "(" or prev in (".", "fn"):
            continue
        if j in shadowed:
            return True  # variable/lambda callee: may capture
        if t.val in fns:
            if has_lambda or global_names:
                return True
            if alias:
                # passing the collection (or b.xs / m["xs"]) can
                # grow it; passing an element xs[i] cannot
                args, _c = e_split_args(toks, j + 1, "")
                for x, y in args:
                    if x < y and toks[x].kind == "id" and \
                            toks[x].val in alias and \
                            (y - x == 1 or toks[x + 1].val == "." or
                             (toks[x + 1].val == "[" and any(
                                 toks[k].kind == "str"
                                 for k in range(x, y)))):
                        return True
            continue
        if t.val in E_BUILTINS:
            continue
        if t.val in variables:
            return True
    return False


def e_grows_bound(toks, a, b, names, shadowed=(),
                  kinds=("push", "set")):
    """push/set in toks[a:b] whose first argument is the bound
    collection, an alias, or a member/index chain rooted at one
    (push(b.xs)). Growing a different list (push(out)) cannot
    extend a len(xs) bound or a for over xs."""
    if not names:
        return False
    alias = e_aliases(toks, names)
    for j in range(a, b - 1):
        if toks[j].val in kinds and \
                toks[j + 1].val == "(" and j not in shadowed:
            args, _close = e_split_args(toks, j + 1, "")
            if not args:
                return True
            x, y = args[0]
            if x < y and toks[x].kind == "id" and \
                    toks[x].val in alias and \
                    (y - x == 1 or toks[x + 1].val == "." or
                     (toks[x + 1].val == "[" and any(
                         toks[k].kind == "str"
                         for k in range(x, y)))):
                return True
    return False


def e_while_bounded(toks, cond_a, cond_b, body_a, body_b, fns,
                    variables, shadowed=(), globals_=()):
    """Declared pattern: while (i < RHS [and REST]) / (i <= RHS)
    with i stepped by a positive literal at top level (first
    statement, or no continue anywhere), i assigned nowhere else,
    RHS names (and the len() list) unmodified in the body, and no
    dangerous callable call in body or REST (variable callee =
    captured-cell mutation; named fn only when it could reach the
    bound collection/global). Mirror >/>=."""
    if cond_b - cond_a < 3:
        return False
    counter, op = toks[cond_a], toks[cond_a + 1]
    rhs_a = cond_a + 2
    if counter.kind == "id" and cond_b - cond_a >= 5 and \
            toks[cond_a + 1].val in ("+", "-") and \
            toks[cond_a + 2].kind == "num" and \
            toks[cond_a + 3].val in ("<", "<=", ">", ">="):
        op, rhs_a = toks[cond_a + 3], cond_a + 4  # while (i + 1 < n)
    if counter.kind != "id" or op.val not in ("<", "<=", ">", ">="):
        return False
    rhs = toks[rhs_a:cond_b]
    # optional trailing `and REST`: REST may read the counter and
    # call named fns, but no dangerous call may move the bound
    rest_a = None
    depth = 0
    for k, t in enumerate(rhs):
        if t.kind == "pun" and t.val in "([{":
            depth += 1
        elif t.kind == "pun" and t.val in ")]}":
            depth -= 1
        elif depth == 0 and t.val in ("and", "&&"):
            rest_a = rhs_a + k + 1
            rhs = rhs[:k]
            break
        elif depth == 0 and t.val in ("or", "||"):
            return False
    if not rhs or any(t.val == counter.val for t in rhs):
        return False
    rhs_names, has_len = set(), False
    for k, t in enumerate(rhs):
        if t.kind == "id":
            if t.val == "len" and k + 1 < len(rhs) and \
                    rhs[k + 1].val == "(":
                if rhs_a + k in shadowed:
                    return False  # shadowed len is a user callable
                has_len = True
            elif t.val in ("true", "false", "nil"):
                return False
            else:
                rhs_names.add(t.val)
        if t.val == "(" and (k == 0 or rhs[k - 1].val != "len"):
            return False  # only len(...) calls in the bound
    assigned = e_assigned_in(toks, body_a, body_b)
    if rhs_names & assigned:
        return False
    # push grows a list, set grows a map: either can extend a
    # len(...) bound when it grows that collection or an alias
    if has_len and e_grows_bound(toks, body_a, body_b, rhs_names,
                                 shadowed):
        return False
    pass_names = rhs_names if has_len else set()
    global_names = ({counter.val} | rhs_names) & set(globals_)
    if e_callable_call(toks, body_a, body_b, fns, variables,
                       shadowed, pass_names, global_names):
        return False
    if rest_a is not None and e_callable_call(
            toks, rest_a, cond_b, fns, variables, shadowed,
            pass_names, global_names):
        return False
    # member bound (len(b.xs), i < b.n): reassigning that field
    # in the body replaces/grows what the bound reads
    if any(t.val == "." for t in rhs) and any(
            toks[j].val == "." and j + 2 < body_b and
            toks[j + 1].kind == "id" and toks[j + 1].val in rhs_names
            and toks[j + 2].val in ("=", "+=", "-=", "*=", "/=", "%=")
            for j in range(body_a, body_b)):
        return False
    # exactly one assignment to the counter, of the step form, at
    # top level of the body
    steps = []
    for s, e in e_top_statements(toks, body_a, body_b):
        seg = [t.val for t in toks[s:e]]
        if len(seg) == 3 and seg[0] == counter.val and \
                seg[1] in ("+=", "-=") and toks[s + 2].kind == "num":
            steps.append((s, seg[1], float(seg[2])))
        elif len(seg) == 5 and seg[0] == counter.val and seg[1] == "=" \
                and seg[2] == counter.val and seg[3] in ("+", "-") \
                and toks[s + 4].kind == "num":
            steps.append((s, "+=" if seg[3] == "+" else "-=",
                          float(seg[4])))
    if len(steps) != 1:
        return False
    step_at, step_op, step_val = steps[0]
    if step_val <= 0:
        return False
    if op.val in ("<", "<=") and step_op != "+=":
        return False
    if op.val in (">", ">=") and step_op != "-=":
        return False
    # counter assigned nowhere else (any depth)
    count = 0
    for j in range(body_a, body_b):
        if toks[j].kind == "id" and toks[j].val == counter.val:
            prev = toks[j - 1].val if j else ""
            nxt = toks[j + 1].val if j + 1 < body_b else ""
            if prev in ("let", "var", "for") or \
                    nxt in ("=", "+=", "-=", "*=", "/=", "%="):
                count += 1
    if count != 1:
        return False
    has_continue = any(toks[j].val == "continue"
                       for j in range(body_a, body_b))
    stmts = e_top_statements(toks, body_a, body_b)
    if has_continue and (not stmts or stmts[0][0] != step_at):
        return False
    return True


def e_for_bounded(toks, iter_a, iter_b, body_a, body_b, fns,
                  variables, shadowed=(), globals_=()):
    """for x in xs: bounded if the body cannot grow the iterated
    list: no push( anywhere in the body (set cannot grow a list),
    no callable call (alias growth), and the iterable name (when a
    plain variable) is not assigned in the body."""
    plain = iter_b - iter_a == 1 and toks[iter_a].kind == "id"
    if e_grows_bound(toks, body_a, body_b,
                     {toks[j].val for j in range(iter_a, iter_b)
                      if toks[j].kind == "id"}, shadowed,
                     ("push",) if plain else ("push", "set")):
        return False
    iter_names_all = {toks[j].val for j in range(iter_a, iter_b)
                      if toks[j].kind == "id"}
    if e_callable_call(toks, body_a, body_b, fns, variables,
                       shadowed, iter_names_all,
                       iter_names_all & set(globals_)):
        return False
    if iter_b - iter_a == 1 and toks[iter_a].kind == "id":
        if toks[iter_a].val in e_assigned_in(toks, body_a, body_b):
            return False
    else:
        # non-plain iterable (b.xs, m["xs"]): set/member-assign in
        # the body can replace the collection being iterated
        if e_grows_bound(toks, body_a, body_b,
                         {toks[j].val for j in range(iter_a, iter_b)
                          if toks[j].kind == "id"}, shadowed):
            return False
        iter_names = {toks[j].val for j in range(iter_a, iter_b)
                      if toks[j].kind == "id"}
        if any(toks[j].val == "." for j in range(iter_a, iter_b)) \
                and any(
                    toks[j].val == "." and j + 2 < body_b and
                    toks[j + 1].kind == "id" and
                    toks[j + 1].val in iter_names and
                    toks[j + 2].val in ("=", "+=", "-=", "*=", "/=",
                                        "%=")
                    for j in range(body_a, body_b)):
            return False
    return True


def e_loops(files, fns, variables, has_budget, regions, shadowed,
            allow_unproven=False):
    loops = []
    for file_idx, (label, _path, _data, toks) in enumerate(files):
        globals_, depth = set(), 0
        for j, t in enumerate(toks):
            if t.kind == "pun" and t.val == "{":
                depth += 1
            elif t.kind == "pun" and t.val == "}":
                depth -= 1
            elif depth == 0 and t.val in ("let", "var") and \
                    j + 1 < len(toks) and toks[j + 1].kind == "id":
                globals_.add(toks[j + 1].val)
        i = 0
        while i < len(toks):
            t = toks[i]
            if i not in regions[file_idx]:
                i += 1; continue
            prev = toks[i - 1].val if i else ""
            if t.kind == "id" and t.val == "while" and prev != "." and \
                    i + 1 < len(toks) and toks[i + 1].val == "(":
                cond_close = e_match(toks, i + 1, label)
                if cond_close + 1 >= len(toks) or \
                        toks[cond_close + 1].val != "{":
                    raise Reject("loops-bounded-or-budgeted",
                                 f"{label}:{t.line}: while without "
                                 "{{ }} body (outside subset)")
                body_close = e_match(toks, cond_close + 1, label)
                bounded = e_while_bounded(toks, i + 2, cond_close,
                                          cond_close + 2, body_close,
                                          fns, variables,
                                          shadowed[file_idx], globals_)
                loops.append((label, t.line, "while", bounded))
                i += 1; continue
            if t.kind == "id" and t.val == "for" and prev != "." and \
                    i + 2 < len(toks) and toks[i + 1].kind == "id" and \
                    toks[i + 2].val == "in":
                depth, body = 0, -1
                for j in range(i + 3, len(toks)):
                    if toks[j].kind == "pun" and toks[j].val in "([":
                        depth += 1
                    elif toks[j].kind == "pun" and toks[j].val in ")]":
                        depth -= 1
                    elif toks[j].kind == "pun" and toks[j].val == "{" and depth == 0:
                        body = j; break
                    elif toks[j].kind == "pun" and toks[j].val == ";" and depth == 0:
                        break
                if body < 0:
                    raise Reject("loops-bounded-or-budgeted",
                                 f"{label}:{t.line}: for without "
                                 "{{ }} body (outside subset)")
                body_close = e_match(toks, body, label)
                bounded = e_for_bounded(toks, i + 3, body, body + 1,
                                        body_close, fns, variables,
                                        shadowed[file_idx], globals_)
                loops.append((label, t.line, "for", bounded))
                i += 1; continue
            i += 1
    out = []
    for label, line, kind, bounded in loops:
        if bounded:
            verdict = "bounded"
        elif has_budget:
            verdict = "budget"
        elif allow_unproven:
            verdict = "unbounded"
        else:
            raise Reject("loops-bounded-or-budgeted",
                         f"{label}:{line}: {kind} loop not provably "
                         "bounded and no intent ops budget")
        out.append({"file": label, "line": line, "kind": kind,
                    "verdict": verdict})
    out.sort(key=lambda x: (x["file"], x["line"], x["kind"]))
    return out


def e_recursion(bodies, lambdas, variables, fns, has_budget,
                reachable, regions, shadowed=(),
                allow_unproven=False):
    edges = {name: set() for name in bodies if name in reachable}
    for name, spans in bodies.items():
        if name not in reachable:
            continue
        for _label, a, b, toks, _decl, _fi in spans:
            for j in range(a, b):
                if toks[j].kind == "id" and toks[j].val in fns and \
                        j + 1 < b and toks[j + 1].val == "(" and \
                        toks[j - 1].val not in (".", "fn"):
                    edges[name].add(toks[j].val)
    recursive = []
    for name in sorted(edges):
        stack, seen = list(edges[name]), set()
        while stack:
            cur = stack.pop()
            if cur == name:
                recursive.append(name); break
            if cur in seen:
                continue
            seen.add(cur)
            stack.extend(edges.get(cur, ()))
    # anonymous lambda calling a variable: possible self-recursion
    # through a captured binding -- outside the bounded pattern
    lambda_var_call = False
    for _label, a, b, toks, _decl, fi in lambdas:
        if a not in regions[fi]:
            continue
        for j in range(a, b):
            if toks[j].kind == "id" and j + 1 < b and \
                    toks[j + 1].val == "(" and \
                    toks[j - 1].val != "." and \
                    (j in shadowed[fi] or
                     (toks[j].val in variables and
                      toks[j].val not in E_BUILTINS)):
                lambda_var_call = True
    if (recursive or lambda_var_call) and not has_budget and \
            not allow_unproven:
        raise Reject("recursion-bounded-or-budgeted",
                     f"recursion {recursive or ['<lambda>']} without "
                     "intent ops budget")
    verdict = "none" if not recursive and not lambda_var_call \
        else ("budget" if has_budget else "unproven")
    return {"recursive_functions": recursive,
            "lambda_variable_call": lambda_var_call, "verdict": verdict}


def e_claim(source: pathlib.Path, std_root: pathlib.Path,
            allow_unproven=False):
    files, import_records = e_load(source, std_root)
    root_label, _p, root_data, root_toks = files[0]
    # declarations only in the root file
    for label, _path, _data, toks in files[1:]:
        depth = 0
        for t in toks:
            if t.kind == "pun" and t.val == "{":
                depth += 1
            elif t.kind == "pun" and t.val == "}":
                depth -= 1
            elif depth == 0 and t.kind == "id" and \
                    t.val in ("intent", "capabilities"):
                raise Reject("intent-wellformed",
                             f"{label}:{t.line}: {t.val} in imported "
                             "module (root file only)")
    intent, caps = e_parse_decls(root_toks, root_label)
    if caps is None:
        raise Reject("capabilities-declared",
                     "no capabilities declaration: legacy full access "
                     "is outside the subset, no proof")
    if intent is not None:
        bad = [c for c in ("native", "graphics", "process", "thread")
               if c in caps["declared"]]
        if bad:
            raise Reject("agent-coherence",
                         f"intent agent refuses {','.join(bad)}")
        rootless_file = [c for c in caps["rootless"]
                         if c in ("file_read", "file_write")]
        if rootless_file:
            raise Reject("agent-coherence",
                         "intent agent requires rooted "
                         f"{','.join(rootless_file)}")
        if "network" in caps["declared"] and not intent["hosts"]:
            raise Reject("agent-coherence",
                         "network capability requires a host clause")
    fns, types, variables, bodies, lambdas = e_collect_defs(files)
    regions, reachable = e_reachable(files, bodies)
    shadowed = e_shadowed(files)
    effects = e_effects(files, caps, intent, fns, types, variables,
                        regions, shadowed)
    has_budget = intent is not None
    loops = e_loops(files, fns, variables, has_budget, regions,
                    shadowed, allow_unproven)
    recursion = e_recursion(bodies, lambdas, variables, fns,
                            has_budget, reachable, regions, shadowed,
                            allow_unproven)
    if all(l["verdict"] == "bounded" for l in loops) and \
            recursion["verdict"] == "none":
        termination = "statically-bounded"
    elif has_budget:
        termination = "ops-budget"
    else:
        # Only reachable with allow_unproven: the certificate
        # proves permissions/budget and states termination is
        # NOT proven, instead of refusing to certify anything.
        termination = "unproven"
    claim = {
        "subset": SUBSET,
        "mode": "agent" if intent is not None else "capped",
        "capabilities": caps,
        "intent": intent,
        "imports": import_records,
        "reachable_functions": sorted(reachable),
        "effects": effects,
        "loops": loops,
        "recursion": recursion,
        "termination": termination,
        "dynamic_targets": sum(
            1 for e in effects for tg in e["targets"]
            if tg["kind"].startswith("dynamic")),
    }
    source_sha = hashlib.sha256(root_data).hexdigest()
    return {"schema": SCHEMA, "rules": list(RULES),
            "source": {"name": root_label, "sha256": source_sha,
                       "bytes": len(root_data)},
            "claim": claim, "digest": _digest(source_sha, claim)}


def emit(source, std_root=None, allow_unproven=False):
    return e_claim(pathlib.Path(source),
                   pathlib.Path(std_root) if std_root
                   else ROOT / "std", allow_unproven)


# =====================================================================
# SECTION V -- VERIFIER (independent re-derivation; calls no E code)
# =====================================================================
V_CATEGORIES = {
    "read_text": ["file_read"], "try_read_text": ["file_read"],
    "try_read_bytes": ["file_read"], "file_exists": ["file_read"],
    "try_list_dir": ["file_read"], "try_stat": ["file_read"],
    "try_cwd": ["file_read"],
    "write_text": ["file_write"], "append_text": ["file_write"],
    "try_write_text": ["file_write"],
    "try_write_text_atomic": ["file_write"],
    "try_claim_file_lock": ["file_write"],
    "try_write_bytes": ["file_write"], "try_mkdir": ["file_write"],
    "try_remove_dir": ["file_write"], "try_remove_file": ["file_write"],
    "try_rename": ["file_write"],
    "env": ["env"], "try_set_env": ["env"],
    "try_run": ["process"], "getpid": ["process"],
    "read_stdin": ["stdin"],
    "try_tcp_connect": ["network"], "try_tcp_send": ["network"],
    "try_tcp_recv": ["network"], "try_tcp_close": ["network"],
    "try_tcp_listen": ["network"], "try_tcp_accept": ["network"],
    "try_tcp_send_bytes": ["network"], "try_tcp_recv_bytes": ["network"],
    "try_poll": ["network"], "try_https_request": ["network"],
    "try_sqlite_open": ["file_read", "file_write"],
    "try_gfx_open": ["graphics"], "try_gfx_draw": ["graphics"],
    "try_gfx_present": ["graphics"], "try_gfx_close": ["graphics"],
    "try_gfx_clipboard": ["graphics"],
    "try_gfx_save": ["file_write", "graphics"],
    "try_thread_spawn": ["thread"], "try_thread_join": ["thread"],
    "try_thread_cancel": ["thread"], "try_thread_channel": ["thread"],
    "try_thread_send": ["thread"], "try_thread_recv": ["thread"],
    "try_thread_close": ["thread"],
}
V_PATH = {}
for _k in ("read_text", "try_read_text", "try_read_bytes", "file_exists",
           "try_list_dir", "try_stat"):
    V_PATH[_k] = ("file_read", [0])
for _k in ("write_text", "append_text", "try_write_text",
           "try_write_text_atomic", "try_claim_file_lock",
           "try_write_bytes", "try_mkdir", "try_remove_dir",
           "try_remove_file", "try_sqlite_open"):
    V_PATH[_k] = ("file_write", [0])
V_PATH["try_rename"] = ("file_write", [0, 1])
V_PATH["try_gfx_save"] = ("file_write", [1])
V_HOST = {"try_tcp_connect": 0, "try_tcp_listen": 0,
          "try_https_request": 1}
V_KNOWN = set(V_CATEGORIES) | set(
    "print str type list map push get set len has assert split join "
    "lower contains slice keys range sqrt abs floor ceil args gc "
    "memory_used try_parse_int __json_parse __json_write __upper __parse_int_or __csv_next __raster_shaded __hash __sort_keyed __strlist_op now_epoch monotonic sleep_ms exit sin "
    "cos tan asin acos atan atan2 sinh cosh tanh log log10 exp pow "
    "try_sqlite_available try_sqlite_exec try_sqlite_query "
    "try_sqlite_close try_arr_create try_arr_op try_arr_stats "
    "try_arr_shape try_arr_get try_arr_close".split())
V_TOKEN_RE = re.compile(r"""
      (?P<ws>[ \t\r]+)
    | (?P<nl>\n)
    | (?P<comment>\#[^\n]*|//[^\n]*)
    | (?P<str>"(?:\\.|[^"\\\n])*")
    | (?P<num>0[xX][0-9A-Fa-f]+|[0-9][0-9.]*(?:[eE][+-]?[0-9]+)?)
    | (?P<id>[A-Za-z_][A-Za-z0-9_]*)
    | (?P<pun>->|==|!=|<=|>=|&&|\|\||\+=|-=|\*=|/=|%=|[(){}[\];,.:=<>+\-*/%!])
    """, re.VERBOSE)


def v_fstring(text, i, line, label):
    """Verifier-side f-string scan (audit fresco): same contract as
    the emitter's, independently written -- interpolation tokens are
    emitted so effect/host/path scans see inside f"...{...}"."""
    n, j, segments, buf = len(text), i + 2, [], ""
    table = {"n": "\n", "r": "\r", "t": "\t", "\\": "\\", '"': '"',
             "{": "{", "}": "}"}
    while True:
        if j >= n or text[j] == "\n":
            raise Reject("verify-lex",
                         f"{label}:{line}: unterminated f-string")
        ch = text[j]
        if ch == '"':
            j += 1
            break
        if ch == "\\":
            e = text[j + 1] if j + 1 < n else ""
            if e not in table:
                raise Reject("verify-lex",
                             f"{label}:{line}: bad escape")
            buf += table[e]; j += 2; continue
        if text[j:j + 2] in ("{{", "}}"):
            buf += ch; j += 2; continue
        if ch == "{":
            if buf:
                segments.append(("str", buf)); buf = ""
            depth, k = 1, j + 1
            while k < n and depth:
                if text[k:k + 2] == 'f"':
                    _t, k = v_fstring(text, k, line, label)
                    continue
                if text[k] == '"':
                    k += 1
                    while k < n and text[k] not in '"\n':
                        k += 2 if text[k] == "\\" else 1
                    k += 1
                    continue
                depth += (text[k] == "{") - (text[k] == "}")
                if depth:
                    k += 1
            if depth:
                raise Reject("verify-lex",
                             f"{label}:{line}: unterminated f-string")
            segments.append(("expr", text[j + 1:k]))
            j = k + 1
            continue
        buf += ch; j += 1
    if buf or not segments:
        segments.append(("str", buf))
    if len(segments) == 1 and segments[0][0] == "str":
        return [("str", segments[0][1], line)], j
    out = [("pun", "(", line)]
    for idx, (kind, val) in enumerate(segments):
        if idx:
            out.append(("pun", "+", line))
        if kind == "str":
            out.append(("str", val, line))
        else:
            out.append(("pun", "(", line))
            out.extend((k2, v2, line) for k2, v2, _l in
                       v_lex(val, label))
            out.append(("pun", ")", line))
    out.append(("pun", ")", line))
    return out, j


def v_lex(text, label):
    if text.startswith("\ufeff"):
        text = text[1:]
    toks, line, pos = [], 1, 0
    while pos < len(text):
        if text[pos:pos + 2] == 'f"':
            ftoks, pos = v_fstring(text, pos, line, label)
            toks.extend(ftoks)
            continue
        m = V_TOKEN_RE.match(text, pos)
        if m is None:
            raise Reject("verify-lex",
                         f"{label}:{line}: bad character "
                         f"{text[pos]!r}")
        pos = m.end()
        kind = m.lastgroup
        if kind == "nl":
            line += 1
        elif kind in ("ws", "comment"):
            pass
        elif kind == "str":
            raw, out, k = m.group()[1:-1], [], 0
            while k < len(raw):
                if raw[k] == "\\":
                    esc = raw[k + 1]
                    table = {"n": "\n", "r": "\r", "t": "\t",
                             "\\": "\\", '"': '"'}
                    if esc not in table:
                        raise Reject("verify-lex",
                                     f"{label}:{line}: bad escape")
                    out.append(table[esc]); k += 2
                else:
                    out.append(raw[k]); k += 1
            toks.append(("str", "".join(out), line))
        else:
            toks.append((kind, m.group(), line))
    return toks


def v_close(toks, i, label):
    want = {"(": ")", "{": "}", "[": "]"}[toks[i][1]]
    depth = 0
    for j in range(i, len(toks)):
        if toks[j][0] == "pun" and toks[j][1] == toks[i][1]:
            depth += 1
        elif toks[j][0] == "pun" and toks[j][1] == want:
            depth -= 1
            if depth == 0:
                return j
    raise Reject("verify-lex", f"{label}:{toks[i][2]}: unbalanced")


def v_args(toks, i, label):
    close = v_close(toks, i, label)
    parts, depth, start = [], 0, i + 1
    for j in range(i + 1, close):
        if toks[j][0] == "pun" and toks[j][1] in "([{":
            depth += 1
        elif toks[j][0] == "pun" and toks[j][1] in ")]}":
            depth -= 1
        elif toks[j][0] == "pun" and toks[j][1] == "," and not depth:
            parts.append((start, j)); start = j + 1
    if start < close or parts:
        parts.append((start, close))
    return parts


def v_fold(toks, a, b):
    seg = toks[a:b]
    while len(seg) >= 2 and seg[0][0] == "pun" and seg[0][1] == "(" and seg[-1][0] == "pun" and seg[-1][1] == ")":
        depth, wraps = 0, True
        for k, t in enumerate(seg):
            if t[0] == "pun" and t[1] == "(":
                depth += 1
            elif t[0] == "pun" and t[1] == ")":
                depth -= 1
                if not depth and k != len(seg) - 1:
                    wraps = False
        if not wraps:
            break
        seg = seg[1:-1]
    if not seg or len(seg) % 2 == 0:
        return None
    vals = []
    for k, t in enumerate(seg):
        if k % 2 == 0:
            if t[0] != "str":
                return None
            vals.append(t[1])
        elif t[1] != "+":
            return None
    return "".join(vals)


def v_under(path, roots):
    if not path or path[0] in "/\\" or ":" in path or "\\" in path:
        return False
    if ".." in path.split("/"):
        return False
    return any(r == "." or path == r or path.startswith(r + "/")
               for r in roots)


def v_root_ok(root):
    return (1 <= len(root) <= 200 and root[0] not in "/\\"
            and ":" not in root and "\\" not in root
            and "//" not in root
            and not (len(root) > 1 and root.endswith("/"))
            and all(ch.isalnum() or ch in "/_.-" for ch in root)
            and (root == "." or all(p not in (".", "..")
                                    for p in root.split("/"))))


def v_load(source, std_root):
    files, records, seen, queue = [], [], set(), \
        [(source.resolve(), source.name, None)]
    while queue:
        path, label, spec = queue.pop(0)
        if path in seen:
            continue
        seen.add(path)
        data = path.read_bytes()
        try:
            text = data.decode("utf-8")
        except UnicodeDecodeError:
            raise Reject("verify-lex", f"{label}: not UTF-8")
        toks = v_lex(text, label)
        files.append((label, path, data, toks))
        if spec is not None:
            try:
                resolved = str(path.relative_to(ROOT))
            except ValueError:
                resolved = path.name
            rec = {"spec": spec, "resolved": resolved,
                   "sha256": hashlib.sha256(data).hexdigest(),
                   "bytes": len(data)}
            if rec not in records:
                records.append(rec)
        depth = 0
        for i, (kind, val, line) in enumerate(toks):
            if kind == "pun" and val == "{":
                depth += 1
            elif kind == "pun" and val == "}":
                depth -= 1
            elif kind == "id" and val == "import":
                if depth:
                    raise Reject("verify-imports",
                                 f"{label}:{line}: import not top-level")
                if i + 1 >= len(toks) or toks[i + 1][0] not in ("str", "id"):
                    raise Reject("verify-imports",
                                 f"{label}:{line}: bad import")
                ispec = toks[i + 1][1]
                if ispec.startswith("pkg:") or \
                        ".." in ispec.split("/") or \
                        ispec.startswith("/") or "\\" in ispec or \
                        ":" in ispec:
                    raise Reject("verify-imports",
                                 f"{label}:{line}: import {ispec!r} "
                                 "outside subset")
                # Same resolution as the compiler: local std/
                # shadow first for short imports, importer-
                # relative quoted paths, std/-component fallback.
                if "/" not in ispec and not ispec.endswith(".n3"):
                    cands = [path.parent / "std" / (ispec + ".n3"),
                             std_root / (ispec + ".n3")]
                else:
                    cands = [path.parent / ispec]
                    parts = ispec.split("/")
                    if "std" in parts:
                        cands.append(std_root / "/".join(
                            parts[parts.index("std") + 1:]))
                target = next((c.resolve() for c in cands if c.is_file()),
                              None)
                if target is None:
                    raise Reject("verify-imports",
                                 f"{label}:{line}: import {ispec!r} "
                                 "not found")
                try:
                    tlabel = str(target.relative_to(ROOT))
                except ValueError:
                    tlabel = target.name
                queue.append((target, tlabel, ispec))
    records.sort(key=lambda r: (r["resolved"], r["spec"]))
    return files, records


def v_decls(toks, label):
    intent = caps = None
    depth, seen_code, i = 0, False, 0
    while i < len(toks):
        kind, val, line = toks[i]
        if kind == "pun" and val == "{":
            depth += 1; i += 1; continue
        if kind == "pun" and val == "}":
            depth -= 1; i += 1; continue
        if depth == 0 and kind == "id" and val in ("intent",
                                                   "capabilities"):
            if seen_code:
                raise Reject("verify-decls",
                             f"{label}:{line}: declaration after code")
            if val == "intent":
                if intent is not None:
                    raise Reject("verify-decls", "duplicate intent")
                intent, i = v_intent(toks, i, label)
            else:
                if caps is not None:
                    raise Reject("verify-decls", "duplicate capabilities")
                caps, i = v_caps(toks, i, label)
            continue
        if depth == 0 and kind == "id" and val == "import":
            while i < len(toks) and not (toks[i][0] == "pun" and toks[i][1] == ";"):
                i += 1
            i += 1; continue
        if depth == 0:
            seen_code = True
        i += 1
    if depth:
        raise Reject("verify-lex", f"{label}: unbalanced braces")
    return intent, caps


def v_host_ok(host):
    if host[:1] in (".", "-") or host[-1:] in (".", "-"):
        return False
    if ".." in host or "//" in host:
        return False
    return all(ord(ch) < 128 and (ch.isalnum() or ch in "._-:")
               for ch in host)


def v_intent(toks, i, label):
    line, j = toks[i][2], i + 1
    if j >= len(toks) or toks[j][1] != "agent":
        raise Reject("verify-decls", f"{label}:{line}: expected agent")
    j += 1
    out = {"time_ms": 10000, "ops": 10000000, "memory_kb": 32768,
           "output_bytes": 262144, "seed": None, "hosts": []}
    limits = {"time_ms": (1, 3600000), "ops": (1, 2000000000),
              "memory_kb": (256, 65536), "output_bytes": (0, 16777216),
              "seed": (0, 9007199254740991)}
    seen = set()
    while j < len(toks) and toks[j][1] == ",":
        j += 1
        if j >= len(toks) or toks[j][0] != "id":
            raise Reject("verify-decls", f"{label}:{line}: bad clause")
        clause = toks[j][1]; j += 1
        if clause == "host":
            if len(out["hosts"]) >= 8 or j >= len(toks) or \
                    toks[j][0] != "str" or \
                    not (1 <= len(toks[j][1]) <= 125) or \
                    not v_host_ok(toks[j][1]) or \
                    toks[j][1] in out["hosts"]:
                raise Reject("verify-decls",
                             f"{label}:{line}: bad/duplicate host")
            out["hosts"].append(toks[j][1]); j += 1
        elif clause in limits and clause not in seen:
            seen.add(clause)
            if j >= len(toks) or toks[j][0] != "num":
                raise Reject("verify-decls",
                             f"{label}:{line}: {clause} needs number")
            val = float(toks[j][1]); j += 1
            lo, hi = limits[clause]
            if val != int(val) or not (lo <= val <= hi):
                raise Reject("verify-decls",
                             f"{label}:{line}: {clause} out of range")
            out[clause] = int(val)
        else:
            raise Reject("verify-decls",
                         f"{label}:{line}: unknown/duplicate {clause!r}")
    if j >= len(toks) or toks[j][1] != ";":
        raise Reject("verify-decls", f"{label}:{line}: expected ';'")
    return out, j + 1


def v_caps(toks, i, label):
    line, j = toks[i][2], i + 1
    roots = {"file_read": [], "file_write": []}
    declared, rootless = [], []
    if j < len(toks) and toks[j][1] == ";":
        return {"declared": [], "roots": roots, "rootless": []}, j + 1
    valid = {"file_read", "file_write", "env", "process", "network",
             "stdin", "native", "graphics", "thread"}
    while True:
        if j >= len(toks) or toks[j][0] != "id" or toks[j][1] not in valid:
            raise Reject("verify-decls",
                         f"{label}:{line}: unknown capability")
        cap = toks[j][1]; j += 1
        if j < len(toks) and toks[j][0] == "str":
            root = toks[j][1]; j += 1
            if cap not in roots or cap in rootless or \
                    not v_root_ok(root) or root in roots[cap] or \
                    len(roots[cap]) >= 8:
                raise Reject("verify-decls",
                             f"{label}:{line}: bad root for {cap}")
            roots[cap].append(root)
        else:
            if cap in rootless or (cap in roots and roots[cap]):
                raise Reject("verify-decls",
                             f"{label}:{line}: duplicate/mixed {cap}")
            rootless.append(cap)
        if cap not in declared:
            declared.append(cap)
        if j < len(toks) and toks[j][1] == ",":
            j += 1; continue
        if j < len(toks) and toks[j][1] == ";":
            return ({"declared": sorted(declared), "roots": roots,
                     "rootless": sorted(rootless)}, j + 1)
        raise Reject("verify-decls",
                     f"{label}:{line}: expected ',' or ';'")


def v_defs(files):
    fns, types, variables, bodies, lambdas = set(), set(), set(), {}, []
    for fi, (label, _p, _d, toks) in enumerate(files):
        for i, (kind, val, _line) in enumerate(toks):
            if kind != "id":
                continue
            if val == "fn" and i + 1 < len(toks) and \
                    (toks[i + 1][0] == "id" or toks[i + 1][1] == "("):
                k = i + 1
                name = None
                if k < len(toks) and toks[k][0] == "id":
                    name = toks[k][1]; fns.add(name); k += 1
                if k < len(toks) and toks[k][0] == "pun" and toks[k][1] == "(":
                    close = v_close(toks, k, label)
                    expect = True
                    for j in range(k + 1, close):
                        if expect and toks[j][0] == "id":
                            variables.add(toks[j][1]); expect = False
                        elif toks[j][0] == "pun" and toks[j][1] == ",":
                            expect = True
                    k = close + 1
                while k < len(toks) and not (toks[k][0] == "pun" and toks[k][1] in ("{", ";")):
                    k += 1
                if k < len(toks) and toks[k][0] == "pun" and toks[k][1] == "{":
                    span = (label, k + 1, v_close(toks, k, label),
                            toks, i, fi)
                    if name:
                        bodies.setdefault(name, []).append(span)
                    else:
                        lambdas.append(span)
            elif val == "type" and i + 1 < len(toks) and \
                    toks[i + 1][0] == "id":
                types.add(toks[i + 1][1])
            elif val in ("let", "var", "for") and i + 1 < len(toks) and \
                    toks[i + 1][0] == "id":
                variables.add(toks[i + 1][1])
    return fns, types, variables, bodies, lambdas


def v_reachable(files, bodies):
    # Roots: top-level tokens of every file plus main; closure
    # over identifier references to fn names (value references
    # count, same-named bodies all count). No main and no root
    # script: library, everything reachable.
    regions = []
    for fi, (label, _p, _d, toks) in enumerate(files):
        hidden = set()
        for spans in bodies.values():
            for _l, a, b, _t, decl, sfi in spans:
                if sfi == fi:
                    hidden.update(range(decl, b + 1))
        for i, (kind, val, _line) in enumerate(toks):
            if kind == "id" and val == "type" and \
                    i + 2 < len(toks) and toks[i + 2][1] == "{":
                hidden.update(range(i, v_close(toks, i + 2, label) + 1))
        regions.append(set(range(len(toks))) - hidden)
    toks = files[0][3]
    script, i = False, 0
    while i < len(toks):
        if i not in regions[0] or toks[i][1] == ";":
            i += 1
        elif toks[i][0] == "id" and toks[i][1] in (
                "import", "intent", "capabilities"):
            while i < len(toks) and toks[i][1] != ";":
                i += 1
            i += 1
        else:
            script = True
            break
    reach = {"main"} if "main" in bodies else \
        (set() if script else set(bodies))
    grew = True
    while grew:
        grew = False
        for name in reach:
            for _l, a, b, _t, _decl, fi in bodies.get(name, ()):
                if not set(range(a, b)) <= regions[fi]:
                    regions[fi].update(range(a, b))
                    grew = True
        for fi, (_l, _p, _d, toks) in enumerate(files):
            for i in list(regions[fi]):
                kind, val, _line = toks[i]
                if kind == "id" and val in bodies and val not in reach \
                        and (not i or toks[i - 1][1] != "fn"):
                    reach.add(val)
                    grew = True
    return regions, reach


def v_shadowed(files):
    # Indexes denoting a local/param/for binding rather than the
    # builtin of the same name. Scope = enclosing block (params:
    # fn body; for: loop body); a let/var binding counts only
    # after its declaration statement, except inside a lambda
    # body in the initializer, which executes later.
    result = []
    for label, _p, _d, toks in files:
        parent = {}
        stack = []
        for i, (kind, val, _line) in enumerate(toks):
            if kind == "pun" and val == "{":
                stack.append(i)
            elif kind == "pun" and val == "}" and stack:
                parent[stack.pop()] = i
        def enclosing(i):
            best = None
            for open_i, close_i in parent.items():
                if open_i < i < close_i and (best is None or
                                             open_i > best[0]):
                    best = (open_i, close_i)
            return best
        binds = {}
        marked = set()
        lambda_spans = []
        for i, (kind, val, _line) in enumerate(toks):
            if kind != "id":
                continue
            if val == "fn":
                k = i + 1 + (1 if i + 1 < len(toks) and
                             toks[i + 1][0] == "id" else 0)
                if k < len(toks) and toks[k][1] == "(":
                    close = v_close(toks, k, label)
                    body = close + 1
                    while body < len(toks) and \
                            toks[body][1] not in ("{", ";"):
                        body += 1
                    if body < len(toks) and toks[body][1] == "{":
                        body_b = v_close(toks, body, label)
                        if toks[i + 1][1] == "(":
                            lambda_spans.append((body, body_b))
                        expect = True
                        for j in range(k + 1, close):
                            if expect and toks[j][0] == "id":
                                marked.add(j)
                                binds.setdefault(toks[j][1], []).append(
                                    (body, body_b, body, -1, -1))
                                expect = False
                            elif toks[j][1] == ",":
                                expect = True
            elif val in ("let", "var") and i + 1 < len(toks) and \
                    toks[i + 1][0] == "id":
                depth, end = 0, len(toks)
                for j in range(i + 2, len(toks)):
                    if toks[j][0] == "pun" and toks[j][1] in "([{":
                        depth += 1
                    elif toks[j][0] == "pun" and toks[j][1] in ")]}":
                        if not depth:
                            end = j
                            break
                        depth -= 1
                    elif toks[j][1] == ";" and not depth:
                        end = j
                        break
                enc = enclosing(i)
                scope = enc if enc else (-1, len(toks))
                marked.add(i + 1)
                binds.setdefault(toks[i + 1][1], []).append(
                    (scope[0], scope[1], end, i + 2, end))
            elif val == "for" and i + 1 < len(toks) and \
                    toks[i + 1][0] == "id":
                names = [i + 1]
                if i + 3 < len(toks) and toks[i + 2][1] == "," and \
                        toks[i + 3][0] == "id":
                    names.append(i + 3)
                depth, body = 0, -1
                for j in range(i + 2, len(toks)):
                    if toks[j][1] in "([":
                        depth += 1
                    elif toks[j][1] in ")]":
                        depth -= 1
                    elif toks[j][1] == "{" and not depth:
                        body = j
                        break
                    elif toks[j][1] == ";" and not depth:
                        break
                if body >= 0:
                    body_b = v_close(toks, body, label)
                    for j in names:
                        marked.add(j)
                        binds.setdefault(toks[j][1], []).append(
                            (body, body_b, body, -1, -1))
        for i, (kind, val, _line) in enumerate(toks):
            if kind != "id" or i in marked:
                continue
            for scope_a, scope_b, eff, init_a, init_b in \
                    binds.get(val, ()):
                in_lambda = any(a < i < b for a, b in lambda_spans)
                if scope_a < i < scope_b and (i > eff or
                        (init_a <= i < init_b and in_lambda)):
                    marked.add(i)
                    break
        result.append(marked)
    return result


def v_effects(files, caps, intent, fns, types, variables,
              regions, shadowed):
    declared = set(caps["declared"])
    keywords = {"fn", "let", "var", "if", "else", "while", "return",
                "true", "false", "nil", "and", "or", "not", "break",
                "continue", "for", "type", "in", "capabilities",
                "native", "intent", "import", "as"}
    out = []
    for fi, (label, _p, _d, toks) in enumerate(files):
        for i, (kind, val, line) in enumerate(toks):
            if kind != "id":
                continue
            if val in ("graph", "port", "prove", "seek", "clock", "app",
                       "__cap_check", "native"):
                raise Reject("verify-effects",
                             f"{label}:{line}: {val} outside subset")
            prev = toks[i - 1][1] if i else ""
            nxt = toks[i + 1][1] if i + 1 < len(toks) else ""
            if prev == ".":
                continue
            if i not in regions[fi] or i in shadowed[fi]:
                continue
            if val in V_CATEGORIES:
                if prev == "fn" or nxt != "(":
                    raise Reject("verify-effects",
                                 f"{label}:{line}: {val} not called "
                                 "directly")
                missing = [c for c in V_CATEGORIES[val]
                           if c not in declared]
                if missing:
                    raise Reject("verify-effects",
                                 f"{label}:{line}: {val} requires "
                                 f"{','.join(missing)}")
                args = v_args(toks, i + 1, label)
                targets = []
                if val in V_PATH:
                    capkind, indexes = V_PATH[val]
                    for idx in indexes:
                        if idx >= len(args):
                            raise Reject("verify-effects",
                                         f"{label}:{line}: {val} "
                                         "missing path argument")
                        lit = v_fold(toks, *args[idx])
                        if lit is None:
                            targets.append({"kind": "dynamic_path",
                                            "capability": capkind})
                        else:
                            roots = caps["roots"][capkind] or ["."]
                            if not v_under(lit, roots):
                                raise Reject("verify-effects",
                                             f"{label}:{line}: path "
                                             f"{lit!r} outside roots")
                            targets.append({"kind": "literal_path",
                                            "capability": capkind,
                                            "value": lit})
                if val in V_HOST:
                    idx = V_HOST[val]
                    if idx >= len(args):
                        raise Reject("verify-effects",
                                     f"{label}:{line}: {val} missing "
                                     "host argument")
                    lit = v_fold(toks, *args[idx])
                    if lit is None:
                        targets.append({"kind": "dynamic_host"})
                    else:
                        if intent is not None and \
                                lit not in intent["hosts"]:
                            raise Reject("verify-effects",
                                         f"{label}:{line}: host "
                                         f"{lit!r} not allowlisted")
                        targets.append({"kind": "literal_host",
                                        "value": lit})
                out.append({"file": label, "line": line, "builtin": val,
                            "categories": sorted(V_CATEGORIES[val]),
                            "targets": targets})
            elif nxt == "(" and prev != "fn" and val not in V_KNOWN and \
                    val not in keywords and val not in fns and \
                    val not in types:
                raise Reject("verify-effects",
                             f"{label}:{line}: unknown callee {val!r}")
    out.sort(key=lambda e: (e["file"], e["line"], e["builtin"],
                            json.dumps(e["targets"], sort_keys=True)))
    return out


def v_assigned(toks, a, b):
    names = set()
    for j in range(a, b):
        if toks[j][0] != "id":
            continue
        prev = toks[j - 1][1] if j else ""
        nxt = toks[j + 1][1] if j + 1 < b else ""
        if prev in ("let", "var", "for"):
            names.add(toks[j][1])
        elif nxt in ("=", "+=", "-=", "*=", "/=", "%=") and prev != ".":
            names.add(toks[j][1])
    return names


def v_statements(toks, a, b):
    stmts, depth, start = [], 0, a
    for j in range(a, b):
        v = toks[j][1]
        if toks[j][0] == "pun" and v in "([{":
            depth += 1
        elif toks[j][0] == "pun" and v in ")]}":
            depth -= 1
            if not depth and v == "}" and start < j + 1 and \
                    (j + 1 >= b or toks[j + 1][1] not in
                     ("else", ";", ")", "]", ",", ".")):
                stmts.append((start, j + 1)); start = j + 1
        elif toks[j][0] == "pun" and v == ";" and not depth:
            stmts.append((start, j)); start = j + 1
    if start < b:
        stmts.append((start, b))
    return [(s, e) for s, e in stmts if s < e]


def v_callable_call(toks, a, b, fns, variables, shadowed=(),
                    pass_names=(), global_names=()):
    # Dangerous call for a bounded pattern: variable/index/member/
    # parenthesised callee (may capture), or a named fn that could
    # reach the bound collection (passed it or an alias), a global
    # counter/bound, or a lambda created in the body. Unshadowed
    # builtins are safe; shadowed builtin names are variables.
    alias = set(pass_names)
    grew = True
    while grew:
        grew = False
        for j in range(len(toks) - 2):
            if toks[j][0] == "id" and toks[j + 1][1] == "=" and \
                    toks[j + 2][0] == "id" and \
                    toks[j + 2][1] in alias and \
                    toks[j][1] not in alias:
                alias.add(toks[j][1])
                grew = True
            elif toks[j][1] in ("let", "var") and \
                    toks[j + 1][0] == "id":
                for k in range(j + 2, min(j + 6, len(toks) - 1)):
                    if toks[k][1] == ";":
                        break
                    if toks[k][1] == "=" and toks[k + 1][0] == "id" \
                            and toks[k + 1][1] in alias and \
                            toks[j + 1][1] not in alias:
                        alias.add(toks[j + 1][1])
                        grew = True
                        break
    has_lambda = any(toks[j][1] == "fn" and j + 1 < b and
                     toks[j + 1][1] == "(" for j in range(a, b))
    for j in range(a, b):
        kind, val, _line = toks[j]
        nxt = toks[j + 1][1] if j + 1 < b else ""
        prev = toks[j - 1][1] if j else ""
        if val in ("]", ")") and nxt == "(":
            return True
        if val == "." and j + 2 < b and toks[j + 1][0] == "id" \
                and toks[j + 2][1] == "(":
            return True
        if kind != "id" or nxt != "(" or prev in (".", "fn"):
            continue
        if j in shadowed:
            return True
        if val in fns:
            if has_lambda or global_names:
                return True
            if alias:
                for x, y in v_args(toks, j + 1, ""):
                    if x < y and toks[x][0] == "id" and \
                            toks[x][1] in alias and \
                            (y - x == 1 or toks[x + 1][1] == "." or
                             (toks[x + 1][1] == "[" and any(
                                 toks[k][0] == "str"
                                 for k in range(x, y)))):
                        return True
            continue
        if val in V_KNOWN:
            continue
        if val in variables:
            return True
    return False


def v_grows_bound(toks, a, b, names, shadowed=(),
                  kinds=("push", "set")):
    if not names:
        return False
    alias = set(names)
    grew = True
    while grew:
        grew = False
        for j in range(len(toks) - 2):
            if toks[j][0] == "id" and toks[j + 1][1] == "=" and \
                    toks[j + 2][0] == "id" and \
                    toks[j + 2][1] in alias and \
                    toks[j][1] not in alias:
                alias.add(toks[j][1]); grew = True
            elif toks[j][1] in ("let", "var") and \
                    toks[j + 1][0] == "id":
                for k in range(j + 2, min(j + 6, len(toks) - 1)):
                    if toks[k][1] == ";":
                        break
                    if toks[k][1] == "=" and toks[k + 1][0] == "id" \
                            and toks[k + 1][1] in alias and \
                            toks[j + 1][1] not in alias:
                        alias.add(toks[j + 1][1]); grew = True
                        break
    for j in range(a, b - 1):
        if toks[j][1] in kinds and toks[j + 1][1] == "(" \
                and j not in shadowed:
            args = v_args(toks, j + 1, "")
            if not args:
                return True
            x, y = args[0]
            if x < y and toks[x][0] == "id" and \
                    toks[x][1] in alias and \
                    (y - x == 1 or toks[x + 1][1] == "." or
                     (toks[x + 1][1] == "[" and any(
                         toks[k][0] == "str"
                         for k in range(x, y)))):
                return True
    return False


def v_while_bounded(toks, ca, cb, ba, bb, fns, variables,
                    shadowed=(), globals_=()):
    if cb - ca < 3 or toks[ca][0] != "id":
        return False
    counter, op = toks[ca][1], toks[ca + 1][1]
    rhs_a = ca + 2
    if cb - ca >= 5 and toks[ca + 1][1] in ("+", "-") and \
            toks[ca + 2][0] == "num" and \
            toks[ca + 3][1] in ("<", "<=", ">", ">="):
        op, rhs_a = toks[ca + 3][1], ca + 4
    rhs = toks[rhs_a:cb]
    rest_a, depth = None, 0
    for k, t in enumerate(rhs):
        if t[0] == "pun" and t[1] in "([{":
            depth += 1
        elif t[0] == "pun" and t[1] in ")]}":
            depth -= 1
        elif not depth and t[1] in ("and", "&&"):
            rest_a = rhs_a + k + 1
            rhs = rhs[:k]
            break
        elif not depth and t[1] in ("or", "||"):
            return False
    if op not in ("<", "<=", ">", ">=") or not rhs or \
            any(t[1] == counter for t in rhs):
        return False
    names, has_len = set(), False
    for k, t in enumerate(rhs):
        if t[0] == "id":
            if t[1] == "len" and k + 1 < len(rhs) and \
                    rhs[k + 1][1] == "(":
                if rhs_a + k in shadowed:
                    return False
                has_len = True
            elif t[1] in ("true", "false", "nil"):
                return False
            else:
                names.add(t[1])
        if t[1] == "(" and (k == 0 or rhs[k - 1][1] != "len"):
            return False
    if names & v_assigned(toks, ba, bb):
        return False
    if has_len and v_grows_bound(toks, ba, bb, names, shadowed):
        return False
    pass_names = names if has_len else set()
    global_names = ({counter} | names) & set(globals_)
    if v_callable_call(toks, ba, bb, fns, variables, shadowed,
                       pass_names, global_names):
        return False
    if rest_a is not None and v_callable_call(
            toks, rest_a, cb, fns, variables, shadowed,
            pass_names, global_names):
        return False
    # member bound (len(b.xs), i < b.n): field reassignment in
    # the body replaces/grows what the bound reads
    if any(t[1] == "." for t in rhs) and any(
            toks[j][1] == "." and j + 2 < bb and
            toks[j + 1][0] == "id" and toks[j + 1][1] in names and
            toks[j + 2][1] in ("=", "+=", "-=", "*=", "/=", "%=")
            for j in range(ba, bb)):
        return False
    steps = []
    for s, e in v_statements(toks, ba, bb):
        seg = [t[1] for t in toks[s:e]]
        if len(seg) == 3 and seg[0] == counter and \
                seg[1] in ("+=", "-=") and toks[s + 2][0] == "num":
            steps.append((s, seg[1], float(seg[2])))
        elif len(seg) == 5 and seg[0] == counter and seg[1] == "=" and \
                seg[2] == counter and seg[3] in ("+", "-") and \
                toks[s + 4][0] == "num":
            steps.append((s, "+=" if seg[3] == "+" else "-=",
                          float(seg[4])))
    if len(steps) != 1 or steps[0][2] <= 0:
        return False
    if op in ("<", "<=") and steps[0][1] != "+=":
        return False
    if op in (">", ">=") and steps[0][1] != "-=":
        return False
    count = 0
    for j in range(ba, bb):
        if toks[j][0] == "id" and toks[j][1] == counter:
            prev = toks[j - 1][1] if j else ""
            nxt = toks[j + 1][1] if j + 1 < bb else ""
            if prev in ("let", "var", "for") or \
                    nxt in ("=", "+=", "-=", "*=", "/=", "%="):
                count += 1
    if count != 1:
        return False
    if any(toks[j][1] == "continue" for j in range(ba, bb)):
        stmts = v_statements(toks, ba, bb)
        if not stmts or stmts[0][0] != steps[0][0]:
            return False
    return True


def v_loops(files, fns, variables, has_budget, regions, shadowed,
            allow_unproven=False):
    out = []
    for fi, (label, _p, _d, toks) in enumerate(files):
        globals_, depth = set(), 0
        for j, (kind, val, _line) in enumerate(toks):
            if kind == "pun" and val == "{":
                depth += 1
            elif kind == "pun" and val == "}":
                depth -= 1
            elif not depth and val in ("let", "var") and \
                    j + 1 < len(toks) and toks[j + 1][0] == "id":
                globals_.add(toks[j + 1][1])
        for i, (kind, val, line) in enumerate(toks):
            prev = toks[i - 1][1] if i else ""
            if kind != "id" or prev == "." or i not in regions[fi]:
                continue
            if val == "while" and i + 1 < len(toks) and \
                    toks[i + 1][1] == "(":
                cc = v_close(toks, i + 1, label)
                if cc + 1 >= len(toks) or toks[cc + 1][1] != "{":
                    raise Reject("verify-loops",
                                 f"{label}:{line}: while body")
                bc = v_close(toks, cc + 1, label)
                bounded = v_while_bounded(toks, i + 2, cc, cc + 2, bc,
                                          fns, variables,
                                          shadowed[fi], globals_)
                out.append((label, line, "while", bounded))
            elif val == "for" and i + 2 < len(toks) and \
                    toks[i + 1][0] == "id" and toks[i + 2][1] == "in":
                depth, body = 0, -1
                for j in range(i + 3, len(toks)):
                    if toks[j][1] in "([":
                        depth += 1
                    elif toks[j][1] in ")]":
                        depth -= 1
                    elif toks[j][1] == "{" and not depth:
                        body = j; break
                    elif toks[j][1] == ";" and not depth:
                        break
                if body < 0:
                    raise Reject("verify-loops",
                                 f"{label}:{line}: for body")
                bc = v_close(toks, body, label)
                # no push (grows the list), no callable call (alias
                # growth), iterable name unassigned; set cannot
                # grow a list, so it stays allowed for a plain
                # iterable, but can replace a non-plain one
                iter_all = {toks[j][1] for j in range(i + 3, body)
                            if toks[j][0] == "id"}
                bounded = not v_grows_bound(
                    toks, body + 1, bc, iter_all, shadowed[fi],
                    ("push",) if body - (i + 3) == 1 and
                    toks[i + 3][0] == "id" else ("push", "set")) and \
                    not v_callable_call(toks, body + 1, bc, fns,
                                        variables, shadowed[fi],
                                        iter_all,
                                        iter_all & globals_)
                if bounded and body - (i + 3) == 1 and \
                        toks[i + 3][0] == "id":
                    if toks[i + 3][1] in v_assigned(toks, body + 1,
                                                     bc):
                        bounded = False
                elif bounded:
                    if v_grows_bound(toks, body + 1, bc, iter_all,
                                     shadowed[fi]):
                        bounded = False
                    iter_names = {toks[j][1]
                                  for j in range(i + 3, body)
                                  if toks[j][0] == "id"}
                    if any(toks[j][1] == "."
                           for j in range(i + 3, body)) and any(
                            toks[j][1] == "." and j + 2 < bc and
                            toks[j + 1][0] == "id" and
                            toks[j + 1][1] in iter_names and
                            toks[j + 2][1] in ("=", "+=", "-=", "*=",
                                               "/=", "%=")
                            for j in range(body + 1, bc)):
                        bounded = False
                out.append((label, line, "for", bounded))
    result = []
    for label, line, kind, bounded in out:
        if bounded:
            verdict = "bounded"
        elif has_budget:
            verdict = "budget"
        elif allow_unproven:
            verdict = "unbounded"
        else:
            raise Reject("verify-loops",
                         f"{label}:{line}: {kind} unbounded, no budget")
        result.append({"file": label, "line": line, "kind": kind,
                       "verdict": verdict})
    result.sort(key=lambda x: (x["file"], x["line"], x["kind"]))
    return result


def v_recursion(bodies, lambdas, variables, fns, has_budget,
                reach, regions, shadowed=(), allow_unproven=False):
    edges = {name: set() for name in bodies if name in reach}
    for name, spans in bodies.items():
        if name not in reach:
            continue
        for _label, a, b, toks, _decl, _fi in spans:
            for j in range(a, b):
                if toks[j][0] == "id" and toks[j][1] in fns and \
                        j + 1 < b and toks[j + 1][1] == "(" and \
                        toks[j - 1][1] not in (".", "fn"):
                    edges[name].add(toks[j][1])
    recursive = []
    for name in sorted(edges):
        stack, seen = list(edges[name]), set()
        while stack:
            cur = stack.pop()
            if cur == name:
                recursive.append(name); break
            if cur not in seen:
                seen.add(cur); stack.extend(edges.get(cur, ()))
    lambda_call = any(
        toks[j][0] == "id" and j + 1 < b and toks[j + 1][1] == "("
        and toks[j - 1][1] != "." and
        (j in shadowed[fi] or
         (toks[j][1] in variables and toks[j][1] not in V_KNOWN))
        for _label, a, b, toks, _decl, fi in lambdas
        if a in regions[fi] for j in range(a, b))
    if (recursive or lambda_call) and not has_budget and \
            not allow_unproven:
        raise Reject("verify-recursion",
                     "recursion without ops budget")
    return {"recursive_functions": recursive,
            "lambda_variable_call": lambda_call,
            "verdict": "none" if not recursive and not lambda_call
                       else ("budget" if has_budget else "unproven")}


def v_claim(source, std_root, allow_unproven=False):
    files, records = v_load(source, std_root)
    label, _p, data, toks = files[0]
    for flabel, _fp, _fd, ftoks in files[1:]:
        depth = 0
        for kind, val, line in ftoks:
            if kind == "pun" and val == "{":
                depth += 1
            elif kind == "pun" and val == "}":
                depth -= 1
            elif not depth and kind == "id" and \
                    val in ("intent", "capabilities"):
                raise Reject("verify-decls",
                             f"{flabel}:{line}: declaration in import")
    intent, caps = v_decls(toks, label)
    if caps is None:
        raise Reject("verify-decls",
                     "no capabilities declaration (legacy full access)")
    if intent is not None:
        if any(c in caps["declared"]
               for c in ("native", "graphics", "process", "thread")):
            raise Reject("verify-decls", "agent refuses "
                         "native/graphics/process/thread")
        if any(c in caps["rootless"]
               for c in ("file_read", "file_write")):
            raise Reject("verify-decls", "agent file access unrooted")
        if "network" in caps["declared"] and not intent["hosts"]:
            raise Reject("verify-decls", "network without host clause")
    fns, types, variables, bodies, lambdas = v_defs(files)
    regions, reach = v_reachable(files, bodies)
    shadowed = v_shadowed(files)
    effects = v_effects(files, caps, intent, fns, types, variables,
                        regions, shadowed)
    loops = v_loops(files, fns, variables, intent is not None,
                    regions, shadowed, allow_unproven)
    recursion = v_recursion(bodies, lambdas, variables, fns,
                            intent is not None, reach, regions,
                            shadowed, allow_unproven)
    if all(l["verdict"] == "bounded" for l in loops) and \
            recursion["verdict"] == "none":
        termination = "statically-bounded"
    elif intent is not None:
        termination = "ops-budget"
    else:
        termination = "unproven"
    claim = {"subset": SUBSET,
             "mode": "agent" if intent is not None else "capped",
             "capabilities": caps, "intent": intent,
             "imports": records,
             "reachable_functions": sorted(reach),
             "effects": effects, "loops": loops,
             "recursion": recursion, "termination": termination,
             "dynamic_targets": sum(
                 1 for e in effects for tg in e["targets"]
                 if tg["kind"].startswith("dynamic"))}
    return label, data, claim


def verify(source, proof, std_root=None, require_termination=False):
    """Recompute everything; trust nothing in `proof`. Returns the
    recomputed claim on success, raises Reject otherwise."""
    source = pathlib.Path(source)
    std = pathlib.Path(std_root) if std_root else ROOT / "std"
    if not isinstance(proof, dict) or proof.get("schema") != SCHEMA:
        raise Reject("verify-schema", "not a nod3proof/1 proof")
    if proof.get("rules") != RULES:
        raise Reject("verify-schema", "rule list mismatch")
    # Recompute in the widest mode: a claim stating
    # termination="unproven" verifies as exactly that (never as
    # bounded/budget), unless the caller requires termination.
    label, data, claim = v_claim(source, std, allow_unproven=True)
    if require_termination and claim["termination"] == "unproven":
        raise Reject("verify-termination",
                     "termination is unproven in this claim")
    sha = hashlib.sha256(data).hexdigest()
    expect_source = {"name": label, "sha256": sha, "bytes": len(data)}
    if proof.get("source") != expect_source:
        raise Reject("verify-source",
                     f"source pin mismatch: proof "
                     f"{proof.get('source')} != actual {expect_source}")
    if proof.get("claim") != claim:
        # name the first differing top-level field for the report
        given = proof.get("claim") or {}
        for key in sorted(set(given) | set(claim)):
            if given.get(key) != claim.get(key):
                raise Reject("verify-claim",
                             f"claim field {key!r} does not match "
                             "independent recomputation")
        raise Reject("verify-claim", "claim mismatch")
    if proof.get("digest") != _digest(sha, claim):
        raise Reject("verify-digest", "digest mismatch")
    return claim


# =====================================================================
# CLI
# =====================================================================
def _summary(claim):
    eff = claim["effects"]
    return (f"mode={claim['mode']} termination={claim['termination']} "
            f"capabilities={','.join(claim['capabilities']['declared']) or '(none)'} "
            f"effects={len(eff)} dynamic_targets={claim['dynamic_targets']} "
            f"loops={len(claim['loops'])}"
            f"(bounded={sum(1 for l in claim['loops'] if l['verdict'] == 'bounded')},"
            f"budget={sum(1 for l in claim['loops'] if l['verdict'] == 'budget')},"
            f"unbounded={sum(1 for l in claim['loops'] if l['verdict'] == 'unbounded')}) "
            f"imports={len(claim['imports'])}")


def main(argv=None):
    ap = argparse.ArgumentParser(prog="nod3proof", description=__doc__)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p_emit = sub.add_parser("emit", help="emit a proof for prog.n3")
    p_emit.add_argument("source")
    p_emit.add_argument("-o", "--out")
    p_emit.add_argument("--std-root")
    p_emit.add_argument("--allow-unproven-termination",
                        action="store_true")
    p_verify = sub.add_parser("verify",
                              help="independently verify a proof")
    p_verify.add_argument("source")
    p_verify.add_argument("proof")
    p_verify.add_argument("--std-root")
    p_verify.add_argument("--require-termination",
                          action="store_true")
    p_check = sub.add_parser("check", help="emit + verify, print summary")
    p_check.add_argument("source")
    p_check.add_argument("--std-root")
    p_check.add_argument("--allow-unproven-termination",
                         action="store_true")
    args = ap.parse_args(argv)
    try:
        if args.cmd == "emit":
            proof = emit(args.source, args.std_root,
                         args.allow_unproven_termination)
            text = json.dumps(proof, indent=1, sort_keys=True,
                              ensure_ascii=False) + "\n"
            if args.out:
                pathlib.Path(args.out).write_text(text, encoding="utf-8")
                print(f"proof written {args.out}: "
                      f"{_summary(proof['claim'])}")
            else:
                sys.stdout.write(text)
            return 0
        if args.cmd == "verify":
            proof = json.loads(pathlib.Path(args.proof).read_text(
                encoding="utf-8"))
            claim = verify(args.source, proof, args.std_root,
                           args.require_termination)
            print(f"VERIFIED {args.source}: {_summary(claim)}")
            return 0
        proof = emit(args.source, args.std_root,
                     args.allow_unproven_termination)
        claim = verify(args.source, proof, args.std_root)
        print(f"OK {args.source}: {_summary(claim)}")
        return 0
    except Reject as exc:
        print(f"REJECT {exc.rule}: {exc.detail}", file=sys.stderr)
        return 1
    except (OSError, json.JSONDecodeError) as exc:
        print(f"ERROR {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
