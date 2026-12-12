#!/usr/bin/env python3
"""Leva2 locality: fused record/list/map layout semantics.

The fused blocks (header+fields/types/values, header+data,
header+keys/values, inline capacity 4 for list()/map(), 16-byte
allocator header) must be invisible except for memory_used()/gc()
accounting, which this test only checks directionally (drops after
gc, stays positive) -- exact byte counts are layout, not semantics.
Cases stress growth past the inline capacity, aliasing, cycles
through fused storage, GC survival/reclamation, record field
set/get, map key overwrite and churn determinism. Run with
NOD3_LEVE_ASAN=1 to build every case with ASan+UBSan.
"""
import os, pathlib, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
ASAN = os.environ.get("NOD3_LEVE_ASAN") == "1"

CASES = [
    ("record_fields",
     'type P { x: int; y: int; tag: str; }'
     'fn main() -> int { var p: P = P(3, 4, "a"); p.x = p.x + 10;'
     ' print(p.x, p.y, p.tag); let q: P = p; q.y = 99;'
     ' print(p.y); return 0; }',
     "13 4 a\n99"),
    ("record_wide",
     'type W { a: int; b: int; c: int; d: int; e: int; f: int;'
     ' g: int; h: int; }'
     'fn main() -> int { let w: W = W(1,2,3,4,5,6,7,8);'
     ' print(w.a+w.b+w.c+w.d+w.e+w.f+w.g+w.h); return 0; }',
     "36"),
    ("list_grow_past_inline",
     'fn main() -> int { var xs: list = list(); var i: int = 0;'
     ' while (i < 100) { push(xs, i * i); i = i + 1; }'
     ' var s: int = 0; i = 0;'
     ' while (i < len(xs)) { s = s + xs[i]; i = i + 1; }'
     ' print(len(xs), s, xs[99]); set(xs, 0, -1); print(xs[0]);'
     ' return 0; }',
     "100 328350 9801\n-1"),
    ("list_literal_and_empty",
     'fn main() -> int { let a: list = list(1, 2, 3);'
     ' let e: list = list(); print(len(a), a[2], len(e));'
     ' push(e, "x"); print(len(e), e[0]); return 0; }',
     "3 3 0\n1 x"),
    ("map_grow_past_inline",
     'fn main() -> int { var m: map = map(); var i: int = 0;'
     ' while (i < 50) { set(m, "k" + str(i), i * 2); i = i + 1; }'
     ' set(m, "k7", -7);'
     ' print(len(m), m["k0"], m["k7"], m["k49"], has(m, "k50"));'
     ' print(len(keys(m))); return 0; }',
     "50 0 -7 98 false\n50"),
    ("map_literal",
     'fn main() -> int { var m: map = {"a": 1, "b": 2};'
     ' set(m, "c", 3); set(m, "a", 10);'
     ' print(len(m), m["a"] + m["b"] + m["c"]); return 0; }',
     "3 15"),
    ("cycle_through_fused",
     'type Node { v: int; next: any; }'
     'fn main() -> int { var a: Node = Node(1, nil);'
     ' var b: Node = Node(2, a); a.next = b;'
     ' var xs: list = list(a, b); push(xs, xs);'
     ' gc(); print(a.next.v, b.next.v, len(xs), xs[2][0].v);'
     ' return 0; }',
     "2 1 3 1"),
    ("gc_survival_and_reclaim",
     'type P { x: int; tag: str; }'
     'fn main() -> int { var keep: list = list(); var i: int = 0;'
     ' while (i < 2000) { push(keep, P(i, "k" + str(i % 10)));'
     ' i = i + 1; }'
     ' i = 0; var junk: int = 0;'
     ' while (i < 50000) { let m: map = map();'
     ' set(m, "a", i); set(m, "b", list(i, i + 1));'
     ' junk = junk + m["a"]; i = i + 1; }'
     ' let before: num = memory_used(); gc();'
     ' print(memory_used() < before, memory_used() > 0);'
     ' var s: int = 0; i = 0;'
     ' while (i < len(keep)) { s = s + keep[i].x; i = i + 1; }'
     ' print(s, junk > 0, keep[1999].tag); return 0; }',
     "true true\n1999000 true k9"),
    ("nested_fused",
     'fn main() -> int { var rows: list = list(); var i: int = 0;'
     ' while (i < 20) { var m: map = map();'
     ' set(m, "xs", list(i, i + 1, i + 2, i + 3, i + 4));'
     ' push(rows, m); i = i + 1; }'
     ' gc(); print(rows[19]["xs"][4], rows[0]["xs"][0]);'
     ' return 0; }',
     "23 0"),
    ("string_churn_deterministic",
     'fn main() -> int { var s: int = 0; var i: int = 0;'
     ' while (i < 20000) { let t: str = "key-" + str(i % 100);'
     ' if (slice(t, 0, 4) == "key-") { s = s + len(t); }'
     ' i = i + 1; } print(s); return 0; }',
     "118000"),
]


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="leve2_test_") as td:
        tmp = pathlib.Path(td)
        nod3c = tmp / "nod3c"
        subprocess.run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                        "-Werror", "-I", str(ROOT / "include"),
                        str(ROOT / "src/nod3c.c"), "-lm",
                        "-o", str(nod3c)], check=True, env=ENV)
        for name, src, expected in CASES:
            n3 = tmp / (name + ".n3"); c = tmp / (name + ".c")
            exe = tmp / name
            n3.write_text(src, encoding="utf-8")
            subprocess.run([str(nod3c), "--general", str(n3), str(c)],
                           check=True, env=ENV, capture_output=True)
            cmd = ["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
                   "-Werror", "-I", str(ROOT / "include"), str(c),
                   "-lm", "-ldl", "-o", str(exe)]
            if ASAN:
                cmd[1:1] = ["-fsanitize=address,undefined",
                            "-fno-sanitize-recover=all", "-g"]
            subprocess.run(cmd, check=True, env=ENV)
            # twice: determinism
            for _ in range(2):
                p = subprocess.run([str(exe)], env=ENV, text=True,
                                   capture_output=True, timeout=60)
                assert p.returncode == 0, (name, p.returncode, p.stderr)
                assert p.stdout.strip() == expected, \
                    (name, p.stdout, expected)
    print(f"leve_locality: {len(CASES)}/{len(CASES)} PASS"
          f"{' (ASan+UBSan)' if ASAN else ''}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
