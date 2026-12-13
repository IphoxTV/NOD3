#!/usr/bin/env python3
"""Minimal NOD3 language server (SUPERARE blocco 10).

JSON-RPC over stdio with Content-Length framing, no dependencies.
Implemented: initialize, shutdown/exit, textDocument/didOpen,
didChange (full sync), didClose, publishDiagnostics from the real
`nod3c --check` (including the machine-readable repair:{...} in
diagnostic.data), textDocument/codeAction (quickfix that applies
the repair through tools/nod3_agent.py), textDocument/formatting
(canonical formatter, byte-parity with the NOD3 self-hosted one),
textDocument/documentSymbol (fn/type/native fn).

Declared limits: full-document sync only; no hover/completion/
rename/references; diagnostics check a temp copy next to the file
(so relative imports resolve) and report the first --check error,
which is what the compiler emits. Usage: python3 tools/nod3_lsp.py
"""
import json
import os
import re
import subprocess
import sys
from pathlib import Path
from urllib.parse import unquote, urlparse

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3_agent  # noqa: E402  (apply_repair)
import nod3fmt  # noqa: E402  (format_src)
from nod3tools_common import create_temp_sibling  # noqa: E402

NOD3C = ROOT / "build_general" / "nod3c"
ERROR_RE = re.compile(
    r"ERROR .*?:(\d+):(\d+): (.*)$")
NEAR_RE = re.compile(r" near '([^']*)'\s*$")


def uri_to_path(uri):
    if uri.startswith("file://"):
        return Path(unquote(urlparse(uri).path))
    return None


def check_diagnostics(uri, text):
    """Run nod3c --check on a temp copy; return LSP diagnostics."""
    if not NOD3C.exists():
        return [{"range": {"start": {"line": 0, "character": 0},
                           "end": {"line": 0, "character": 1}},
                 "severity": 1, "source": "nod3-lsp",
                 "message": "nod3c not built: run "
                            "python3 tools/nod3.py check <file> once"}]
    path = uri_to_path(uri)
    if path is not None and path.parent.is_dir():
        tmp = create_temp_sibling(path.parent, ".nod3-lsp-")
    else:
        tmp = None
    if tmp is None:
        (ROOT / "build_general").mkdir(exist_ok=True)
        tmp = create_temp_sibling(ROOT / "build_general",
                                  ".nod3-lsp-")
    if tmp is None:
        return [{"range": {"start": {"line": 0, "character": 0},
                           "end": {"line": 0, "character": 1}},
                 "severity": 1, "source": "nod3-lsp",
                 "message": "check failed to run: no writable "
                            "temp directory"}]
    try:
        tmp.write_text(text)
        env = {**os.environ, "NOD3_HOME": str(ROOT)}
        proc = subprocess.run([str(NOD3C), "--check", str(tmp)],
                              capture_output=True, text=True,
                              timeout=15, env=env)
    except (OSError, subprocess.TimeoutExpired) as e:
        return [{"range": {"start": {"line": 0, "character": 0},
                           "end": {"line": 0, "character": 1}},
                 "severity": 1, "source": "nod3-lsp",
                 "message": f"check failed to run: {e}"}]
    finally:
        try:
            tmp.unlink()
        except OSError:
            pass
    if proc.returncode == 0:
        return []
    diags = []
    for line in proc.stderr.splitlines():
        m = ERROR_RE.search(line)
        if not m:
            continue
        lineno, col, rest = int(m.group(1)), int(m.group(2)), m.group(3)
        repair = None
        idx = rest.find(" repair:{")
        if idx >= 0:
            try:
                repair, end = json.JSONDecoder().raw_decode(rest[idx + 8:])
                rest = rest[:idx] + rest[idx + 8 + end:]
            except json.JSONDecodeError:
                repair = None
        near = NEAR_RE.search(rest)
        token = near.group(1) if near else ""
        message = NEAR_RE.sub("", rest).strip()
        diag = {
            "range": {
                "start": {"line": lineno - 1, "character": col - 1},
                "end": {"line": lineno - 1,
                        "character": col - 1 + max(len(token), 1)},
            },
            "severity": 1,
            "source": "nod3c --check",
            "message": message + (f" near '{token}'" if token else ""),
        }
        if repair is not None:
            diag["data"] = {"repair": repair,
                            "line": lineno, "col": col}
        diags.append(diag)
    if not diags:
        diags.append({
            "range": {"start": {"line": 0, "character": 0},
                      "end": {"line": 0, "character": 1}},
            "severity": 1, "source": "nod3c --check",
            "message": (proc.stderr.strip().splitlines() or
                        ["check failed"])[0],
        })
    return diags


class Server:
    def __init__(self, rfile, wfile):
        self.rfile = rfile
        self.wfile = wfile
        self.docs = {}
        self.shutdown = False

    def send(self, obj):
        body = json.dumps(obj).encode()
        self.wfile.write(f"Content-Length: {len(body)}\r\n\r\n".encode())
        self.wfile.write(body)
        self.wfile.flush()

    def reply(self, id_, result):
        self.send({"jsonrpc": "2.0", "id": id_, "result": result})

    def notify(self, method, params):
        self.send({"jsonrpc": "2.0", "method": method, "params": params})

    def publish(self, uri):
        self.notify("textDocument/publishDiagnostics", {
            "uri": uri,
            "diagnostics": check_diagnostics(uri, self.docs.get(uri, "")),
        })

    def handle(self, msg):
        if not isinstance(msg, dict):
            return True
        method = msg.get("method", "")
        params = msg.get("params")
        if not isinstance(params, dict):
            params = {}
        id_ = msg.get("id")
        if method == "initialize":
            self.reply(id_, {
                "capabilities": {
                    "textDocumentSync": 1,  # full
                    "documentFormattingProvider": True,
                    "documentSymbolProvider": True,
                    "codeActionProvider": {"codeActionKinds": ["quickfix"]},
                },
                "serverInfo": {"name": "nod3-lsp", "version": "0.1"},
            })
        elif method == "shutdown":
            self.shutdown = True
            self.reply(id_, None)
        elif method == "exit":
            return False
        elif method == "textDocument/didOpen":
            doc = params.get("textDocument") or {}
            if "uri" in doc and "text" in doc:
                self.docs[doc["uri"]] = doc["text"]
                self.publish(doc["uri"])
        elif method == "textDocument/didChange":
            uri = (params.get("textDocument") or {}).get("uri")
            if uri is None:
                return True
            changes = params.get("contentChanges") or []
            if changes and isinstance(changes[-1], dict) \
                    and "text" in changes[-1]:
                self.docs[uri] = changes[-1]["text"]
            self.publish(uri)
        elif method == "textDocument/didClose":
            uri = (params.get("textDocument") or {}).get("uri")
            self.docs.pop(uri, None)
            self.notify("textDocument/publishDiagnostics",
                        {"uri": uri, "diagnostics": []})
        elif method == "textDocument/formatting":
            uri = (params.get("textDocument") or {}).get("uri", "")
            text = self.docs.get(uri, "")
            try:
                formatted = nod3fmt.format_src(text)
            except ValueError:
                self.reply(id_, [])
                return True
            lines = text.split("\n")
            self.reply(id_, [{
                "range": {"start": {"line": 0, "character": 0},
                          "end": {"line": len(lines),
                                  "character": 0}},
                "newText": formatted,
            }])
        elif method == "textDocument/documentSymbol":
            uri = (params.get("textDocument") or {}).get("uri", "")
            symbols = []
            for i, line in enumerate(self.docs.get(uri, "").splitlines()):
                m = re.match(r"\s*(native\s+fn|fn|type)\s+([A-Za-z_]\w*)",
                             line)
                if m:
                    kind = 5 if m.group(1) == "type" else 12  # Class/Function
                    symbols.append({
                        "name": m.group(2), "kind": kind,
                        "range": {"start": {"line": i, "character": 0},
                                  "end": {"line": i,
                                          "character": len(line)}},
                        "selectionRange": {
                            "start": {"line": i,
                                      "character": m.start(2)},
                            "end": {"line": i, "character": m.end(2)}},
                    })
            self.reply(id_, symbols)
        elif method == "textDocument/codeAction":
            uri = (params.get("textDocument") or {}).get("uri", "")
            text = self.docs.get(uri, "")
            actions = []
            for diag in (params.get("context") or {}).get("diagnostics", []):
                data = diag.get("data") or {}
                repair = data.get("repair")
                if not repair:
                    continue
                try:
                    fixed = nod3_agent.apply_repair(
                        text, repair, line=data.get("line"),
                        col=data.get("col"))
                except Exception:
                    continue
                if fixed is None:
                    continue  # unapplicable repair: no null edit
                lines = text.split("\n")
                actions.append({
                    "title": f"NOD3 repair: {repair.get('action', 'fix')}",
                    "kind": "quickfix",
                    "diagnostics": [diag],
                    "edit": {"changes": {uri: [{
                        "range": {"start": {"line": 0, "character": 0},
                                  "end": {"line": len(lines),
                                          "character": 0}},
                        "newText": fixed,
                    }]}},
                })
            self.reply(id_, actions)
        elif id_ is not None:
            self.send({"jsonrpc": "2.0", "id": id_, "error": {
                "code": -32601, "message": f"method not found: {method}"}})
        return True

    def serve(self):
        while True:
            headers = {}
            while True:
                line = self.rfile.readline()
                if not line:
                    return 0
                line = line.strip()
                if not line:
                    break
                if b":" in line:
                    k, v = line.split(b":", 1)
                    headers[k.strip().lower()] = v.strip()
            try:
                length = int(headers.get(b"content-length", b"0"))
            except ValueError:
                return 1
            if length <= 0:
                continue
            if length > 64 * 1024 * 1024:
                return 1  # no editor document is this large
            body = self.rfile.read(length)
            try:
                msg = json.loads(body)
            except json.JSONDecodeError:
                continue
            if not self.handle(msg):
                return 0 if self.shutdown else 1


if __name__ == "__main__":
    raise SystemExit(Server(sys.stdin.buffer, sys.stdout.buffer).serve())
