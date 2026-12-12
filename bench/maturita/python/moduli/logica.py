"""Regole di business: prezzi, IVA, credito, evasione, riordino,
aggregazioni e statistiche. Nessun I/O qui dentro."""
import math

from .modelli import STATI_APERTI, STATI_ORDINE, Movimento
from .util import (chiavi_ordinate, cmp_num, cmp_str, giorni_tra,
                   incrementa, media_num, mediana_num, mese_chiave,
                   ordina_copia, quota_pct, ris_err, ris_ok, soldi_euro,
                   somma_campo)


def indice_prodotti(prodotti):
    return {p.sku: p for p in prodotti}


def indice_clienti(clienti):
    return {c.id: c for c in clienti}


def trova_ordine(ordini, id_):
    return next((o for o in ordini if o.id == id_), None)


def trova_cliente(clienti, id_):
    return next((c for c in clienti if c.id == id_), None)


def errori_referenziali(stato):
    errori = []
    idx_p = indice_prodotti(stato["prodotti"])
    idx_c = indice_clienti(stato["clienti"])
    for o in stato["ordini"]:
        if o.cliente not in idx_c:
            errori.append(f"ordine {o.id}: cliente sconosciuto {o.cliente}")
        for r in o.righe:
            if r.sku not in idx_p:
                errori.append(f"ordine {o.id}: SKU sconosciuto {r.sku}")
    for m in stato["movimenti"]:
        if m.sku not in idx_p:
            errori.append(f"movimento {m.ordine}: SKU sconosciuto {m.sku}")
    return errori


def data_piu_recente(stato):
    return max((o.data for o in stato["ordini"]), default=0)


def avvisi_stato(stato):
    avvisi = []
    idx_c = indice_clienti(stato["clienti"])
    idx_p = indice_prodotti(stato["prodotti"])
    for p in stato["prodotti"]:
        if p.attivo and p.scorta == 0:
            avvisi.append(f"prodotto {p.sku} attivo ma esaurito")
        elif p.attivo and p.scorta < p.minimo:
            avvisi.append(f"prodotto {p.sku} sotto scorta minima "
                          f"({p.scorta} < {p.minimo})")
        if not p.attivo and p.scorta > 0:
            avvisi.append(f"prodotto {p.sku} disattivato con "
                          f"{p.scorta} pezzi a magazzino")
    riferimento = data_piu_recente(stato)
    for o in stato["ordini"]:
        if o.stato in STATI_APERTI:
            cliente = idx_c.get(o.cliente)
            if cliente is not None and not cliente.attivo:
                avvisi.append(f"ordine {o.id} aperto per cliente "
                              f"inattivo {o.cliente}")
            if riferimento > 0 and giorni_tra(o.data, riferimento) > 30:
                avvisi.append(f"ordine {o.id} aperto da oltre 30 giorni")
            for r in o.righe:
                p = idx_p.get(r.sku)
                if p is not None and not p.attivo:
                    avvisi.append(f"ordine {o.id} contiene prodotto "
                                  f"disattivato {r.sku}")
    return avvisi


def totali_riga(prodotto, qta, sconto_pct):
    lordo = prodotto.prezzo * qta
    sconto = quota_pct(lordo, sconto_pct)
    netto = lordo - sconto
    iva = quota_pct(netto, prodotto.iva)
    return {"sku": prodotto.sku, "nome": prodotto.nome, "qta": qta,
            "prezzo": prodotto.prezzo, "aliquota": prodotto.iva,
            "lordo": lordo, "sconto": sconto, "netto": netto,
            "iva": iva, "totale": netto + iva}


def dettaglio_ordine(ordine, idx_p, cliente):
    righe, pezzi = [], 0
    for r in ordine.righe:
        p = idx_p.get(r.sku)
        if p is None:
            continue
        righe.append(totali_riga(p, r.qta, cliente.sconto))
        pezzi += r.qta
    return {"righe": righe, "pezzi": pezzi}


def totali_ordine(ordine, idx_p, cliente):
    dettaglio = dettaglio_ordine(ordine, idx_p, cliente)
    righe = dettaglio["righe"]
    return {"pezzi": dettaglio["pezzi"],
            "lordo": somma_campo(righe, "lordo"),
            "sconto": somma_campo(righe, "sconto"),
            "netto": somma_campo(righe, "netto"),
            "iva": somma_campo(righe, "iva"),
            "totale": somma_campo(righe, "totale")}


def riepilogo_iva(dettaglio):
    per_aliquota = {}
    for r in dettaglio["righe"]:
        voce = per_aliquota.setdefault(
            r["aliquota"], {"aliquota": r["aliquota"],
                            "imponibile": 0, "imposta": 0})
        voce["imponibile"] += r["netto"]
        voce["imposta"] += r["iva"]
    return [per_aliquota[k] for k in sorted(per_aliquota)]


def valore_magazzino(prodotti):
    return sum(p.prezzo * p.scorta for p in prodotti)


def pezzi_magazzino(prodotti):
    return sum(p.scorta for p in prodotti)


def prodotti_sotto_minimo(prodotti):
    sotto = [p for p in prodotti if p.attivo and p.scorta < p.minimo]
    return ordina_copia(sotto, lambda a, b: cmp_str(a.sku, b.sku))


def aggrega_prodotti(prodotti, chiave_di):
    gruppi = {}
    for p in prodotti:
        g = gruppi.setdefault(chiave_di(p), [0, 0, 0])
        g[0] += 1
        g[1] += p.scorta
        g[2] += p.prezzo * p.scorta
    return [{"chiave": k, "prodotti": gruppi[k][0],
             "pezzi": gruppi[k][1], "valore": gruppi[k][2]}
            for k in chiavi_ordinate(gruppi)]


def aggregati_categoria(prodotti):
    return aggrega_prodotti(prodotti, lambda p: p.categoria)


def aggregati_fornitore(prodotti):
    return aggrega_prodotti(prodotti, lambda p: p.fornitore)


def _cmp_valore_desc(a, b):
    va, vb = a.prezzo * a.scorta, b.prezzo * b.scorta
    return cmp_num(vb, va) if va != vb else cmp_str(a.sku, b.sku)


def top_prodotti_valore(prodotti, limite):
    return ordina_copia(prodotti, _cmp_valore_desc)[:limite]


def classifica_abc(prodotti):
    totale = valore_magazzino(prodotti)
    conteggi = {"A": 0, "B": 0, "C": 0}
    valori = {"A": 0, "B": 0, "C": 0}
    cumulato = 0
    for p in ordina_copia(prodotti, _cmp_valore_desc):
        valore = p.prezzo * p.scorta
        cumulato += valore
        if totale > 0 and cumulato * 100 <= totale * 80:
            classe = "A"
        elif totale > 0 and cumulato * 100 <= totale * 95:
            classe = "B"
        else:
            classe = "C"
        conteggi[classe] += 1
        valori[classe] += valore
    return {"conteggi": conteggi, "valori": valori, "totale": totale}


def credito_usato(stato, cliente, idx_p):
    return sum(totali_ordine(o, idx_p, cliente)["totale"]
               for o in stato["ordini"]
               if o.cliente == cliente.id and o.stato in STATI_APERTI)


def spesa_cliente(stato, cliente, idx_p):
    evasi = [o for o in stato["ordini"]
             if o.cliente == cliente.id and o.stato == "evaso"]
    return {"totale": sum(totali_ordine(o, idx_p, cliente)["totale"]
                          for o in evasi),
            "ordini": len(evasi)}


def conteggi_stati(ordini):
    conteggi = {s: 0 for s in STATI_ORDINE}
    for o in ordini:
        incrementa(conteggi, o.stato, 1)
    return conteggi


def ordini_per_mese(stato, idx_p, idx_c):
    mesi = {}
    for o in stato["ordini"]:
        if o.stato == "annullato":
            continue
        cliente = idx_c.get(o.cliente)
        if cliente is None:
            continue
        voce = mesi.setdefault(mese_chiave(o.data),
                               {"mese": mese_chiave(o.data),
                                "ordini": 0, "totale": 0})
        voce["ordini"] += 1
        voce["totale"] += totali_ordine(o, idx_p, cliente)["totale"]
    return [mesi[k] for k in chiavi_ordinate(mesi)]


def top_clienti(stato, idx_p, limite):
    righe = []
    for c in stato["clienti"]:
        spesa = spesa_cliente(stato, c, idx_p)
        righe.append({"id": c.id, "nome": c.nome,
                      "ordini": spesa["ordini"], "totale": spesa["totale"]})
    ordinati = ordina_copia(righe, lambda a, b:
                            cmp_num(b["totale"], a["totale"])
                            if a["totale"] != b["totale"]
                            else cmp_str(a["id"], b["id"]))
    return ordinati[:limite]


def proposte_riordino(stato):
    proposte = []
    for p in prodotti_sotto_minimo(stato["prodotti"]):
        obiettivo = max(p.minimo * 2, 10)
        qta = obiettivo - p.scorta
        if qta <= 0:
            continue
        proposte.append({"fornitore": p.fornitore, "sku": p.sku,
                         "nome": p.nome, "scorta": p.scorta,
                         "minimo": p.minimo, "qta": qta,
                         "costo": qta * p.prezzo})
    return ordina_copia(proposte, lambda a, b:
                        cmp_str(a["fornitore"], b["fornitore"])
                        or cmp_str(a["sku"], b["sku"]))


def costo_riordino(proposte):
    return somma_campo(proposte, "costo")


def quantita_per_sku(ordine):
    quantita = {}
    for r in ordine.righe:
        incrementa(quantita, r.sku, r.qta)
    return quantita


def evadi_ordine(stato, ordine_id, simula, data_movimento):
    ordine = trova_ordine(stato["ordini"], ordine_id)
    if ordine is None:
        return ris_err(f"ordine sconosciuto: {ordine_id}")
    if ordine.stato not in STATI_APERTI:
        return ris_err(f"ordine {ordine_id} non evadibile "
                       f"(stato {ordine.stato})")
    idx_p = indice_prodotti(stato["prodotti"])
    cliente = trova_cliente(stato["clienti"], ordine.cliente)
    if cliente is None:
        return ris_err(f"cliente sconosciuto: {ordine.cliente}")
    if not cliente.attivo:
        return ris_err(f"cliente inattivo: {cliente.id}")
    problemi = []
    quantita = quantita_per_sku(ordine)
    for sku in chiavi_ordinate(quantita):
        p = idx_p.get(sku)
        if p is None:
            problemi.append(f"SKU sconosciuto {sku}")
        elif not p.attivo:
            problemi.append(f"prodotto disattivato {sku}")
        elif p.scorta < quantita[sku]:
            problemi.append(f"scorta insufficiente per {sku}: richiesti "
                            f"{quantita[sku]}, disponibili {p.scorta}")
    totali = totali_ordine(ordine, idx_p, cliente)
    usato = credito_usato(stato, cliente, idx_p)
    if usato > cliente.credito_max:
        problemi.append(f"credito superato per {cliente.id}: ordini "
                        f"aperti {soldi_euro(usato)} oltre il massimo "
                        f"{soldi_euro(cliente.credito_max)}")
    if problemi:
        return ris_err("; ".join(problemi))
    messaggi, movimenti = [], []
    for sku in chiavi_ordinate(quantita):
        p, qta = idx_p[sku], quantita[sku]
        messaggi.append(f"{sku} {p.nome}: scorta {p.scorta} -> "
                        f"{p.scorta - qta}")
        movimenti.append(Movimento(data_movimento, ordine.id, sku,
                                   -qta, "evasione"))
        if not simula:
            p.scorta -= qta
    if not simula:
        ordine.stato = "evaso"
        stato["movimenti"].extend(movimenti)
    return ris_ok({"messaggi": messaggi, "movimenti": movimenti,
                   "totale": totali["totale"], "pezzi": totali["pezzi"]})


def statistiche(stato):
    prodotti = stato["prodotti"]
    prezzi = [p.prezzo for p in prodotti]
    idx_p = indice_prodotti(prodotti)
    idx_c = indice_clienti(stato["clienti"])
    fatturato_evaso = valore_aperto = 0
    for o in stato["ordini"]:
        cliente = idx_c.get(o.cliente)
        if cliente is None:
            continue
        if o.stato == "evaso":
            fatturato_evaso += totali_ordine(o, idx_p, cliente)["totale"]
        elif o.stato in STATI_APERTI:
            valore_aperto += totali_ordine(o, idx_p, cliente)["totale"]
    return {
        "prodotti": len(prodotti),
        "prodotti_attivi": sum(1 for p in prodotti if p.attivo),
        "clienti": len(stato["clienti"]),
        "clienti_attivi": sum(1 for c in stato["clienti"] if c.attivo),
        "ordini": len(stato["ordini"]),
        "movimenti": len(stato["movimenti"]),
        "pezzi": pezzi_magazzino(prodotti),
        "valore_magazzino": valore_magazzino(prodotti),
        "prezzo_medio": math.floor(media_num(prezzi) + 0.5),
        "prezzo_mediano": math.floor(mediana_num(prezzi) + 0.5),
        "sotto_minimo": len(prodotti_sotto_minimo(prodotti)),
        "fatturato_evaso": fatturato_evaso,
        "valore_aperto": valore_aperto,
    }
