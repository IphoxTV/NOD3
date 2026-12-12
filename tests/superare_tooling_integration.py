#!/usr/bin/env python3
"""SUPERARE blocco 9-10 integration: self-hosted formatter sample
parity, WASM playground via the repo's own shim under Node (headless,
no browser), LSP over stdio (diagnostics with repairs, quickfix,
formatting, symbols), task step debugger + deterministic replay.
Full-corpus formatter parity/timing: bench/superare/selfhost_bench.py.
"""
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CHECKS = []


def check(name, cond, detail=""):
    CHECKS.append((name, bool(cond), detail))
    print(("PASS " if cond else "FAIL ") + name +
          (f" [{detail}]" if detail and not cond else ""))


def run(cmd, **kw):
    return subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True,
                          timeout=180, **kw)


def test_selfhost_sample():
    exe = ROOT / "build_general" / "nod3fmt"
    if not exe.exists():
        run([sys.executable, "tools/nod3.py", "build", "tools/nod3fmt.n3"])
    check("selfhost exe built", exe.exists())
    for f in ["tools/nod3fmt.n3", "std/task.n3", "std/task_debug.n3",
              "examples/general/snake.n3"]:
        a = run([str(exe), f])
        b = run([sys.executable, "tools/nod3fmt.py", f])
        check(f"selfhost format parity {f}",
              a.returncode == 0 and a.stdout == b.stdout)
        a = run([str(exe), "--docs", f])
        b = run([sys.executable, "tools/nod3fmt.py", "--docs", f])
        check(f"selfhost docs parity {f}",
              a.returncode == 0 and a.stdout == b.stdout)


def test_playground():
    runner = ROOT / "build_general" / "playground_runner.js"
    runner.write_text("""
const fs = require('fs');
const {runWasm} = require(process.argv[2]);
(async () => {
  const cases = [['fib',['25']],['fib',['10']],['loop',['10000000']],
                 ['wordcount',[]]];
  for (const [name, args] of cases) {
    const r = await runWasm(
      fs.readFileSync('tools/playground/' + name + '.wasm'), args, '');
    console.log(name, args.join(','), r.exit, JSON.stringify(r.stdout));
  }
  const demos = require(process.argv[3]);
  for (const d of demos) {
    const b = Buffer.from(d.wasm_b64, 'base64');
    const f = fs.readFileSync('tools/playground/' + d.name + '.wasm');
    console.log('b64', d.name, b.equals(f));
  }
})();
""")
    p = run(["node", str(runner),
             str(ROOT / "tools/playground/playground.js"),
             str(ROOT / "tools/playground/demos.js")])
    check("playground node shim runs", p.returncode == 0, p.stderr[:300])
    for expected in ['fib 25 0 "75025\\n"', 'fib 10 0 "55\\n"',
                     'loop 10000000 0 "50000005000000\\n"',
                     'wordcount  0 "red 3 distinct 3 value 50\\n"',
                     "b64 fib true", "b64 loop true", "b64 wordcount true"]:
        check(f"playground {expected}", expected in p.stdout, p.stdout)
    index = (ROOT / "tools/playground/index.html").read_text()
    check("playground page wires shim+demos",
          "playground.js" in index and "demos.js" in index
          and "runWasm" in index)


class Lsp:
    def __init__(self):
        self.proc = subprocess.Popen(
            [sys.executable, "tools/nod3_lsp.py"], cwd=ROOT,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.next_id = 1

    def send(self, obj):
        body = json.dumps(obj).encode()
        self.proc.stdin.write(
            f"Content-Length: {len(body)}\r\n\r\n".encode() + body)
        self.proc.stdin.flush()

    def read(self):
        headers = {}
        while True:
            line = self.proc.stdout.readline()
            if not line:
                raise EOFError("lsp closed")
            line = line.strip()
            if not line:
                break
            k, v = line.split(b":", 1)
            headers[k.strip().lower()] = v.strip()
        body = self.proc.stdout.read(int(headers[b"content-length"]))
        return json.loads(body)

    def request(self, method, params):
        id_ = self.next_id
        self.next_id += 1
        self.send({"jsonrpc": "2.0", "id": id_, "method": method,
                   "params": params})
        notes = []
        while True:
            msg = self.read()
            if msg.get("id") == id_:
                return msg, notes
            notes.append(msg)

    def notify(self, method, params):
        self.send({"jsonrpc": "2.0", "method": method, "params": params})


def test_lsp():
    lsp = Lsp()
    msg, _ = lsp.request("initialize", {"processId": None})
    caps = msg["result"]["capabilities"]
    check("lsp initialize capabilities",
          caps["textDocumentSync"] == 1
          and caps["documentFormattingProvider"]
          and caps["codeActionProvider"]["codeActionKinds"] == ["quickfix"])
    lsp.notify("initialized", {})
    uri = (ROOT / "build_general" / "lsp_prog.n3").as_uri()
    bad = 'fn main() -> int {\n    println(1);\n    return 0;\n}\n'
    lsp.notify("textDocument/didOpen", {"textDocument": {
        "uri": uri, "languageId": "nod3", "version": 1, "text": bad}})
    note = lsp.read()
    diags = note["params"]["diagnostics"]
    check("lsp didOpen publishes diagnostic",
          note["method"] == "textDocument/publishDiagnostics"
          and len(diags) == 1, json.dumps(note)[:300])
    diag = diags[0]
    check("lsp diagnostic range/message",
          diag["range"]["start"] == {"line": 1, "character": 4}
          and "undefined function" in diag["message"])
    check("lsp diagnostic carries repair",
          diag.get("data", {}).get("repair", {}).get("action")
          == "replace_call")
    msg, _ = lsp.request("textDocument/codeAction", {
        "textDocument": {"uri": uri},
        "range": diag["range"],
        "context": {"diagnostics": [diag]}})
    actions = msg["result"]
    fixed = actions[0]["edit"]["changes"][uri][0]["newText"] \
        if actions else ""
    check("lsp quickfix applies repair",
          len(actions) == 1 and "print(1);" in fixed
          and "println" not in fixed, json.dumps(actions)[:300])
    # The fixed text passes the real compiler check.
    tmp = ROOT / "build_general" / "lsp_fixed.n3"
    tmp.write_text(fixed)
    p = run([sys.executable, "tools/nod3.py", "check", str(tmp)])
    check("lsp fixed text passes --check", p.returncode == 0, p.stderr)
    lsp.notify("textDocument/didChange", {
        "textDocument": {"uri": uri, "version": 2},
        "contentChanges": [{"text": fixed}]})
    note = lsp.read()
    check("lsp didChange clears diagnostics",
          note["params"]["diagnostics"] == [])
    messy = "fn   main( ) -> int {print( 1 );return 0;}\n"
    lsp.notify("textDocument/didChange", {
        "textDocument": {"uri": uri, "version": 3},
        "contentChanges": [{"text": messy}]})
    lsp.read()  # diagnostics (valid, empty)
    msg, _ = lsp.request("textDocument/formatting", {
        "textDocument": {"uri": uri},
        "options": {"tabSize": 4, "insertSpaces": True}})
    edits = msg["result"]
    check("lsp formatting canonical",
          len(edits) == 1
          and edits[0]["newText"].startswith("fn main() -> int {\n"),
          json.dumps(edits)[:200])
    msg, _ = lsp.request("textDocument/documentSymbol",
                         {"textDocument": {"uri": uri}})
    check("lsp documentSymbol",
          [s["name"] for s in msg["result"]] == ["main"])
    lsp.notify("textDocument/didClose", {"textDocument": {"uri": uri}})
    note = lsp.read()
    check("lsp didClose clears", note["params"]["diagnostics"] == [])
    msg, _ = lsp.request("shutdown", None)
    check("lsp shutdown", msg["result"] is None)
    lsp.notify("exit", None)
    rc = lsp.proc.wait(timeout=10)
    check("lsp exit code 0", rc == 0, str(rc))


DBG_PROG = '''
import "std/task_debug.n3";
fn make_specs() -> list {
    var specs: list = list();
    var a: map = map();
    set(a, "name", "sleeper");
    set(a, "fn", fn(ctx: map) -> map {
        if (ctx["step"] == 1) { return task_sleep(100); }
        return task_done(42);
    });
    push(specs, a);
    var b: map = map();
    set(b, "name", "yielder");
    set(b, "fn", fn(ctx: map) -> map {
        if (ctx["step"] < 3) { return task_yield(); }
        return task_done(7);
    });
    push(specs, b);
    return specs;
}
fn main() -> int {
    let created: map = task_debug_new(make_specs(), map());
    let dbg: map = created["value"];
    let hit: map = task_debug_run_until(dbg, "yielder");
    print("breakpoint", hit["value"]["last_completed"],
          hit["value"]["steps"], hit["value"]["now_ms"],
          hit["value"]["done"]);
    while (not dbg["done"]) {
        let s: map = task_debug_step(dbg);
        print("step", s["value"]["slice"], s["value"]["now_ms"],
              s["value"]["completed"], s["value"]["done"]);
    }
    let replay: map = task_debug_replay(make_specs, map());
    print("replay identical", replay["value"]["identical"]);
    let after: map = task_debug_step(dbg);
    print("after done", after["ok"], after["error"]);
    return 0;
}
'''


def test_debugger():
    prog = ROOT / "build_general" / "tooling_dbg.n3"
    prog.write_text(DBG_PROG)
    p = run([sys.executable, "tools/nod3.py", "run", str(prog)])
    check("debugger program runs", p.returncode == 0, p.stderr[:300])
    for expected in ["breakpoint yielder 4 0 false",
                     "step 5 100 2 true",
                     "replay identical true",
                     "after done false debug_finished"]:
        check(f"debugger {expected}", expected in p.stdout, p.stdout)


def main():
    test_selfhost_sample()
    test_playground()
    test_lsp()
    test_debugger()
    passed = sum(1 for _, ok, _ in CHECKS if ok)
    print(f"superare tooling integration: {passed}/{len(CHECKS)} PASS")
    return 0 if passed == len(CHECKS) else 1


if __name__ == "__main__":
    raise SystemExit(main())
