#!/usr/bin/env python3
"""Gate blocco E (strumenti): lint / REPL / debugger record-replay.

    python3 bench/maturita2/test_e.py

Exit 0 = all pass. Prints MEASURE lines consumed by E.md.
"""
from __future__ import annotations

import json
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"
passed = failed = 0


def check(name: str, cond: bool, detail: str = "") -> None:
    global passed, failed
    if cond:
        passed += 1
        print(f"PASS {name}")
    else:
        failed += 1
        print(f"FAIL {name} {detail}")


def run(cmd: list[str], inp: str | None = None,
        cwd: Path | None = None, timeout: float = 180):
    t0 = time.perf_counter()
    proc = subprocess.run(cmd, input=inp, capture_output=True,
                          text=True, cwd=cwd or ROOT, timeout=timeout)
    return proc, time.perf_counter() - t0


def lint(*files: Path, extra: list[str] | None = None):
    return run([sys.executable, str(TOOLS / "nod3lint.py"),
                *(extra or []), *[str(f) for f in files]])


def main() -> int:
    tmp = Path(tempfile.mkdtemp(prefix="nod3-e-"))

    def write(name: str, src: str) -> Path:
        p = tmp / name
        p.write_text(src, encoding="utf-8")
        return p

    # ---------------------------------------------------------- lint
    clean = write("clean.n3", """import idiom;
fn main() {
    let counts = count_by(words(lower("RED green red")));
    print("red", counts["red"]);
    return 0;
}
""")
    proc, _ = lint(clean)
    check("lint clean rc0", proc.returncode == 0, proc.stdout)

    unused = write("unused.n3", """import sort;
fn main() {
    let usato = 1;
    let dimenticato = 2;
    print(usato);
    return 0;
}
""")
    proc, _ = lint(unused)
    check("lint unused var+import rc1",
          proc.returncode == 1 and "UNU001" in proc.stdout
          and "dimenticato" in proc.stdout
          and "UNU002" in proc.stdout and "repair:" in proc.stdout,
          proc.stdout)

    typo = write("typo.n3", """fn main() {
    let r = {"ok": true, "value": 42, "error": nil};
    print(r["vlaue"]);
    return 0;
}
""")
    proc, _ = lint(typo)
    check("lint key typo", proc.returncode == 1
          and "KEY001" in proc.stdout
          and 'did you mean "value"' in proc.stdout, proc.stdout)

    # legitimate plural key must not fire (measured FP, web_app.n3)
    plural = write("plural.n3", """fn main() {
    let r = {"ok": true, "value": {"errors": 0}, "error": nil};
    print(r["error"], r["value"]["errors"]);
    return 0;
}
""")
    proc, _ = lint(plural)
    check("lint plural key no FP", proc.returncode == 0, proc.stdout)

    cap = write("cap.n3", """capabilities env;
fn main() {
    let r = try_read_text("dati.txt");
    print(r["ok"]);
    return 0;
}
""")
    proc, _ = lint(cap)
    check("lint capability missing", proc.returncode == 1
          and "CAP001" in proc.stdout and "file_read" in proc.stdout,
          proc.stdout)

    legacy = write("legacy.n3", """fn main() {
    print(env("HOME"));
    return 0;
}
""")
    proc, _ = lint(legacy)
    check("lint legacy silent by default", proc.returncode == 0,
          proc.stdout)
    proc, _ = lint(legacy, extra=["--strict-capabilities"])
    check("lint strict capabilities", proc.returncode == 1
          and "CAP003" in proc.stdout
          and "capabilities env;" in proc.stdout, proc.stdout)

    quad = write("quad.n3", """fn conta(s: str) -> int {
    var i = 0;
    var out = "";
    while (i < len(s)) {
        out = out + slice(s, i, i + 1);
        i += 1;
    }
    return len(out);
}
fn taglia(s: str) -> str {
    var rest = s;
    while (len(rest) > 0) {
        rest = slice(rest, 1, len(rest));
    }
    return rest;
}
fn main() {
    print(conta("abc"), taglia("abc"));
    return 0;
}
""")
    proc, _ = lint(quad)
    # QUA001 retired in cross-block: len(str) is O(1) on both
    # targets (stored length), so len-in-loop must NOT fire.
    check("lint quadratic slice/concat, len retired",
          proc.returncode == 1 and "QUA001" not in proc.stdout
          and "QUA002" in proc.stdout and "QUA003" in proc.stdout,
          proc.stdout)

    broken = write("broken.n3", "fn main() { print(inesistente); }\n")
    proc, _ = lint(broken)
    check("lint reuses --check", proc.returncode == 1
          and "CHECK" in proc.stdout, proc.stdout)

    proc, _ = lint(typo, extra=["--json"])
    try:
        data = json.loads(proc.stdout)
        ok = any(d["code"] == "KEY001" and d["line"] == 3 for d in data)
    except (ValueError, KeyError, IndexError):
        ok = False
    check("lint --json", ok, proc.stdout[:200])

    proc, _ = run([sys.executable, str(TOOLS / "nod3lint.py")])
    check("lint usage rc2", proc.returncode == 2)
    proc, _ = lint(tmp / "non-esiste.n3")
    check("lint missing file rc2", proc.returncode == 2)

    # clean corpus: the maturita gestionale (7 files, 2163 lines)
    corpus = [ROOT / "bench/maturita/gestionale.n3",
              *sorted((ROOT / "bench/maturita/moduli").glob("*.n3"))]
    proc, dt = lint(*corpus)
    print(f"MEASURE lint_corpus_check_s={dt:.2f} files={len(corpus)}")
    check("lint gestionale corpus zero findings",
          proc.returncode == 0, proc.stdout[:500])
    proc, dt = lint(*corpus, extra=["--no-check"])
    print(f"MEASURE lint_corpus_nocheck_s={dt:.2f}")
    check("lint gestionale corpus --no-check zero",
          proc.returncode == 0, proc.stdout[:500])

    std_files = [p for p in sorted((ROOT / "std").glob("*.n3"))
                 if not p.name.startswith("parity_")]
    proc, dt = lint(*std_files, extra=["--no-check", "--json"])
    try:
        data = json.loads(proc.stdout)
        codes = sorted({d["code"] for d in data})
    except ValueError:
        data, codes = [], []
    print(f"MEASURE lint_std_nocheck_s={dt:.2f} files={len(std_files)} "
          f"findings={len(data)} codes={','.join(codes)}")
    check("lint std census runs", proc.returncode in (0, 1)
          and set(codes) <= {"CAP001", "CAP002", "CAP003", "UNU001",
                             "UNU002", "KEY001", "QUA002",
                             "QUA003", "QUA004"}, str(codes))

    # ---------------------------------------------------------- REPL
    script = "\n".join([
        "1 + 2",
        "let xs = [1, 2, 3];",
        "push(xs, 4);",
        "xs",
        'let m = {"ok": true, "value": [1, "a"]};',
        "m",
        "fn doppio(x) {",
        "    return x * 2;",
        "}",
        "doppio(21)",
        "import idiom;",
        'count_by(words("a b a"))',
        'print("ciao");',
        "1 / 0",                 # runtime error: rolled back
        "let rotto = ;",         # compile error: rolled back
        "xs",                    # state intact, no replay duplicates
        ":vars",
        ":reset",
        "2 + 3",
        ":quit",
        "99",                    # never evaluated
    ]) + "\n"
    proc, dt = run([sys.executable, str(TOOLS / "nod3repl.py")],
                   inp=script, cwd=tmp)
    lines = proc.stdout.splitlines()
    print(f"MEASURE repl_session_s={dt:.2f} chunks=17 "
          f"s_per_eval={dt / 17:.2f}")
    check("repl scripted session",
          proc.returncode == 0
          and lines == ["3", "[1, 2, 3]", "[1, 2, 3, 4]",
                        "[1, 2, 3, 4]",
                        '{"ok": true, "value": [1, "a"]}',
                        '{"ok": true, "value": [1, "a"]}',
                        "42", '{"a": 2, "b": 1}', "ciao",
                        "[1, 2, 3, 4]", "xs, m", "(session reset)",
                        "5"],
          f"rc={proc.returncode} lines={lines} err={proc.stderr}")
    check("repl errors defined + rollback",
          "division by zero" in proc.stderr
          and "rolled back" in proc.stderr
          and "<repl>:" in proc.stderr, proc.stderr)

    proc, _ = run([sys.executable, str(TOOLS / "nod3repl.py"),
                   "--strict"], inp="1 / 0\n", cwd=tmp)
    check("repl --strict rc1 on error", proc.returncode == 1)
    proc, _ = run([sys.executable, str(TOOLS / "nod3repl.py"),
                   "--bogus"], inp="", cwd=tmp)
    check("repl usage rc2", proc.returncode == 2)

    # ---------------------------------------------------------- debugger
    prog = write("somma.n3", """fn somma(n) {
    var totale = 0;
    var i = 1;
    while (i <= n) {
        totale += i;
        i += 1;
    }
    return totale;
}
fn main() {
    let r = somma(5);
    print("somma", r);
    if (r > 100) {
        print("grande");
    } else {
        print("piccola");
    }
    return 0;
}
""")
    proc, _ = run([sys.executable, str(TOOLS / "nod3dbg.py"),
                   str(prog), "--break", "5", "--watch", "i",
                   "--watch", "totale", "--hit", "3", "--steps", "4",
                   "--trace", "--replay", "--json"])
    try:
        data = json.loads(proc.stdout)
    except ValueError:
        data = {}
    check("dbg break/watch/hit/steps/trace/replay",
          proc.returncode == 0
          and data.get("stdout") == "somma 15\npiccola\n"
          and data.get("break_hits") == 5
          and data["stops"][2]["watches"] == {"i": "3", "totale": "3"}
          and data.get("steps_after_break") == [6, 5, 6, 5]
          and data.get("replay") == {"identical": True}
          and data["trace"][:4] == [11, 2, 3, 4],
          f"rc={proc.returncode} out={proc.stdout[:400]} "
          f"err={proc.stderr[:200]}")

    proc, _ = run([sys.executable, str(TOOLS / "nod3dbg.py"),
                   str(prog), "--break", "4"])
    check("dbg break on while line hits once",
          proc.returncode == 0 and "hit 1/1" in proc.stderr,
          proc.stderr)
    proc, _ = run([sys.executable, str(TOOLS / "nod3dbg.py"),
                   str(prog), "--break", "7"])
    check("dbg non-statement line rc4", proc.returncode == 4,
          proc.stderr)
    proc, _ = run([sys.executable, str(TOOLS / "nod3dbg.py"),
                   str(prog), "--break", "14"])
    check("dbg breakpoint never hit rc4", proc.returncode == 4,
          proc.stderr)
    proc, _ = run([sys.executable, str(TOOLS / "nod3dbg.py"),
                   str(prog), "--break", "5", "--watch", "inesistente"])
    check("dbg watch out of scope rc2", proc.returncode == 2,
          proc.stderr[:200])

    nondet = write("nondet.n3", """capabilities process;
fn main() {
    print(getpid());
    return 0;
}
""")
    proc, _ = run([sys.executable, str(TOOLS / "nod3dbg.py"),
                   str(nondet), "--replay"])
    check("dbg replay divergence rc3", proc.returncode == 3
          and "DIVERGENT" in proc.stderr, proc.stderr)

    argprog = write("argprog.n3", """fn main() {
    print(join(args(), " "));
    return 7;
}
""")
    proc, _ = run([sys.executable, str(TOOLS / "nod3dbg.py"),
                   str(argprog), "--", "uno", "due"])
    check("dbg args + exit propagation",
          proc.returncode == 7 and "uno" in proc.stdout,
          f"rc={proc.returncode} out={proc.stdout}")

    # existing task replay still composes (std/task_debug.n3)
    taskprog = write("taskprog.n3", """import task_debug;
fn factory() {
    var spec = map();
    set(spec, "name", "worker");
    set(spec, "fn", fn(ctx) {
        if (ctx["step"] == 1) { return task_sleep(100); }
        return task_done(42);
    });
    return list(spec);
}
fn main() {
    let r = task_debug_replay(factory, map());
    print(r["ok"], r["value"]["identical"],
          r["value"]["summary"]["now_ms"]);
    return 0;
}
""")
    proc, _ = run([sys.executable, str(TOOLS / "nod3.py"),
                   "run", str(taskprog)])
    check("task_debug replay identical",
          proc.returncode == 0 and "true true 100" in proc.stdout,
          f"rc={proc.returncode} out={proc.stdout} err={proc.stderr}")

    # debugger overhead on a loop (cached builds, run cost only)
    loop = write("loop.n3", """fn main() {
    var totale = 0;
    var i = 0;
    while (i < 50000) {
        totale += i;
        i += 1;
    }
    print(totale);
    return 0;
}
""")
    run([sys.executable, str(TOOLS / "nod3.py"), "run", str(loop)])
    _, plain_s = run([sys.executable, str(TOOLS / "nod3.py"),
                      "run", str(loop)])
    run([sys.executable, str(TOOLS / "nod3dbg.py"), str(loop)])
    proc, dbg_s = run([sys.executable, str(TOOLS / "nod3dbg.py"),
                       str(loop)])
    print(f"MEASURE dbg_loop_plain_s={plain_s:.2f} dbg_s={dbg_s:.2f} "
          f"ratio={dbg_s / max(plain_s, 0.001):.1f}x")
    check("dbg loop output clean",
          proc.returncode == 0 and "1249975000" in proc.stdout,
          proc.stdout[:200])

    # ------------------------------------------------- existing tools
    proc, _ = run([sys.executable, str(TOOLS / "nod3.py"), "--help"])
    check("existing nod3.py --help", proc.returncode == 0
          and "check" in proc.stdout)
    proc, _ = run([sys.executable, str(TOOLS / "nod3.py"),
                   "check", str(clean)])
    check("existing nod3.py check", proc.returncode == 0, proc.stderr)
    proc, _ = run([sys.executable, str(TOOLS / "nod3.py"),
                   "fmt", "-", "--check"],
                  inp="fn main() {\n    print(1);\n    return 0;\n}\n")
    check("existing nod3.py fmt stdin --check",
          proc.returncode in (0, 1), proc.stderr)
    proc, _ = run([sys.executable, "-m", "py_compile",
                   *[str(p) for p in sorted(TOOLS.glob("*.py"))]])
    check("all tools/*.py compile", proc.returncode == 0, proc.stderr)

    print(f"test_e: {passed} passed, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
