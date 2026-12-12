#!/usr/bin/env python3
"""Genera un dataset grande deterministico per la misura di scala:
5000 prodotti, 500 clienti, 3000 ordini (in media 4 righe)."""
import csv
import json
import random
import sys
from pathlib import Path

CATEGORIE = ["Cancelleria", "Elettronica", "Arredo", "Pulizia",
             "Alimentari", "Ferramenta", "Giardino", "Sport"]
FORNITORI = ["Alfa Office", "Beta Tech", "Gamma Arredi", "Delta Clean",
             "Epsilon Tools", "Zeta Sport"]
PREFISSI = ["CAN", "ELE", "ARR", "PUL", "ALI", "FER", "GIA", "SPO"]
CITTA = ["Torino", "Milano", "Genova", "Bologna", "Rivoli", "Asti",
         "Novara", "Cuneo"]


def main(cartella, prefisso="grande", n_prodotti=5000, n_clienti=500, n_ordini=3000):
    rng = random.Random(20261212)
    base = Path(cartella)
    base.mkdir(parents=True, exist_ok=True)
    prodotti = []
    with open(base / f"{prefisso}_prodotti.csv", "w", newline="",
              encoding="utf-8") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(["sku", "nome", "categoria", "prezzo_cents", "iva",
                    "scorta", "minimo", "fornitore", "attivo"])
        for i in range(n_prodotti):
            sku = f"{PREFISSI[i % 8]}-{i // 8:03d}"
            categoria = CATEGORIE[i % 8]
            prezzo = rng.randrange(50, 30000)
            iva = rng.choice([4, 10, 22, 22, 22])
            scorta = rng.randrange(0, 500)
            minimo = rng.randrange(0, 80)
            fornitore = FORNITORI[rng.randrange(len(FORNITORI))]
            attivo = "si" if rng.random() > 0.05 else "no"
            nome = f"Prodotto {categoria} numero {i}"
            w.writerow([sku, nome, categoria, prezzo, iva, scorta,
                        minimo, fornitore, attivo])
            prodotti.append(sku)
    clienti = [{
        "id": f"C{i + 1}", "nome": f"Cliente {i + 1}",
        "citta": CITTA[i % len(CITTA)], "sconto": rng.randrange(0, 31),
        "credito_max": rng.randrange(10000, 1000000),
        "attivo": rng.random() > 0.05,
    } for i in range(n_clienti)]
    (base / f"{prefisso}_clienti.json").write_text(
        json.dumps(clienti, ensure_ascii=False), encoding="utf-8")
    stati = ["nuovo", "confermato", "evaso", "evaso", "annullato"]
    ordini = []
    for i in range(n_ordini):
        righe = [{"sku": prodotti[rng.randrange(len(prodotti))],
                  "qta": rng.randrange(1, 30)}
                 for _ in range(rng.randrange(1, 8))]
        ordini.append({
            "id": f"O{i + 1}",
            "cliente": f"C{rng.randrange(n_clienti) + 1}",
            "data": f"2026-{rng.randrange(1, 13):02d}-"
                    f"{rng.randrange(1, 29):02d}",
            "stato": stati[rng.randrange(len(stati))],
            "priorita": rng.randrange(1, 6), "righe": righe,
        })
    (base / f"{prefisso}_ordini.json").write_text(
        json.dumps(ordini, ensure_ascii=False), encoding="utf-8")
    print(f"dataset {prefisso} in {base}: {n_prodotti} prodotti, "
          f"{n_clienti} clienti, {n_ordini} ordini")


if __name__ == "__main__":
    args = sys.argv[1:]
    main(args[0] if args else "bench/maturita/dati",
         args[1] if len(args) > 1 else "grande",
         int(args[2]) if len(args) > 2 else 5000,
         int(args[3]) if len(args) > 3 else 500,
         int(args[4]) if len(args) > 4 else 3000)
