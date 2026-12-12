#!/usr/bin/env python3
"""Harness di confronto NOD3 vs Python per il gestionale.

Esegue la stessa sequenza di comandi con entrambe le implementazioni
(sugli stessi percorsi, in sequenza, resettando il lavoro), confronta
stdout byte a byte, codici di uscita e file prodotti, e misura tempi
e dimensioni del codice. Scrive risultati/misure.json e
risultati/scenari.txt. Da lanciare dalla radice del repo.
"""
import hashlib
import json
import re
import subprocess
import sys
import time
from pathlib import Path

RADICE = Path.cwd()
BASE = "bench/maturita"
STATO = f"{BASE}/lavoro/stato.json"
DATI = f"{BASE}/dati"

SCENARI = [
    ["aiuto"],
    [],
    ["autotest"],
    ["importa", "--prodotti", f"{DATI}/prodotti.csv",
     "--clienti", f"{DATI}/clienti.json",
     "--ordini", f"{DATI}/ordini.json", "--stato", STATO],
    ["valida", "--stato", STATO],
    ["report", "--stato", STATO],
    ["report", "--stato", STATO, "--categoria", "Elettronica"],
    ["report", "--stato", STATO, "--json"],
    ["elenco", "--stato", STATO],
    ["elenco", "--stato", STATO, "--cerca", "caffe"],
    ["elenco", "--stato", STATO, "--ordina", "valore", "--limite", "5"],
    ["elenco", "--stato", STATO, "--solo-attivi", "--ordina", "prezzo"],
    ["ordini", "--stato", STATO],
    ["ordini", "--stato", STATO, "--stato-ordine", "nuovo"],
    ["cliente", "--stato", STATO, "--id", "C3"],
    ["cliente", "--stato", STATO, "--id", "C99"],
    ["fattura", "--stato", STATO, "--ordine", "O3"],
    ["fattura", "--stato", STATO, "--ordine", "O99"],
    ["evadi", "--stato", STATO, "--ordine", "O3", "--simula"],
    ["evadi", "--stato", STATO, "--ordine", "O5"],
    ["evadi", "--stato", STATO, "--ordine", "O8"],
    ["evadi", "--stato", STATO, "--ordine", "O3",
     "--data", "2026-12-12"],
    ["movimenti", "--stato", STATO],
    ["valida", "--stato", STATO],
    ["report", "--stato", STATO],
    ["export", "--stato", STATO, "--out", f"{BASE}/lavoro/export.csv"],
    ["importa", "--prodotti", f"{DATI}/prodotti_invalidi.csv",
     "--clienti", f"{DATI}/clienti.json",
     "--ordini", f"{DATI}/ordini_invalidi.json",
     "--stato", f"{BASE}/lavoro/stato_invalidi.json"],
    ["report", "--stato", f"{BASE}/lavoro/manca.json"],
    ["comando-inesistente", "--stato", STATO],
    ["report"],
    ["elenco", "--stato", STATO, "--ordina", "boh"],
    ["report", "--stato", STATO, "--opzione-ignota"],
    ["report", "--stato", STATO, "--limite"],
]

SCENARI_MEDI = [
    ["importa", "--prodotti", f"{DATI}/medio_prodotti.csv",
     "--clienti", f"{DATI}/medio_clienti.json",
     "--ordini", f"{DATI}/medio_ordini.json",
     "--stato", f"{BASE}/lavoro/stato_medio.json"],
    ["valida", "--stato", f"{BASE}/lavoro/stato_medio.json"],
    ["report", "--stato", f"{BASE}/lavoro/stato_medio.json"],
    ["stats", "--stato", f"{BASE}/lavoro/stato_medio.json"],
    ["elenco", "--stato", f"{BASE}/lavoro/stato_medio.json",
     "--ordina", "valore", "--limite", "20"],
    ["ordini", "--stato", f"{BASE}/lavoro/stato_medio.json",
     "--stato-ordine", "nuovo"],
    ["riordino", "--stato", f"{BASE}/lavoro/stato_medio.json"],
]

FILE_CONFRONTATI = ["stato.json", "export.csv", "autotest_stato.json",
                    "stato_medio.json"]


def esegui(comando):
    inizio = time.perf_counter()
    esito = subprocess.run(comando, capture_output=True)
    durata = time.perf_counter() - inizio
    return {"exit": esito.returncode, "stdout": esito.stdout,
            "stderr": esito.stderr, "secondi": durata}


def resetta_lavoro():
    lavoro = RADICE / BASE / "lavoro"
    lavoro.mkdir(parents=True, exist_ok=True)
    for nome in FILE_CONFRONTATI + ["stato_invalidi.json"]:
        (lavoro / nome).unlink(missing_ok=True)


def hash_file():
    lavoro = RADICE / BASE / "lavoro"
    esiti = {}
    for nome in FILE_CONFRONTATI:
        percorso = lavoro / nome
        if percorso.exists():
            dati = percorso.read_bytes()
            esiti[nome] = {"byte": len(dati),
                           "sha256": hashlib.sha256(dati).hexdigest()}
        else:
            esiti[nome] = None
    return esiti


def sequenza(prefisso, scenari):
    risultati = []
    for args in scenari:
        r = esegui(prefisso + args)
        risultati.append({"args": args, "exit": r["exit"],
                          "stdout": r["stdout"], "stderr": r["stderr"],
                          "secondi": r["secondi"]})
    return risultati


def conta_codice(percorsi, commento):
    totale = {"file": len(percorsi), "righe": 0, "righe_codice": 0,
              "byte": 0, "token_stimati": 0}
    for percorso in percorsi:
        testo = percorso.read_text(encoding="utf-8")
        totale["byte"] += len(testo.encode())
        totale["token_stimati"] += len(re.findall(r"\w+|[^\w\s]", testo))
        for riga in testo.splitlines():
            totale["righe"] += 1
            pulita = riga.strip()
            if pulita and not pulita.startswith(commento):
                totale["righe_codice"] += 1
    return totale


def conta_pattern(percorsi, pattern):
    return sum(len(re.findall(pattern, p.read_text(encoding="utf-8")))
               for p in percorsi)


def main():
    misure = {}
    # build NOD3 (check + build completo) e byte-compile Python
    r = esegui([sys.executable, "tools/nod3.py", "check",
                f"{BASE}/gestionale.n3"])
    misure["nod3_check_s"] = r["secondi"]
    misure["nod3_check_stdout"] = r["stdout"].decode().strip()
    r = esegui([sys.executable, "tools/nod3.py", "build",
                f"{BASE}/gestionale.n3"])
    misure["nod3_build_s"] = r["secondi"]
    misure["nod3_build_stdout"] = r["stdout"].decode().strip()
    exe = RADICE / "build_general" / "gestionale"
    misure["nod3_exe_byte"] = exe.stat().st_size
    misure["nod3_c_generato_byte"] = (
        RADICE / "build_general" / "gestionale.c").stat().st_size
    r = esegui([sys.executable, "-m", "compileall", "-q",
                f"{BASE}/python"])
    misure["python_bytecompile_s"] = r["secondi"]

    prefissi = {
        "nod3": [str(exe)],
        "python": [sys.executable, f"{BASE}/python/gestionale.py"],
    }
    esiti, file_esiti = {}, {}
    for nome, prefisso in prefissi.items():
        resetta_lavoro()
        esiti[nome] = sequenza(prefisso, SCENARI)
        medi = sequenza(prefisso, SCENARI_MEDI)
        esiti[nome + "_medi"] = medi
        file_esiti[nome] = hash_file()
        misure[nome + "_scenari_s"] = sum(
            x["secondi"] for x in esiti[nome])
        misure[nome + "_medi_s"] = sum(x["secondi"] for x in medi)
        misure[nome + "_medi_dettaglio"] = [
            {"args": " ".join(x["args"][:1]), "secondi": x["secondi"],
             "exit": x["exit"], "stdout_byte": len(x["stdout"])}
            for x in medi]

    differenze = []
    for etichetta in ("", "_medi"):
        for a, b in zip(esiti["nod3" + etichetta],
                        esiti["python" + etichetta]):
            if a["exit"] != b["exit"] or a["stdout"] != b["stdout"]:
                differenze.append({
                    "args": a["args"], "exit_nod3": a["exit"],
                    "exit_python": b["exit"],
                    "stdout_nod3": a["stdout"].decode(
                        "utf-8", "replace")[:2000],
                    "stdout_python": b["stdout"].decode(
                        "utf-8", "replace")[:2000]})
    misure["scenari_totali"] = len(SCENARI) + len(SCENARI_MEDI)
    misure["scenari_differenti"] = len(differenze)
    misure["differenze"] = differenze
    misure["file"] = file_esiti
    misure["file_identici"] = file_esiti["nod3"] == file_esiti["python"]

    # ripetizione report piccolo: costo per invocazione
    for nome, prefisso in prefissi.items():
        resetta_lavoro()
        esegui(prefisso + SCENARI[3])
        inizio = time.perf_counter()
        for _ in range(20):
            esegui(prefisso + ["report", "--stato", STATO])
        misure[nome + "_report_x20_s"] = time.perf_counter() - inizio

    file_nod3 = [RADICE / BASE / "gestionale.n3"] + sorted(
        (RADICE / BASE / "moduli").glob("*.n3"))
    file_python = [RADICE / BASE / "python" / "gestionale.py"] + sorted(
        p for p in (RADICE / BASE / "python" / "moduli").glob("*.py")
        if p.name != "__init__.py")
    misure["codice_nod3"] = conta_codice(file_nod3, "//")
    misure["codice_python"] = conta_codice(file_python, "#")
    misure["funzioni_nod3"] = conta_pattern(file_nod3, r"(?m)^fn ")
    misure["funzioni_python"] = conta_pattern(
        file_python, r"(?m)^\s*def ")
    misure["boilerplate"] = {
        "nod3_ris_ok_err": conta_pattern(file_nod3, r"ris_(ok|err)\("),
        "python_ris_ok_err": conta_pattern(file_python, r"ris_(ok|err)\("),
        "nod3_check_ok": conta_pattern(file_nod3, r'\["ok"\]'),
        "python_check_ok": conta_pattern(file_python, r'\["ok"\]'),
        "nod3_accesso_value": conta_pattern(file_nod3, r'\["value"\]'),
        "python_accesso_value": conta_pattern(file_python, r'\["value"\]'),
        "nod3_push": conta_pattern(file_nod3, r"\bpush\("),
        "python_append": conta_pattern(file_python, r"\.append\("),
        "nod3_set_mappa_lista": conta_pattern(file_nod3, r"\bset\("),
        "nod3_str_concat": conta_pattern(file_nod3, r'" \+'),
        "python_fstring": conta_pattern(file_python, r'f"'),
    }

    risultati = RADICE / BASE / "risultati"
    risultati.mkdir(exist_ok=True)
    (risultati / "misure.json").write_text(
        json.dumps(misure, indent=2, ensure_ascii=False),
        encoding="utf-8")
    righe = []
    for a in esiti["nod3"]:
        righe.append("$ gestionale " + " ".join(a["args"])
                     + f"  [exit {a['exit']}]")
        righe.append(a["stdout"].decode("utf-8", "replace"))
    (risultati / "scenari.txt").write_text("\n".join(righe),
                                           encoding="utf-8")
    print(json.dumps({k: v for k, v in misure.items()
                      if k not in ("differenze", "file",
                                   "nod3_medi_dettaglio",
                                   "python_medi_dettaglio")},
                     indent=2, ensure_ascii=False))
    print("medi nod3:", misure["nod3_medi_dettaglio"])
    print("medi python:", misure["python_medi_dettaglio"])
    print("file:", json.dumps(file_esiti, indent=2))
    if differenze:
        print("DIFFERENZE:", json.dumps(differenze, indent=2,
                                         ensure_ascii=False))
    return 1 if differenze or not misure["file_identici"] else 0


if __name__ == "__main__":
    sys.exit(main())
