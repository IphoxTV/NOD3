#!/usr/bin/env python3
"""Repair loop to green + wider formal proof on real programs.

Repair: injected multi-error programs must reach --check pass by
mechanical correction only (error -> machine-readable repair ->
mechanical edit -> check, repeated); hint-only / contradictory /
dynamic-allowlist cases must be reported, never guessed, with a
machine-readable status string.

Proof (subset/2): permissions/budget/termination on existing real
programs, reachability (unreachable effects are not claimed,
reachable-through-value/lambda/script/import-top-level are),
shadowed builtins, named-call bounded loops, hostile refusals,
and the explicit termination="unproven" tier (opt-in emit, never
verifiable as bounded). Exit 0 iff every check passes.
"""
from __future__ import annotations

import copy
import json
import os
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import nod3proof as npf  # noqa: E402

PASS = 0
FAIL = []


def check(name, cond, detail=""):
    global PASS
    if cond:
        PASS += 1
        print(f"PASS {name}")
    else:
        FAIL.append(name)
        print(f"FAIL {name} {detail}")


def repair(tmp, name, src):
    broken = tmp / f"{name}.n3"
    fixed = tmp / f"{name}.fixed.n3"
    broken.write_text(src, encoding="utf-8")
    proc = subprocess.run(
        [sys.executable, str(ROOT / "tools/nod3_agent.py"), "repair",
         str(broken), "--out", str(fixed)],
        capture_output=True, text=True, timeout=300)
    try:
        report = json.loads(proc.stdout.strip().splitlines()[-1])
    except Exception:
        report = {"repair": None, "stdout": proc.stdout,
                  "stderr": proc.stderr}
    return proc.returncode, report, \
        fixed.read_text(encoding="utf-8") if fixed.exists() else None


def repair_cases(tmp):
    ok_cases = {
        # alias + alias + immutable let + undeclared capability
        "multi_cap_alias_mutable":
            'fn main() -> int { let a: list = sort(list(3, 1));'
            ' append(a, 2); let x: int = len(a); x = x + 1;'
            ' let r = try_read_text("data/x.txt");'
            ' print(x, r["ok"]); return 0; }\n',
        # intent without capabilities + alias + effect
        "multi_agent":
            'intent agent, ops 100000;\n'
            'fn main() -> int { let r = try_read_text("data/x.txt");'
            ' print(length("abcd"), r["ok"]); return 0; }\n',
        # malformed intent (action "write")
        "intent_write":
            'intent;\ncapabilities;\nfn main() -> int { return 0; }\n',
        # network coherence fires before the literal-host check:
        # the host written in the call is transcribed
        "network_host_literal":
            'intent agent, ops 1000;\ncapabilities network;\n'
            'fn main() -> int { let r = try_tcp_connect('
            '"127.0.0.1", 9, 100); print(r["ok"]); return 0; }\n',
        # rootless file + network without host + literal host
        "multi_root_host":
            'intent agent, ops 1000;\n'
            'capabilities file_read, network;\n'
            'fn main() -> int { let a = try_read_text("x.txt");'
            ' let b = try_tcp_connect("127.0.0.1", 9, 100);'
            ' print(a["ok"], b["ok"]); return 0; }\n',
        # legacy program using thread: declaration is created
        "thread_legacy":
            'fn main() -> int { let r = try_thread_channel(4);'
            ' print(r["ok"]); return 0; }\n',
        # capabilities only inside a comment must not be edited
        "comment_trap":
            '// capabilities;\nintent agent, ops 1000;\n'
            'fn main() -> int { let r = try_read_text("x.txt");'
            ' print(r["ok"]); return 0; }\n',
        # missing semicolons + null token, twice
        "multi_semicolon_null":
            'fn main() -> int { let x: any = null\n'
            ' print(x == nil); let y: int = 1\n'
            ' print(y); return 0; }\n',
        # typo variable + typo field in one program
        "multi_typo":
            'type P { x: int; }\nfn main() -> int {'
            ' let count: int = 1; let p: P = P(count);'
            ' print(cuont, p.y); return 0; }\n',
    }
    for name, src in ok_cases.items():
        rc, report, fixed = repair(tmp, name, src)
        check(f"repair {name} to green",
              rc == 0 and report.get("repair") == "check_passed"
              and fixed is not None, f"rc={rc} {report}")

    # the string literal must survive replace_call untouched
    rc, report, fixed = repair(
        tmp, "string_trap",
        'fn main() -> int { print("sort(");'
        ' let a: list = sort(list(2, 1)); print(a[0]); return 0; }\n')
    check("repair string_trap preserves literal",
          rc == 0 and fixed is not None and '"sort("' in fixed
          and "sort_num(list" in fixed, f"{report} {fixed}")
    # make_mutable must hit the binding in the error's fn only
    rc, report, fixed = repair(
        tmp, "shadow_let",
        'fn f() -> int { let x: int = 1; return x; }\n'
        'fn main() -> int { let x: int = 2; x = x + f();'
        ' print(x); return 0; }\n')
    check("repair shadow_let targeted",
          rc == 0 and fixed is not None
          and "fn f() -> int { let x" in fixed
          and "fn main() -> int { var x" in fixed, f"{fixed}")
    # byte column vs character index with a multibyte character
    rc, report, fixed = repair(
        tmp, "unicode_insert",
        'fn main() -> int { let s: str = "città" print(s);'
        ' return 0; }\n')
    check("repair unicode insert_before", rc == 0, f"{report}")
    # 15 injected errors of one class: one round per site
    src = "fn main() -> int { var t: int = 0;\n" + "".join(
        f' t = t + length("x{i}");\n' for i in range(15)) + \
        " print(t); return 0; }\n"
    rc, report, fixed = repair(tmp, "many_alias", src)
    check("repair 15 injected aliases",
          rc == 0 and report.get("rounds") == 15, f"{report}")

    refuse = {
        # path traversal is reported, never moved under the root
        "traversal": (
            'intent agent, ops 1000;\ncapabilities file_read "data";\n'
            'fn main() -> int { let r = try_read_text("../secret.txt");'
            ' print(r["ok"]); return 0; }\n', "hint_only"),
        # unknown function: generic machine-readable hint
        "unknown_fn": (
            'fn main() -> int { print(mystery(1)); return 0; }\n',
            "hint_only"),
        # dynamic host: no allowlist entry may be invented
        "dynamic_host": (
            'intent agent, ops 1000;\ncapabilities network;\n'
            'fn main() -> int { let a = args();'
            ' let r = try_tcp_connect(a[0], 9, 100);'
            ' print(r["ok"]); return 0; }\n', "not_applicable"),
        # agent + thread is a contradiction, cycle-detected
        "agent_thread": (
            'intent agent, ops 1000;\ncapabilities thread;\n'
            'fn main() -> int { let r = try_thread_channel(4);'
            ' print(r["ok"]); return 0; }\n', "cycle_detected"),
    }
    for name, (src, status) in refuse.items():
        rc, report, fixed = repair(tmp, name, src)
        check(f"repair {name} reported not guessed",
              rc == 1 and report.get("repair") == status
              and isinstance(report.get("repair"), str)
              and fixed is None, f"rc={rc} {report}")
        if name == "unknown_fn":
            err = report.get("error", "")
            at = err.find("repair:{")
            parsed = None
            if at >= 0:
                try:
                    parsed, _ = json.JSONDecoder().raw_decode(
                        err[at + len("repair:"):])
                except json.JSONDecodeError:
                    parsed = None
            check("every compiler error carries parseable repair",
                  isinstance(parsed, dict)
                  and parsed.get("action") == "hint", err)


def emit_src(tmp, name, src, **kw):
    path = tmp / f"{name}.n3"
    path.write_text(src, encoding="utf-8")
    return path, npf.emit(path, **kw)


def rejects(tmp, name, src, **kw):
    path = tmp / f"{name}.n3"
    path.write_text(src, encoding="utf-8")
    try:
        npf.emit(path, **kw)
    except npf.Reject:
        check(f"proof rejects {name}", True)
        return
    check(f"proof rejects {name}", False, "proof emitted")


def proof_cases(tmp):
    # ---- existing real programs, strict tier ---------------------
    strict = {
        "examples/public/01_cli.n3": ("capped", "statically-bounded"),
        "examples/public/04_agent.n3": ("agent", "ops-budget"),
        "examples/general/agent_report.n3": ("agent", "ops-budget"),
        "examples/general/numeric_agent.n3": ("agent", "ops-budget"),
        "examples/general/embedded_control.n3":
            ("capped", "statically-bounded"),
        "examples/general/embedded_sensor.n3":
            ("capped", "statically-bounded"),
    }
    nod3c = ROOT / "build_general" / "nod3c"
    for rel, (mode, term) in strict.items():
        path = ROOT / rel
        claim = npf.verify(path, npf.emit(path))
        check(f"proof real {rel}",
              claim["mode"] == mode and claim["termination"] == term
              and claim["subset"] == "nod3proof-subset/2",
              f"{claim['mode']} {claim['termination']}")
        if nod3c.exists():
            env = {**os.environ, "NOD3_HOME": str(ROOT)}
            r = subprocess.run([str(nod3c), "--check", str(path)],
                               capture_output=True, text=True, env=env)
            check(f"compiler check {rel}", r.returncode == 0,
                  r.stdout + r.stderr)
    # permissions proven, termination explicitly unproven (opt-in)
    for rel in ("examples/public/02_data.n3",
                "examples/public/03_web.n3",
                "examples/general/dashboard.n3",
                "examples/app/ledger.n3"):
        path = ROOT / rel
        try:
            npf.emit(path)
            check(f"proof strict refuses {rel}", False, "emitted")
        except npf.Reject:
            check(f"proof strict refuses {rel}", True)
        proof = npf.emit(path, allow_unproven=True)
        claim = npf.verify(path, proof)
        check(f"proof unproven tier {rel}",
              claim["termination"] == "unproven"
              and len(claim["effects"]) > 0)
        try:
            npf.verify(path, proof, require_termination=True)
            check(f"require-termination refuses {rel}", False)
        except npf.Reject:
            check(f"require-termination refuses {rel}", True)
        forged = copy.deepcopy(proof)
        forged["claim"]["termination"] = "statically-bounded"
        forged["digest"] = npf._digest(forged["source"]["sha256"],
                                       forged["claim"])
        try:
            npf.verify(path, forged)
            check(f"unproven cannot forge bounded {rel}", False)
        except npf.Reject:
            check(f"unproven cannot forge bounded {rel}", True)

    # ---- hostile shipped examples stay refused -------------------
    for name in ("hostile_network", "hostile_traversal",
                 "hostile_host", "hostile_process",
                 "hostile_unbounded", "hostile_legacy"):
        path = ROOT / f"bench/leve/examples/{name}.n3"
        try:
            npf.emit(path)
            check(f"proof rejects {name}", False, "emitted")
        except npf.Reject:
            check(f"proof rejects {name}", True)

    # ---- reachability ---------------------------------------------
    path, proof = emit_src(
        tmp, "unreachable_hostile",
        'capabilities;\n'
        'fn evil() -> int { let r = try_run("id"); return 0; }\n'
        'fn main() -> int { print(1); return 0; }\n')
    claim = npf.verify(path, proof)
    check("unreachable effect not claimed",
          claim["effects"] == []
          and "evil" not in claim["reachable_functions"])
    rejects(tmp, "reachable_via_value",
            'capabilities;\n'
            'fn evil() -> int { let r = try_run("id"); return 0; }\n'
            'fn main() -> int { let f = evil; print(f());'
            ' return 0; }\n')
    rejects(tmp, "reachable_via_lambda",
            'capabilities;\n'
            'fn evil() -> int { let r = try_run("id"); return 0; }\n'
            'fn main() -> int { let g = fn() { return evil(); };'
            ' print(g()); return 0; }\n')
    rejects(tmp, "library_all_reachable",
            'capabilities;\n'
            'fn evil() -> int { let r = try_run("id"); return 0; }\n')
    lib = tmp / "libtop.n3"
    lib.write_text('let r = try_read_text("/etc/passwd");\n'
                   'fn helper() -> int { return 1; }\n')
    rejects(tmp, "import_toplevel_effect",
            'import "libtop.n3";\ncapabilities;\n'
            'fn main() -> int { print(helper()); return 0; }\n')
    rejects(tmp, "script_reachable",
            'capabilities;\n'
            'fn evil() -> int { let r = try_run("id"); return 0; }\n'
            'print(evil());\n')

    # ---- shadowed builtins -----------------------------------------
    path, proof = emit_src(
        tmp, "shadow_effect",
        'capabilities;\nfn main() -> int {'
        ' let try_read_text = fn(p) { return 42; };'
        ' print(try_read_text("x")); return 0; }\n')
    check("shadowed effect builtin is not an effect",
          npf.verify(path, proof)["effects"] == [])
    rejects(tmp, "shadow_use_before_binding",
            'capabilities;\nfn main() -> int {'
            ' let a = try_read_text("x");'
            ' let try_read_text = fn(p) { return 42; };'
            ' print(a["ok"]); return 0; }\n')
    rejects(tmp, "shadow_inner_block_only",
            'capabilities;\nfn main() -> int {'
            ' if (true) { let try_read_text = fn(p) { return 1; };'
            ' print(try_read_text("x")); }'
            ' let a = try_read_text("y"); print(a["ok"]);'
            ' return 0; }\n')
    rejects(tmp, "shadow_alias_initializer",
            'capabilities;\nfn main() -> int {'
            ' let f = try_read_text; print(1); return 0; }\n')
    path, proof = emit_src(
        tmp, "shadow_param",
        'capabilities;\nfn g(env) -> int { return env("HOME"); }\n'
        'fn main() -> int { print(g(fn(k) { return 7; }));'
        ' return 0; }\n')
    check("param-shadowed env is not an effect",
          npf.verify(path, proof)["effects"] == [])

    # ---- bounded-loop widening, with hostile counterparts ----------
    path, proof = emit_src(
        tmp, "named_call_bounded",
        'capabilities;\nfn twice(n) { return n * 2; }\n'
        'fn main() -> int { var xs: list = [1, 2]; var i: int = 0;'
        ' var out: list = [];\n'
        ' while (i < len(xs)) { push(out, twice(xs[i]));'
        ' i = i + 1; } print(len(out)); return 0; }\n')
    check("named call + push(other) stays bounded",
          npf.verify(path, proof)["termination"]
          == "statically-bounded")
    rejects(tmp, "named_call_grows_bound",
            'capabilities;\nfn grow(ys) { push(ys, 1); return 0; }\n'
            'fn main() -> int { var xs: list = [1]; var i: int = 0;'
            ' while (i < len(xs)) { grow(xs); i = i + 1; }'
            ' return 0; }\n')
    rejects(tmp, "named_call_grows_global",
            'capabilities;\nvar xs: list = [1];\n'
            'fn grow() -> int { push(xs, 1); return 0; }\n'
            'fn main() -> int { var i: int = 0;'
            ' while (i < len(xs)) { grow(); i = i + 1; }'
            ' return 0; }\n')
    rejects(tmp, "variable_callee_captures",
            'capabilities;\nfn apply(f, xs) -> int {'
            ' var i: int = 0;'
            ' while (i < len(xs)) { print(f(xs[i])); i = i + 1; }'
            ' return 0; }\n'
            'fn main() -> int { var xs: list = [1];'
            ' print(apply(fn(v) { push(xs, 1); return v; }, xs));'
            ' return 0; }\n')
    path, proof = emit_src(
        tmp, "operators",
        'capabilities;\nfn main() -> int {'
        ' if (!false && (true || false)) { print(1); }'
        ' return 0; }\n')
    check("real operators && || ! lex",
          npf.verify(path, proof)["termination"]
          == "statically-bounded")

    # ---- differential scan of real programs: emitter/verifier
    # must agree on everything either accepts (allow_unproven) or
    # refuses; no crashes.
    accepted = refused = 0
    for base in ("examples/public", "examples/general",
                 "examples/app"):
        for path in sorted((ROOT / base).rglob("*.n3")):
            try:
                proof = npf.emit(path, allow_unproven=True)
            except npf.Reject:
                refused += 1
                continue
            npf.verify(path, proof)  # raises on any divergence
            accepted += 1
    check("real corpus emit/verify agreement, no crash",
          accepted >= 15 and refused > 0,
          f"accepted={accepted} refused={refused}")
    print(f"real corpus: {accepted} proofs verified, "
          f"{refused} refused (legacy/native/graph/outside)")


def main():
    tmp = pathlib.Path(tempfile.mkdtemp(prefix="repair-proof-"))
    repair_cases(tmp)
    proof_cases(tmp)
    print(f"\n{PASS} PASS, {len(FAIL)} FAIL"
          + (f": {FAIL}" if FAIL else ""))
    return 1 if FAIL else 0


if __name__ == "__main__":
    raise SystemExit(main())
