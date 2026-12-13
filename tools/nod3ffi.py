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
declared here. Without a header, --audit is the mitigation surface:

  python3 tools/nod3ffi.py --audit program.n3 [--strict] [--json]
      Classify every declaration verified-known (compiler libc/libm
      table) or unverified-trusted, probe symbol existence by
      loading the library (initializers run, as at first native
      call; --no-probe skips), and read the library file's ELF
      .dynsym metadata WITHOUT loading it: a symbol that is a data
      OBJECT there is not a function however it is declared, and
      that is caught here instead of faulting at the call.
      --strict exits 1 on any unverified declaration, missing
      symbol, or object-as-function. At runtime, unverified calls
      run inside a fault guard (native_call_fault, docs/native.md):
      containment, not verification.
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
RESERVED = {"fn", "let", "var", "if", "else", "while", "return",
            "true", "false", "nil", "and", "or", "not", "break",
            "continue", "for", "type", "capabilities", "native",
            "intent", "port", "prove", "seek", "clock", "in", "app",
            "void", "import", "graph", "as", "out"}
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
            name in RESERVED:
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
    definitions = []
    for ch in text:
        if ch == "{":
            if depth == 0 and cur.strip() and \
                    not cur.strip().startswith(
                        ("typedef", "struct", "enum", "union")):
                definitions.append(cur.strip())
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
    for stmt in definitions:
        m = re.match(r"^(.*?)\b([A-Za-z_]\w*)\s*\((.*)\)\s*$",
                     stmt, flags=re.S)
        if m and m.group(2) not in ("if", "while", "for", "sizeof"):
            proto = Proto(m.group(2), None, [],
                          " ".join(stmt.split()))
            proto.skip = ("function definition in header "
                          "(static inline), not a prototype")
            protos.append(proto)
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
        if not params_text:
            # C `int f();` is an unspecified parameter list, not
            # `f(void)`: emitting a zero-arg declaration would be a
            # silently wrong signature.
            proto.skip = ("unspecified parameter list () is not "
                          "(void) in C")
            protos.append(proto)
            continue
        if params_text != "void":
            for i, ptext in enumerate(split_params(params_text)):
                parsed, reason = parse_param(ptext, i, aliases, enums)
                if parsed is None:
                    proto.skip = f"parameter {i + 1}: {reason}"
                    proto.params = []
                    break
                proto.params.append(parsed)
        seen_names = set()
        renamed = []
        for idx, (pname, ptype) in enumerate(proto.params):
            if pname in seen_names:
                pname = f"{pname}_{idx}"
            seen_names.add(pname)
            renamed.append((pname, ptype))
        proto.params = renamed
        if len(proto.params) > 8:
            proto.skip = "more than 8 parameters (native fn limit)"
        protos.append(proto)
    by_name: dict[str, Proto] = {}
    for proto in protos:
        first = by_name.get(proto.name)
        if first is None:
            by_name[proto.name] = proto
        elif not proto.skip and not first.skip:
            if proto.signature() == first.signature():
                proto.skip = "duplicate prototype (identical)"
            else:
                proto.skip = "conflicting duplicate prototype"
                first.skip = "conflicting duplicate prototype"
    return protos


def generate(header, lib, prefix, as_json):
    protos = parse_header(header)
    for proto in protos:
        if not proto.skip and (prefix + proto.name) in RESERVED:
            proto.skip = ("name is a NOD3 reserved word; "
                          "use --prefix to rename")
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
    safe_header = "".join(ch if 32 <= ord(ch) < 127 else "?"
                          for ch in str(header))
    print(f"# Generated by tools/nod3ffi.py from {safe_header} "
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


KNOWN_LIBS = {"c", "m", "msvcrt", "ucrtbase"}
DANGEROUS_SYMBOLS = {
    "system", "popen", "execve", "execl", "execv", "execvp", "fork",
    "dlopen", "dlsym", "mprotect", "mmap", "ptrace", "kill", "raise",
    "abort", "exit", "_exit", "longjmp", "setjmp", "signal",
}


def known_symbols():
    """The compiler's known libc/libm table (src/nod3_capabilities.h),
    parsed, never duplicated: audit classification cannot drift from
    what the compiler actually verifies. Empty when the header is
    not next to the tool (installed layout keeps src/ out of the
    prefix; then every declaration audits as unverified, the safe
    direction)."""
    header = (pathlib.Path(__file__).resolve().parent.parent /
              "src" / "nod3_capabilities.h")
    try:
        text = header.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return set()
    m = re.search(r"gp_native_known_table\[\]=\{(.*?)NULL\};", text,
                  flags=re.S)
    if not m:
        return set()
    return {entry.split()[0] for entry in
            re.findall(r'"([A-Za-z_]\w* [a-z]:[a-z.]*)"', m.group(1))}


def probe_symbol(lib, symbol):
    """Existence probe without calling anything: load the declared
    library by the runtime's candidate order (docs/native.md) and
    resolve the symbol. Returns (state, detail): present / missing
    (library loaded, symbol absent -- the runtime would raise
    native_symbol_unavailable) / not-probed (library itself not
    found here; absence on this machine proves nothing about the
    target). Loading runs the library's initializers, exactly as
    the program's first native call would; --no-probe skips it."""
    import ctypes
    import os
    import sys as _sys
    if lib == "c":
        candidates = [None]  # process symbols
    elif _sys.platform.startswith("win"):
        candidates = [f"{lib}.dll", f"lib{lib}.dll",
                      f"lib{lib}-3-x64.dll", f"lib{lib}-3.dll"]
    elif _sys.platform == "darwin":
        candidates = [f"lib{lib}.dylib", f"lib{lib}.3.dylib",
                      f"lib{lib}.0.dylib", f"/usr/lib/lib{lib}.dylib",
                      f"/opt/homebrew/lib/lib{lib}.dylib",
                      f"/usr/local/lib/lib{lib}.dylib"]
    else:
        candidates = [f"lib{lib}.so.3", f"lib{lib}.so.0",
                      f"lib{lib}.so.6", f"lib{lib}.so.1",
                      f"lib{lib}.so.2", f"lib{lib}.so"]
        # The runtime loader follows LD_LIBRARY_PATH; ctypes does
        # too, but only for names the loader searches -- mirror the
        # declared candidates inside it explicitly so a custom
        # library audits the same way it runs.
        extra = []
        for directory in os.environ.get("LD_LIBRARY_PATH", "").split(":"):
            if directory:
                extra += [f"{directory}/{c}" for c in candidates]
        candidates = extra + candidates
    handle = None
    loaded = None
    for cand in candidates:
        try:
            handle = ctypes.CDLL(cand)
            loaded = cand or "<process>"
            break
        except OSError:
            continue
    if handle is None:
        return "not-probed", f"library \"{lib}\" not found here"
    try:
        getattr(handle, symbol)
    except AttributeError:
        return "missing", f"symbol absent in {loaded}"
    return "present", loaded



ELF_SYMBOL_TYPES = {0: "NOTYPE", 1: "OBJECT", 2: "FUNC",
                    3: "SECTION", 4: "FILE", 5: "COMMON",
                    6: "TLS", 10: "GNU_IFUNC"}


def locate_library_file(lib):
    """Path of the declared library file on this machine, or None.
    Search mirrors the runtime candidate order (docs/native.md):
    LD_LIBRARY_PATH first, then the usual system directories.
    Metadata only: the file is parsed, never loaded here."""
    import ctypes.util
    import os
    import sys as _sys
    if _sys.platform.startswith("win") or _sys.platform == "darwin":
        return None        # PE/Mach-O metadata: not parsed, declared
    names = [f"lib{lib}.so.3", f"lib{lib}.so.0", f"lib{lib}.so.6",
             f"lib{lib}.so.1", f"lib{lib}.so.2", f"lib{lib}.so"]
    found = ctypes.util.find_library(lib)
    if found and found not in names:
        names.append(found)
    dirs = [d for d in os.environ.get("LD_LIBRARY_PATH", "")
            .split(":") if d]
    dirs += ["/lib/x86_64-linux-gnu", "/usr/lib/x86_64-linux-gnu",
             "/lib/aarch64-linux-gnu", "/usr/lib/aarch64-linux-gnu",
             "/lib64", "/usr/lib64", "/lib", "/usr/lib",
             "/usr/local/lib"]
    for directory in dirs:
        for name in names:
            path = pathlib.Path(directory) / name
            if path.is_file():
                return path
    return None


def elf_dynsym(path):
    """{name: (type, size)} from an ELF file's .dynsym, parsed
    directly (no loading, no initializer execution). Empty dict
    when the file is not ELF or has no dynamic symbol table."""
    import struct
    try:
        data = path.read_bytes()
    except OSError:
        return {}
    if len(data) < 64 or data[:4] != b"\x7fELF":
        return {}
    is64 = data[4] == 2
    endian = "<" if data[5] == 1 else ">"
    try:
        if is64:
            shoff = struct.unpack_from(endian + "Q", data, 0x28)[0]
            shentsize, shnum, shstrndx = struct.unpack_from(
                endian + "HHH", data, 0x3A)
        else:
            shoff = struct.unpack_from(endian + "I", data, 0x20)[0]
            shentsize, shnum, shstrndx = struct.unpack_from(
                endian + "HHH", data, 0x2E)
        if not shoff or not shentsize or shstrndx >= shnum:
            return {}

        def section(i):
            off = shoff + i * shentsize
            if is64:
                name, typ = struct.unpack_from(
                    endian + "II", data, off)
                addr, offset, size = struct.unpack_from(
                    endian + "QQQ", data, off + 0x10)
                _link_info = struct.unpack_from(
                    endian + "IIQQ", data, off + 0x28)
                link, entsize = _link_info[0], _link_info[3]
            else:
                name, typ = struct.unpack_from(
                    endian + "II", data, off)
                addr, offset, size = struct.unpack_from(
                    endian + "III", data, off + 0x0C)
                link, entsize = struct.unpack_from(
                    endian + "II", data, off + 0x18)[0], \
                    struct.unpack_from(endian + "I", data,
                                       off + 0x24)[0]
            return name, typ, offset, size, link, entsize

        _, _, stroff, strsize, _, _ = section(shstrndx)
        shstr = data[stroff:stroff + strsize]

        def sec_name(name_off):
            end = shstr.find(b"\0", name_off)
            return shstr[name_off:end].decode("latin1")

        symbols = {}
        for i in range(shnum):
            name_off, typ, offset, size, link, entsize = section(i)
            if sec_name(name_off) != ".dynsym" or not entsize:
                continue
            _, _, dstroff, dstrsize, _, _ = section(link)
            dynstr = data[dstroff:dstroff + dstrsize]
            for at in range(offset, offset + size, entsize):
                if is64:
                    st_name, st_info = struct.unpack_from(
                        endian + "IB", data, at)
                    st_size = struct.unpack_from(
                        endian + "Q", data, at + 0x10)[0]
                else:
                    st_name = struct.unpack_from(
                        endian + "I", data, at)[0]
                    st_size = struct.unpack_from(
                        endian + "I", data, at + 0x08)[0]
                    st_info = data[at + 0x0C]
                if not st_name or st_name >= len(dynstr):
                    continue
                end = dynstr.find(b"\0", st_name)
                name = dynstr[st_name:end].decode("latin1")
                # Versioned names (foo@@GLIBC_2.2.5) alias the base.
                name = name.split("@")[0]
                symbols.setdefault(
                    name, (ELF_SYMBOL_TYPES.get(st_info & 0xF,
                                                str(st_info & 0xF)),
                           st_size))
        return symbols
    except (struct.error, IndexError, OverflowError):
        return {}


def symbol_metadata(lib, symbol, cache):
    """ELF metadata verdict for one declaration, no header needed:
    present with symbol type/size, absent from .dynsym, or
    not-probed (no library file found here / non-ELF platform)."""
    if lib not in cache:
        path = locate_library_file(lib)
        cache[lib] = (path, elf_dynsym(path) if path else {})
    path, symbols = cache[lib]
    if path is None or not symbols:
        return {"state": "not-probed", "library_file": None,
                "symbol_type": None, "size": None}
    if symbol not in symbols:
        return {"state": "absent", "library_file": str(path),
                "symbol_type": None, "size": None}
    sym_type, size = symbols[symbol]
    return {"state": "present", "library_file": str(path),
            "symbol_type": sym_type, "size": size}


def audit(program, as_json, strict, probe):
    """Blocco B, no header available: classify every declaration as
    verified-known (compiler table) or unverified-trusted, probe
    symbol existence, and flag the shapes that fault or execute
    when the promise is wrong. --strict is the CI gate: any
    unverified declaration, missing symbol, or ELF-metadata
    object-as-function exits 1. The runtime
    fault guard (native_call_fault) is the last line, not a
    substitute for this list being reviewed."""
    decls = parse_nod3_decls(program)
    known = known_symbols()
    rows = []
    problems = 0
    metadata_cache = {}
    for d in decls:
        verified = d["lib"] in KNOWN_LIBS and d["symbol"] in known
        risks = []
        if not verified:
            risks.append("unverified signature (trusted as written; "
                         "runtime fault guard applies)")
        if d["ret"] == "str":
            risks.append("str return dereferences the returned "
                         "pointer (bounded scan; wrong type faults)")
        if "handle" in d["params"] or "out handle" in d["params"]:
            risks.append("handle parameter is an unchecked pointer "
                         "value")
        if d["symbol"] in DANGEROUS_SYMBOLS:
            risks.append("dangerous symbol name (arbitrary native "
                         "effect by design when signature is right)")
        state, detail = (probe_symbol(d["lib"], d["symbol"])
                         if probe else ("not-probed", "--no-probe"))
        metadata = symbol_metadata(d["lib"], d["symbol"],
                                   metadata_cache)
        if metadata["symbol_type"] in ("OBJECT", "TLS", "COMMON"):
            risks.append("ELF metadata: symbol is a data "
                         + metadata["symbol_type"] +
                         " in the library, not a function; calling "
                         "it as declared faults (runtime guard "
                         "contains it as native_call_fault)")
            problems += 1
        elif metadata["state"] == "absent":
            risks.append("ELF metadata: symbol absent from "
                         ".dynsym of the library file found here")
        if state == "missing":
            problems += 1
        if not verified:
            problems += 1
        rows.append({**d, "verified_known": verified,
                     "probe": state, "probe_detail": detail,
                     "metadata": metadata,
                     "risks": risks})
    if as_json:
        print(json.dumps({"program": str(program),
                          "declarations": rows,
                          "unverified": sum(
                              1 for r in rows
                              if not r["verified_known"]),
                          "missing_symbols": sum(
                              1 for r in rows
                              if r["probe"] == "missing")},
                         indent=1, sort_keys=True))
    else:
        for r in rows:
            where = f"{program}:{r['line']}"
            cls = ("verified-known" if r["verified_known"]
                   else "UNVERIFIED")
            sig = ("(" + ", ".join(r["params"]) + f") -> {r['ret']}")
            meta = r["metadata"]
            meta_text = (f"metadata={meta['symbol_type']}"
                         f"({meta['size']}B) in "
                         f"{meta['library_file']}"
                         if meta["state"] == "present" else
                         f"metadata={meta['state']}")
            print(f"{where}: {cls} {r['name']} {sig} from "
                  f"\"{r['lib']}\" symbol \"{r['symbol']}\" "
                  f"probe={r['probe']} ({r['probe_detail']}) "
                  f"{meta_text}")
            for risk in r["risks"]:
                print(f"    risk: {risk}")
        unverified = sum(1 for r in rows if not r["verified_known"])
        missing = sum(1 for r in rows if r["probe"] == "missing")
        print(f"nod3ffi audit: {len(rows)} declaration(s), "
              f"{unverified} unverified, {missing} missing symbol(s)"
              + ("; STRICT FAIL" if strict and problems else ""))
    return 1 if strict and problems else 0


def main(argv):
    args = argv[1:]
    lib = None
    prefix = ""
    as_json = False
    positional = []
    mode = "generate"
    strict = False
    probe = True
    i = 0
    while i < len(args):
        a = args[i]
        if a in ("--help", "-h"):
            print(__doc__.strip())
            return 0
        elif a == "--check":
            mode = "check"
        elif a == "--audit":
            mode = "audit"
        elif a == "--strict":
            strict = True
        elif a == "--no-probe":
            probe = False
        elif a == "--json":
            as_json = True
        elif a == "--lib":
            if i + 1 >= len(args):
                print("nod3ffi: --lib needs a value", file=sys.stderr)
                return 2
            i += 1
            lib = args[i]
        elif a == "--prefix":
            if i + 1 >= len(args):
                print("nod3ffi: --prefix needs a value",
                      file=sys.stderr)
                return 2
            i += 1
            prefix = args[i]
        elif a.startswith("--"):
            print(f"nod3ffi: unknown option {a}", file=sys.stderr)
            return 2
        else:
            positional.append(a)
        i += 1
    # lib/prefix are interpolated into generated source: validate
    # them as the compiler validates a native library base name and
    # an identifier, so neither can break out of the declaration.
    if lib is not None and not re.fullmatch(
            r"[A-Za-z0-9][A-Za-z0-9_.-]*", lib):
        print(f"nod3ffi: invalid --lib {lib!r}: expected a base name "
              "([A-Za-z0-9_.-], no path or quote)", file=sys.stderr)
        return 2
    if prefix and not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", prefix):
        print(f"nod3ffi: invalid --prefix {prefix!r}: expected an "
              "identifier prefix", file=sys.stderr)
        return 2
    try:
        return _dispatch(mode, positional, lib, prefix, as_json,
                         strict, probe)
    except OSError as exc:
        print(f"nod3ffi: {exc.strerror or exc}: {exc.filename or ''}",
              file=sys.stderr)
        return 1


def _dispatch(mode, positional, lib, prefix, as_json, strict, probe):
    if mode == "check":
        if len(positional) != 2:
            print("usage: nod3ffi.py --check header.h program.n3 "
                  "[--lib name]", file=sys.stderr)
            return 2
        return check(positional[0], positional[1], lib)
    if mode == "audit":
        if len(positional) != 1:
            print("usage: nod3ffi.py --audit program.n3 "
                  "[--strict] [--json] [--no-probe]", file=sys.stderr)
            return 2
        return audit(positional[0], as_json, strict, probe)
    if len(positional) != 1 or not lib:
        print("usage: nod3ffi.py header.h --lib name "
              "[--prefix p_] [--json]", file=sys.stderr)
        return 2
    return generate(positional[0], lib, prefix, as_json)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
