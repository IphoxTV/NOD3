"""Rendering testuale di elenchi, fatture e riepiloghi.

Ogni funzione ritorna una stringa: la stampa e compito del main,
cosi i report sono confrontabili byte a byte nei test.
"""
import json

from .logica import (aggregati_categoria, aggregati_fornitore,
                     avvisi_stato, classifica_abc, conteggi_stati,
                     costo_riordino, credito_usato, dettaglio_ordine,
                     errori_referenziali, indice_clienti, indice_prodotti,
                     ordini_per_mese, pezzi_magazzino,
                     prodotti_sotto_minimo, proposte_riordino,
                     riepilogo_iva, spesa_cliente, statistiche,
                     top_clienti, top_prodotti_valore, totali_ordine,
                     trova_cliente, trova_ordine, valore_magazzino)
from .modelli import STATI_ORDINE
from .util import (bool_a_str, cmp_num, cmp_str, contiene_ci, data_breve,
                   minuscolo, ordina_copia, pad_destra, percentuale,
                   riga_tabella, ris_err, ris_ok, separatore, soldi,
                   soldi_euro, tronca, unisci_righe)


def intestazione(titolo):
    return [titolo, separatore(len(titolo.encode()))]


def riga_kv(chiave, valore):
    return pad_destra(chiave, 28) + valore


def report_generale(stato, categoria):
    righe = intestazione("REPORT MAGAZZINO")
    prodotti = stato["prodotti"]
    if categoria != "":
        prodotti = [p for p in prodotti
                    if minuscolo(p.categoria) == minuscolo(categoria)]
        righe.append(riga_kv("Categoria", categoria))
    stats = statistiche(stato)
    righe.append(riga_kv("Prodotti", f"{len(prodotti)} "
                         f"({stats['prodotti_attivi']} attivi in totale)"))
    righe.append(riga_kv("Pezzi a magazzino",
                         str(pezzi_magazzino(prodotti))))
    righe.append(riga_kv("Valore magazzino",
                         soldi_euro(valore_magazzino(prodotti))))
    righe.append(riga_kv("Clienti", f"{stats['clienti']} "
                         f"({stats['clienti_attivi']} attivi)"))
    righe.append(riga_kv("Ordini", str(stats["ordini"])))
    righe.append(riga_kv("Fatturato evaso",
                         soldi_euro(stats["fatturato_evaso"])))
    righe.append(riga_kv("Valore ordini aperti",
                         soldi_euro(stats["valore_aperto"])))
    for titolo, aggregati in (("Per categoria:",
                               aggregati_categoria(prodotti)),
                              ("Per fornitore:",
                               aggregati_fornitore(prodotti))):
        righe.append("")
        righe.append(titolo)
        righe.append(riga_tabella(
            ["Categoria" if "categoria" in titolo else "Fornitore",
             "Prodotti", "Pezzi", "Valore"], [22, 10, 10]))
        for g in aggregati:
            righe.append(riga_tabella(
                [g["chiave"], str(g["prodotti"]), str(g["pezzi"]),
                 soldi_euro(g["valore"])], [22, 10, 10]))
    righe.append("")
    sotto = prodotti_sotto_minimo(prodotti)
    righe.append(f"Sotto scorta minima: {len(sotto)}")
    for p in sotto:
        righe.append(f"  {p.sku} {pad_destra(tronca(p.nome, 30), 30)} "
                     f"scorta {p.scorta} minimo {p.minimo}")
    righe.append("")
    righe.append("Top 5 per valore di giacenza:")
    for p in top_prodotti_valore(prodotti, 5):
        righe.append(f"  {p.sku} {pad_destra(tronca(p.nome, 30), 30)} "
                     f"{soldi_euro(p.prezzo * p.scorta)}")
    return unisci_righe(righe)


def report_generale_json(stato):
    stats = statistiche(stato)
    mappa = {"prodotti": stats["prodotti"],
             "prodotti_attivi": stats["prodotti_attivi"],
             "clienti": stats["clienti"], "ordini": stats["ordini"],
             "pezzi": stats["pezzi"],
             "valore_magazzino_cents": stats["valore_magazzino"],
             "fatturato_evaso_cents": stats["fatturato_evaso"],
             "valore_aperto_cents": stats["valore_aperto"],
             "sotto_minimo": stats["sotto_minimo"]}
    return json.dumps(mappa, ensure_ascii=False, separators=(",", ":"))


def cmp_prodotti_per(criterio):
    if criterio == "prezzo":
        return lambda a, b: (cmp_num(a.prezzo, b.prezzo)
                             or cmp_str(a.sku, b.sku))
    if criterio == "scorta":
        return lambda a, b: (cmp_num(a.scorta, b.scorta)
                             or cmp_str(a.sku, b.sku))
    if criterio == "valore":
        return lambda a, b: (cmp_num(b.prezzo * b.scorta,
                                     a.prezzo * a.scorta)
                             or cmp_str(a.sku, b.sku))
    if criterio == "nome":
        return lambda a, b: (cmp_str(minuscolo(a.nome), minuscolo(b.nome))
                             or cmp_str(a.sku, b.sku))
    return lambda a, b: cmp_str(a.sku, b.sku)


def elenco_prodotti(stato, cerca, solo_attivi, criterio, limite):
    selezionati = []
    for p in stato["prodotti"]:
        if solo_attivi and not p.attivo:
            continue
        if cerca != "" and not any(
                contiene_ci(campo, cerca) for campo in
                (p.nome, p.sku, p.categoria, p.fornitore)):
            continue
        selezionati.append(p)
    ordinati = ordina_copia(selezionati, cmp_prodotti_per(criterio))
    mostrati = ordinati[:limite] if limite > 0 else ordinati
    righe = intestazione("ELENCO PRODOTTI")
    righe.append(riga_tabella(
        ["SKU", "Nome", "Categoria", "Prezzo", "IVA", "Scorta", "Attivo"],
        [9, 30, 16, 12, 5, 8]))
    for p in mostrati:
        righe.append(riga_tabella(
            [p.sku, p.nome, p.categoria, soldi(p.prezzo), f"{p.iva}%",
             str(p.scorta), bool_a_str(p.attivo)],
            [9, 30, 16, 12, 5, 8]))
    righe.append(f"Mostrati {len(mostrati)} di {len(selezionati)} prodotti")
    return unisci_righe(righe)


def elenco_ordini(stato, filtro_stato):
    idx_p = indice_prodotti(stato["prodotti"])
    idx_c = indice_clienti(stato["clienti"])
    selezionati = [o for o in stato["ordini"]
                   if filtro_stato == "" or o.stato == filtro_stato]
    ordinati = ordina_copia(selezionati, lambda a, b:
                            cmp_num(a.data, b.data) or cmp_str(a.id, b.id))
    righe = intestazione("ELENCO ORDINI")
    righe.append(riga_tabella(
        ["Ordine", "Data", "Cliente", "Stato", "Prio", "Pezzi", "Totale"],
        [8, 12, 10, 12, 6, 8]))
    totale_generale = 0
    for o in ordinati:
        cliente = idx_c.get(o.cliente)
        pezzi = totale = 0
        if cliente is not None:
            t = totali_ordine(o, idx_p, cliente)
            pezzi, totale = t["pezzi"], t["totale"]
        totale_generale += totale
        righe.append(riga_tabella(
            [o.id, data_breve(o.data), o.cliente, o.stato,
             str(o.priorita), str(pezzi), soldi_euro(totale)],
            [8, 12, 10, 12, 6, 8]))
    righe.append(f"Ordini: {len(ordinati)}  "
                 f"Totale: {soldi_euro(totale_generale)}")
    return unisci_righe(righe)


def fattura(stato, ordine_id):
    ordine = trova_ordine(stato["ordini"], ordine_id)
    if ordine is None:
        return ris_err(f"ordine sconosciuto: {ordine_id}")
    idx_p = indice_prodotti(stato["prodotti"])
    cliente = trova_cliente(stato["clienti"], ordine.cliente)
    if cliente is None:
        return ris_err(f"cliente sconosciuto: {ordine.cliente}")
    dettaglio = dettaglio_ordine(ordine, idx_p, cliente)
    totali = totali_ordine(ordine, idx_p, cliente)
    righe = intestazione(f"FATTURA {ordine.id}")
    righe.append(riga_kv("Cliente", f"{cliente.id} {cliente.nome} "
                         f"({cliente.citta})"))
    righe.append(riga_kv("Data ordine", data_breve(ordine.data)))
    righe.append(riga_kv("Stato", ordine.stato))
    righe.append(riga_kv("Sconto cliente", f"{cliente.sconto}%"))
    righe.append("")
    righe.append(riga_tabella(
        ["SKU", "Descrizione", "Qta", "Prezzo", "Netto", "IVA", "Totale"],
        [9, 30, 6, 12, 12, 6]))
    for r in dettaglio["righe"]:
        righe.append(riga_tabella(
            [r["sku"], r["nome"], str(r["qta"]), soldi(r["prezzo"]),
             soldi(r["netto"]), f"{r['aliquota']}%", soldi(r["totale"])],
            [9, 30, 6, 12, 12, 6]))
    righe.append(separatore(72))
    righe.append(riga_kv("Totale lordo", soldi_euro(totali["lordo"])))
    righe.append(riga_kv("Sconto", "-" + soldi_euro(totali["sconto"])))
    righe.append(riga_kv("Imponibile", soldi_euro(totali["netto"])))
    for voce in riepilogo_iva(dettaglio):
        righe.append(riga_kv(
            f"IVA {voce['aliquota']}% su {soldi(voce['imponibile'])}",
            soldi_euro(voce["imposta"])))
    righe.append(riga_kv("TOTALE", soldi_euro(totali["totale"])))
    return ris_ok(unisci_righe(righe))


def dettaglio_cliente(stato, cliente_id):
    cliente = trova_cliente(stato["clienti"], cliente_id)
    if cliente is None:
        return ris_err(f"cliente sconosciuto: {cliente_id}")
    idx_p = indice_prodotti(stato["prodotti"])
    righe = intestazione(f"CLIENTE {cliente.id}")
    righe.append(riga_kv("Nome", cliente.nome))
    righe.append(riga_kv("Citta", cliente.citta))
    righe.append(riga_kv("Sconto", f"{cliente.sconto}%"))
    righe.append(riga_kv("Attivo", bool_a_str(cliente.attivo)))
    righe.append(riga_kv("Credito massimo",
                         soldi_euro(cliente.credito_max)))
    usato = credito_usato(stato, cliente, idx_p)
    righe.append(riga_kv("Credito usato (aperti)",
                         f"{soldi_euro(usato)} "
                         f"({percentuale(usato, cliente.credito_max)})"))
    spesa = spesa_cliente(stato, cliente, idx_p)
    righe.append(riga_kv("Spesa evasa",
                         f"{soldi_euro(spesa['totale'])} in "
                         f"{spesa['ordini']} ordini"))
    righe.append("")
    righe.append("Ordini del cliente:")
    suoi = [o for o in stato["ordini"] if o.cliente == cliente.id]
    ordinati = ordina_copia(suoi, lambda a, b:
                            cmp_num(a.data, b.data) or cmp_str(a.id, b.id))
    for o in ordinati:
        t = totali_ordine(o, idx_p, cliente)
        righe.append(f"  {o.id} {data_breve(o.data)} "
                     f"{pad_destra(o.stato, 12)}{soldi_euro(t['totale'])}")
    if not ordinati:
        righe.append("  nessuno")
    return ris_ok(unisci_righe(righe))


def report_riordino(stato):
    proposte = proposte_riordino(stato)
    righe = intestazione("PROPOSTE DI RIORDINO")
    if not proposte:
        righe.append("Nessun prodotto sotto scorta minima.")
        return unisci_righe(righe)
    fornitore_corrente, subtotale = "", 0
    for proposta in proposte:
        if proposta["fornitore"] != fornitore_corrente:
            if fornitore_corrente != "":
                righe.append(f"  Subtotale {fornitore_corrente}: "
                             f"{soldi_euro(subtotale)}")
            fornitore_corrente, subtotale = proposta["fornitore"], 0
            righe.append(f"Fornitore: {fornitore_corrente}")
        subtotale += proposta["costo"]
        righe.append(f"  {proposta['sku']} "
                     f"{pad_destra(tronca(proposta['nome'], 30), 30)} "
                     f"scorta {proposta['scorta']} "
                     f"minimo {proposta['minimo']} "
                     f"ordina {proposta['qta']} "
                     f"costo {soldi_euro(proposta['costo'])}")
    righe.append(f"  Subtotale {fornitore_corrente}: "
                 f"{soldi_euro(subtotale)}")
    righe.append(f"Costo totale riordino: "
                 f"{soldi_euro(costo_riordino(proposte))}")
    return unisci_righe(righe)


def report_stats(stato):
    stats = statistiche(stato)
    idx_p = indice_prodotti(stato["prodotti"])
    idx_c = indice_clienti(stato["clienti"])
    righe = intestazione("STATISTICHE")
    righe.append(riga_kv("Prodotti", f"{stats['prodotti']} "
                         f"({stats['prodotti_attivi']} attivi)"))
    righe.append(riga_kv("Prezzo medio", soldi_euro(stats["prezzo_medio"])))
    righe.append(riga_kv("Prezzo mediano",
                         soldi_euro(stats["prezzo_mediano"])))
    righe.append(riga_kv("Valore magazzino",
                         soldi_euro(stats["valore_magazzino"])))
    righe.append(riga_kv("Sotto scorta minima", str(stats["sotto_minimo"])))
    righe.append(riga_kv("Fatturato evaso",
                         soldi_euro(stats["fatturato_evaso"])))
    righe.append(riga_kv("Valore ordini aperti",
                         soldi_euro(stats["valore_aperto"])))
    righe.append("")
    righe.append("Ordini per stato:")
    conteggi = conteggi_stati(stato["ordini"])
    for s in STATI_ORDINE:
        righe.append(f"  {pad_destra(s, 14)}{conteggi[s]} "
                     f"({percentuale(conteggi[s], stats['ordini'])})")
    righe.append("")
    righe.append("Ordini per mese (annullati esclusi):")
    for voce in ordini_per_mese(stato, idx_p, idx_c):
        righe.append(f"  {voce['mese']}  ordini {voce['ordini']}  "
                     f"totale {soldi_euro(voce['totale'])}")
    righe.append("")
    righe.append("Classificazione ABC per valore di giacenza:")
    abc = classifica_abc(stato["prodotti"])
    for classe in ("A", "B", "C"):
        righe.append(f"  {classe}: {abc['conteggi'][classe]} prodotti, "
                     f"{soldi_euro(abc['valori'][classe])} "
                     f"({percentuale(abc['valori'][classe], abc['totale'])})")
    righe.append("")
    righe.append("Top clienti per spesa evasa:")
    for voce in top_clienti(stato, idx_p, 5):
        righe.append(f"  {voce['id']} "
                     f"{pad_destra(tronca(voce['nome'], 28), 28)} "
                     f"ordini {voce['ordini']}  "
                     f"{soldi_euro(voce['totale'])}")
    return unisci_righe(righe)


def report_movimenti(stato, limite):
    righe = intestazione("MOVIMENTI MAGAZZINO")
    movimenti = stato["movimenti"]
    mostrati = movimenti[-limite:] if 0 < limite < len(movimenti) \
        else movimenti
    righe.append(riga_tabella(["Data", "Ordine", "SKU", "Delta", "Tipo"],
                              [12, 10, 10, 8]))
    for m in mostrati:
        righe.append(riga_tabella(
            [data_breve(m.data), m.ordine, m.sku, str(m.delta), m.tipo],
            [12, 10, 10, 8]))
    righe.append(f"Movimenti mostrati: {len(mostrati)} di {len(movimenti)}")
    return unisci_righe(righe)


def report_valida(stato, errori_caricamento):
    errori = list(errori_caricamento) + errori_referenziali(stato)
    avvisi = avvisi_stato(stato)
    righe = intestazione("VALIDAZIONE STATO")
    righe.append(riga_kv("Prodotti", str(len(stato["prodotti"]))))
    righe.append(riga_kv("Clienti", str(len(stato["clienti"]))))
    righe.append(riga_kv("Ordini", str(len(stato["ordini"]))))
    righe.append(riga_kv("Movimenti", str(len(stato["movimenti"]))))
    righe.append("")
    righe.append(f"Errori: {len(errori)}")
    righe.extend("  ERRORE " + e for e in errori)
    righe.append(f"Avvisi: {len(avvisi)}")
    righe.extend("  AVVISO " + a for a in avvisi)
    righe.append("Esito: VALIDO" if not errori else "Esito: NON VALIDO")
    return {"testo": unisci_righe(righe), "errori": len(errori),
            "avvisi": len(avvisi)}
