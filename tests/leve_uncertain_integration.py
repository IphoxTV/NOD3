#!/usr/bin/env python3
"""Leva5 integration: std/uncertain.n3 semantics + schema/intent fit.

Compiles three small programs (core decisions, schema coherence,
agent intent/budget/audit) plus the bench agent under fault
injection with NOD3_AUDIT_FILE set. Run:
    python3 tests/leve_uncertain_integration.py
"""
import os, pathlib, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
PASS = 0

CORE = r'''
import uncertain;
fn check(name: str, cond: bool) -> nil {
    if (not cond) { print("FAIL", name); exit(1); }
    print("ok", name);
    return nil;
}
fn fail_attempt(name: str, v: any) -> map {
    let r: map = map();
    set(r, "ok", false); set(r, "value", nil);
    set(r, "error", "down:" + name);
    return r;
}
fn main() -> int {
    let c: map = unc_choice("src", list(
        unc_alt("a", "A", 0.7), unc_alt("b", "B", 0.2),
        unc_alt("c", "C", 0.1)), "FB");
    unc_tune(c, 0, -1, 42);
    check("validate_ok", unc_validate(c)["ok"]);
    # seeded pick: deterministic, replayable from decision.seed
    let d1: map = unc_pick(c);
    let d2: map = unc_pick(c);
    check("pick_deterministic", d1["chosen"] == d2["chosen"]
          and d1["draw"] == d2["draw"] and d1["seed"] == 42);
    let d3: map = unc_pick_rng(c, unc_rng(d1["seed"]));
    check("pick_replay_from_seed", d3["chosen"] == d1["chosen"]
          and d3["draw"] == d1["draw"]);
    check("best_argmax", unc_best(c)["chosen"] == "a");
    let w: list = unc_weights(c);
    check("weights_normalized",
          abs(w[0]["weight"] + w[1]["weight"] + w[2]["weight"] - 1) < 0.000001
          and abs(w[0]["weight"] - 0.7) < 0.000001);
    # zero confidence everywhere: uniform, still seeded
    let z: map = unc_choice_no_fallback("z", list(
        unc_alt("x", 1, 0), unc_alt("y", 2, 0)));
    unc_tune(z, 0, -1, 7);
    check("zero_conf_uniform", unc_weights(z)[0]["weight"] == 0.5
          and unc_pick(z)["ok"]);
    # min_confidence excludes all -> fallback; without -> repair
    let hi: map = unc_choice("hi", list(unc_alt("a", "A", 0.3)), "FB");
    unc_tune(hi, 0.9, -1, 1);
    let dh: map = unc_pick(hi);
    check("min_conf_fallback", dh["source"] == "fallback"
          and dh["value"] == "FB" and dh["draw"] == -1);
    let nf: map = unc_choice_no_fallback("nf", list(unc_alt("a", "A", 0.3)));
    unc_tune(nf, 0.9, -1, 1);
    let dn: map = unc_best(nf);
    check("no_eligible_repair", not dn["ok"]
          and dn["error"] == "no_eligible_alternative"
          and len(dn["repairs"]) == 1
          and dn["repairs"][0]["field"] == "alternatives");
    # budget cap excludes the expensive favourite in pick/best
    let bc: map = unc_choice("bc", list(
        unc_alt_cost("dear", "D", 0.9, 5),
        unc_alt_cost("cheap", "C", 0.1, 1)), "FB");
    unc_tune(bc, 0, 1, 3);
    check("budget_excludes", unc_best(bc)["chosen"] == "cheap"
          and unc_pick(bc)["chosen"] == "cheap");
    # try: confidence order, errors preserved, attempt value wins
    let t: map = unc_try(c, fn(name: str, v: any) -> map {
        let r: map = map();
        set(r, "ok", name == "b"); set(r, "value", v + "!");
        set(r, "error", "down:" + name);
        return r;
    });
    check("try_order", t["chosen"] == "b" and t["value"] == "B!"
          and t["cost"] == 2 and len(t["attempts"]) == 2
          and t["attempts"][0]["error"] == "down:a");
    # try: cumulative budget skips, recorded, then fallback
    let tc: map = unc_choice("tc", list(
        unc_alt_cost("a", "A", 0.9, 2), unc_alt_cost("b", "B", 0.8, 1),
        unc_alt_cost("c", "C", 0.7, 1)), "FB");
    unc_tune(tc, 0, 2, 5);
    let dt: map = unc_try(tc, fail_attempt);
    check("try_budget_skip", dt["source"] == "fallback" and dt["cost"] == 2
          and dt["attempts"][1]["error"] == "budget_skipped"
          and dt["attempts"][1]["skipped"]);
    # try: all fail, no fallback -> defined error, attempts kept
    let af: map = unc_choice_no_fallback("af", list(
        unc_alt("a", "A", 0.9), unc_alt("b", "B", 0.8)));
    let da: map = unc_try(af, fail_attempt);
    check("try_all_failed", not da["ok"]
          and da["error"] == "all_alternatives_failed"
          and len(da["attempts"]) == 2 and len(da["repairs"]) == 1);
    # malformed attempt result is a failed attempt, not a crash
    let bt: map = unc_try(c, fn(name: str, v: any) -> map {
        if (name == "a") { return map(); }
        let r: map = map();
        set(r, "ok", true); set(r, "value", v); set(r, "error", nil);
        return r;
    });
    check("attempt_bad_result", bt["chosen"] == "b"
          and bt["attempts"][0]["error"] == "attempt_bad_result");
    # validation repairs: duplicate, range, missing value, empty label
    let bad: map = unc_choice("", list(
        unc_alt("x", 1, 1.5), unc_alt("x", 2, 0.5)), nil);
    let vb: map = unc_validate(bad);
    check("validate_repairs", not vb["ok"]
          and vb["error"] == "uncertain_invalid"
          and len(vb["repairs"]) == 3);
    let dg: map = unc_pick(bad);
    check("invalid_decision_carries_repairs", not dg["ok"]
          and dg["error"] == "uncertain_invalid"
          and len(dg["repairs"]) == 3);
    # rng stream: repeatable, in (0,1)
    let r1: map = unc_rng(99);
    let r2: map = unc_rng(99);
    var same: bool = true;
    var in_range: bool = true;
    var i: int = 0;
    while (i < 100) {
        let x: num = unc_rng_next(r1);
        if (x != unc_rng_next(r2)) { same = false; }
        if (x <= 0 or x >= 1) { in_range = false; }
        i = i + 1;
    }
    check("rng_stream", same and in_range);
    check("algebra", unc_and(0.5, 0.5) == 0.25
          and unc_or(0.5, 0.5) == 0.75 and unc_not(0.25) == 0.75
          and unc_decay(0.8, 10, 10) == 0.4
          and unc_decay(0.8, 5, 0) == 0 and unc_decay(0.8, -1, 10) == 0.8);
    check("audit_line", contains(unc_audit_line(t),
          "label=src source=alternative chosen=b"));
    print("CORE ALL PASS");
    return 0;
}
'''

SCHEMA = r'''
import schema;
import uncertain;
fn main() -> int {
    let good: map = schema_validate(unc_alt_schema(),
                                    unc_alt_cost("a", "A", 0.7, 2));
    print("schema_good", good["ok"]);
    let bad: map = schema_validate(unc_alt_schema(),
                                   unc_alt("a", "A", 1.5));
    print("schema_bad", bad["ok"], bad["error"],
          bad["repairs"][0]["field"], bad["repairs"][0]["problem"]);
    return 0;
}
'''

AGENT_NONE = r'''
import uncertain;
intent agent, ops 2000000, seed 42;
capabilities;
fn main() -> int {
    let c: map = unc_choice("src", list(unc_alt("a", "A", 0.7)), "FB");
    unc_tune(c, 0, -1, 42);
    print("agent_no_capability_pick", unc_pick(c)["chosen"], now_epoch());
    return 0;
}
'''

AGENT_BUDGET = r'''
import uncertain;
intent agent, ops 10, seed 42;
capabilities;
fn main() -> int {
    let c: map = unc_choice("src", list(unc_alt("a", "A", 0.7)), "FB");
    print(unc_pick(c)["chosen"]);
    return 0;
}
'''


def ok(cond, label, extra=""):
    global PASS
    assert cond, f"{label}: {extra}"
    PASS += 1
    print(f"PASS {label}")


def build(src_text, tmp, name):
    src = tmp / f"{name}.n3"; c = tmp / f"{name}.c"; exe = tmp / name
    src.write_text(src_text)
    p = subprocess.run([str(ROOT / "build_general/nod3c"), "--general",
                        str(src), str(c)], env=ENV, capture_output=True,
                       text=True, timeout=120)
    assert p.returncode == 0, p.stderr
    p = subprocess.run(["gcc", "-O2", "-std=c11",
                        "-I" + str(ROOT / "include"), str(c), "-o", str(exe),
                        "-lm", "-ldl"], capture_output=True, text=True,
                       timeout=300)
    assert p.returncode == 0, p.stderr
    return exe


def main():
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        exe = build(CORE, tmp, "core")
        p = subprocess.run([str(exe)], capture_output=True, text=True)
        ok(p.returncode == 0 and "CORE ALL PASS" in p.stdout
           and "FAIL" not in p.stdout, "core_decisions",
           p.stdout + p.stderr)
        n_ok = p.stdout.count("\nok ") + p.stdout.startswith("ok ")
        ok(n_ok >= 17, "core_check_count", str(n_ok))
        exe = build(SCHEMA, tmp, "schema_case")
        p = subprocess.run([str(exe)], capture_output=True, text=True)
        ok("schema_good true" in p.stdout
           and "schema_bad false schema_invalid confidence range"
           in p.stdout, "schema_coherence", p.stdout + p.stderr)
        exe = build(AGENT_NONE, tmp, "agent_none")
        p = subprocess.run([str(exe)], capture_output=True, text=True)
        ok(p.returncode == 0
           and "agent_no_capability_pick a 1700000042" in p.stdout,
           "intent_no_capability_seed_clock", p.stdout + p.stderr)
        exe = build(AGENT_BUDGET, tmp, "agent_budget")
        p = subprocess.run([str(exe)], capture_output=True, text=True)
        ok(p.returncode == 2 and "budget_exceeded:ops" in
           (p.stdout + p.stderr), "intent_budget_hard_exit",
           p.stdout + p.stderr)
        # bench agent: fault injection + audit file + decision record
        agent_src = (ROOT / "bench/leve/uncertain_agent.n3").read_text()
        exe = build(agent_src, tmp, "uncertain_agent")
        work = tmp / "work"; (work / "data").mkdir(parents=True)
        (work / "out").mkdir()
        (work / "data/mirror.txt").write_text("124")  # primary missing
        audit = work / "audit.jsonl"
        p = subprocess.run([str(exe)], cwd=work, capture_output=True,
                           text=True,
                           env={**os.environ, "NOD3_AUDIT_FILE": str(audit)})
        ok(p.returncode == 0 and "rate=124 source=mirror" in p.stdout,
           "agent_fallback_chain", p.stdout + p.stderr)
        decision = (work / "out/decision.txt").read_text()
        ok("chosen=mirror" in decision and "attempts=2" in decision
           and "seed=42" in decision, "agent_decision_record", decision)
        lines = audit.read_text().strip().splitlines() \
            if audit.exists() else []
        ok(len(lines) >= 3 and any("primary" in l for l in lines)
           and any("mirror" in l for l in lines),
           "agent_audit_effects", "\n".join(lines))
    print(f"leve_uncertain integration: {PASS}/{PASS} PASS")


if __name__ == "__main__":
    main()
