#!/usr/bin/env python3
import csv
import json
import re
import sqlite3
import sys
from datetime import date
from pathlib import Path

LOG_RE = re.compile(
    r"^ORD-[0-9]+ email=([A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+) "
    r"totale=([0-9]+\.[0-9][0-9])$")


def main():
    if len(sys.argv) < 5:
        print("uso: etl_vendite vendite.csv tassi.json log.txt out.db "
              "[export.json]")
        return 2
    try:
        tassi = json.loads(Path(sys.argv[2]).read_text())
        with open(sys.argv[1], newline="") as f:
            dati = list(csv.DictReader(f))
        log = Path(sys.argv[3]).read_text().splitlines()
    except (OSError, ValueError):
        print("errore: input illeggibile")
        return 2

    valide = invalide = 0
    aggregati = {}
    for riga in dati:
        try:
            if not re.fullmatch(r"\d{4}-\d{2}-\d{2}", riga["data"]):
                raise ValueError
            d = date.fromisoformat(riga["data"])
            if not re.fullmatch(r"-?\d+", riga["qta"].strip()):
                raise ValueError
            qta = int(riga["qta"])
            if not re.fullmatch(r"-?\d+(\.\d+)?([eE][+-]?\d+)?",
                                riga["prezzo"]):
                raise ValueError
            prezzo = float(riga["prezzo"])
            regione = riga["regione"]
            if qta <= 0 or prezzo < 0 or regione not in tassi:
                raise ValueError
        except (ValueError, KeyError, TypeError):
            invalide += 1
            continue
        valide += 1
        chiave = (riga["data"][:7], regione)
        a = aggregati.setdefault(chiave, {
            "mese": chiave[0], "regione": regione, "ordini": 0,
            "qta": 0, "ricavo": 0.0})
        a["ordini"] += 1
        a["qta"] += qta
        a["ricavo"] += qta * prezzo * tassi[regione]

    email = set()
    log_validi = 0
    for linea in log:
        m = LOG_RE.match(linea)
        if m:
            log_validi += 1
            email.add(m.group(1))

    db = sqlite3.connect(sys.argv[4])
    db.execute("DROP TABLE IF EXISTS aggregati")
    db.execute("CREATE TABLE aggregati(mese TEXT, regione TEXT, "
               "ordini INTEGER, qta INTEGER, ricavo REAL)")
    db.executemany(
        "INSERT INTO aggregati VALUES (?,?,?,?,?)",
        [(a["mese"], a["regione"], a["ordini"], a["qta"], a["ricavo"])
         for _, a in sorted(aggregati.items())])
    db.commit()
    rows = [dict(zip(("mese", "regione", "ordini", "qta", "ricavo"), r))
            for r in db.execute(
                "SELECT mese, regione, ordini, qta, ricavo FROM aggregati "
                "ORDER BY ricavo DESC")]
    db.close()

    ricavo_tot = sum(r["ricavo"] for r in rows)
    print("righe valide", valide, "invalide", invalide)
    print("log validi", log_validi, "email uniche", len(email))
    tabella = [[r["mese"], r["regione"], str(r["ordini"]), str(r["qta"]),
                f"{r['ricavo']:.2f}",
                f"{(r['ricavo'] / ricavo_tot if ricavo_tot else 0):.1%}"]
               for r in rows]
    intestazioni = ["mese", "regione", "ordini", "qta", "ricavo", "quota"]
    larghezze = [max(len(intestazioni[i]),
                     *(len(r[i]) for r in tabella)) if tabella
                 else len(intestazioni[i])
                 for i in range(len(intestazioni))]

    def riga(celle):
        return " ".join(c.ljust(larghezze[i])
                        for i, c in enumerate(celle)).rstrip()

    print(riga(intestazioni))
    for r in tabella:
        print(riga(r))
    print("ricavo totale",
          f"{ricavo_tot:,.2f}".replace(",", "X").replace(".", ",")
          .replace("X", "."))

    if len(sys.argv) >= 6:
        export = {"valide": valide, "invalide": invalide,
                  "log_validi": log_validi, "email_uniche": len(email),
                  "aggregati": rows}
        Path(sys.argv[5]).write_text(
            json.dumps(export, separators=(",", ":")) + "\n")
        print("export", sys.argv[5])
    return 0


if __name__ == "__main__":
    sys.exit(main())
