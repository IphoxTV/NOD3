#!/usr/bin/env python3
"""Probe errori comuni LLM/umani: check (compile) su casi piccoli."""
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
TMP = Path("/tmp/maturita3_b_probe.n3")
ENV = dict(os.environ, NOD3_HOME=str(ROOT))

# nome -> sorgente (script mode salvo indicazione)
CASI = {
    "elif": "let x = 1;\nif (x == 1) { print(1); } elif (x == 2) { print(2); }\n",
    "def": "def f(x):\n    return x\n",
    "None": "let x = None;\nprint(x);\n",
    "True": "let x = True;\nprint(x);\n",
    "fstring": "let x = 1;\nprint(f\"x={x}\");\n",
    "single_quote": "let x = 'ciao';\nprint(x);\n",
    "ternary": "let x = true ? 1 : 2;\nprint(x);\n",
    "plusplus": "var x = 1;\nx++;\nprint(x);\n",
    "append_method": "let xs = [1];\nxs.append(2);\nprint(xs);\n",
    "upper_method": "let s = \"ciao\";\nprint(s.upper());\n",
    "strip_method": "let s = \" ciao \";\nprint(s.strip());\n",
    "split_method": "let s = \"a,b\";\nprint(s.split(\",\"));\n",
    "dict_get": "let m = {\"a\": 1};\nprint(m.get(\"a\"));\n",
    "keys_method": "let m = {\"a\": 1};\nprint(m.keys());\n",
    "int_conv": "let x = int(\"42\");\nprint(x);\n",
    "float_conv": "let x = float(\"1.5\");\nprint(x);\n",
    "str_method_len": "let s = \"ciao\";\nprint(s.len());\n",
    "range_1arg": "for i in range(5) { print(i); }\n",
    "range_3arg": "for i in range(0, 10, 2) { print(i); }\n",
    "print_no_parens": "print \"ciao\";\n",
    "missing_semi": "let x = 1\nprint(x);\n",
    "missing_braces": "if (true) print(1);\n",
    "lambda_python": "let f = lambda x: x + 1;\nprint(f(1));\n",
    "arrow_fn": "let f = (x) => x + 1;\nprint(f(1));\n",
    "switch": "let x = 1;\nswitch (x) { case 1: print(1); }\n",
    "const": "const x = 1;\nprint(x);\n",
    "var_no_init": "var x;\nx = 1;\nprint(x);\n",
    "tuple": "let t = (1, 2);\nprint(t);\n",
    "set_literal": "let s = {1, 2};\nprint(s);\n",
    "slice_syntax": "let xs = [1, 2, 3];\nprint(xs[0:2]);\n",
    "str_times": "print(\"ab\" * 3);\n",
    "list_plus": "print([1] + [2]);\n",
    "unquoted_keys": "let m = {a: 1};\nprint(m);\n",
    "trailing_comma_list": "let xs = [1, 2,];\nprint(xs);\n",
    "trailing_comma_map": "let m = {\"a\": 1,};\nprint(m);\n",
    "multiline_string": "let s = \"riga1\nriga2\";\nprint(s);\n",
    "unicode_escape": "let s = \"\\u00e8\";\nprint(s);\n",
    "interpolation": "let x = 1;\nprint(\"x=${x}\");\n",
    "chained_cmp": "let x = 2;\nprint(1 < x < 3);\n",
    "assign_expr": "var x = 0;\nif ((x = 1) == 1) { print(x); }\n",
    "default_param": "fn f(x = 1) { return x; }\nprint(f());\n",
    "varargs": "fn f(...xs) { return xs; }\nprint(f(1));\n",
    "class": "class Foo { }\n",
    "try_catch": "try { print(1); } catch (e) { print(e); }\n",
    "import_os": "import os;\nprint(1);\n",
    "from_import": "from idiom import words;\nprint(words(\"a b\"));\n",
    "import_std_dot": "import std.json;\nprint(1);\n",
    "shadow_builtin": "fn print(x) { return x; }\nprint(1);\n",
    "redeclare": "let x = 1;\nlet x = 2;\nprint(x);\n",
    "use_before": "print(x);\nlet x = 1;\n",
    "typo_var": "let totale = 1;\nprint(total);\n",
    "typo_fn": "prnt(1);\n",
    "wrong_arity_builtin": "print(len(\"a\", \"b\"));\n",
    "wrong_arity_user": "fn f(a, b) { return a; }\nprint(f(1));\n",
    "record_field_typo": "type P { name: str; }\nlet p = P(\"a\");\nprint(p.nme);\n",
    "map_key_typo": "let m = {\"nome\": \"a\"};\nprint(m[\"nomee\"]);\n",
    "break_outside": "break;\n",
    "main_params": "fn main(argv) { return 0; }\n",
    "duplicate_fn": "fn f() { return 1; }\nfn f() { return 2; }\nprint(f());\n",
    "reserved_app": "let app = 1;\nprint(app);\n",
    "reserved_port": "let port = 8080;\nprint(port);\n",
    "reserved_clock": "let clock = 1;\nprint(clock);\n",
    "reserved_in": "let inn = 1;\nlet in = 2;\nprint(in);\n",
    "builtin_var_exp": "let exp = 1;\nprint(exp);\n",
    "builtin_var_len": "let len = 1;\nprint(len);\n",
    "hex_literal": "print(0x10);\n",
    "underscore_num": "print(1_000);\n",
    "leading_zero": "print(012);\n",
    "long_string": "let s = \"" + "a" * 1100 + "\";\nprint(len(s));\n",
    "long_ident": "let " + "a" * 70 + " = 1;\nprint(1);\n",
    "let_reassign": "let x = 1;\nx = 2;\nprint(x);\n",
    "param_reassign_ok": "fn f(x) { x = 2; return x; }\nprint(f(1));\n",
    "if_int_cond": "if (1) { print(1); }\n",
    "for_map": "let m = {\"a\": 1};\nfor k in m { print(k); }\n",
    "for_string": "for c in \"abc\" { print(c); }\n",
    "neg_index": "let xs = [1, 2];\nprint(xs[-1]);\n",
    "div_zero": "print(1 / 0);\n",
    "mod_zero": "print(1 % 0);\n",
    "sqrt_neg": "print(sqrt(-1));\n",
    "index_oob": "let xs = [1];\nprint(xs[5]);\n",
    "plus_type": "print(1 + \"a\");\n",
    "str_plus_num": "print(\"n=\" + 42);\n",
    "eq_list": "print([1] == [1]);\n",
    "eq_int_bool": "print(1 == true);\n",
    "sort_no_import": "print(sort_num([2, 1]));\n",
    "upper_no_import": "print(upper(\"ciao\"));\n",
    "json_no_import": "print(parse_json(\"{}\"));\n",
    "idiom_result_ok": "import idiom;\nprint(result_ok(1));\n",
    "web_names_from_spec": "import web;\nlet w = web_app();\nprint(web_json(200, {\"a\": 1}));\n",
    "capability_web_network_only":
        "import web;\ncapabilities network;\nfn main() { let w = web_app(); return 0; }\n",
    "capability_json_none":
        "import json;\ncapabilities;\nfn main() { print(parse_json(\"{}\")[\"ok\"]); return 0; }\n",
    "capability_dead_import":
        "import fs;\ncapabilities;\nfn main() { print(1); return 0; }\n",
    "import_alias_and_plain":
        "import idiom;\nimport idiom as I;\nprint(words(\"a b\"), I.words(\"c d\"));\n",
    "import_same_twice": "import idiom;\nimport idiom;\nprint(words(\"a\"));\n",
    "transitive_names": "import web;\nprint(parse_json(\"{}\")[\"ok\"]);\n",
    "fn_value_arity": "let f = fn(x) { return x; };\nprint(f(1, 2));\n",
    "record_ctor_arity": "type P { name: str; hp: num; }\nlet p = P(\"a\");\nprint(p);\n",
    "record_ctor_type": "type P { name: str; hp: num; }\nlet p = P(\"a\", \"x\");\nprint(p);\n",
    "annotation_mismatch": "let x: str = 1;\nprint(x);\n",
    "int_annotation_float": "let x: int = 1.5;\nprint(x);\n",
    "return_type_mismatch": "fn f() -> str { return 1; }\nprint(f());\n",
}


def main():
    esiti = {}
    for nome, src in CASI.items():
        TMP.write_text(src)
        r = subprocess.run([str(ROOT / "build_general/nod3c"), "--check",
                            str(TMP)], capture_output=True, text=True,
                           env=ENV, timeout=30)
        msg = (r.stderr or r.stdout).strip().splitlines()
        esiti[nome] = {"rc": r.returncode,
                       "msg": msg[0] if msg else ""}
        print(f"{nome:32} rc={r.returncode} {esiti[nome]['msg'][:150]}")
    out = Path(__file__).with_name("errori.json")
    out.write_text(json.dumps(esiti, indent=2, ensure_ascii=False))
    ok = [n for n, e in esiti.items() if e["rc"] == 0]
    print(f"\n{len(esiti)} casi, check OK: {len(ok)} {ok}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
