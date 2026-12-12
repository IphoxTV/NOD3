#!/usr/bin/env python3
"""Regressione blocco cinque-a: idiom CLI/fs/json/task + scenari.

Programmi campione riscritti (rotatore/guardiano) confrontati col
gemello Python sugli stessi scenari di bench/maturita3_b/misura_b.py
(solo cli+guardiano), piu' un programma di assert sugli idiom nuovi.
"""
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BASE = ROOT / "bench/maturita3_b"
LAV = BASE / "lavoro"
ENV = dict(os.environ, NOD3_HOME=str(ROOT), CINQUE_A_ENV="da-env")
falliti = []


def check(nome, cond, dettaglio=""):
    print(("OK  " if cond else "FAIL"), nome,
          "" if cond else str(dettaglio)[:400])
    if not cond:
        falliti.append(nome)


def esegui(cmd, env=None):
    e = dict(ENV)
    if env:
        e.update(env)
    r = subprocess.run(cmd, capture_output=True, text=True, cwd=ROOT, env=e)
    return r.returncode, r.stdout, r.stderr


PROGRAMMA = r'''
import cli;
import fs;
import idiom;
import json;
import task;
capabilities file_read, file_write, env, process;

fn spec_demo() {
    return [["dir", "str", env_or("CINQUE_A_ENV", "."), "cartella"],
            ["keep", "int", nil, "quanti", 0],
            ["ratio", "num", 1.5, "rapporto"],
            ["json", "flag", false, "output JSON"]];
}

fn main() {
    # cli_spec: tipi, default, flag, positional, env default
    let ok = cli_spec(["--keep", "3", "--json", "file.txt"], spec_demo());
    assert(ok["ok"]);
    assert(ok["value"]["dir"] == "da-env");
    assert(ok["value"]["keep"] == 3);
    assert(ok["value"]["ratio"] == 1.5);
    assert(ok["value"]["json"] == true);
    assert(ok["value"]["positional"][0] == "file.txt");
    let num = cli_spec(["--keep=1", "--ratio", "-2.5e2"], spec_demo());
    assert(num["ok"] and num["value"]["ratio"] == -250);
    # errori definiti, mai crash
    assert(cli_spec([], spec_demo())["error"] == "missing_option:--keep");
    assert(cli_spec(["--keep", "x"], spec_demo())["error"] ==
           "invalid_value:--keep");
    assert(cli_spec(["--keep", "-1"], spec_demo())["error"] ==
           "invalid_value:--keep");
    assert(cli_spec(["--keep", "1", "--ratio", "1.2.3"],
                    spec_demo())["error"] == "invalid_value:--ratio");
    assert(cli_spec(["--boh"], spec_demo())["error"] ==
           "unknown_option:--boh");
    assert(cli_spec(["--keep"], spec_demo())["error"] ==
           "missing_value:--keep");
    assert(cli_spec(["--json=1", "--keep", "1"], spec_demo())["error"] ==
           "unexpected_value:--json");
    assert(cli_spec([], [["x", "boh", 1, "d"]])["error"] ==
           "invalid_spec");
    assert(cli_spec([], [["positional", "str", "", "d"]])["error"] ==
           "invalid_spec");
    assert(cli_spec([], [["x", "int", "non-num", "d"]])["error"] ==
           "invalid_spec");
    assert(cli_spec([], [["x", "str", "", "d"],
                         ["x", "str", "", "d"]])["error"] ==
           "invalid_spec");
    assert(cli_spec([], ["non-lista"])["error"] == "invalid_spec");
    assert(cli_spec([], [["x", "flag", nil, "d"]])["error"] ==
           "invalid_spec");
    # cli_usage dalla stessa tabella
    let uso = cli_usage("prog", spec_demo());
    assert(contains(uso, "Usage: prog [options]"));
    assert(contains(uso, "--keep <value>"));
    assert(contains(uso, "--json"));
    # env_or / arg_at / exit_code
    assert(env_or("CINQUE_A_ASSENTE_XYZ", "def") == "def");
    assert(arg_at(0, "def") == "ARG0");
    assert(arg_at(9, "def") == "def");
    assert(exit_code(-3) == 1 and exit_code(300) == 255 and
           exit_code(7) == 7);
    # diff_keys / sort_desc_by stabile sui pari
    let d = diff_keys({"a": 1, "b": 2, "c": 3}, {"b": 2, "c": 9, "e": 5});
    assert(join(d, ",") == "a,c,e");
    let righe = [{"n": "b", "m": 5}, {"n": "a", "m": 5},
                 {"n": "c", "m": 9}];
    let ord = sort_desc_by(sort_by(righe, fn(f) { return f["n"]; }),
                           fn(f) { return f["m"]; });
    assert(ord[0]["n"] == "c" and ord[1]["n"] == "a" and
           ord[2]["n"] == "b");
    # fs_files / fs_snapshot su albero vero (arg 1 = dir)
    let dir = arg_at(1, ".");
    let tutti = fs_files(dir, "*.txt", true, 0);
    assert(tutti["ok"] and len(tutti["value"]) == 3);
    assert(tutti["value"][0]["name"] == "a.txt");
    assert(tutti["value"][2]["name"] == "sub/c.txt");
    let grandi = fs_files(dir, "*.txt", true, 3);
    assert(len(grandi["value"]) == 2);
    let piatti = fs_files(dir, "*.txt", false, 0);
    assert(len(piatti["value"]) == 2);
    assert(not fs_files(dir + "/manca", "*", true, 0)["ok"]);
    let snap = fs_snapshot(dir, "*.txt");
    assert(snap["ok"] and has(snap["value"], "sub/c.txt"));
    # json file atomico: round-trip ed errori
    let stato = dir + "/stato.json";
    assert(write_json_atomic(stato, {"x": [1, 2]})["ok"]);
    let letto = read_json_file(stato);
    assert(letto["ok"] and letto["value"]["x"][1] == 2);
    assert(not read_json_file(dir + "/manca.json")["ok"]);
    # processi: run_out appiattito, run_retry con callback
    let echo = run_out(["echo", "ciao"], 5000);
    assert(echo["ok"] and echo["exit"] == 0 and echo["out"] == "ciao");
    let no = run_out(["comando-che-non-esiste-xyz"], 5000);
    assert(not no["ok"] and no["exit"] == 1 and no["out"] == "");
    var tentativi = 0;
    let ultimo = run_retry(["false"], 5000, 3, fn(i, r) {
        tentativi = i;
        return r["exit"] == 0;
    });
    assert(ultimo == 1 and tentativi == 3);
    let primo = run_retry(["true"], 5000, 3, fn(i, r) {
        return r["exit"] == 0;
    });
    assert(primo == 0);
    # claim_lock: seconda claim stesso processo rifiutata
    assert(claim_lock(dir + "/prova.lock", "lock:"));
    assert(not claim_lock(dir + "/prova.lock", "lock:"));
    # run_watch: cicli completi + heartbeat, stop anticipato
    var visti = [];
    let w = run_watch(3, 30, fn(ciclo) {
        push(visti, ciclo);
        return true;
    });
    assert(w["ok"] and w["value"]["cycles"] == 3);
    assert(w["value"]["tick"] >= 1);
    assert(join_str(visti, ",") == "1,2,3");
    let w2 = run_watch(5, 0, fn(ciclo) { return ciclo < 2; });
    assert(w2["ok"] and w2["value"]["cycles"] == 2);
    let w3 = run_watch(4, 0, fn(ciclo) { return true; });
    assert(w3["ok"] and w3["value"]["cycles"] == 4);
    let w0 = run_watch(0, 0, fn(ciclo) { return true; });
    assert(w0["ok"] and w0["value"]["cycles"] == 0);
    print("idiom ok");
    return 0;
}
'''

CLI_MAIN = r'''
import cli;
fn cmd_a(o) { print("a", o["n"], join(o["positional"], ",")); return 0; }
fn main() {
    return cli_main(args(), "prog",
        [["a", [["n", "int", 1, "numero"]], cmd_a]], nil);
}
'''


def test_idiom():
    with tempfile.TemporaryDirectory() as td:
        d = Path(td)
        (d / "sub").mkdir()
        (d / "a.txt").write_text("aaa\n")
        (d / "b.txt").write_text("b\n")
        (d / "sub" / "c.txt").write_text("cccc\n")
        (d / "d.log").write_text("log\n")
        prog = d / "idiom.n3"
        prog.write_text(PROGRAMMA)
        rc, out, err = esegui([sys.executable, "tools/nod3.py", "run",
                               str(prog), "ARG0", str(d)])
        check("idiom assert", rc == 0 and "idiom ok" in out,
              (rc, out, err))
        prog2 = d / "main.n3"
        prog2.write_text(CLI_MAIN)
        casi = [
            (["a", "--n", "4", "x"], 0, "a 4 x\n"),
            (["a", "-h"], 0, "Usage: prog a [options]\n"
                             "  --n <value>  numero\n"),
            (["help"], 0, "usage: prog <a|help> [options]\n"
                          "Usage: prog a [options]\n"
                          "  --n <value>  numero\n"),
            ([], 0, "usage: prog <a|help> [options]\n"
                    "Usage: prog a [options]\n"
                    "  --n <value>  numero\n"),
            (["boh"], 2, "error: unknown command: boh\n"),
            (["a", "--n", "x"], 2, "error: invalid_value:--n\n"),
        ]
        for argv, atteso_rc, atteso_out in casi:
            rc, out, err = esegui([sys.executable, "tools/nod3.py", "run",
                                   str(prog2)] + argv)
            check(f"cli_main {argv}", rc == atteso_rc and out == atteso_out,
                  (rc, out, err))


def reset_logs():
    d = LAV / "logs"
    d.mkdir(parents=True, exist_ok=True)
    for f in d.iterdir():
        f.unlink()
    (d / "a.log").write_text("aaa\n")
    (d / "b.log").write_text("bbbbbbbb\n")
    (d / "c.txt").write_text("x\n")
    os.utime(d / "a.log", (1796119200, 1796119200))
    os.utime(d / "b.log", (1796896800, 1796896800))
    os.utime(d / "c.txt", (1797099774, 1797099774))


def scenari():
    LAV.mkdir(parents=True, exist_ok=True)
    prefissi = {}
    for nome, n3, py in (("rotatore", "cli/rotatore.n3",
                           "python/rotatore.py"),
                          ("guardiano", "auto/guardiano.n3",
                           "python/guardiano.py")):
        rc, out, err = esegui([sys.executable, "tools/nod3.py", "build",
                               f"bench/maturita3_b/{n3}", "-o",
                               f"bench/maturita3_b/lavoro/{nome}"])
        check(f"build {nome}", rc == 0, (out, err))
        prefissi[nome] = {"nod3": [str(LAV / nome)],
                          "python": [sys.executable,
                                     f"bench/maturita3_b/{py}"]}
    casi = [
        ("cli aiuto", ["aiuto"], True),
        ("cli scan", ["scan", "--dir", "bench/maturita3_b/lavoro/logs",
                      "--pattern", "*.log"], True),
        ("cli scan json", ["scan", "--dir",
                           "bench/maturita3_b/lavoro/logs", "--json"], True),
        ("cli scan min-size", ["scan", "--dir",
                               "bench/maturita3_b/lavoro/logs",
                               "--min-size", "5"], True),
        ("cli prune dry", ["prune", "--dir",
                           "bench/maturita3_b/lavoro/logs",
                           "--pattern", "*.log", "--keep", "1"], True),
        ("cli scan recursive", ["scan", "--dir",
                                "bench/maturita3_b/lavoro/logs",
                                "--pattern", "*.log", "--recursive"], True),
        ("cli run echo", ["run", "--", "echo", "ciao mondo"], True),
        ("cli run fail retry", ["run", "--retries", "2", "--", "false"],
         True),
        ("cli comando ignoto exit", ["boh"], False),
        ("cli scan dir mancante exit", ["scan", "--dir", "/inesistente-xyz"],
         False),
        ("cli opzione ignota exit", ["scan", "--boh", "1"], False),
        ("cli keep mancante exit",
         ["prune", "--dir", "bench/maturita3_b/lavoro/logs"], False),
        ("cli min-size invalido exit",
         ["scan", "--min-size", "-1"], False),
    ]
    for nome, args, confronta_out in casi:
        esiti = {}
        for lang, prefisso in prefissi["rotatore"].items():
            reset_logs()
            rc, out, err = esegui(prefisso + args)
            # aiuto: testi diversi per design (argparse vs cli_main),
            # si confronta solo exit; gli altri output devono coincidere
            esiti[lang] = (rc, out) if confronta_out and nome != "cli aiuto" \
                else (rc,)
        check(nome, esiti["nod3"] == esiti["python"], esiti)
    esiti = {}
    for lang, prefisso in prefissi["rotatore"].items():
        reset_logs()
        rc, out, err = esegui(prefisso + [
            "prune", "--dir", "bench/maturita3_b/lavoro/logs",
            "--pattern", "*.log", "--keep", "1", "--yes"])
        restanti = sorted(f.name for f in (LAV / "logs").iterdir())
        esiti[lang] = (rc, out, restanti)
    check("cli prune yes", esiti["nod3"] == esiti["python"], esiti)
    esiti = {}
    for lang, prefisso in prefissi["rotatore"].items():
        reset_logs()
        rc, out, err = esegui(
            prefisso + ["scan", "--pattern", "*.log"],
            env={"ROTATORE_DIR": "bench/maturita3_b/lavoro/logs"})
        esiti[lang] = (rc, out)
    check("cli env dir", esiti["nod3"] == esiti["python"], esiti)
    # guardiano: due giri, tick normalizzato come in misura_b
    watch = LAV / "watch"
    watch.mkdir(parents=True, exist_ok=True)
    (watch / "x.txt").write_text("uno\n")
    cfg = {"dir": "bench/maturita3_b/lavoro/watch", "pattern": "*.txt",
           "cmd": ["echo", "ricostruito"], "cicli": 3,
           "intervallo_ms": 100, "timeout_ms": 5000,
           "stato": "bench/maturita3_b/lavoro/guardiano_stato.json"}
    (LAV / "guardiano.json").write_text(json.dumps(cfg))
    for giro in (1, 2):
        esiti = {}
        for lang, prefisso in prefissi["guardiano"].items():
            if giro == 1:
                for f in ("guardiano_stato.json",
                          "guardiano_stato.json.lock"):
                    (LAV / f).unlink(missing_ok=True)
            rc, out, err = esegui(
                prefisso + ["bench/maturita3_b/lavoro/guardiano.json"])
            stato = json.loads((LAV / "guardiano_stato.json").read_text())
            esiti[lang] = (rc, re.sub(r"tick \d+", "tick N", out), stato)
            (LAV / "guardiano_stato.json.lock").unlink(missing_ok=True)
        check(f"guardiano giro {giro}",
              esiti["nod3"] == esiti["python"], esiti)


def test_spec_probe():
    # programmi nuovi scritti solo dalla LLM_SPEC ridietata
    with tempfile.TemporaryDirectory() as td:
        d = Path(td)
        (d / "sub").mkdir()
        (d / "a.txt").write_text("aaa\n")
        (d / "sub" / "b.txt").write_text("b\n")
        for prog in ("spec_probe_cli", "spec_probe_auto",
                     "spec_probe_dati"):
            rc, out, err = esegui([sys.executable, "tools/nod3.py",
                                   "check", f"bench/cinque_a/{prog}.n3"])
            check(f"spec check {prog}", rc == 0, (out, err))
        rc, out, err = esegui([sys.executable, "tools/nod3.py", "run",
                               "bench/cinque_a/spec_probe_cli.n3",
                               "lista", "--dir", str(d)])
        check("spec cli", rc == 0 and out == "a.txt 4\nsub/b.txt 2\n"
              "totale 6\n", (rc, out, err))
        rc, out, err = esegui([sys.executable, "tools/nod3.py", "run",
                               "bench/cinque_a/spec_probe_auto.n3",
                               str(d)])
        check("spec auto giro1", rc == 0 and out ==
              "ciclo 1 a.txt,sub/b.txt\nciclo 2 invariato\ncicli 2\n",
              (rc, out, err))
        rc, out, err = esegui([sys.executable, "tools/nod3.py", "run",
                               "bench/cinque_a/spec_probe_auto.n3",
                               str(d)])
        check("spec auto giro2", rc == 0 and out ==
              "ciclo 1 invariato\nciclo 2 invariato\ncicli 2\n",
              (rc, out, err))
        rc, out, err = esegui([sys.executable, "tools/nod3.py", "run",
                               "bench/cinque_a/spec_probe_dati.n3"])
        check("spec dati", rc == 0 and out ==
              "ana 5 2\nbob 5 1\nred=2\n", (rc, out, err))


def main():
    test_idiom()
    test_spec_probe()
    scenari()
    print(f"falliti {len(falliti)} {falliti}")
    return 1 if falliti else 0


if __name__ == "__main__":
    sys.exit(main())
