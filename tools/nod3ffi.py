#!/usr/bin/env python3
"""nod3ffi: verified native declarations from a C header.

`native fn` is trusted FFI (docs/native.md): for an unknown library
the compiler cannot verify a declared signature, and a wrong one
segfaults instead of producing a defined error. This tool narrows
that trust to the library's own header:

  python3 tools/nod3ffi.py header.h --lib asound [--prefix alsa_]
      Print `native fn` declarations generated from the header's
      simple prototypes, plus a verification table (comments, or
      JSON with --json). Prototypes that cannot be declared
      honestly (variadic, function pointers, struct by value,
      unknown bare types, macros) are listed as skipped with the
      reason, never silently approximated.

  python3 tools/nod3ffi.py --check header.h program.n3 [--lib asound]
      Verify every `native fn` declaration in program.n3 against
      the header: symbol must exist there and arity/types must
      match the header mapping. A mismatch is reported as
      file:line with the expected declaration as repair, exit 1,
      BEFORE the program is compiled or run -- a wrong signature
      is caught here instead of segfaulting in foreign code.

Type mapping (declared boundary, docs/native.md):
  double -> num        float -> f32
  int / enum / int32_t -> i32     long, long long, size_t,
  ssize_t, int64_t, unsigned int, uint32_t -> int
  bool / _Bool -> bool
  const char* -> str (parameter and return)
  const unsigned char* / const uint8_t* / const void* -> bytes
      (input-only copy; length is a separate declared int)
  T* (any other pointer, incl. mutable buffers) -> handle
  T** -> out handle    void -> nil (return only)
Sub-int types (short, char) map to i32: C passes/returns them in
the low bits of the int register; this is the one approximation,
declared here. Without a header there is nothing to verify
against and the declaration stays trusted as written.
"""
from __future__ import annotations

import json
import pathlib
import re
import sys

TYPE_WORDS = {
    "const", "volatile", "restrict", "unsigned", "signed", "long",
    "short", "int", "char", "void", "float", "double", "bool",
    "_Bool", "size_t", "ssize_t", "ptrdiff_t", "int8_t", "uint8_t",
    "int16_t", "uint16_t", "int32_t", "uint32_t", "int64_t",
    "uint64_t", "intptr_t", "uintptr_t", "struct", "enum", "union",
    "static", "extern", "inline",
}
QUALIFIERS = {"const", "volatile", "restrict", "static", "extern",
              "inline", "_Noreturn"}
# NOD3 builtin names a C parameter may not reuse in a declaration
# (the common ones; a collision the list misses is a compile error
# in the generated program, never a silent wrong signature).
BUILTINS = {"print", "str", "type", "list", "map", "push", "get",
            "set", "len", "has", "assert", "range", "keys", "split",
            "join", "slice", "contains", "lower", "args", "env",
            "floor", "ceil", "sqrt", "abs", "exit", "sleep_ms"}


class Proto:
    def __init__(self, name, ret, params, raw):
        self.name = name          # C symbol
        self.ret = ret            # NOD3 type or None if skipped
        self.params = params      # list[(param_name, nod3_type)]
        self.raw = raw
        self.skip = None          # reason when not declarable

    def decl(self, lib, prefix=""):
        params = ", ".join(f"{n}: {t}" for n, t in self.params)
        return (f'native fn {prefix}{self.name}({params}) -> {self.ret} '
                f'from "{lib}" symbol "{self.name}";')

    def signature(self):
        return "(" + ", ".join(t for _, t in self.params) + \
               f") -> {self.ret}"


def strip_header(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    text = re.sub(r"(?m)^\s*#.*$", " ", text)
    text = re.sub(r'extern\s+"C"\s*\{', " ", text)
    text = text.replace('extern "C"', " ")
    # __attribute__((...)) / __declspec(...) balanced removal
    for kw in ("__attribute__", "__declspec"):
        while kw in text:
            i = text.index(kw)
            j = text.find("(", i)
            if j < 0:
                break
            depth = 0
            k = j
            while k < len(text):
                if text[k] == "(":
                    depth += 1
                elif text[k] == ")":
                    depth -= 1
                    if depth == 0:
                        break
                k += 1
            text = text[:i] + " " + text[k + 1:]
    return text


def collect_typedefs(text):
    """Simple aliases and enum names; opaque structs need no entry
    (any T* is a handle, T** an out handle)."""
    aliases = {}
    enums = set()
    for m in re.finditer(r"typedef\s+enum\s*(?:\w+\s*)?\{[^}]*\}\s*(\w+)\s*;",
                         text):
        enums.add(m.group(1))
    for m in re.finditer(r"typedef\s+([^;{}()]+?)\s*;", text):
        body = m.group(1).strip()
        words = body.replace("*", " * ").split()
        if len(words) >= 2 and words[-1] not in TYPE_WORDS and \
                "*" not in words:
            aliases[words[-1]] = " ".join(words[:-1])
    return aliases, enums


def map_type(words, stars, is_return, aliases, enums):
    """C type words + pointer stars -> NOD3 type, or (None, reason)."""
    words = [w for w in words if w not in ("static", "extern", "inline")]
    # Resolve a simple typedef alias for the base type.
    if len(words) == 1 and words[0] in aliases and stars == 0:
        return map_type(aliases[words[0]].split(), 0, is_return,
                        aliases, enums)
    if stars >= 2:
        if stars == 2 and not is_return:
            return "out handle", None
        return None, "pointer to pointer return / triple pointer"
    if stars == 1:
        base = [w for w in words if w not in QUALIFIERS]
        if base == ["char"] and "const" in words:
            return "str", None
        if "const" in words and base in (["unsigned", "char"],
                                         ["uint8_t"], ["void"],
                                         ["char"]):
            # const char* handled above; const void*/byte buffer in.
            return "bytes", None
        return "handle", None
    base = [w for w in words if w not in QUALIFIERS]
    if base == ["void"]:
        return ("nil", None) if is_return else (None, "void parameter")
    if base == ["double"]:
        return "num", None
    if base == ["float"]:
        return "f32", None
    if base in (["bool"], ["_Bool"]):
        return "bool", None
    if base in (["int"], ["int32_t"], ["short"], ["signed", "short"],
                ["char"], ["signed", "char"], ["int16_t"],
                ["int8_t"]) or \
            (len(base) == 1 and base[0] in enums) or \
            (len(base) == 2 and base[0] == "enum"):
        return "i32", None
    if base in (["long"], ["long", "long"], ["unsigned", "long"],
                ["unsigned", "long", "long"], ["unsigned", "int"],
                ["unsigned"], ["size_t"], ["ssize_t"], ["ptrdiff_t"],
                ["int64_t"], ["uint64_t"], ["uint32_t"],
                ["intptr_t"], ["uintptr_t"], ["unsigned", "short"],
                ["unsigned", "char"], ["uint16_t"], ["uint8_t"]):
        return "int", None
    return None, f"unknown bare type {' '.join(base)!r} " \
                 "(struct by value / undeclared typedef)"


def split_params(text):
    parts, depth, cur = [], 0, ""
    for ch in text:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            parts.append(cur)
            cur = ""
        else:
            cur += ch
    if cur.strip():
        parts.append(cur)
    return [p.strip() for p in parts]


def parse_param(text, index, aliases, enums):
    """One C parameter -> (name, nod3_type) or (None, reason)."""
    if "..." in text:
        return None, "variadic parameter"
    if "(*" in text.replace(" ", ""):
        return None, "function pointer parameter"
    text = re.sub(r"\[[^\]]*\]", " * ", text)  # array param decays
    stars = text.count("*")
    words = text.replace("*", " ").split()
    if not words:
        return None, "empty parameter"
    # The parameter name is the last word when it is not a type word
    # and something precedes it (or a star does).
    name = f"arg{index}"
    if len(words) >= 2 and words[-1] not in TYPE_WORDS and \
            words[-1] not in aliases and words[-1] not in enums:
        name = words[-1]
        words = words[:-1]
    elif stars and len(words) >= 2 and words[-1] not in TYPE_WORDS:
        name = words[-1]
        words = words[:-1]
    nod3, reason = map_type(words, stars, False, aliases, enums)
    if nod3 is None:
        return None, reason
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", name) or \
            name in ("fn", "let", "var", "type", "native", "out",
                     "capabilities", "intent", "import", "return",
                     "if", "else", "while", "for", "in", "and", "or",
                     "not", "true", "false", "nil"):
        name = f"arg{index}"
    elif name in BUILTINS:
        # A C parameter named e.g. `len` collides with the NOD3
        # builtin of the same name in a declaration.
        name = f"{name}_arg"
    return (name, nod3), None


def parse_header(path):
    text = strip_header(pathlib.Path(path).read_text(
        encoding="utf-8", errors="replace"))
    aliases, enums = collect_typedefs(text)
    # Remove brace blocks (struct/enum bodies, inline definitions):
    # only declarations ending in ';' outside braces are prototypes.
    stmts, depth, cur = [], 0, ""
    for ch in text:
        if ch == "{":
            depth += 1
            cur = ""
            continue
        if ch == "}":
            depth = max(0, depth - 1)
            cur = ""
            continue
        if depth:
            continue
        if ch == ";":
            if cur.strip():
                stmts.append(cur.strip())
            cur = ""
        else:
            cur += ch
    protos = []
    for stmt in stmts:
        if stmt.startswith("typedef"):
            continue
        m = re.match(r"^(.*?)\b([A-Za-z_]\w*)\s*\((.*)\)\s*$",
                     stmt, flags=re.S)
        if not m:
            continue
        ret_words = m.group(1).replace("*", " * ").split()
        ret_stars = ret_words.count("*")
        ret_words = [w for w in ret_words if w != "*"]
        name = m.group(2)
        if name in ("if", "while", "for", "sizeof", "return"):
            continue
        proto = Proto(name, None, [], " ".join(stmt.split()))
        ret, reason = map_type(ret_words, ret_stars, True,
                               aliases, enums)
        if ret is None:
            proto.skip = f"return: {reason}"
            protos.append(proto)
            continue
        if ret == "bytes":
            proto.skip = "bytes return has no length; declare handle"
            protos.append(proto)
            continue
        proto.ret = ret
        params_text = m.group(3).strip()
        if params_text and params_text != "void":
            for i, ptext in enumerate(split_params(params_text)):
                parsed, reason = parse_param(ptext, i, aliases, enums)
                if parsed is None:
                    proto.skip = f"parameter {i + 1}: {reason}"
                    proto.params = []
                    break
                proto.params.append(parsed)
        if len(proto.params) > 8:
            proto.skip = "more than 8 parameters (native fn limit)"
        protos.append(proto)
    return protos


def generate(header, lib, prefix, as_json):
    protos = parse_header(header)
    ok = [p for p in protos if not p.skip]
    skipped = [p for p in protos if p.skip]
    if as_json:
        print(json.dumps({
            "lib": lib,
            "declarations": {p.name: {"signature": p.signature(),
                                      "decl": p.decl(lib, prefix)}
                             for p in ok},
            "skipped": {p.name: p.skip for p in skipped},
        }, indent=1, sort_keys=True))
        return 0
    print(f"# Generated by tools/nod3ffi.py from {header} "
          f"(lib \"{lib}\").")
    print("# Verified against the header mapping in docs/native.md; "
          "regenerate, do not hand-edit signatures.")
    print("capabilities native;")
    for p in ok:
        print(p.decl(lib, prefix))
    for p in skipped:
        print(f"# skipped {p.name}: {p.skip}  [{p.raw};]")
    return 0


NATIVE_DECL = re.compile(
    r"native\s+fn\s+(\w+)\s*\((.*?)\)\s*->\s*([\w ]+?)\s+from\s+"
    r'"([^"]+)"\s+symbol\s+"([^"]+)"\s*;',
    flags=re.S)


def parse_nod3_decls(path):
    text = pathlib.Path(path).read_text(encoding="utf-8",
                                         errors="replace")
    decls = []
    for m in NATIVE_DECL.finditer(text):
        line = text.count("\n", 0, m.start()) + 1
        params = []
        body = m.group(2).strip()
        if body:
            for part in body.split(","):
                if ":" in part:
                    params.append(part.split(":", 1)[1].strip())
        decls.append({
            "name": m.group(1), "params": params,
            "ret": m.group(3).strip(), "lib": m.group(4),
            "symbol": m.group(5), "line": line,
        })
    return decls


def check(header, program, lib):
    protos = {p.name: p for p in parse_header(header)}
    decls = parse_nod3_decls(program)
    errors = 0
    checked = 0
    for d in decls:
        if lib and d["lib"] != lib:
            continue
        checked += 1
        where = f"{program}:{d['line']}"
        proto = protos.get(d["symbol"])
        if proto is None:
            print(f"{where}: native symbol \"{d['symbol']}\" is not "
                  f"declared in {header} repair:{{\"action\":"
                  f"\"hint\",\"text\":\"check the symbol name "
                  f"against the header, or verify against the "
                  f"header that declares it\"}}")
            errors += 1
            continue
        if proto.skip:
            print(f"{where}: \"{d['symbol']}\" cannot be declared "
                  f"honestly from {header}: {proto.skip}")
            errors += 1
            continue
        want_params = [t for _, t in proto.params]
        # int is the legacy spelling of a pointer/i32 slot in some
        # hand-written declarations; the header mapping is stricter
        # on purpose, so only exact types pass.
        if d["params"] != want_params or d["ret"] != proto.ret:
            got = "(" + ", ".join(d["params"]) + f") -> {d['ret']}"
            print(f"{where}: native signature mismatch: "
                  f"\"{d['symbol']}\" is {proto.signature()} in "
                  f"{header}; declared {got} repair:{{\"action\":"
                  f"\"replace_declaration\",\"text\":"
                  f"\"{proto.decl(d['lib'])}\"}}")
            errors += 1
    if errors:
        print(f"nod3ffi: {errors} mismatch(es) in {checked} "
              f"declaration(s) checked against {header}")
        return 1
    print(f"nod3ffi: {checked} declaration(s) verified against "
          f"{header}")
    return 0


def main(argv):
    args = argv[1:]
    lib = None
    prefix = ""
    as_json = False
    positional = []
    mode = "generate"
    i = 0
    while i < len(args):
        a = args[i]
        if a == "--check":
            mode = "check"
        elif a == "--json":
            as_json = True
        elif a == "--lib" and i + 1 < len(args):
            i += 1
            lib = args[i]
        elif a == "--prefix" and i + 1 < len(args):
            i += 1
            prefix = args[i]
        elif a.startswith("--"):
            print(f"nod3ffi: unknown option {a}", file=sys.stderr)
            return 2
        else:
            positional.append(a)
        i += 1
    if mode == "check":
        if len(positional) != 2:
            print("usage: nod3ffi.py --check header.h program.n3 "
                  "[--lib name]", file=sys.stderr)
            return 2
        return check(positional[0], positional[1], lib)
    if len(positional) != 1 or not lib:
        print("usage: nod3ffi.py header.h --lib name "
              "[--prefix p_] [--json]", file=sys.stderr)
        return 2
    return generate(positional[0], lib, prefix, as_json)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
