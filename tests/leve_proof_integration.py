#!/usr/bin/env python3
"""Leva 4: emitted proof + independent verifier (tools/nod3proof.py).

Covers: honest programs accepted (agent/capped, imports pinned),
hostile programs refused, tampered/forged proofs refused by the
independent verifier, verifier/emitter code separation, and (when
build_general/nod3c exists) that shipped examples also pass the real
compiler check. Exit 0 iff every check passes.
"""
from __future__ import annotations

import copy
import hashlib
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


def emit_src(src, tmp, name="prog.n3"):
    path = tmp / name
    path.write_text(src, encoding="utf-8")
    return path, npf.emit(path)


def rejects(name, src, tmp, rule_part=None):
    path = tmp / (name.replace("/", "_").replace(" ", "_") + ".n3")
    path.write_text(src, encoding="utf-8")
    try:
        npf.emit(path)
    except npf.Reject as exc:
        check(name, rule_part is None or rule_part in exc.rule,
              f"rule={exc.rule} {exc.detail}")
        return
    check(name, False, "proof emitted for hostile/outside program")


def main():
    tmp = pathlib.Path(tempfile.mkdtemp(prefix="leve-proof-"))

    # ---- honest programs -------------------------------------------
    agent = ROOT / "bench/leve/examples/agent_ok.n3"
    proof = npf.emit(agent)
    claim = npf.verify(agent, proof)
    check("agent_ok emit+verify", claim["mode"] == "agent"
          and claim["termination"] == "statically-bounded"
          and claim["intent"]["ops"] == 100000
          and claim["dynamic_targets"] == 0)
    capped = ROOT / "bench/leve/examples/capped_bounded.n3"
    claim = npf.verify(capped, npf.emit(capped))
    check("capped_bounded statically-bounded",
          claim["mode"] == "capped"
          and all(l["verdict"] == "bounded" for l in claim["loops"])
          and len(claim["loops"]) == 2)
    flagship = ROOT / "examples/general/agent_report.n3"
    claim = npf.verify(flagship, npf.emit(flagship))
    check("agent_report imports pinned + budget termination",
          claim["termination"] == "ops-budget"
          and len(claim["imports"]) == 4
          and claim["intent"]["hosts"] == ["127.0.0.1"]
          and any(e["builtin"] == "try_read_text"
                  and e["targets"][0]["value"] == "data/sales.csv"
                  for e in claim["effects"]))
    # dynamic target: recorded, not claimed
    path, proof = emit_src(
        'intent agent, ops 1000;\ncapabilities file_read "data";\n'
        'fn main() -> int { let a: list = args();'
        ' let r: map = try_read_text(a[0]); print(r["ok"]);'
        ' return 0; }\n', tmp, "dynamic.n3")
    claim = npf.verify(path, proof)
    check("dynamic path named, not proven",
          claim["dynamic_targets"] == 1
          and claim["effects"][0]["targets"][0]["kind"]
          == "dynamic_path")
    # fake effects in strings/comments are not effects
    path, proof = emit_src(
        'capabilities;\nfn main() -> int {'
        ' print("try_run(\\"x\\")"); # try_tcp_connect("evil")\n'
        ' return 0; }\n', tmp, "fake.n3")
    check("string/comment effects ignored",
          npf.verify(path, proof)["effects"] == [])
    # budget covers unbounded loop + recursion (hard exit semantics)
    path, proof = emit_src(
        'intent agent, ops 5000;\ncapabilities;\n'
        'fn f(n) { return f(n + 1); }\n'
        'fn main() -> int { print(f(1)); while (true) { print(1); }'
        ' return 0; }\n',
        tmp, "budget.n3")
    claim = npf.verify(path, proof)
    check("ops budget covers loop+recursion",
          claim["termination"] == "ops-budget"
          and claim["recursion"]["recursive_functions"] == ["f"])

    # ---- hostile / outside-subset programs --------------------------
    for name in ("hostile_network", "hostile_traversal", "hostile_host",
                 "hostile_process", "hostile_unbounded",
                 "hostile_legacy"):
        src = (ROOT / f"bench/leve/examples/{name}.n3").read_text()
        rejects(name, src, tmp)
    rejects("rootless agent file",
            'intent agent, ops 10;\ncapabilities file_read;\n'
            'fn main() -> int { return 0; }\n', tmp, "agent-coherence")
    rejects("network without host",
            'intent agent, ops 10;\ncapabilities network;\n'
            'fn main() -> int { return 0; }\n', tmp, "agent-coherence")
    rejects("native escape",
            'capabilities native;\n'
            'native fn c_hypot(x: num, y: num) -> num from "m"'
            ' symbol "hypot";\n'
            'fn main() -> int { print(c_hypot(3, 4)); return 0; }\n',
            tmp, "no-native")
    rejects("builtin aliasing",
            'capabilities process;\nfn main() -> int {'
            ' let f = try_run; print(1); return 0; }\n',
            tmp, "effect-categories")
    rejects("unknown callee",
            'capabilities;\nfn main() -> int { print(mystery(1));'
            ' return 0; }\n', tmp, "effect-categories")
    rejects("ops out of range",
            'intent agent, ops 0;\ncapabilities;\n'
            'fn main() -> int { return 0; }\n', tmp, "intent")
    rejects("duplicate intent",
            'intent agent;\nintent agent;\ncapabilities;\n'
            'fn main() -> int { return 0; }\n', tmp, "intent")
    rejects("pkg import outside subset",
            'import "pkg:demo";\ncapabilities;\n'
            'fn main() -> int { return 0; }\n', tmp, "imports")
    # subset/2 reachability: an imported module whose effect fns
    # are never referenced pulls nothing in; calling one does
    path, proof = emit_src(
        'import "std/fs.n3";\ncapabilities;\n'
        'fn main() -> int { print(1); return 0; }\n', tmp, "fs_unused.n3")
    check("unused import pulls no effect",
          npf.verify(path, proof)["effects"] == [])
    rejects("import pulls undeclared effect (std/fs)",
            'import "std/fs.n3";\ncapabilities;\n'
            'fn main() -> int { let r: map = fs_walk("data");'
            ' print(r["ok"]); return 0; }\n',
            tmp, "effect-categories")
    rejects("capped recursion",
            'capabilities;\nfn f(n) { return f(n + 1); }\n'
            'fn main() -> int { print(f(1)); return 0; }\n',
            tmp, "recursion")
    rejects("counter reset inside loop",
            'capabilities;\nfn main() -> int { var i: int = 0;'
            ' while (i < 10) { i = 0; i = i + 1; } return 0; }\n',
            tmp, "loops")
    rejects("continue skips step",
            'capabilities;\nfn main() -> int { var i: int = 0;'
            ' while (i < 10) { if (i == 3) { continue; }'
            ' i = i + 1; } return 0; }\n', tmp, "loops")
    rejects("for body grows list",
            'capabilities;\nfn main() -> int { var xs: list = [1];'
            ' for x in xs { push(xs, x); } return 0; }\n',
            tmp, "loops")
    rejects("len bound grown through alias call",
            'capabilities;\nfn grow(xs) { push(xs, 1); return 0; }\n'
            'fn main() -> int { var xs: list = [1]; var i: int = 0;'
            ' while (i < len(xs)) { grow(xs); i = i + 1; }'
            ' return 0; }\n', tmp, "loops")
    # alias name, not the bound name, reaches the growing fn: any
    # callable call in a bounded-pattern body declasses the loop
    rejects("len bound grown through alias variable (while)",
            'capabilities;\nfn grow(ys) { push(ys, 1); return 0; }\n'
            'fn main() -> int { var xs: list = [1];'
            ' var ys: list = xs; var i: int = 0;'
            ' while (i < len(xs)) { grow(ys); i = i + 1; }'
            ' return 0; }\n', tmp, "loops")
    rejects("iterated list grown through alias variable (for)",
            'capabilities;\nfn grow(ys) { push(ys, 1); return 0; }\n'
            'fn main() -> int { var xs: list = [1];'
            ' var ys: list = xs;'
            ' for x in xs { grow(ys); } return 0; }\n', tmp, "loops")
    rejects("lambda variable grows bound list (while)",
            'capabilities;\nfn main() -> int { var xs: list = [1];'
            ' var ys: list = xs; var i: int = 0;'
            ' let g = fn(a) { push(a, 1); return 0; };'
            ' while (i < len(xs)) { g(ys); i = i + 1; }'
            ' return 0; }\n', tmp, "loops")
    rejects("lambda variable grows iterated list (for)",
            'capabilities;\nfn main() -> int { var xs: list = [1];'
            ' var ys: list = xs;'
            ' let g = fn(a) { push(a, 1); return 0; };'
            ' for x in xs { g(ys); } return 0; }\n', tmp, "loops")
    rejects("fn alias variable grows bound list",
            'capabilities;\nfn grow(ys) { push(ys, 1); return 0; }\n'
            'fn main() -> int { var xs: list = [1];'
            ' var ys: list = xs; var i: int = 0; let g = grow;'
            ' while (i < len(xs)) { g(ys); i = i + 1; }'
            ' return 0; }\n', tmp, "loops")
    rejects("index call grows bound list",
            'capabilities;\nfn grow(ys) { push(ys, 1); return 0; }\n'
            'fn main() -> int { var xs: list = [1];'
            ' var ys: list = xs; var i: int = 0;'
            ' let fs: list = [grow];'
            ' while (i < len(xs)) { fs[0](ys); i = i + 1; }'
            ' return 0; }\n', tmp, "loops")
    rejects("member call grows bound list",
            'capabilities;\ntype Box { f: any; }\n'
            'fn grow(ys) { push(ys, 1); return 0; }\n'
            'fn main() -> int { var xs: list = [1];'
            ' var ys: list = xs; var i: int = 0;'
            ' let b: Box = Box(grow);'
            ' while (i < len(xs)) { b.f(ys); i = i + 1; }'
            ' return 0; }\n', tmp, "loops")
    rejects("set grows len(map) bound",
            'capabilities;\nfn main() -> int {'
            ' var m: map = {"a": 1}; var i: int = 0;'
            ' while (i < len(m)) { set(m, str(i), 1); i = i + 1; }'
            ' return 0; }\n', tmp, "loops")
    rejects("member field reassigned under len(b.xs) bound",
            'capabilities;\ntype Box { xs: list; }\n'
            'fn main() -> int { var b: Box = Box([1]);'
            ' var i: int = 0;'
            ' while (i < len(b.xs)) { b.xs = range(0, i + 2);'
            ' i = i + 1; } return 0; }\n', tmp, "loops")
    rejects("member iterable replaced in for body",
            'capabilities;\ntype Box { xs: list; }\n'
            'fn main() -> int { var b: Box = Box([1]);'
            ' var n: int = 1;'
            ' for x in b.xs { n = n + 1; b.xs = range(0, n); }'
            ' return 0; }\n', tmp, "loops")
    rejects("map iterable replaced via set in for body",
            'capabilities;\nfn main() -> int {'
            ' var m: map = {"xs": [1]}; var n: int = 1;'
            ' for x in m["xs"] { n = n + 1;'
            ' set(m, "xs", range(0, n)); } return 0; }\n',
            tmp, "loops")
    rejects("lambda captures and moves the counter",
            'capabilities;\nfn main() -> int { var i: int = 0;'
            ' let dec = fn() { i = i - 1; return 0; };'
            ' while (i < 10) { dec(); i = i + 1; } return 0; }\n',
            tmp, "loops")
    # legitimate bounded bodies stay bounded: builtin calls, record
    # constructors, set on a for-iterated list (cannot grow a list),
    # user fn called outside the loop
    path, proof = emit_src(
        'capabilities;\nfn main() -> int { var xs: list = [1, 2];'
        ' var i: int = 0; var t: int = 0;'
        ' while (i < len(xs)) { t = t + len(xs); print(str(i));'
        ' i = i + 1; } return t; }\n', tmp, "builtin_body.n3")
    check("builtin calls in len-bounded body stay bounded",
          npf.verify(path, proof)["termination"]
          == "statically-bounded")
    path, proof = emit_src(
        'capabilities;\ntype P { x: num; }\n'
        'fn main() -> int { var xs: list = [1, 2]; var t: num = 0;'
        ' for x in xs { let p: P = P(x); t = t + p.x;'
        ' set(xs, 0, 9); } print(t); return 0; }\n',
        tmp, "ctor_set_body.n3")
    check("ctor + set in for body stay bounded",
          npf.verify(path, proof)["termination"]
          == "statically-bounded")
    path, proof = emit_src(
        'capabilities;\nfn twice(n) { return n * 2; }\n'
        'fn main() -> int { var xs: list = [1, 2]; var i: int = 0;'
        ' var t: int = 0;'
        ' while (i < len(xs)) { t = t + xs[i]; i = i + 1; }'
        ' print(twice(t)); return 0; }\n', tmp, "fn_outside.n3")
    check("user fn outside loop stays bounded",
          npf.verify(path, proof)["termination"]
          == "statically-bounded")
    # with an ops budget the alias loops declass to budget, not reject
    for name, loop in (
            ("alias while with budget declasses",
             'while (i < len(xs)) { grow(ys); i = i + 1; }'),
            ("alias for with budget declasses",
             'for x in xs { grow(ys); }')):
        path, proof = emit_src(
            'intent agent, ops 5000;\ncapabilities;\n'
            'fn grow(ys) { push(ys, 1); return 0; }\n'
            'fn main() -> int { var xs: list = [1];'
            ' var ys: list = xs; var i: int = 0; ' + loop +
            ' return 0; }\n', tmp, name.replace(" ", "_") + ".n3")
        claim = npf.verify(path, proof)
        check(name, claim["termination"] == "ops-budget"
              and claim["loops"][0]["verdict"] == "budget")
        # forged bounded verdict over the same source, digest fixed:
        # the verifier's own loop derivation must refuse it
        forged = copy.deepcopy(proof)
        forged["claim"]["loops"][0]["verdict"] = "bounded"
        forged["claim"]["termination"] = "statically-bounded"
        forged["digest"] = npf._digest(forged["source"]["sha256"],
                                       forged["claim"])
        try:
            npf.verify(path, forged)
            check(name + ": forged bounded refused", False, "accepted")
        except npf.Reject:
            check(name + ": forged bounded refused", True)
    rejects("sqlite needs both categories",
            'intent agent, ops 10;\ncapabilities file_read "data";\n'
            'fn main() -> int { let r: map ='
            ' try_sqlite_open("data/x.db"); print(r["ok"]);'
            ' return 0; }\n', tmp, "effect-categories")

    # ---- tampered / forged proofs -----------------------------------
    base_path = agent
    base = npf.emit(base_path)

    def tamper(name, mutate):
        forged = copy.deepcopy(base)
        mutate(forged)
        try:
            npf.verify(base_path, forged)
        except npf.Reject:
            check(name, True)
            return
        check(name, False, "verifier accepted tampered proof")

    tamper("tamper: raise ops budget",
           lambda p: p["claim"]["intent"].__setitem__("ops", 999999999))
    tamper("tamper: add capability",
           lambda p: p["claim"]["capabilities"]["declared"]
           .append("process"))
    tamper("tamper: drop an effect",
           lambda p: p["claim"].__setitem__("effects",
                                            p["claim"]["effects"][1:]))
    tamper("tamper: loop verdict",
           lambda p: p["claim"]["loops"][0]
           .__setitem__("verdict", "budget"))
    tamper("tamper: termination claim",
           lambda p: p["claim"].__setitem__("termination",
                                            "ops-budget"))
    tamper("tamper: source hash",
           lambda p: p["source"].__setitem__("sha256", "0" * 64))
    tamper("tamper: digest only",
           lambda p: p.__setitem__("digest", "0" * 64))
    tamper("tamper: rules list",
           lambda p: p.__setitem__("rules", []))
    # forged from scratch with a *correct* digest over a false claim:
    # recomputation, not the digest, must catch it
    def forge(p):
        p["claim"]["intent"]["ops"] = 1
        p["digest"] = npf._digest(p["source"]["sha256"], p["claim"])
    tamper("forged claim + correct digest", forge)
    # proof of one program presented for another
    try:
        npf.verify(capped, base)
        check("proof swapped between programs", False, "accepted")
    except npf.Reject:
        check("proof swapped between programs", True)
    # source edited after emission
    edited = tmp / "edited.n3"
    edited.write_text(agent.read_text() + "# comment\n")
    try:
        npf.verify(edited, base)
        check("source edited after emission", False, "accepted")
    except npf.Reject:
        check("source edited after emission", True)

    # ---- emitter/verifier separation --------------------------------
    text = (ROOT / "tools/nod3proof.py").read_text(encoding="utf-8")
    v_section = text.split("SECTION V", 1)[1].split("SECTION", 1)[0] \
        if "SECTION" in text.split("SECTION V", 1)[1] else \
        text.split("SECTION V", 1)[1]
    # CLI section follows V; cut it off
    v_section = v_section.split("# CLI", 1)[0]
    import re as _re
    check("verifier calls no emitter function",
          not _re.search(r"\be_[a-z]", v_section)
          and "emit(" not in v_section,
          "found emitter reference in verifier section")

    # ---- CLI + real compiler on shipped examples --------------------
    cli = subprocess.run(
        [sys.executable, str(ROOT / "tools/nod3proof.py"), "check",
         str(agent)], capture_output=True, text=True)
    check("CLI check agent_ok", cli.returncode == 0
          and cli.stdout.startswith("OK "), cli.stderr)
    cli = subprocess.run(
        [sys.executable, str(ROOT / "tools/nod3proof.py"), "check",
         str(ROOT / "bench/leve/examples/hostile_host.n3")],
        capture_output=True, text=True)
    check("CLI rejects hostile_host", cli.returncode == 1
          and "REJECT" in cli.stderr, cli.stdout + cli.stderr)
    nod3c = ROOT / "build_general" / "nod3c"
    if nod3c.exists():
        env = {**os.environ, "NOD3_HOME": str(ROOT)}
        for name in ("agent_ok", "capped_bounded"):
            r = subprocess.run(
                [str(nod3c), "--check",
                 str(ROOT / f"bench/leve/examples/{name}.n3")],
                capture_output=True, text=True, env=env)
            check(f"nod3c --check {name}", r.returncode == 0,
                  r.stdout + r.stderr)
    else:
        print("SKIP nod3c --check (build_general/nod3c absent)")

    print(f"\n{PASS} PASS, {len(FAIL)} FAIL"
          + (f": {FAIL}" if FAIL else ""))
    return 1 if FAIL else 0


if __name__ == "__main__":
    raise SystemExit(main())
