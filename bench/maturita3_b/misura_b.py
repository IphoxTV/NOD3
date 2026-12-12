#!/usr/bin/env python3
"""Confronto NOD3 vs Python dei 4 programmi Blocco B (stessi scenari)."""
import http.client
import json
import os
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BASE = ROOT / "bench/maturita3_b"
LAV = BASE / "lavoro"
PROGRAMMI = {
    "rotatore": ("cli/rotatore.n3", "python/rotatore.py"),
    "api_todo": ("web/api_todo.n3", "python/api_todo.py"),
    "etl_vendite": ("dati/etl_vendite.n3", "python/etl_vendite.py"),
    "guardiano": ("auto/guardiano.n3", "python/guardiano.py"),
}
risultati = {"scenari": [], "codice": {}}
fallimenti = []


def esegui(cmd, env=None):
    e = dict(os.environ)
    if env:
        e.update(env)
    t = time.perf_counter()
    r = subprocess.run(cmd, capture_output=True, text=True, cwd=ROOT, env=e)
    return r.returncode, r.stdout, r.stderr, time.perf_counter() - t


def confronta(nome, nod3, python, normalizza=None):
    n = normalizza(nod3) if normalizza else nod3
    p = normalizza(python) if normalizza else python
    ok = n == p
    risultati["scenari"].append(
        {"nome": nome, "ok": ok, "nod3": nod3, "python": python})
    print(("OK  " if ok else "DIFF"), nome)
    if not ok:
        fallimenti.append(nome)
        print("  NOD3:  ", nod3)
        print("  Python:", python)
    return ok


def conta(path):
    testo = path.read_text()
    return {"righe": len(testo.splitlines()),
            "byte": len(testo.encode()),
            "token": len(re.findall(r"\w+|[^\w\s]", testo))}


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


def scenari_cli(prefissi):
    casi = [
        ("cli scan", ["scan", "--dir", "bench/maturita3_b/lavoro/logs",
                      "--pattern", "*.log"]),
        ("cli scan json", ["scan", "--dir",
                           "bench/maturita3_b/lavoro/logs", "--json"]),
        ("cli scan min-size", ["scan", "--dir",
                               "bench/maturita3_b/lavoro/logs",
                               "--min-size", "5"]),
        ("cli prune dry", ["prune", "--dir",
                           "bench/maturita3_b/lavoro/logs",
                           "--pattern", "*.log", "--keep", "1"]),
        ("cli scan recursive", ["scan", "--dir",
                                "bench/maturita3_b/lavoro/logs",
                                "--pattern", "*.log", "--recursive"]),
        ("cli run echo", ["run", "--", "echo", "ciao mondo"]),
        ("cli run fail retry", ["run", "--retries", "2", "--", "false"]),
        ("cli comando ignoto exit", ["boh"]),
        ("cli scan dir mancante exit",
         ["scan", "--dir", "/inesistente-xyz"]),
        ("cli opzione ignota exit", ["scan", "--boh", "1"]),
    ]
    for nome, args in casi:
        esiti = {}
        for lang, prefisso in prefissi.items():
            reset_logs()
            rc, out, err, _ = esegui(prefisso + args)
            esiti[lang] = (rc, out) if "exit" not in nome else (rc,)
        confronta(nome, esiti["nod3"], esiti["python"])
    # prune --yes con effetto su file
    esiti = {}
    for lang, prefisso in prefissi.items():
        reset_logs()
        rc, out, err, _ = esegui(prefisso + [
            "prune", "--dir", "bench/maturita3_b/lavoro/logs",
            "--pattern", "*.log", "--keep", "1", "--yes"])
        restanti = sorted(f.name for f in (LAV / "logs").iterdir())
        esiti[lang] = (rc, out, restanti)
    confronta("cli prune yes", esiti["nod3"], esiti["python"])
    # env default dir
    esiti = {}
    for lang, prefisso in prefissi.items():
        reset_logs()
        rc, out, err, _ = esegui(
            prefisso + ["scan", "--pattern", "*.log"],
            env={"ROTATORE_DIR": "bench/maturita3_b/lavoro/logs"})
        esiti[lang] = (rc, out)
    confronta("cli env dir", esiti["nod3"], esiti["python"])


def scenari_etl(prefissi):
    esiti = {}
    for lang, prefisso in prefissi.items():
        for f in ("out.db", "export.json"):
            (LAV / f).unlink(missing_ok=True)
        rc, out, err, _ = esegui(prefisso + [
            "bench/maturita3_b/dati/input/vendite.csv",
            "bench/maturita3_b/dati/input/tassi.json",
            "bench/maturita3_b/dati/input/log.txt",
            "bench/maturita3_b/lavoro/out.db",
            "bench/maturita3_b/lavoro/export.json"])
        export = json.loads((LAV / "export.json").read_text())
        esiti[lang] = (rc, out, export)
    confronta("etl completo", esiti["nod3"], esiti["python"])
    esiti = {}
    for lang, prefisso in prefissi.items():
        rc, out, err, _ = esegui(prefisso + [
            "manca.csv", "bench/maturita3_b/dati/input/tassi.json",
            "bench/maturita3_b/dati/input/log.txt",
            "bench/maturita3_b/lavoro/out.db"])
        esiti[lang] = (rc,)
    confronta("etl input mancante exit", esiti["nod3"], esiti["python"])


def scenari_guardiano(prefissi):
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
        for lang, prefisso in prefissi.items():
            if giro == 1:
                for f in ("guardiano_stato.json",
                          "guardiano_stato.json.lock"):
                    (LAV / f).unlink(missing_ok=True)
            rc, out, err, _ = esegui(
                prefisso + ["bench/maturita3_b/lavoro/guardiano.json"])
            stato = json.loads(
                (LAV / "guardiano_stato.json").read_text())
            esiti[lang] = (rc, re.sub(r"tick \d+", "tick N", out), stato)
            # lock NOD3 residuo (flock rilasciato, file resta) va
            # rimosso per il gemello O_EXCL: differenza nel report
            (LAV / "guardiano_stato.json.lock").unlink(missing_ok=True)
        confronta(f"guardiano giro {giro}", esiti["nod3"], esiti["python"])


def client_web(porta):
    esiti = []
    cookie = None

    def req(method, path, body=None, ctype=None, cookie=None, extra=None):
        c = http.client.HTTPConnection("127.0.0.1", porta, timeout=5)
        h = {}
        if ctype:
            h["Content-Type"] = ctype
        if cookie:
            h["Cookie"] = cookie
        if extra:
            h.update(extra)
        c.request(method, path, body=body, headers=h)
        r = c.getresponse()
        data = r.read().decode()
        hd = dict(r.getheaders())
        c.close()
        esiti.append((method, path, r.status, hd.get("Content-Type"),
                      data, "Set-Cookie" in hd,
                      hd.get("Allow")))
        return hd

    req("GET", "/health")
    req("POST", "/todos", json.dumps({"title": "comprare latte"}),
        "application/json")
    req("POST", "/todos", json.dumps({"title": "  "}), "application/json")
    req("POST", "/todos", "{rotto", "application/json")
    req("GET", "/todos")
    req("PUT", "/todos/1", json.dumps({"done": True}), "application/json")
    req("GET", "/todos?done=true")
    req("GET", "/todos/99")
    hd = req("POST", "/login", "user=dario",
             "application/x-www-form-urlencoded")
    cookie = hd.get("Set-Cookie", "").split(";")[0]
    req("GET", "/me", cookie=cookie)
    req("GET", "/me")
    req("GET", "/pagina/%3Cscript%3E")
    req("DELETE", "/todos/1")
    req("GET", "/todos")
    req("POST", "/health")
    req("GET", "/inesistente")
    req("HEAD", "/health")
    req("GET", "/admin")
    req("GET", "/admin", extra={"Authorization": "Bearer segreto-admin"})
    return esiti


def scenari_web(prefissi):
    esiti = {}
    porta = 20000 + (os.getpid() % 20000)
    for i, (lang, prefisso) in enumerate(prefissi.items()):
        print("web", lang, porta, flush=True)
        proc = subprocess.Popen(prefisso + [str(porta), "19"],
                                cwd=ROOT, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, text=True)
        # attesa attiva: connessione a vuoto (non conta come
        # richiesta servita, verificato) finche' la porta risponde
        import socket
        if lang == "python":
            time.sleep(0.5)  # sonda vuota conterebbe come richiesta
        for _ in range(200 if lang == "nod3" else 0):
            if proc.poll() is not None:
                break
            try:
                with socket.create_connection(("127.0.0.1", porta),
                                              timeout=0.2):
                    break
            except OSError:
                time.sleep(0.05)
        try:
            risposte = client_web(porta)
        finally:
            out, err = proc.communicate(timeout=15)
        esiti[lang] = (proc.returncode, risposte, out.replace(str(porta), "PORTA"))
    confronta("web 19 richieste", esiti["nod3"], esiti["python"])


def main():
    LAV.mkdir(parents=True, exist_ok=True)
    prefissi = {}
    for nome, (n3, py) in PROGRAMMI.items():
        exe = LAV / nome
        t = time.perf_counter()
        rc, out, err, _ = esegui([sys.executable, "tools/nod3.py", "build",
                                  f"bench/maturita3_b/{n3}", "-o",
                                  f"bench/maturita3_b/lavoro/{nome}"])
        build_s = time.perf_counter() - t
        if rc != 0:
            print("BUILD FAIL", nome, out, err)
            return 1
        rc2, check_out, check_err, check_s = esegui(
            [sys.executable, "tools/nod3.py", "check",
             f"bench/maturita3_b/{n3}"])
        risultati["codice"][nome] = {
            "nod3": conta(BASE / n3), "python": conta(BASE / py),
            "build_s": round(build_s, 2), "check_s": round(check_s, 2),
            "check": check_out.strip(), "exe_byte": exe.stat().st_size}
        prefissi[nome] = {"nod3": [str(exe)],
                           "python": [sys.executable,
                                      f"bench/maturita3_b/{py}"]}
        print(nome, risultati["codice"][nome])
    scenari_cli(prefissi["rotatore"])
    scenari_etl(prefissi["etl_vendite"])
    scenari_guardiano(prefissi["guardiano"])
    scenari_web(prefissi["api_todo"])
    tot_n = sum(v["nod3"]["token"] for v in risultati["codice"].values())
    tot_p = sum(v["python"]["token"] for v in risultati["codice"].values())
    risultati["token_totali"] = {"nod3": tot_n, "python": tot_p,
                                 "rapporto": round(tot_n / tot_p, 3)}
    print("TOKEN", risultati["token_totali"])
    print(f"scenari {len(risultati['scenari'])} "
          f"falliti {len(fallimenti)} {fallimenti}")
    (BASE / "risultati.json").write_text(
        json.dumps(risultati, indent=2, ensure_ascii=False, default=str))
    return 1 if fallimenti else 0


if __name__ == "__main__":
    sys.exit(main())
