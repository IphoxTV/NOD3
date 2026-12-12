#!/usr/bin/env python3
"""Maturita2 blocco D: capability transitive/cwd, typo chiave mappa.

- Capability: un effetto in codice importato ma irraggiungibile da
  main/script non forza ad allargare la dichiarazione; un effetto
  raggiungibile (diretto, transitivo, callback, closure, alias)
  resta errore compile se main/intent non lo dichiara. Un modulo
  importato non puo' dichiarare capabilities/intent/native.
- Root ancorate "./data": relative alla directory del sorgente
  principale, non alla cwd; root piane restano cwd-relative.
- Typo chiave: lettura near-miss su mappa a chiavi staticamente
  chiuse (literal, result-map try_*/std, schema_validate) e'
  errore --check con did-you-mean e repair; chiave assente lontana
  resta probe nil legale; runtime assente = nil, has() distingue.

Run from repo root: python3 bench/maturita2/test_d.py
Builds nod3c from src/ into a temp dir; no repo files written.
"""
from __future__ import annotations
import os, pathlib, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
CC = os.environ.get("CC", "gcc")
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
passed = failed = 0


def run(cmd, cwd=None):
    return subprocess.run([str(c) for c in cmd], cwd=cwd, env=ENV,
                          text=True, capture_output=True, timeout=180)


class Harness:
    def __init__(self, tmp: pathlib.Path):
        self.tmp = tmp
        self.nod3c = tmp / "nod3c"
        p = run([CC, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                 "-I" + str(ROOT / "include"), ROOT / "src/nod3c.c",
                 "-lm", "-ldl", "-o", self.nod3c])
        assert p.returncode == 0, p.stderr
        self.seq = 0

    def case_dir(self, files: dict) -> pathlib.Path:
        self.seq += 1
        d = self.tmp / f"case{self.seq}"
        for name, content in files.items():
            f = d / name
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_text(content)
        return d

    def check(self, name, files, ok=True, needle=None, main="main.n3"):
        global passed, failed
        d = self.case_dir(files)
        p = run([self.nod3c, "--check", d / main], cwd=d)
        good = (p.returncode == 0) == ok
        if needle:
            good = good and needle in (p.stderr + p.stdout)
        if good:
            passed += 1
            print(f"PASS {name}")
        else:
            failed += 1
            print(f"FAIL {name}: rc={p.returncode} want_ok={ok} "
                  f"needle={needle!r} err={p.stderr[-400:]!r}")
        return d

    def run_prog(self, name, files, expected, cwd_sub=None,
                 main="main.n3"):
        global passed, failed
        d = self.case_dir(files)
        out_c = d / "prog.c"
        p = run([self.nod3c, "--general", d / main, out_c], cwd=d)
        if p.returncode != 0:
            failed += 1
            print(f"FAIL {name}: compile rc={p.returncode} "
                  f"err={p.stderr[-400:]!r}")
            return d
        exe = d / "prog"
        p = run([CC, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                 "-I" + str(ROOT / "include"), out_c, "-lm", "-ldl",
                 "-o", exe], cwd=d)
        if p.returncode != 0:
            failed += 1
            print(f"FAIL {name}: cc err={p.stderr[-400:]!r}")
            return d
        cwd = d / cwd_sub if cwd_sub else d
        cwd.mkdir(parents=True, exist_ok=True)
        p = run([exe], cwd=cwd)
        if p.returncode == 0 and p.stdout == expected:
            passed += 1
            print(f"PASS {name}")
        else:
            failed += 1
            print(f"FAIL {name}: rc={p.returncode} out={p.stdout!r} "
                  f"want={expected!r} err={p.stderr[-400:]!r}")
        return d


EVIL = ('fn scrivi() { return try_write_text("data/x.txt", "x"); }\n'
        'fn leggi() { return try_read_text("data/a.txt"); }\n')


def main():
    with tempfile.TemporaryDirectory() as td:
        h = Harness(pathlib.Path(td))

        # ---- capability: dead imported code does not widen ----
        h.run_prog("json-readonly-no-file-write", {"main.n3": """
import json;
capabilities file_read "data";
fn main() {
    let r = parse_json("{\\"a\\": 1}");
    print(r["ok"], r["value"]["a"], r["error"]);
    return 0;
}
"""}, "true 1 nil\n")
        h.run_prog("dead-imported-write", {
            "evil.n3": EVIL,
            "main.n3": 'import "evil.n3";\n'
                       'capabilities file_read "data";\n'
                       'fn main() { print("ciao"); return 0; }\n',
        }, "ciao\n")
        h.check("dead-transitive-chain", {
            "evil.n3": EVIL,
            "mid.n3": 'import "evil.n3";\n'
                      'fn via() { return scrivi(); }\n',
            "main.n3": 'import "mid.n3";\n'
                       'capabilities file_read "data";\n'
                       'fn main() { print("ok"); return 0; }\n',
        })
        h.check("script-mode-dead-write", {
            "evil.n3": EVIL,
            "main.n3": 'import "evil.n3";\n'
                       'capabilities file_read "data";\n'
                       'print("script");\n',
        })

        # ---- capability: reachable imported effect still denied ----
        for name, main_src in [
            ("reachable-direct",
             'import "evil.n3";\ncapabilities file_read "data";\n'
             'fn main() { print(scrivi()["ok"]); return 0; }\n'),
            ("reachable-callback-value",
             'import "evil.n3";\ncapabilities file_read "data";\n'
             'fn chiama(f) { return f(); }\n'
             'fn main() { print(chiama(scrivi)["ok"]); return 0; }\n'),
            ("reachable-closure",
             'import "evil.n3";\ncapabilities file_read "data";\n'
             'fn main() { let g = fn() { return scrivi(); };\n'
             '            print(g()["ok"]); return 0; }\n'),
            ("reachable-alias",
             'import "evil.n3" as E;\ncapabilities file_read "data";\n'
             'fn main() { print(E.scrivi()["ok"]); return 0; }\n'),
            ("reachable-transitive",
             'import "mid.n3";\ncapabilities file_read "data";\n'
             'fn main() { print(via()["ok"]); return 0; }\n'),
        ]:
            files = {"evil.n3": EVIL, "main.n3": main_src,
                     "mid.n3": 'import "evil.n3";\n'
                               'fn via() { return scrivi(); }\n'}
            h.check(name, files, ok=False,
                    needle="capability not declared: file_write")
        h.check("alias-dead-passes", {
            "evil.n3": EVIL,
            "main.n3": 'import "evil.n3" as E;\n'
                       'capabilities file_read "data";\n'
                       'fn main() { print(E.leggi()["ok"]); return 0; }\n',
        })
        h.check("std-bytes-write-reachable-denied", {"main.n3": """
import bytes;
capabilities file_read "data";
fn main() { print(write_bytes_file("data/x.bin", list(1))["ok"]); return 0; }
"""}, ok=False, needle="capability not declared: file_write")
        h.check("no-main-library-stays-strict", {
            "evil.n3": EVIL,
            "main.n3": 'import "evil.n3";\n'
                       'capabilities file_read "data";\n'
                       'fn helper() { return 1; }\n',
        }, ok=False, needle="capability not declared: file_write")

        # ---- imported module cannot declare its own permissions ----
        for name, decl in [
            ("imported-capabilities-decl",
             'capabilities file_write "data";\n'),
            ("imported-intent-decl", 'intent agent;\n'),
        ]:
            h.check(name, {
                "mod.n3": decl + EVIL,
                "main.n3": 'import "mod.n3";\n'
                           'capabilities file_read "data";\n'
                           'fn main() { print(scrivi()["ok"]); return 0; }\n',
            }, ok=False, needle="main source file")
        h.check("imported-native-decl", {
            "mod.n3": 'native fn f(x: num) -> num from "m" '
                      'symbol "fabs";\n',
            "main.n3": 'import "mod.n3";\n'
                       'capabilities native;\n'
                       'fn main() { print(f(-1)); return 0; }\n',
        }, ok=False, needle="main source file")
        h.check("intent-dead-write-passes", {
            "evil.n3": EVIL,
            "main.n3": 'import "evil.n3";\nintent agent;\n'
                       'capabilities file_read "data";\n'
                       'fn main() { print("ok"); return 0; }\n',
        })
        h.check("intent-reachable-write-denied", {
            "evil.n3": EVIL,
            "main.n3": 'import "evil.n3";\nintent agent;\n'
                       'capabilities file_read "data";\n'
                       'fn main() { print(scrivi()["ok"]); return 0; }\n',
        }, ok=False, needle="capability not declared: file_write")

        # ---- anchored roots: source dir, not cwd ----
        anchor_src = """
capabilities file_read "./data", file_write "./data";
fn main() {
    let r = try_read_text("data/a.txt");
    print(r["ok"], r["value"]);
    print(try_write_text("./data/b.txt", "B")["ok"]);
    let dyn: str = "data/" + "a.txt";
    print(try_read_text(dyn)["value"]);
    print(try_read_text("../secret")["error"]);
    print(try_read_text("data/../a.txt")["error"]);
    print(try_read_text("/etc/passwd")["error"]);
    print(try_read_text("@/data/a.txt")["error"]);
    print(try_read_text("altro/a.txt")["error"]);
    return 0;
}
"""
        files = {"main.n3": anchor_src, "data/a.txt": "ROOT",
                 "sub/data/a.txt": "SUB"}
        expected = ("true ROOT\ntrue\nROOT\ncapability_denied\n"
                    "capability_denied\ncapability_denied\n"
                    "capability_denied\ncapability_denied\n")
        d = h.run_prog("anchored-from-source-dir", files, expected)
        assert (d / "data/b.txt").read_text() == "B"
        d = h.run_prog("anchored-from-other-cwd", files, expected,
                       cwd_sub="sub")
        assert (d / "data/b.txt").read_text() == "B"
        assert not (d / "sub/data/b.txt").exists()
        # legacy plain root keeps cwd meaning (documented contrast)
        h.run_prog("legacy-root-is-cwd-relative", {
            "main.n3": 'capabilities file_read "data";\n'
                       'fn main() { print(try_read_text("data/a.txt")["value"]);'
                       ' return 0; }\n',
            "data/a.txt": "ROOT", "sub/data/a.txt": "SUB",
        }, "SUB\n", cwd_sub="sub")
        h.check("anchored-duplicate-with-plain", {"main.n3":
            'capabilities file_read "./data", file_read "data";\n'
            'fn main() { return 0; }\n'},
            ok=False, needle="duplicate capability root")
        h.check("anchored-traversal-root-rejected", {"main.n3":
            'capabilities file_read "./../data";\n'
            'fn main() { return 0; }\n'}, ok=False)
        # agent mode: anchored read works, symlink escape denied
        d = h.case_dir({
            "main.n3": """
intent agent;
capabilities file_read "./data";
fn main() {
    print(try_read_text("data/a.txt")["value"]);
    print(try_read_text("data/link/secret.txt")["error"]);
    return 0;
}
""",
            "data/a.txt": "ROOT", "outside/secret.txt": "SECRET",
        })
        os.symlink(d / "outside", d / "data/link")
        out_c = d / "prog.c"
        p = run([h.nod3c, "--general", d / "main.n3", out_c], cwd=d)
        assert p.returncode == 0, p.stderr
        exe = d / "prog"
        p = run([CC, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                 "-I" + str(ROOT / "include"), out_c, "-lm", "-ldl",
                 "-o", exe], cwd=d)
        assert p.returncode == 0, p.stderr
        p = run([exe], cwd=d / "outside")
        global passed, failed
        if p.returncode == 0 and p.stdout == "ROOT\ncapability_denied\n":
            passed += 1
            print("PASS agent-anchored-symlink-escape-denied")
        else:
            failed += 1
            print(f"FAIL agent-anchored: rc={p.returncode} "
                  f"out={p.stdout!r} err={p.stderr[-300:]!r}")

        # ---- typo chiave: closed maps ----
        for name, src, needle in [
            ("typo-result-map", """
import json;
fn main() { let r = parse_json("{}"); print(r["errori"]); return 0; }
""", "did you mean 'error'"),
            ("typo-map-literal", """
fn main() { let m = {"nome": "Ana", "eta": 3}; print(m["nme"]); return 0; }
""", "did you mean 'nome'"),
            ("typo-get", """
fn main() { let m = {"nome": "Ana"}; print(get(m, "nme")); return 0; }
""", "unknown map key 'nme'"),
            ("typo-has-near-miss", """
fn main() { let r = try_read_text("x"); print(has(r, "errori")); return 0; }
""", "did you mean 'error'"),
            ("typo-direct-call-result", """
import json;
fn main() { print(parse_json("{}")["errori"]); return 0; }
""", "did you mean 'error'"),
            ("typo-schema-validate-summary", """
import schema;
fn main() {
    let v = schema_validate({"nome": "str"}, {"nome": "Ana"});
    print(v["errori"]);
    return 0;
}
""", "did you mean 'error'"),
            ("typo-schema-literal-key", """
fn main() { let s = {"nome": "str", "eta": "int"}; print(s["nme"]); return 0; }
""", "did you mean 'nome'"),
            ("typo-alias", """
fn main() { let m = {"nome": "Ana"}; let n = m; print(n["nme"]); return 0; }
""", "did you mean 'nome'"),
            ("typo-before-escape", """
fn helper(m) { set(m, "nme", 1); return m; }
fn main() { let m = {"nome": "Ana"}; print(m["nme"]); print(helper(m)); return 0; }
""", "did you mean 'nome'"),
            ("dot-on-map-literal", """
fn main() { let m = {"nome": "Ana"}; print(m.nome); return 0; }
""", 'use m["nome"]'),
            ("dot-on-result-map", """
fn main() { let r = try_read_text("x"); print(r.ok); return 0; }
""", 'use r["ok"]'),
            ("dot-on-annotated-map", """
fn f(m: map) { return m.nome; }
fn main() { print(f({"nome": "Ana"})); return 0; }
""", "field access '.nome' on map"),
            ("record-field-typo", """
type Cliente { nome: str; eta: int; }
fn main() { let c = Cliente("Ana", 3); print(c.nme); return 0; }
""", "unknown record field 'nme' on Cliente, did you mean 'nome'"),
            ("record-index-instead-of-field", """
type Cliente { nome: str; eta: int; }
fn main() { let c = Cliente("Ana", 3); print(c["nome"]); return 0; }
""", "did you mean c.nome"),
            ("record-field-assign-typo", """
type Cliente { nome: str; eta: int; }
fn main() { var c: Cliente = Cliente("Ana", 3); c.nme = "Bo"; return 0; }
""", "unknown record field 'nme'"),
        ]:
            h.check(name, {"main.n3": src}, ok=False, needle=needle)

        # ---- typo: legal probes and defined runtime ----
        h.run_prog("absent-key-nil-has-distinguishes", {"main.n3": """
fn main() {
    let m = {"nome": "Ana", "vuoto": nil};
    print(m["assente"], has(m, "assente"), has(m, "vuoto"), m["vuoto"]);
    print(has(m, "zzz"), get(m, "zzz"));
    return 0;
}
"""}, "nil false true nil\nfalse nil\n")
        h.run_prog("escaped-map-not-checked", {"main.n3": """
fn helper(m) { set(m, "nme", "Bo"); return m; }
fn main() {
    let m = {"nome": "Ana"};
    let n = helper(m);
    print(n["nme"], m["nme"]);
    return 0;
}
"""}, "Bo Bo\n")
        h.run_prog("dynamic-set-escapes", {"main.n3": """
fn main() {
    var m = {"nome": "Ana"};
    let k: str = "nme";
    set(m, k, "Bo");
    print(m["nme"]);
    return 0;
}
"""}, "Bo\n")
        h.run_prog("creating-near-key-is-legal", {"main.n3": """
fn main() {
    var m = {"error": "x"};
    m["errors"] = "y";
    print(m["error"], m["errors"]);
    return 0;
}
"""}, "x y\n")
        h.run_prog("schema-validate-ok-errors-keys", {"main.n3": """
import schema;
fn main() {
    let v = schema_validate({"nome": "str"}, {"nome": 3});
    print(v["ok"], v["error"], len(v["errors"]), len(v["repairs"]));
    return 0;
}
"""}, "false schema_invalid nome type:num 1 1\n")
        h.run_prog("record-ok", {"main.n3": """
type Cliente { nome: str; eta: int; }
fn main() { let c = Cliente("Ana", 3); print(c.nome, c.eta); return 0; }
"""}, "Ana 3\n")

    print(f"\n{passed} passed, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
