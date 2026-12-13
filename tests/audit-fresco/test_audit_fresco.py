#!/usr/bin/env python3
"""Audit fresco D (ergonomia/sicurezza/strumenti): regression probes.

Each check pins a defect found by hostile probing of tools/** at
head e51ef03 (see docs/audit-fresco.md): formatter hex/BOM breakage,
proof blindness to f-string effects, lint wrapper filename injection
and shadow false positives, missing thread capability in lint/proof,
unhandled mechanical repairs, FFI code generation injection and
uncompilable declarations, package name/path control characters,
canon duplicate JSON keys, LSP malformed-input crashes.
Exit 0 iff every check passes. No network, no program execution
except `nod3c --check` on generated declarations when available.
"""
from __future__ import annotations

import json
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

PASS = 0
FAIL: list[str] = []


def check(name, cond, detail=""):
    global PASS
    if cond:
        PASS += 1
        print(f"PASS {name}")
    else:
        FAIL.append(name)
        print(f"FAIL {name} {detail}")


def run(args, inp=None, cwd=None):
    p = subprocess.run(args, input=inp, cwd=cwd, capture_output=True,
                       text=True, timeout=60)
    return p.returncode, p.stdout, p.stderr


def main() -> int:
    tmp = pathlib.Path(tempfile.mkdtemp(prefix="audit-fresco-"))

    # ---- formatter: hex literal must survive, BOM is canonicalised
    import nod3fmt
    out = nod3fmt.format_src("fn main() { print(0x10); print(0Xff);"
                             " return 0; }\n")
    check("fmt hex preserved", "0x10" in out and "0Xff" in out
          and "0 x" not in out, repr(out))
    out = nod3fmt.format_src(
        "fn main() { var x = 1; x += 2; x -= 1; x *= 3; x /= 2;"
        " x %= 2; print(x); return 0; }\n")
    check("fmt compound assign preserved",
          all(op in out for op in ("+=", "-=", "*=", "/=", "%="))
          and "+ =" not in out, repr(out))
    out = nod3fmt.format_src("\ufefffn main() { print(1); return 0; }\n")
    check("fmt BOM stripped", out.startswith("fn main()"), repr(out))

    # ---- shared tokenizer: hex is one number token, BOM skipped
    from nod3tools_common import tokenize
    toks = tokenize("\ufeffprint(0x10);")
    check("common tokenize hex+BOM",
          [t.text for t in toks] == ["print", "(", "0x10", ")", ";"],
          str([t.text for t in toks]))

    # ---- proof: effects inside f-string interpolation are seen
    import nod3proof as npf

    def proof_rejects(name, src):
        path = tmp / (name + ".n3")
        path.write_text(src, encoding="utf-8")
        try:
            npf.emit(path)
        except npf.Reject:
            check("proof rejects " + name, True)
            return
        check("proof rejects " + name, False, "proof emitted")

    def proof_accepts(name, src):
        path = tmp / (name + ".n3")
        path.write_text(src, encoding="utf-8")
        try:
            proof = npf.emit(path)
            npf.verify(path, proof)
            check("proof accepts " + name, True)
        except npf.Reject as exc:
            check("proof accepts " + name, False, f"{exc.rule} {exc.detail}")

    proof_rejects("fstring_effect",
                  'capabilities;\nfn main() { print(f"{read_text("x")}");'
                  " return 0; }\n")
    proof_rejects("fstring_path_escape",
                  'capabilities file_read "data";\n'
                  'fn main() { print(f"{read_text("/etc/hostname")}");'
                  " return 0; }\n")
    proof_accepts("fstring_benign",
                  'capabilities file_read "data";\n'
                  'fn main() { let s = read_text("data/x.txt");'
                  ' print(f"got {len(s)} {{ok}}"); return 0; }\n')
    proof_accepts("thread_capped",
                  "capabilities thread;\n"
                  "fn main() { let r = try_thread_channel(1);"
                  " print(r[\"ok\"]); return 0; }\n")
    proof_rejects("thread_agent",
                  "intent agent, ops 100000;\ncapabilities thread;\n"
                  "fn main() { print(1); return 0; }\n")
    proof_rejects("host_wildcard",
                  'intent agent, host "*";\ncapabilities network;\n'
                  "fn main() { print(1); return 0; }\n")
    proof_accepts("bom_source",
                  "\ufeffcapabilities;\nfn main() { print(0x10);"
                  " return 0; }\n")

    # ---- lint: thread category, shadow precision, wrapper injection
    lint = [sys.executable, str(ROOT / "tools" / "nod3lint.py")]
    p = tmp / "thread_lint.n3"
    p.write_text("capabilities;\nfn main() { let r ="
                 " try_thread_channel(1); print(r[\"ok\"]); return 0; }\n")
    rc, out, _ = run(lint + ["--no-check", str(p)])
    check("lint CAP001 thread", rc == 1 and "CAP001" in out
          and "thread" in out, out)
    p = tmp / "shadow_lint.n3"
    p.write_text("capabilities;\nfn main() {\n"
                 "    let read_text = fn(q) { return \"ok\"; };\n"
                 "    print(read_text(\"x\"));\n    return 0;\n}\n")
    rc, out, _ = run(lint + ["--no-check", str(p)])
    check("lint shadowed builtin silent", "CAP001" not in out, out)
    # Crafted library filename must not inject into the check wrapper:
    # before the fix this linted a benign ok.n3 and reported 0 findings
    # for a syntactically broken file.
    (tmp / "ok.n3").write_text("fn ok() { return 1; }\n")
    evil = tmp / 'ok.n3"; fn _x(){return 0;} #evil.n3'
    evil.write_text("fn broken( { return 1; }\n")
    rc, out, err = run(lint + [str(evil)])
    check("lint wrapper filename injection refused", rc == 1
          and "CHECK" in out, out + err)

    # ---- agent repair: mechanical actions + comment trap
    import nod3_agent
    src = ("// capabilities;\ncapabilities;\n"
           "fn main() { print(read_text(\"data/x.txt\")); return 0; }\n")
    fixed = nod3_agent.apply_repair(
        src, {"action": "add_capability", "capability": "file_read"})
    check("repair edits real decl not comment",
          fixed is not None
          and fixed.splitlines()[0] == "// capabilities;"
          and 'capabilities file_read ".";' in fixed, repr(fixed))
    src = ("intent agent, ops 100000;\ncapabilities thread, env;\n"
           "fn main() { print(1); return 0; }\n")
    fixed = nod3_agent.apply_repair(
        src, {"action": "remove_capability",
              "capability": "native|graphics|process|thread"})
    check("repair remove_capability",
          fixed is not None and "capabilities env;" in fixed, repr(fixed))
    src = ("intent agent, ops 100000;\n"
           "capabilities file_read, file_write \"out\";\n"
           "fn main() { print(1); return 0; }\n")
    fixed = nod3_agent.apply_repair(src, {"action": "add_capability_root"})
    check("repair add_capability_root",
          fixed is not None and 'file_read "."' in fixed
          and 'file_write "out"' in fixed, repr(fixed))
    src = ("intent agent, ops 1000;\ncapabilities network;\n"
           "fn main() { print(1); return 0; }\n")
    fixed = nod3_agent.apply_repair(
        src, {"action": "add_intent_host", "host": 'x"; print(1); //'})
    check("repair host injection refused", fixed is None, repr(fixed))

    # ---- FFI generation: validation + compilable output
    ffi = [sys.executable, str(ROOT / "tools" / "nod3ffi.py")]
    header = tmp / "evil.h"
    header.write_text(
        "int type(int x);\n"
        "int f(int graph, int x, int x);\n"
        "int dup(int x);\n"
        "double dup(double x);\n"
        "int kr();\n"
        "double hypot(double x, double y);\n")
    rc, out, err = run(ffi + [str(header), "--lib", "m"])
    check("ffi reserved/dup/K&R skipped, not emitted",
          rc == 0 and "native fn type(" not in out
          and out.count("native fn dup(") <= 1
          and "native fn kr(" not in out
          and "skipped" in out, out + err)
    check("ffi dup params renamed", "x: i32, x: i32" not in out, out)
    rc, out, err = run(ffi + [str(header), "--lib", 'm"; print(1); //'])
    check("ffi --lib injection refused", rc != 0
          and "print(1)" not in out, out + err)
    rc, out, err = run(ffi + [str(header), "--lib", "m",
                              "--prefix", 'x"; print(1);//'])
    check("ffi --prefix injection refused", rc != 0
          and "print(1)" not in out, out + err)
    rc, out, err = run(ffi + ["--help"])
    check("ffi --help", rc == 0 and "native fn" in out, out + err)
    rc, out, err = run(ffi + [str(tmp / "missing.h"), "--lib", "m"])
    check("ffi missing header clean error",
          rc != 0 and "Traceback" not in err, err)

    # ---- package manifest/path validation
    pkg = [sys.executable, str(ROOT / "tools" / "nod3pkg.py")]

    def mkpkg(dirname, manifest, files):
        d = tmp / dirname
        d.mkdir(parents=True, exist_ok=True)
        (d / "nod3-package.json").write_text(json.dumps(manifest))
        for name, body in files.items():
            (d / name).write_text(body)
        return d

    base = {"name": "demo", "version": "1.0.0", "entry": "main.n3",
            "dependencies": {}}
    for label, manifest in [
            ("pkg_name_newline", {**base, "name": "evil\n"}),
            ("pkg_version_unicode", {**base, "version": "١.0.0"}),
            ("pkg_version_newline", {**base, "version": "1.0.0\n"}),
            ("pkg_dep_newline",
             {**base, "dependencies": {"evil\n": "*"}})]:
        d = mkpkg(label, manifest, {"main.n3": "fn demo() { return 1; }\n"})
        rc, out, err = run(pkg + ["verify", str(d)])
        check(label + " refused", rc != 0, out + err)
    d = mkpkg("pkg_ctrl_file", base,
              {"main.n3": "fn demo() { return 1; }\n",
               "evil\nname.n3": "fn x() { return 1; }\n"})
    rc, out, err = run(pkg + ["verify", str(d)])
    check("pkg control-char filename refused", rc != 0, out + err)
    import unicodedata
    nfc = unicodedata.normalize("NFC", "café.n3")
    nfd = unicodedata.normalize("NFD", "café.n3")
    d = mkpkg("pkg_unicode_collide", base,
              {"main.n3": "fn demo() { return 1; }\n",
               nfc: "fn a() { return 1; }\n",
               nfd: "fn b() { return 2; }\n"})
    rc, out, err = run(pkg + ["verify", str(d)])
    check("pkg NFC/NFD collision refused", rc != 0, out + err)

    # ---- canon: duplicate keys, record name, --help
    canon = [sys.executable, str(ROOT / "tools" / "nod3canon.py")]
    dup = tmp / "dup.json"
    dup.write_bytes(b'{"a":1,"a":2}')
    rc, out, err = run(canon + ["hash-json", str(dup)])
    check("canon duplicate JSON keys refused", rc != 0, out + err)
    rec = tmp / "rec.n3c"
    rec.write_bytes(b"N3C\x01\x08\x04Abc\n\x00")
    rc, out, err = run(canon + ["decode", str(rec)])
    check("canon record name newline refused", rc != 0, out + err)
    rc, out, err = run(canon + ["--help"])
    check("canon --help", rc == 0 and "N3C1" in out, out + err)

    # ---- LSP: malformed input must not crash the server
    def frame(obj):
        body = obj if isinstance(obj, bytes) else json.dumps(obj).encode()
        return (b"Content-Length: " + str(len(body)).encode()
                + b"\r\n\r\n" + body)

    lsp = [sys.executable, str(ROOT / "tools" / "nod3_lsp.py")]
    for label, data in [
            ("lsp bad content-length", b"Content-Length: abc\r\n\r\n{}"),
            ("lsp non-dict message", frame(b"[1,2]")),
            ("lsp didOpen missing params",
             frame({"jsonrpc": "2.0", "method": "textDocument/didOpen",
                    "params": {}}))]:
        p = subprocess.run(lsp, input=data, capture_output=True, timeout=30)
        check(label + " no traceback",
              b"Traceback" not in p.stderr, p.stderr.decode(errors="replace"))
    msgs = b"".join([
        frame({"jsonrpc": "2.0", "method": "textDocument/didOpen",
               "params": {"textDocument": {
                   "uri": "file:///tmp/x.n3",
                   "text": "fn main() { print(1); return 0; }\n"}}}),
        frame({"jsonrpc": "2.0", "id": 2,
               "method": "textDocument/codeAction",
               "params": {"textDocument": {"uri": "file:///tmp/x.n3"},
                          "context": {"diagnostics": [{"data": {
                              "repair": {"action": "add_capability",
                                         "capability": "file_read"},
                              "line": 1, "col": 1}}]}}}),
        frame({"jsonrpc": "2.0", "method": "exit"})])
    p = subprocess.run(lsp, input=msgs, capture_output=True, timeout=30)
    check("lsp unapplicable repair yields no null edit",
          b'"newText": null' not in p.stdout
          and b"Traceback" not in p.stderr,
          p.stdout.decode(errors="replace"))

    # ---- repl/dbg: non-finite timeout is a usage error, not a crash
    for tool in ("nod3repl.py", "nod3dbg.py"):
        rc, out, err = run([sys.executable, str(ROOT / "tools" / tool),
                            "--timeout", "nan"],
                           inp="" if tool == "nod3repl.py" else None)
        check(tool + " --timeout nan refused",
              rc == 2 and "Traceback" not in err, out + err)

    # ---- gen works offline (registry optional), unicode expect
    schema = {"name": "genpkg", "version": "1.0.0",
              "functions": [{"name": "greet", "params": [],
                             "returns": "str", "expr": '"città"'}],
              "tests": [{"call": "greet()", "expect": "città"}]}
    spath = tmp / "schema.json"
    spath.write_text(json.dumps(schema), encoding="utf-8")
    rc, out, err = run(pkg + ["gen", str(spath), "--out",
                              str(tmp / "genout")])
    check("pkg gen offline + unicode expect", rc == 0, out + err)
    schema["functions"][0]["name"] = "type"
    schema["tests"] = []
    spath.write_text(json.dumps(schema), encoding="utf-8")
    rc, out, err = run(pkg + ["gen", str(spath), "--out",
                              str(tmp / "genout2")])
    check("pkg gen reserved fn refused clearly",
          rc != 0 and "reserved" in (out + err), out + err)

    # ---- repair oscillation is a defined cycle, not 11 rounds
    prog = tmp / "agent_thread.n3"
    prog.write_text("intent agent, ops 100000;\ncapabilities thread;\n"
                    "fn main() { let r = try_thread_channel(1);"
                    " print(r[\"ok\"]); return 0; }\n")
    rc, out, err = run([sys.executable,
                        str(ROOT / "tools" / "nod3_agent.py"),
                        "repair", str(prog), "--out",
                        str(tmp / "agent_thread.fixed.n3")])
    check("repair cycle detected", rc == 1
          and "cycle_detected" in out, out + err)

    # ---- runner: unknown check flag names the flag
    rc, out, err = run([sys.executable, str(ROOT / "tools" / "nod3.py"),
                        "check", "--bogus", "x.n3"])
    check("nod3 check unknown flag", rc == 2
          and "unknown option '--bogus'" in (out + err), out + err)

    print(f"\n{PASS} passed, {len(FAIL)} failed")
    return 1 if FAIL else 0


if __name__ == "__main__":
    raise SystemExit(main())
