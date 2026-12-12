"""Lettura/scrittura CSV, JSON e file di stato (JSON atomico)."""
import csv
import io
import json
import os
import tempfile

from .modelli import (Prodotto, cliente_a_mappa, cliente_da_mappa,
                      movimento_a_mappa, movimento_da_mappa,
                      ordine_a_mappa, ordine_da_mappa, prodotto_a_mappa,
                      prodotto_da_mappa, valida_cliente, valida_movimento,
                      valida_ordine, valida_prodotto)
from .util import (bool_a_str, bool_da_str, cmp_str, intero_da_str,
                   ordina_copia, ris_err, ris_ok)

INTESTAZIONE_PRODOTTI = ["sku", "nome", "categoria", "prezzo_cents", "iva",
                         "scorta", "minimo", "fornitore", "attivo"]


def leggi_testo(percorso):
    try:
        with open(percorso, encoding="utf-8") as f:
            return ris_ok(f.read())
    except FileNotFoundError:
        return ris_err(f"lettura {percorso} fallita: not_found")
    except OSError as e:
        return ris_err(f"lettura {percorso} fallita: {e.strerror}")


def scrivi_testo_atomico(percorso, testo):
    cartella = os.path.dirname(percorso) or "."
    try:
        fd, temporaneo = tempfile.mkstemp(dir=cartella)
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            f.write(testo)
        os.replace(temporaneo, percorso)
    except OSError as e:
        return ris_err(f"scrittura {percorso} fallita: {e.strerror}")
    return ris_ok(percorso)


def importa_prodotti_csv(percorso):
    letto = leggi_testo(percorso)
    if not letto["ok"]:
        return letto
    righe = list(csv.reader(io.StringIO(letto["value"])))
    errori, prodotti = [], []
    if not righe:
        return ris_ok({"prodotti": prodotti,
                       "errori": ["file prodotti vuoto"]})
    if [c.strip() for c in righe[0]] != INTESTAZIONE_PRODOTTI:
        return ris_ok({"prodotti": prodotti, "errori": [
            "intestazione CSV diversa da quella attesa"]})
    visti = set()
    for i, riga in enumerate(righe[1:], start=1):
        numero = i + 1
        if len(riga) == 1 and riga[0].strip() == "":
            continue
        if len(riga) != 9:
            errori.append(f"riga {numero}: attese 9 colonne, "
                          f"trovate {len(riga)}")
            continue
        campi = [("prezzo_cents", intero_da_str(riga[3])),
                 ("iva", intero_da_str(riga[4])),
                 ("scorta", intero_da_str(riga[5])),
                 ("minimo", intero_da_str(riga[6])),
                 ("attivo", bool_da_str(riga[8]))]
        riga_ok = True
        for nome, esito in campi:
            if not esito["ok"]:
                errori.append(f"riga {numero}: {nome} {esito['error']}")
                riga_ok = False
        if not riga_ok:
            continue
        valori = [esito["value"] for _, esito in campi]
        p = Prodotto(riga[0].strip(), riga[1].strip(), riga[2].strip(),
                     valori[0], valori[1], valori[2], valori[3],
                     riga[7].strip(), valori[4])
        if p.sku in visti:
            errori.append(f"riga {numero}: SKU duplicato {p.sku}")
            continue
        visti.add(p.sku)
        valida_prodotto(p, errori)
        prodotti.append(p)
    return ris_ok({"prodotti": prodotti, "errori": errori})


def leggi_json(percorso):
    letto = leggi_testo(percorso)
    if not letto["ok"]:
        return letto
    try:
        return ris_ok(json.loads(letto["value"]))
    except json.JSONDecodeError:
        return ris_err(f"JSON {percorso} non valido: invalid_json")


def converti_lista(elementi, converti, valida, chiave_di, etichetta):
    errori, out, visti = [], [], set()
    for i, elemento in enumerate(elementi):
        if not isinstance(elemento, dict):
            errori.append(f"{etichetta} {i + 1}: non e una mappa")
            continue
        r = converti(elemento)
        if not r["ok"]:
            errori.append(f"{etichetta} {i + 1}: {r['error']}")
            continue
        record = r["value"]
        chiave = chiave_di(record)
        if chiave in visti:
            errori.append(f"{etichetta} {chiave}: duplicato")
            continue
        visti.add(chiave)
        valida(record, errori)
        out.append(record)
    return {"elementi": out, "errori": errori}


def importa_clienti_json(percorso):
    letto = leggi_json(percorso)
    if not letto["ok"]:
        return letto
    if not isinstance(letto["value"], list):
        return ris_err("clienti: atteso un array JSON")
    esito = converti_lista(letto["value"], cliente_da_mappa,
                           valida_cliente, lambda c: c.id, "cliente")
    return ris_ok({"clienti": esito["elementi"], "errori": esito["errori"]})


def importa_ordini_json(percorso):
    letto = leggi_json(percorso)
    if not letto["ok"]:
        return letto
    if not isinstance(letto["value"], list):
        return ris_err("ordini: atteso un array JSON")
    esito = converti_lista(letto["value"], ordine_da_mappa,
                           valida_ordine, lambda o: o.id, "ordine")
    return ris_ok({"ordini": esito["elementi"], "errori": esito["errori"]})


def stato_a_mappa(stato):
    return {
        "versione": 1,
        "prodotti": [prodotto_a_mappa(p) for p in stato["prodotti"]],
        "clienti": [cliente_a_mappa(c) for c in stato["clienti"]],
        "ordini": [ordine_a_mappa(o) for o in stato["ordini"]],
        "movimenti": [movimento_a_mappa(m) for m in stato["movimenti"]],
    }


def stato_da_mappa(m):
    if not isinstance(m, dict):
        return ris_err("stato: attesa una mappa JSON")
    if m.get("versione") != 1:
        return ris_err("stato: versione non supportata")
    for campo in ("prodotti", "clienti", "ordini", "movimenti"):
        if not isinstance(m.get(campo), list):
            return ris_err(f"stato: campo {campo} mancante o non lista")
    prodotti = converti_lista(m["prodotti"], prodotto_da_mappa,
                              valida_prodotto, lambda p: p.sku, "prodotto")
    clienti = converti_lista(m["clienti"], cliente_da_mappa,
                             valida_cliente, lambda c: c.id, "cliente")
    ordini = converti_lista(m["ordini"], ordine_da_mappa,
                            valida_ordine, lambda o: o.id, "ordine")
    movimenti, errori_mov = [], []
    for mm in m["movimenti"]:
        if not isinstance(mm, dict):
            errori_mov.append("movimento: non e una mappa")
            continue
        r = movimento_da_mappa(mm)
        if not r["ok"]:
            errori_mov.append("movimento: " + r["error"])
            continue
        valida_movimento(r["value"], errori_mov)
        movimenti.append(r["value"])
    errori = (prodotti["errori"] + clienti["errori"] + ordini["errori"]
              + errori_mov)
    stato = {"prodotti": prodotti["elementi"],
             "clienti": clienti["elementi"],
             "ordini": ordini["elementi"], "movimenti": movimenti}
    return ris_ok({"stato": stato, "errori": errori})


def carica_stato(percorso):
    letto = leggi_json(percorso)
    if not letto["ok"]:
        return letto
    return stato_da_mappa(letto["value"])


def salva_stato(percorso, stato):
    testo = json.dumps(stato_a_mappa(stato), ensure_ascii=False,
                       separators=(",", ":"))
    return scrivi_testo_atomico(percorso, testo + "\n")


def prodotti_a_csv(prodotti):
    ordinati = ordina_copia(prodotti, lambda a, b: cmp_str(a.sku, b.sku))
    buffer = io.StringIO()
    scrittore = csv.writer(buffer, lineterminator="\n")
    scrittore.writerow(INTESTAZIONE_PRODOTTI)
    for p in ordinati:
        scrittore.writerow([p.sku, p.nome, p.categoria, p.prezzo, p.iva,
                            p.scorta, p.minimo, p.fornitore,
                            bool_a_str(p.attivo)])
    return ris_ok(buffer.getvalue())
