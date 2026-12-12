#!/usr/bin/env python3
"""Maturita blocco 2: strumenti/errori tool (tools/nod3.py, nod3fmt.py).

Ogni caso e' un attrito di ATTRITI-B.md (P1.2 falso verde, P2.9 test
runner, P2.11 cache/-o, P3.13 fmt --check/stdin/traceback, P3.17
--help/--version) con comportamento prima/dopo verificato via CLI.
Run: python3 bench/maturita/test_b2.py   (exit 1 se qualcosa fallisce)
"""
import importlib.util
import subprocess
import sys
import tempfile
import time
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NOD3 = [sys.executable, str(ROOT / "tools" / "nod3.py")]
FMT = [sys.executable, str(ROOT / "tools" / "nod3fmt.py")]
passed = failed = 0


def ok(cond, name, detail=""):
    global passed, failed
    if cond:
        passed += 1
        print(f"PASS {name}")
    else:
        failed += 1
        print(f"FAIL {name} {detail}")


def run(cmd, stdin=None, cwd=None):
    return subprocess.run(cmd, capture_output=True, text=True,
                          input=stdin, cwd=cwd, timeout=180)


def no_traceback(p):
    return "Traceback" not in (p.stdout + p.stderr)


with tempfile.TemporaryDirectory() as td:
    td = Path(td)
    uniq = uuid.uuid4().hex[:8]
    ok_n3 = td / "ok.n3"
    ok_n3.write_text(f'fn main() -> int {{ print("ok-{uniq}"); return 0; }}\n')
    broken = td / "broken.n3"
    broken.write_text('fn main() -> int { prnit("x"); return 0; }\n')

    # --- falso verde: argomenti extra rifiutati (prima: rc 0) ---
    p = run(NOD3 + ["check", str(ok_n3), str(broken)])
    ok(p.returncode == 2 and "not silently ignored" in p.stderr,
       "check extra file rejected rc2", f"rc={p.returncode} err={p.stderr!r}")
    p = run(FMT + [str(ok_n3), str(broken)])
    ok(p.returncode == 2 and no_traceback(p),
       "fmt extra file rejected rc2", f"rc={p.returncode}")
    p = run(NOD3 + ["build", str(ok_n3), "extra"])
    ok(p.returncode == 2, "build extra arg rejected", f"rc={p.returncode}")
    p = run(NOD3 + ["wasm", str(ok_n3), "extra"])
    ok(p.returncode == 2, "wasm extra arg rejected", f"rc={p.returncode}")
    p = run(NOD3 + ["check", "--bogus"])
    ok(p.returncode == 2, "check unknown flag rejected", f"rc={p.returncode}")
    p = run(FMT + ["--bogus", str(ok_n3)])
    ok(p.returncode == 2 and no_traceback(p), "fmt unknown flag rc2")
    p = run(FMT + ["--check", "--write", str(ok_n3)])
    ok(p.returncode == 2, "fmt conflicting modes rc2", f"rc={p.returncode}")

    # --- check normale invariato ---
    p = run(NOD3 + ["check", str(ok_n3)])
    ok(p.returncode == 0, "check ok rc0", p.stderr)
    p = run(NOD3 + ["check", str(broken)])
    ok(p.returncode == 1, "check broken rc1", f"rc={p.returncode}")
    p = run(NOD3 + ["check", str(td / "missing.n3")])
    ok(p.returncode == 2 and no_traceback(p), "check missing rc2 clean")

    # --- --version / --help coerenti (prima: help su stderr, rc 2) ---
    p = run(NOD3 + ["--version"])
    ok(p.returncode == 0 and p.stdout.startswith("NOD3 "),
       "--version rc0", f"rc={p.returncode} out={p.stdout!r}")
    p = run(NOD3 + ["--version", "extra"])
    ok(p.returncode == 2, "--version extra rejected")
    for args, name in [(["--help"], "--help"), (["-h"], "-h"),
                       (["help"], "help"), (["help", "test"], "help test"),
                       (["check", "--help"], "check --help"),
                       (["test", "--help"], "test --help"),
                       (["fmt", "--help"], "fmt --help")]:
        p = run(NOD3 + args)
        ok(p.returncode == 0 and "usage" in p.stdout.lower(),
           f"{name} rc0 on stdout", f"rc={p.returncode}")
    p = run(NOD3 + ["chek", str(ok_n3)])
    ok(p.returncode == 2 and "did you mean 'check'" in p.stderr,
       "unknown command suggests close match", p.stderr)
    p = run(NOD3)
    ok(p.returncode == 2 and no_traceback(p), "no args rc2")

    # --- build -o (prima: ignorato, scriveva in build_general/) ---
    out = td / "sub" / "custom"
    p = run(NOD3 + ["build", str(ok_n3), "-o", str(out)])
    ok(p.returncode == 0 and out.exists(), "build -o creates output+parents",
       p.stderr)
    p = run([str(out)])
    ok(p.stdout == f"ok-{uniq}\n", "build -o exe runs", repr(p.stdout))

    # --- cache: seconda build dichiarata cached; sorgente cambiata mai stale ---
    p = run(NOD3 + ["build", str(ok_n3), "-o", str(out)])
    ok("(cached)" in p.stderr, "second build from cache", p.stderr)
    t0 = time.time()
    p = run(NOD3 + ["run", str(ok_n3)])
    dt_cached = time.time() - t0
    ok(p.returncode == 0 and p.stdout == f"ok-{uniq}\n",
       "run stdout is program-only (no compiler chatter)", repr(p.stdout))
    ok_n3.write_text(f'fn main() -> int {{ print("changed-{uniq}"); return 0; }}\n')
    t0 = time.time()
    p = run(NOD3 + ["run", str(ok_n3)])
    dt_fresh = time.time() - t0
    ok(p.stdout == f"changed-{uniq}\n", "edited source not served stale",
       repr(p.stdout))
    print(f"     run cached {dt_cached:.3f}s vs fresh-compile {dt_fresh:.3f}s")
    p = run(NOD3 + ["build", "--no-cache", str(ok_n3), "-o", str(out)])
    ok(p.returncode == 0 and "(cached)" not in p.stderr,
       "--no-cache forces recompile", p.stderr)
    p = run(NOD3 + ["build", "--debug", str(ok_n3), "-o", str(out)])
    ok(p.returncode == 0, "build --debug", p.stderr)

    # --- run: args passthrough, '--' separator ---
    args_n3 = td / "args.n3"
    args_n3.write_text("fn main() -> int { print(len(args())); return 0; }\n")
    p = run(NOD3 + ["run", str(args_n3), "a", "--debug"])
    ok(p.stdout == "2\n", "run passes args incl. flag-like", repr(p.stdout))
    p = run(NOD3 + ["run", str(args_n3), "--", "a"])
    ok(p.stdout == "1\n", "run '--' separator stripped", repr(p.stdout))

    # --- test runner: isolamento per file (prima: non esisteva) ---
    suite = td / "suite"
    suite.mkdir()
    (suite / "a_test.n3").write_text(
        'import "std/test.n3";\nfn main() -> int {\n'
        '    let t: map = test_suite("a");\n'
        '    test_assert_eq(t, "sum", 1 + 1, 2);\n'
        '    test_exit(t);\n    return 0;\n}\n')
    (suite / "b_test.n3").write_text(
        "fn main() -> int { let x: int = 1 / 0; print(x); return 0; }\n")
    (suite / "c_test.n3").write_text(
        'import "std/test.n3";\nfn main() -> int {\n'
        '    let t: map = test_suite("c");\n'
        '    test_assert_eq(t, "wrong", 2 + 2, 5);\n'
        '    test_exit(t);\n    return 0;\n}\n')
    (suite / "d_test.n3").write_text(
        'fn main() -> int { prnit("x"); return 0; }\n')
    (suite / "e_test.n3").write_text(
        "fn main() -> int { while (true) { } return 0; }\n")
    (suite / "helper.n3").write_text("fn helper() -> int { return 1; }\n")
    p = run(NOD3 + ["test", str(suite), "--timeout", "2"])
    out_all = p.stdout
    ok(p.returncode == 1, "test suite rc1 on failures", f"rc={p.returncode}")
    for label in ("PASS", "CRASH", "FAIL", "BUILD-FAIL", "TIMEOUT"):
        ok(label in out_all, f"test reports {label}", out_all)
    ok("1 passed, 1 failed, 1 crashed, 1 timed out, 1 build-failed "
       "(5 files)" in out_all, "test summary counts", out_all)
    ok("helper.n3" not in out_all, "test discovery skips non-test files")
    ok("got 4 want 5" in out_all, "test shows failing output")
    p = run(NOD3 + ["test", str(suite / "a_test.n3")])
    ok(p.returncode == 0 and "1 passed" in p.stdout,
       "test all-pass rc0", p.stdout + p.stderr)
    p = run(NOD3 + ["test", str(suite), "-k", "a_test"])
    ok(p.returncode == 0 and "(1 files)" in p.stdout,
       "test -k filter", p.stdout)
    p = run(NOD3 + ["test", str(td / "nope")])
    ok(p.returncode == 2 and no_traceback(p), "test missing path rc2")
    empty = td / "empty"
    empty.mkdir()
    p = run(NOD3 + ["test", str(empty)])
    ok(p.returncode == 2, "test empty dir rc2 (no false green)")
    p = run(NOD3 + ["test", "--bogus"])
    ok(p.returncode == 2, "test unknown flag rc2")
    p = run(NOD3 + ["test", str(suite), "--timeout", "abc"])
    ok(p.returncode == 2, "test bad --timeout rc2")

    # --- fmt --check/--diff/stdin (prima: --check ignorato, '-' traceback) ---
    p = run(FMT + ["--check", str(ok_n3)])
    ok(p.returncode == 1 and "would reformat" in p.stderr,
       "fmt --check non-canonical rc1", f"rc={p.returncode}")
    p = run(FMT + [str(ok_n3)])
    canon = td / "canon.n3"
    canon.write_text(p.stdout)
    p = run(FMT + ["--check", str(canon)])
    ok(p.returncode == 0, "fmt --check canonical rc0")
    p = run(FMT + ["--diff", str(ok_n3)])
    ok(p.returncode == 1 and "---" in p.stdout and "+++" in p.stdout,
       "fmt --diff prints unified diff rc1", p.stdout)
    p = run(FMT + ["-"], stdin="fn main() -> int { return 0; }\n")
    ok(p.returncode == 0 and "return 0;" in p.stdout, "fmt stdin", p.stderr)
    p = run(FMT + ["--check", "-"], stdin="fn main() -> int { return 0; }\n")
    ok(p.returncode == 1, "fmt --check stdin rc1")
    p = run(FMT + ["--write", "-"], stdin="fn main() -> int { return 0; }\n")
    ok(p.returncode == 2, "fmt --write stdin rejected")
    p = run(NOD3 + ["fmt", "--check", str(ok_n3)])
    ok(p.returncode == 1, "nod3.py fmt delegates --check")

    # --- fmt: errori puliti, niente traceback (prima: traceback grezzi) ---
    for args, name in [([str(td / "missing.n3")], "missing file"),
                       ([], "no args")]:
        p = run(FMT + args)
        ok(p.returncode == 2 and no_traceback(p),
           f"fmt {name} rc2 clean", p.stderr[-200:])
    bad = td / "bad.n3"
    bad.write_text("fn main() {\n    @\n}\n")
    p = run(FMT + [str(bad)])
    ok(p.returncode == 2 and "2:5" in p.stderr and no_traceback(p),
       "fmt bad char line:col", p.stderr)
    p = run(FMT + ["--help"])
    ok(p.returncode == 0 and "usage" in p.stdout, "fmt --help rc0")
    p = run(FMT + ["--version"])
    ok(p.returncode == 0 and "nod3fmt" in p.stdout, "fmt --version rc0")

    # --- fmt --write + --docs invariati ---
    w = td / "w.n3"
    w.write_text("# Adds one.\nfn inc(x) { return x + 1; }\n"
                 "fn main() -> int { return 0; }\n")
    p = run(FMT + ["--docs", str(w)])
    ok(p.returncode == 0 and "inc" in p.stdout, "fmt --docs still works",
       p.stdout)
    p = run(FMT + ["--write", str(w)])
    q = run(FMT + ["--check", str(w)])
    ok(p.returncode == 0 and q.returncode == 0,
       "fmt --write then --check rc0")

    # --- algoritmo fmt invariato vs backup pre-blocco (parita' self-host) ---
    backup = ROOT.parent / "backup-maturita" / "b2" / "tools" / "nod3fmt.py"
    if backup.exists():
        def load(path, name):
            spec = importlib.util.spec_from_file_location(name, path)
            mod = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(mod)
            return mod
        old = load(backup, "nod3fmt_old")
        new = load(ROOT / "tools" / "nod3fmt.py", "nod3fmt_new")
        sample = (ROOT / "std" / "kit.n3").read_text()
        ok(old.format_src(sample) == new.format_src(sample)
           and old.docs(sample) == new.docs(sample),
           "format_src/docs byte-identical to pre-block backup")
    else:
        print("SKIP parity vs backup (backup assente)")

print(f"\n{passed} passed, {failed} failed")
raise SystemExit(1 if failed else 0)
