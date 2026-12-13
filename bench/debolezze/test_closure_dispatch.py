#!/usr/bin/env python3
"""Leva1 differential test: arity-specialised closure dispatch.

Every case is compiled and run with BOTH the old and the new
compiler; exit code, stdout and stderr must match (error text included:
arity/kind errors keep their messages and their position after
argument evaluation). Two normalisations, both declared: the
per-side work path, and the synthetic dispatch frame name in stack
traces (__fn_dispatchN vs the old single __fn_dispatch; error text
is outside the parity contract, see tests/parity/run_parity.py). Cases cover arity 0..12
(specialised <=8, legacy list dispatch above), arity/kind/type
errors, let/var/param captures, loop cells, nesting, shadowing,
self-recursion, top-level references and their identity, currying
chains, evaluation order, and GC stress with live closures.

Usage:
  python3 bench/debolezze/test_closure_dispatch.py --old /path/old-repo \
      [--new /path/new-repo] [--work /tmp/debolezze-diff]
"""
from __future__ import annotations

import argparse
import os
import pathlib
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]

CASES: dict[str, str] = {}


def case(name: str, src: str) -> None:
    CASES[name] = src


# Arity sweep: specialised 0..8 and legacy 9..12, exact call.
for n in range(0, 13):
    params = ", ".join(f"a{i}" for i in range(n))
    body = " + ".join([f"a{i} * {i + 1}" for i in range(n)] or ["7"])
    args = ", ".join(str(i + 1) for i in range(n))
    case(f"arity_{n}", f"""
fn main() -> int {{
    let f: fn = fn({params}) {{ return {body}; }};
    print(f({args}));
    return 0;
}}
""")

# Arity mismatch in both shapes (too many / too few), args have
# side effects that must run before the error, in order.
case("arity_too_many", """
fn side(x: int) -> int { print("side", x); return x; }
fn main() -> int {
    let f: fn = fn(a) { return a; };
    print(f(side(1), side(2)));
    return 0;
}
""")
case("arity_too_few", """
fn side(x: int) -> int { print("side", x); return x; }
fn main() -> int {
    let f: fn = fn(a, b, c) { return a + b + c; };
    print(f(side(1)));
    return 0;
}
""")
case("arity_legacy_mismatch", """
fn main() -> int {
    let f: fn = fn(a, b, c, d, e, g, h, i, j, k) { return a + k; };
    print(f(1, 2, 3));
    return 0;
}
""")
case("not_function", """
fn side(x: int) -> int { print("side", x); return x; }
fn main() -> int {
    var x: any = 42;
    print(x(side(1), side(2)));
    return 0;
}
""")
case("not_function_0arg", """
fn main() -> int {
    var x: any = "nope";
    print(x());
    return 0;
}
""")
case("typed_param_mismatch", """
fn main() -> int {
    let f: fn = fn(a: int, b: int) -> int { return a + b; };
    print(f(1, "two"));
    return 0;
}
""")
case("error_inside_lambda", """
fn main() -> int {
    let f: fn = fn(a, b) { return a / b; };
    print(f(1, 0));
    return 0;
}
""")

# Captures: let snapshot, var shared both ways, param capture,
# let-of-list contents shared, loop fresh cells.
case("captures", """
fn make(start: int) -> fn {
    var n: int = start;
    let base: int = start * 100;
    return fn() -> int { n = n + 1; return base + n; };
}
fn main() -> int {
    var v: int = 1;
    let snap: int = v;
    let f: fn = fn() { v = v + 10; return snap + v; };
    print(f(), v);
    v = 100;
    print(f(), v);
    let xs: list = list(1, 2);
    let g: fn = fn() { push(xs, 3); return len(xs); };
    print(g(), len(xs));
    let a: fn = make(1);
    let b: fn = make(2);
    print(a(), a(), b());
    var fs: list = list();
    var i: int = 0;
    while (i < 3) {
        var x: int = i * 10;
        let y: int = i;
        push(fs, fn() { x = x + 1; return x + y; });
        i = i + 1;
    }
    print(get(fs, 0)(), get(fs, 1)(), get(fs, 2)(), get(fs, 0)());
    return 0;
}
""")

# Nesting, shadowing (param over capture, local over builtin and
# over top-level fn), currying chain, postfix calls.
case("nested_shadow_curry", """
fn apply(f: fn, x: int) -> int { return f(x); }
fn main() -> int {
    let x: int = 5;
    let outer: fn = fn(x: int) -> fn {
        var acc: int = x;
        return fn(y: int) -> fn {
            acc = acc + y;
            return fn(z: int) -> int { return acc + z + x; };
        };
    };
    print(outer(10)(1)(100));
    print(x);
    var len: fn = fn(s: str) -> int { return 42; };
    print(len("hello"));
    let fs: list = list(fn(a) { return a + 1; }, fn(a) { return a + 2; });
    print(get(fs, 0)(10), get(fs, 1)(10), apply(get(fs, 1), 20));
    let m: map = map();
    set(m, "f", fn(a, b) { return a * b; });
    let mf: fn = m["f"];
    print(mf(6, 7));
    return 0;
}
""")

# Recursion: self-recursive let and var, mutual via var cells,
# deep closure recursion.
case("recursion", """
fn main() -> int {
    let fact: fn = fn(n: int) -> int {
        if (n <= 1) { return 1; }
        return n * fact(n - 1);
    };
    var fib: fn = fn(n: int) -> int {
        if (n < 2) { return n; }
        return fib(n - 1) + fib(n - 2);
    };
    var is_even: fn = fn(n: int) -> bool { return n >= 0; };
    var is_odd: fn = fn(n: int) -> bool {
        if (n == 0) { return false; }
        return is_even(n - 1);
    };
    is_even = fn(n: int) -> bool {
        if (n == 0) { return true; }
        return is_odd(n - 1);
    };
    let deep: fn = fn(n: int) -> int {
        if (n == 0) { return 0; }
        return 1 + deep(n - 1);
    };
    print(fact(10), fib(15), is_even(10), is_odd(10), deep(100));
    return 0;
}
""")

# Top-level references: identity, arity error, through apply,
# reassigning a var holding one.
case("top_refs", """
fn heal(x: int) -> int { return x + 10; }
fn hurt(x: int) -> int { return x - 10; }
fn apply(f: fn, x: int) -> int { return f(x); }
fn main() -> int {
    let g: fn = heal;
    let h: fn = heal;
    var v: fn = heal;
    print(g == h, g == hurt, g(1), apply(heal, 2));
    v = hurt;
    print(v(20), v == hurt);
    let lam: fn = fn(x: int) -> int { return x + 10; };
    print(lam == g, lam(1));
    return 0;
}
""")
case("top_ref_arity_error", """
fn heal(x: int) -> int { return x + 10; }
fn main() -> int {
    let g: fn = heal;
    print(g(1, 2));
    return 0;
}
""")

# Evaluation order: callee expression before arguments, arguments
# left to right, nested indirect calls.
case("eval_order", """
fn side(x: int) -> int { print("arg", x); return x; }
fn mk(tag: int) -> fn {
    print("mk", tag);
    return fn(a, b) { return a * 10 + b; };
}
fn main() -> int {
    print(mk(1)(side(2), side(3)));
    let add: fn = fn(a, b) { return a + b; };
    print(add(side(4), add(side(5), side(6))));
    return 0;
}
""")

# GC stress: many live closures with cells, heavy allocation churn
# between creation and calls, closures stored in maps/lists.
case("gc_stress", """
fn main() -> int {
    var fs: list = list();
    var i: int = 0;
    while (i < 2000) {
        var n: int = i;
        push(fs, fn(x) { n = n + x; return n; });
        i = i + 1;
    }
    var total: int = 0;
    var round: int = 0;
    while (round < 30) {
        var junk: list = list();
        var j: int = 0;
        while (j < 2000) {
            push(junk, {"k": j, "s": "value-" + str(j), "l": list(j, j + 1)});
            j = j + 1;
        }
        total = total + len(junk);
        let f: fn = get(fs, round * 61 % 2000);
        total = total + f(1);
        round = round + 1;
    }
    var check: int = 0;
    i = 0;
    while (i < 2000) {
        let f: fn = get(fs, i);
        check = (check + f(0)) % 1000000007;
        i = i + 1;
    }
    print(total, check);
    return 0;
}
""")

# Closure created but never called indirectly; fn value printed,
# compared, stored. No dispatch of any arity is needed.
case("never_called", """
fn main() -> int {
    let f: fn = fn(x) { return x + 1; };
    let xs: list = list(f);
    print(type(f), f, len(xs), f == f);
    return 0;
}
""")

case("too_many_args", """
fn main() -> int {
    let f: fn = fn(a) { return a; };
    print(f(%s));
    return 0;
}
""" % ", ".join(str(i) for i in range(25)))

# Std callback APIs in miniature (sort/map/filter/group/task shapes
# are timed by run_ab.py; here just semantics).
case("std_callbacks", """
import "std/idiom.n3";
import "std/list.n3";
fn main() -> int {
    let xs: list = list(5, 3, 8, 1);
    let ys: list = map_list(xs, fn(x) { return x * 2; });
    let zs: list = filter_list(xs, fn(x) { return x > 3; });
    let sorted: list = sort_with(xs, fn(a, b) { return b - a; });
    let g: map = group_by(xs, fn(x) { return x % 2; });
    print(ys[0], ys[3], len(zs), sorted[0], sorted[3],
          len(g["0"]), len(g["1"]));
    return 0;
}
""")


def build_compiler(repo: pathlib.Path, work: pathlib.Path, tag: str) -> pathlib.Path:
    nod3c = work / f"nod3c_{tag}"
    p = subprocess.run(
        ["gcc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
         "-I", str(repo / "include"), str(repo / "src" / "nod3c.c"),
         "-o", str(nod3c), "-lm", "-ldl"],
        capture_output=True, text=True)
    if p.returncode != 0:
        sys.exit(f"building nod3c ({tag}) failed:\n{p.stderr}")
    return nod3c


def run_case(repo: pathlib.Path, nod3c: pathlib.Path, work: pathlib.Path,
             name: str, src: str) -> tuple[int, str, str]:
    work = work / name
    work.mkdir(parents=True, exist_ok=True)
    src_path = work / f"{name}.n3"
    src_path.write_text(src)
    gen = work / f"{name}.c"
    exe = work / f"{name}.exe"
    env = {**os.environ, "NOD3_HOME": str(repo)}
    p = subprocess.run([str(nod3c), "--general", str(src_path), str(gen)],
                       capture_output=True, text=True, env=env)
    if p.returncode != 0:
        return (p.returncode, "", p.stderr)
    p = subprocess.run(
        ["gcc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
         "-I", str(repo / "include"), str(gen), "-o", str(exe),
         "-lm", "-ldl"], capture_output=True, text=True)
    if p.returncode != 0:
        return (-99, "", "gcc: " + p.stderr)
    p = subprocess.run([str(exe)], capture_output=True, text=True,
                       timeout=60)
    return (p.returncode, p.stdout, p.stderr)


def normalize(result, work: pathlib.Path):
    rc, out, err = result
    err = err.replace(str(work), "<work>")
    err = re.sub(r"__fn_dispatch\d*", "__fn_dispatch", err)
    return (rc, out, err)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--old", required=True, type=pathlib.Path)
    ap.add_argument("--new", type=pathlib.Path, default=ROOT)
    ap.add_argument("--work", type=pathlib.Path,
                    default=pathlib.Path("/tmp/debolezze-diff"))
    a = ap.parse_args()
    sides = {}
    for tag, repo in (("old", a.old), ("new", a.new)):
        work = a.work / tag
        work.mkdir(parents=True, exist_ok=True)
        sides[tag] = (repo, build_compiler(repo, work, tag), work)
    failed = 0

    def check(item):
        name, src = item
        return name, {tag: normalize(run_case(repo, nod3c, work, name, src),
                                     work)
                      for tag, (repo, nod3c, work) in sides.items()}

    with ThreadPoolExecutor(max_workers=4) as pool:
        checked = list(pool.map(check, sorted(CASES.items())))
    for name, results in checked:
        if results["old"] != results["new"]:
            failed += 1
            print(f"FAIL {name}\n  old={results['old']}\n  new={results['new']}")
        else:
            print(f"ok   {name}: rc={results['old'][0]} "
                  f"out={results['old'][1].strip()!r}")
    print(f"{len(CASES) - failed}/{len(CASES)} differential cases match")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
