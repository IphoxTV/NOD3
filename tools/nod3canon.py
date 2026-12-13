#!/usr/bin/env python3
"""NOD3 canonical binary form (Leva 3): deterministic, verifiable encoding.

    python tools/nod3canon.py hash-json   <file.json|->
    python tools/nod3canon.py encode-json <file.json|-> [-o out.n3c]
    python tools/nod3canon.py decode      <file.n3c>          # JSON to stdout
    python tools/nod3canon.py verify      <file.n3c> [--hash HEX]
    python tools/nod3canon.py manifest    <nod3-package.json>
    python tools/nod3canon.py source      <file.n3>

Format N3C1 (full spec: docs/leve-canon.md). One value, no options:

    header  "N3C" 0x01
    nil     0x00
    false   0x01          true 0x02
    int     0x03 sLEB128  |x| <= 2^53-1 (NOD3 exact-integer domain)
    float   0x04 8 bytes big-endian IEEE-754 double, finite only;
                  integral values inside the int domain use the int tag,
                  so 1, 1.0 and JSON 1.0 share one canonical form
    str     0x05 uvarint byte-length + UTF-8 bytes (strict)
    list    0x06 uvarint count + items
    map     0x07 uvarint count + entries sorted by key UTF-8 bytes,
                  each uvarint key-length + key bytes + value
    record  0x08 uvarint name-length + name + uvarint field-count +
                  fields exactly like map entries

Decoding is strict: any accepted byte string re-encodes to itself
(canonical fixed point). Non-minimal varints, unsorted/duplicate map
keys, non-finite float bits, invalid UTF-8, trailing bytes, unknown
tags and budget violations are defined CanonError codes, never crashes.

The same bytes are produced by std/canon.n3 (pure NOD3, byte lists);
tests/leve_canon_nod3.py cross-validates the two implementations.

Exit codes: 0 ok, 1 defined refusal (CanonError / bad input), 2 usage.
"""
from __future__ import annotations

import hashlib
import json
import math
import re
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

MAGIC = b"N3C"
VERSION = 1
HEADER = MAGIC + bytes([VERSION])

TAG_NIL, TAG_FALSE, TAG_TRUE = 0x00, 0x01, 0x02
TAG_INT, TAG_FLOAT, TAG_STR = 0x03, 0x04, 0x05
TAG_LIST, TAG_MAP, TAG_RECORD = 0x06, 0x07, 0x08

INT_MAX = 2**53 - 1          # NOD3 int domain: |x| <= 2^53-1
DEFAULT_MAX_DEPTH = 64       # same nesting cap as std/json.n3
DEFAULT_MAX_NODES = 1_000_000
DEFAULT_MAX_BYTES = 16 * 1024 * 1024
RECORD_NAME_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]{0,63}\Z")


class CanonError(Exception):
    """Defined refusal. `code` is the stable machine-readable error."""

    def __init__(self, code: str, detail: str = ""):
        self.code = code
        super().__init__(f"{code}: {detail}" if detail else code)


@dataclass(frozen=True)
class Record:
    """A NOD3 nominal record value: type name + named fields."""
    name: str
    fields: dict = field(default_factory=dict)


# ------------------------------------------------------------------ encode

class _Encoder:
    def __init__(self, max_depth, max_nodes, max_bytes):
        self.out = bytearray(HEADER)
        self.max_depth = max_depth
        self.max_nodes = max_nodes
        self.max_bytes = max_bytes
        self.nodes = 0
        self.path: set[int] = set()   # container ids on the current path

    def _emit(self, chunk: bytes) -> None:
        self.out += chunk
        if len(self.out) > self.max_bytes:
            raise CanonError("budget_exceeded",
                             f"encoded size over {self.max_bytes} bytes")

    def _uvarint(self, value: int) -> None:
        # minimal unsigned LEB128; value >= 0 by construction
        buf = bytearray()
        while True:
            byte = value & 0x7F
            value >>= 7
            if value:
                buf.append(byte | 0x80)
            else:
                buf.append(byte)
                break
        self._emit(bytes(buf))

    def _sleb128(self, value: int) -> None:
        buf = bytearray()
        while True:
            byte = value & 0x7F
            value >>= 7              # arithmetic shift keeps the sign
            if (value == 0 and not byte & 0x40) or \
               (value == -1 and byte & 0x40):
                buf.append(byte)
                break
            buf.append(byte | 0x80)
        self._emit(bytes(buf))

    def _text(self, text: str, what: str) -> bytes:
        try:
            raw = text.encode("utf-8", "strict")
        except UnicodeEncodeError as exc:
            raise CanonError("invalid_string",
                             f"{what} is not encodable as UTF-8: {exc}")
        self._uvarint(len(raw))
        self._emit(raw)
        return raw

    def value(self, v, depth: int) -> None:
        self.nodes += 1
        if self.nodes > self.max_nodes:
            raise CanonError("budget_exceeded",
                             f"more than {self.max_nodes} nodes")
        if v is None:
            self._emit(bytes([TAG_NIL]))
        elif v is True or v is False:      # before int: bool subclasses int
            self._emit(bytes([TAG_TRUE if v else TAG_FALSE]))
        elif isinstance(v, int):
            if abs(v) > INT_MAX:
                raise CanonError("int_out_of_range",
                                 f"{v} outside +/-(2^53-1)")
            self._emit(bytes([TAG_INT]))
            self._sleb128(v)
        elif isinstance(v, float):
            if not math.isfinite(v):
                raise CanonError("non_finite", f"{v!r} has no canonical form")
            if v == math.floor(v) and abs(v) <= INT_MAX:
                self._emit(bytes([TAG_INT]))
                self._sleb128(int(v))     # also merges -0.0 into 0
            else:
                self._emit(bytes([TAG_FLOAT]) + struct.pack(">d", v))
        elif isinstance(v, str):
            self._emit(bytes([TAG_STR]))
            self._text(v, "string")
        elif isinstance(v, (list, tuple)):
            self._container(v, depth)
            self._emit(bytes([TAG_LIST]))
            self._uvarint(len(v))
            for item in v:
                self.value(item, depth + 1)
            self.path.discard(id(v))
        elif isinstance(v, dict):
            self._container(v, depth)
            self._emit(bytes([TAG_MAP]))
            self._entries(v, depth)
            self.path.discard(id(v))
        elif isinstance(v, Record):
            if not isinstance(v.name, str) or not RECORD_NAME_RE.match(v.name):
                raise CanonError("invalid_record_name", repr(v.name))
            if not isinstance(v.fields, dict):
                raise CanonError("unsupported_type",
                                 "record fields must be a dict")
            self._container(v.fields, depth)
            self._emit(bytes([TAG_RECORD]))
            self._text(v.name, "record name")
            self._entries(v.fields, depth)
            self.path.discard(id(v.fields))
        else:
            raise CanonError("unsupported_type", type(v).__name__)

    def _container(self, v, depth: int) -> None:
        if depth > self.max_depth:
            raise CanonError("too_deep", f"nesting over {self.max_depth}")
        if id(v) in self.path:
            raise CanonError("cycle", "container reachable from itself")
        self.path.add(id(v))

    def _entries(self, mapping: dict, depth: int) -> None:
        items = []
        for key in mapping:
            if not isinstance(key, str):
                raise CanonError("invalid_key",
                                 f"map key must be str, got {type(key).__name__}")
            try:
                raw = key.encode("utf-8", "strict")
            except UnicodeEncodeError as exc:
                raise CanonError("invalid_string", f"map key: {exc}")
            items.append((raw, mapping[key]))
        items.sort(key=lambda kv: kv[0])   # by UTF-8 bytes: total order
        self._uvarint(len(items))
        for raw, val in items:
            self._uvarint(len(raw))
            self._emit(raw)
            self.value(val, depth + 1)


def encode(value, *, max_depth=DEFAULT_MAX_DEPTH,
           max_nodes=DEFAULT_MAX_NODES, max_bytes=DEFAULT_MAX_BYTES) -> bytes:
    """Canonical bytes for a NOD3-shaped value (see module docstring)."""
    enc = _Encoder(max_depth, max_nodes, max_bytes)
    enc.value(value, 0)
    return bytes(enc.out)


def canon_hash(value, **kw) -> str:
    """SHA-256 hex of the canonical bytes. Integrity, not a signature."""
    return hashlib.sha256(encode(value, **kw)).hexdigest()


def hash_bytes(data: bytes) -> str:
    """SHA-256 hex of already-canonical bytes (validates first)."""
    decode(data)
    return hashlib.sha256(data).hexdigest()


# ------------------------------------------------------------------ decode

class _Decoder:
    def __init__(self, data: bytes, max_depth, max_nodes, max_bytes):
        if not isinstance(data, (bytes, bytearray)):
            raise CanonError("unsupported_type", "decode needs bytes")
        if len(data) > max_bytes:
            raise CanonError("budget_exceeded",
                             f"input over {max_bytes} bytes")
        self.data = bytes(data)
        self.pos = 0
        self.max_depth = max_depth
        self.max_nodes = max_nodes
        self.nodes = 0

    def _byte(self) -> int:
        if self.pos >= len(self.data):
            raise CanonError("truncated", "unexpected end of input")
        byte = self.data[self.pos]
        self.pos += 1
        return byte

    def _take(self, count: int, what: str) -> bytes:
        # Declared lengths are checked against what actually remains
        # before any allocation proportional to them happens.
        if count > len(self.data) - self.pos:
            raise CanonError("truncated",
                             f"{what} declares {count} bytes, "
                             f"{len(self.data) - self.pos} remain")
        chunk = self.data[self.pos:self.pos + count]
        self.pos += count
        return chunk

    def _uvarint(self, what: str) -> int:
        result = 0
        shift = 0
        count = 0
        while True:
            byte = self._byte()
            count += 1
            if count > 9 or (count == 9 and byte > 1):
                raise CanonError("varint_too_long", what)
            result |= (byte & 0x7F) << shift
            if not byte & 0x80:
                if count > 1 and byte == 0:
                    raise CanonError("non_canonical_varint", what)
                return result
            shift += 7

    def _sleb128(self) -> int:
        result = 0
        shift = 0
        count = 0
        prev = 0
        while True:
            byte = self._byte()
            count += 1
            if count > 8:
                raise CanonError("varint_too_long", "int")
            result |= (byte & 0x7F) << shift
            shift += 7
            if not byte & 0x80:
                if count > 1 and ((byte == 0x00 and not prev & 0x40) or
                                  (byte == 0x7F and prev & 0x40)):
                    raise CanonError("non_canonical_varint", "int")
                if byte & 0x40:
                    result -= 1 << shift
                if abs(result) > INT_MAX:
                    raise CanonError("int_out_of_range",
                                     f"{result} outside +/-(2^53-1)")
                return result
            prev = byte & 0x7F

    def _text(self, what: str) -> str:
        length = self._uvarint(what + " length")
        raw = self._take(length, what)
        try:
            return raw.decode("utf-8", "strict")
        except UnicodeDecodeError:
            raise CanonError("invalid_utf8", what)

    def _count(self, what: str) -> int:
        count = self._uvarint(what + " count")
        # Every entry costs at least one byte, so a count larger than
        # the remaining input can never be satisfied: refuse early
        # instead of looping/allocating on a hostile declaration.
        if count > len(self.data) - self.pos:
            raise CanonError("budget_exceeded",
                             f"{what} count {count} exceeds remaining input")
        return count

    def _entries(self, depth: int) -> dict:
        count = self._count("map")
        out = {}
        prev_key = None
        for _ in range(count):
            key_len = self._uvarint("key length")
            raw_key = self._take(key_len, "key")
            if prev_key is not None and raw_key <= prev_key:
                raise CanonError("keys_not_sorted",
                                 "map keys must strictly increase by "
                                 "UTF-8 bytes (duplicates included)")
            prev_key = raw_key
            try:
                key = raw_key.decode("utf-8", "strict")
            except UnicodeDecodeError:
                raise CanonError("invalid_utf8", "map key")
            out[key] = self.value(depth + 1)
        return out

    def value(self, depth: int):
        self.nodes += 1
        if self.nodes > self.max_nodes:
            raise CanonError("budget_exceeded",
                             f"more than {self.max_nodes} nodes")
        tag = self._byte()
        if tag == TAG_NIL:
            return None
        if tag == TAG_FALSE:
            return False
        if tag == TAG_TRUE:
            return True
        if tag == TAG_INT:
            return self._sleb128()
        if tag == TAG_FLOAT:
            raw = self._take(8, "float")
            val = struct.unpack(">d", raw)[0]
            if not math.isfinite(val):
                raise CanonError("non_finite", "float bits are Inf/NaN")
            if val == math.floor(val) and abs(val) <= INT_MAX:
                raise CanonError("non_canonical_float",
                                 "integral float in int domain must use "
                                 "the int tag")
            return val
        if tag == TAG_STR:
            return self._text("string")
        if tag == TAG_LIST:
            if depth > self.max_depth:
                raise CanonError("too_deep", f"nesting over {self.max_depth}")
            return [self.value(depth + 1)
                    for _ in range(self._count("list"))]
        if tag == TAG_MAP:
            if depth > self.max_depth:
                raise CanonError("too_deep", f"nesting over {self.max_depth}")
            return self._entries(depth)
        if tag == TAG_RECORD:
            if depth > self.max_depth:
                raise CanonError("too_deep", f"nesting over {self.max_depth}")
            name = self._text("record name")
            if not RECORD_NAME_RE.match(name):
                raise CanonError("invalid_record_name", repr(name))
            return Record(name, self._entries(depth))
        raise CanonError("unknown_tag", f"0x{tag:02x}")


def decode(data: bytes, *, max_depth=DEFAULT_MAX_DEPTH,
           max_nodes=DEFAULT_MAX_NODES, max_bytes=DEFAULT_MAX_BYTES):
    """Strict decode: accepted input re-encodes to itself, byte for byte."""
    dec = _Decoder(data, max_depth, max_nodes, max_bytes)
    if len(dec.data) < len(HEADER):
        raise CanonError("truncated", "shorter than the N3C1 header")
    if dec.data[:3] != MAGIC:
        raise CanonError("bad_magic", "expected N3C header")
    if dec.data[3] != VERSION:
        raise CanonError("unsupported_version", f"version {dec.data[3]}")
    dec.pos = len(HEADER)
    value = dec.value(0)
    if dec.pos != len(dec.data):
        raise CanonError("trailing_bytes",
                         f"{len(dec.data) - dec.pos} bytes after the value")
    return value


# ------------------------------------------------------- manifest / source

def manifest_hash(manifest: dict) -> str:
    """Canonical hash of a package manifest dict (nod3-package.json).

    Key order and JSON formatting of the source file do not matter:
    two manifests with the same content hash identically. Validation
    of the manifest shape stays with tools/nod3pkg.py; this is only
    the content identity.
    """
    if not isinstance(manifest, dict):
        raise CanonError("unsupported_type", "manifest must be a JSON object")
    return canon_hash(manifest)


_TOKEN_RE = re.compile(r"""
      (?P<ws>\s+)
    | (?P<comment>\#[^\n]*|//[^\n]*)
    | (?P<str>"(?:\\.|[^"\\\n])*")
    | (?P<num>\d+(?:\.\d+)?(?:[eE][+-]?\d+)?)
    | (?P<id>[A-Za-z_][A-Za-z0-9_]*)
    | (?P<punct>->|==|!=|<=|>=|\+=|-=|\*=|/=|%=|.)
    """, re.VERBOSE)
_STR_ESCAPES = {"n": "\n", "r": "\r", "t": "\t", "\\": "\\", '"': '"'}


def source_tokens(source: str) -> list:
    """Simplified token stream of a NOD3 program: [kind, value] pairs.

    Whitespace and comments (# and //) are dropped; string literals
    are decoded (escapes \\n \\r \\t \\\\ \\"), number literals become
    numbers (so 1, 1.0, 1e0 coincide). This is a token form, not an
    AST: no alpha-renaming, no desugaring, identifier text matters.
    """
    tokens = []
    pos = 0
    while pos < len(source):
        match = _TOKEN_RE.match(source, pos)
        if not match:                       # pragma: no cover - punct eats 1
            raise CanonError("invalid_source", f"at offset {pos}")
        pos = match.end()
        kind = match.lastgroup
        text = match.group()
        if kind in ("ws", "comment"):
            continue
        if kind == "str":
            body = text[1:-1]
            out = []
            i = 0
            while i < len(body):
                if body[i] == "\\":
                    esc = body[i + 1] if i + 1 < len(body) else ""
                    if esc not in _STR_ESCAPES:
                        raise CanonError("invalid_source",
                                         f"unsupported escape \\{esc}")
                    out.append(_STR_ESCAPES[esc])
                    i += 2
                else:
                    out.append(body[i])
                    i += 1
            tokens.append(["str", "".join(out)])
        elif kind == "num":
            value = float(text) if any(c in text for c in ".eE") else int(text)
            if isinstance(value, float) and not math.isfinite(value):
                raise CanonError("invalid_source", f"number {text} not finite")
            tokens.append(["num", value])
        elif kind == "id":
            tokens.append(["id", text])
        else:
            tokens.append(["punct", text])
    return tokens


_KIND_CODE = {"id": "i", "num": "n", "str": "s", "punct": "p"}


def source_canon_value(source: str) -> list:
    """Compact token form that actually gets hashed: [kinds, values],
    kinds one char per token (i/n/s/p). Still larger than the source
    text itself (measured +15% on std/json.n3): the gain is a
    formatting/comment-invariant identity, not size."""
    tokens = source_tokens(source)
    return ["".join(_KIND_CODE[kind] for kind, _ in tokens),
            [value for _, value in tokens]]


def source_hash(source: str) -> str:
    """Canonical hash of a program's token stream (formatting-free)."""
    return canon_hash(source_canon_value(source))


def to_jsonable(value):
    """Record -> {"$record": name, "fields": {...}} for JSON display."""
    if isinstance(value, Record):
        return {"$record": value.name,
                "fields": {k: to_jsonable(v) for k, v in value.fields.items()}}
    if isinstance(value, dict):
        return {k: to_jsonable(v) for k, v in value.items()}
    if isinstance(value, (list, tuple)):
        return [to_jsonable(v) for v in value]
    return value


# --------------------------------------------------------------------- CLI

def _read(path: str) -> bytes:
    if path == "-":
        return sys.stdin.buffer.read()
    return Path(path).read_bytes()


def _read_json(path: str):
    def no_dupes(pairs):
        obj = {}
        for key, value in pairs:
            if key in obj:
                # Canonical form must not silently drop a value:
                # {"a":1,"a":2} hashed as {"a":2} before.
                raise CanonError("duplicate_key",
                                 f"duplicate JSON key {key!r}")
            obj[key] = value
        return obj
    try:
        return json.loads(_read(path).decode("utf-8"),
                          object_pairs_hook=no_dupes)
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        raise CanonError("invalid_json", str(exc))


def main(argv: list[str]) -> int:
    if len(argv) < 2:
        print(__doc__.split("\n\n")[1], file=sys.stderr)
        return 2
    cmd, args = argv[1], argv[2:]
    if cmd in ("--help", "-h", "help"):
        print(__doc__.strip())
        return 0
    try:
        if cmd == "hash-json" and len(args) == 1:
            value = _read_json(args[0])
            data = encode(value)
            print(f"sha256 {hashlib.sha256(data).hexdigest()}")
            print(f"canon_bytes {len(data)}")
            print(f"json_bytes {len(json.dumps(value, separators=(',', ':'), sort_keys=True).encode())}")
        elif cmd == "encode-json" and args:
            value = _read_json(args[0])
            data = encode(value)
            if "-o" in args:
                Path(args[args.index("-o") + 1]).write_bytes(data)
            else:
                sys.stdout.buffer.write(data)
        elif cmd == "decode" and len(args) == 1:
            value = decode(_read(args[0]))
            print(json.dumps(to_jsonable(value), ensure_ascii=False,
                             sort_keys=True))
        elif cmd == "verify" and args:
            data = _read(args[0])
            digest = hash_bytes(data)      # strict decode inside
            print(f"ok sha256 {digest} bytes {len(data)}")
            if "--hash" in args:
                want = args[args.index("--hash") + 1].lower()
                if want != digest:
                    print(f"nod3canon: error: hash_mismatch: want {want}",
                          file=sys.stderr)
                    return 1
        elif cmd == "manifest" and len(args) == 1:
            manifest = _read_json(args[0])
            data = encode(manifest)
            print(f"manifest_sha256 {manifest_hash(manifest)}")
            print(f"canon_bytes {len(data)}")
        elif cmd == "source" and len(args) == 1:
            source = _read(args[0]).decode("utf-8")
            tokens = source_tokens(source)
            print(f"source_sha256 {source_hash(source)}")
            print(f"tokens {len(tokens)}")
            print(f"source_bytes {len(source.encode())}")
            print(f"canon_bytes {len(encode(source_canon_value(source)))}")
        else:
            print(f"nod3canon: error: usage: unknown command {cmd!r}",
                  file=sys.stderr)
            return 2
    except CanonError as exc:
        print(f"nod3canon: error: {exc}", file=sys.stderr)
        return 1
    except OSError as exc:
        print(f"nod3canon: error: io: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
