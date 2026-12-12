"""Test interni, dati in memoria piu giro salva/carica su file.

Stesse asserzioni e stesso formato di output di std/test in NOD3:
"ok <nome>" / "FAIL <nome>", riepilogo "autotest: P passed, F failed".
"""
import csv
import io
import json

from .io_dati import carica_stato, prodotti_a_csv, salva_stato
from .logica import (classifica_abc, costo_riordino, errori_referenziali,
                     evadi_ordine, indice_prodotti, prodotti_sotto_minimo,
                     proposte_riordino, statistiche, totali_ordine,
                     trova_cliente, trova_ordine, valore_magazzino)
from .modelli import (Cliente, Ordine, Prodotto, Riga, id_cliente_valido,
                      id_ordine_valido, prodotto_da_mappa, sku_valido,
                      valida_prodotto)
from .report import fattura, report_generale, report_stats
from .util import (bool_da_str, cmp_num, cmp_str, contiene_ci,
                   intero_da_str, mediana_num, ordina_copia, parse_iso,
                   percentuale, quota_pct, soldi, tronca, unici_str)


class Suite:
    def __init__(self, nome):
        self.nome, self.passati, self.falliti = nome, 0, []

    def assert_(self, nome, condizione):
        if condizione:
            self.passati += 1
            print("ok " + nome)
        else:
            self.falliti.append(nome)
            print("FAIL " + nome)
        return condizione

    def assert_eq(self, nome, ottenuto, atteso):
        return self.assert_(nome, ottenuto == atteso)

    def summary(self):
        print(f"{self.nome}: {self.passati} passed, "
              f"{len(self.falliti)} failed")
        return len(self.falliti)


def stato_di_prova():
    prodotti = [
        Prodotto("CAN-001", "Penna blu", "Cancelleria", 150, 22, 100,
                 20, "Alfa", True),
        Prodotto("CAN-002", "Quaderno A4", "Cancelleria", 450, 22, 5,
                 20, "Alfa", True),
        Prodotto("ELE-001", "Mouse wireless", "Elettronica", 2599, 22,
                 30, 10, "Beta", True),
        Prodotto("ALI-001", "Caffe 1kg", "Alimentari", 1299, 10, 0,
                 5, "Gamma", True),
    ]
    clienti = [
        Cliente("C1", "Bar Centrale", "Torino", 10, 100000, True),
        Cliente("C2", "Studio Bianchi", "Milano", 0, 5000, True),
    ]
    d1 = parse_iso("2026-12-01")["value"]
    d2 = parse_iso("2026-12-10")["value"]
    ordini = [
        Ordine("O1", "C1", d1, "confermato", 3,
               [Riga("CAN-001", 10), Riga("ELE-001", 2)]),
        Ordine("O2", "C2", d2, "nuovo", 1, [Riga("CAN-002", 50)]),
        Ordine("O3", "C1", d2, "evaso", 2, [Riga("ALI-001", 3)]),
    ]
    return {"prodotti": prodotti, "clienti": clienti,
            "ordini": ordini, "movimenti": []}


def esegui_autotest(percorso_temp):
    s = Suite("autotest")
    s.assert_eq("soldi zero", soldi(0), "0,00")
    s.assert_eq("soldi centesimi", soldi(5), "0,05")
    s.assert_eq("soldi migliaia", soldi(123456), "1.234,56")
    s.assert_eq("soldi negativo", soldi(-123456), "-1.234,56")
    s.assert_eq("soldi milioni", soldi(123456789), "1.234.567,89")
    s.assert_eq("percentuale meta", percentuale(1, 2), "50,0%")
    s.assert_eq("percentuale zero totale", percentuale(5, 0), "0,0%")
    s.assert_eq("percentuale terzo", percentuale(1, 3), "33,3%")
    s.assert_eq("quota pct esatta", quota_pct(10000, 22), 2200)
    s.assert_eq("quota pct arrotonda su", quota_pct(1050, 10), 105)
    s.assert_eq("quota pct half up", quota_pct(1055, 10), 106)
    s.assert_eq("quota pct negativa", quota_pct(-1055, 10), -106)
    s.assert_eq("intero da str ok", intero_da_str(" 42 ")["value"], 42)
    s.assert_("intero da str ko", not intero_da_str("4.2")["ok"])
    s.assert_("intero da str vuoto", not intero_da_str("")["ok"])
    s.assert_eq("bool si", bool_da_str("si")["value"], True)
    s.assert_("bool ko", not bool_da_str("forse")["ok"])
    s.assert_("contiene ci", contiene_ci("Mouse Wireless", "wire"))
    s.assert_("contiene ci ko", not contiene_ci("Mouse", "tastiera"))
    s.assert_eq("tronca", tronca("abcdefghij", 6), "abcd..")
    s.assert_eq("mediana dispari", mediana_num([3, 1, 2]), 2)
    s.assert_eq("mediana pari", mediana_num([1, 2, 3, 4]), 2.5)
    s.assert_eq("unici", len(unici_str(["a", "b", "a"])), 2)
    parole = ordina_copia(["pera", "mela", "kiwi"], cmp_str)
    s.assert_eq("ordina str primo", parole[0], "kiwi")
    s.assert_eq("ordina str ultimo", parole[2], "pera")
    numeri = ordina_copia([5, 3, 9, 3, 1], lambda a, b: cmp_num(b, a))
    s.assert_eq("ordina desc", numeri[0], 9)
    s.assert_eq("ordina desc ultimo", numeri[4], 1)
    s.assert_("sku valido", sku_valido("CAN-001"))
    s.assert_("sku invalido", not sku_valido("can-1"))
    s.assert_("id cliente", id_cliente_valido("C12"))
    s.assert_("id ordine ko", not id_ordine_valido("X1"))
    errori = []
    cattivo = Prodotto("x", "", "", -5, 7, -1, 0, "", True)
    s.assert_("prodotto cattivo molti errori",
              valida_prodotto(cattivo, errori) >= 6)
    errori2 = []
    buono = Prodotto("CAN-009", "Gomma", "Cancelleria", 80, 22, 10, 2,
                     "Alfa", True)
    s.assert_eq("prodotto buono", valida_prodotto(buono, errori2), 0)
    base = {"sku": "CAN-001", "nome": "x", "categoria": "c",
            "prezzo": 100, "iva": 22, "scorta": 1, "minimo": 0,
            "fornitore": "f", "attivo": True}
    s.assert_("schema rifiuta campo extra",
              not prodotto_da_mappa({**base, "sorpresa": 1})["ok"])
    s.assert_("schema rifiuta prezzo str",
              not prodotto_da_mappa({**base, "prezzo": "cento"})["ok"])
    righe_csv = list(csv.reader(io.StringIO('a,b\n"x,y",2\n')))
    s.assert_("csv quoted", righe_csv[1][0] == "x,y")
    try:
        list(csv.reader(io.StringIO('"aperto'), strict=True))
        csv_ko = False
    except csv.Error:
        csv_ko = True
    s.assert_("csv invalido", csv_ko)
    s.assert_("json ok", json.loads('{"a": [1, 2]}')["a"][1] == 2)
    try:
        json.loads("{a:1}")
        json_ko = False
    except json.JSONDecodeError:
        json_ko = True
    s.assert_("json invalido", json_ko)
    stato = stato_di_prova()
    s.assert_eq("errori referenziali zero",
                len(errori_referenziali(stato)), 0)
    idx_p = indice_prodotti(stato["prodotti"])
    cliente = trova_cliente(stato["clienti"], "C1")
    ordine = trova_ordine(stato["ordini"], "O1")
    totali = totali_ordine(ordine, idx_p, cliente)
    s.assert_eq("totale lordo O1", totali["lordo"], 6698)
    s.assert_eq("totale sconto O1", totali["sconto"], 670)
    s.assert_eq("totale netto O1", totali["netto"], 6028)
    s.assert_eq("pezzi O1", totali["pezzi"], 12)
    s.assert_eq("valore magazzino", valore_magazzino(stato["prodotti"]),
                150 * 100 + 450 * 5 + 2599 * 30)
    s.assert_eq("sotto minimo",
                len(prodotti_sotto_minimo(stato["prodotti"])), 2)
    proposte = proposte_riordino(stato)
    s.assert_eq("proposte riordino", len(proposte), 2)
    s.assert_("costo riordino positivo", costo_riordino(proposte) > 0)
    abc = classifica_abc(stato["prodotti"])
    s.assert_eq("abc totale", abc["totale"],
                valore_magazzino(stato["prodotti"]))
    stats = statistiche(stato)
    s.assert_eq("stats prodotti", stats["prodotti"], 4)
    s.assert_eq("stats ordini", stats["ordini"], 3)
    data_mov = parse_iso("2026-12-12")["value"]
    sim = evadi_ordine(stato, "O1", True, data_mov)
    s.assert_("evasione simulata ok", sim["ok"])
    s.assert_eq("simulazione non muta scorta", idx_p["CAN-001"].scorta, 100)
    s.assert_eq("simulazione non muta stato", ordine.stato, "confermato")
    vera = evadi_ordine(stato, "O1", False, data_mov)
    s.assert_("evasione vera ok", vera["ok"])
    s.assert_eq("scorta decrementata", idx_p["CAN-001"].scorta, 90)
    s.assert_eq("ordine evaso", ordine.stato, "evaso")
    s.assert_eq("movimenti registrati", len(stato["movimenti"]), 2)
    s.assert_("doppia evasione rifiutata",
              not evadi_ordine(stato, "O1", False, data_mov)["ok"])
    s.assert_("evasione senza scorta rifiutata",
              not evadi_ordine(stato, "O2", False, data_mov)["ok"])
    s.assert_("evasione ordine ignoto",
              not evadi_ordine(stato, "O99", False, data_mov)["ok"])
    salvato = salva_stato(percorso_temp, stato)
    s.assert_("salva stato", salvato["ok"])
    caricato = carica_stato(percorso_temp)
    s.assert_("carica stato", caricato["ok"])
    if caricato["ok"]:
        stato2 = caricato["value"]["stato"]
        s.assert_eq("stato ricaricato prodotti", len(stato2["prodotti"]), 4)
        s.assert_eq("stato ricaricato errori",
                    len(caricato["value"]["errori"]), 0)
        idx2 = indice_prodotti(stato2["prodotti"])
        s.assert_eq("scorta persistita", idx2["CAN-001"].scorta, 90)
        s.assert_eq("movimenti persistiti", len(stato2["movimenti"]), 2)
    esportato = prodotti_a_csv(stato["prodotti"])
    s.assert_("export csv ok", esportato["ok"])
    if esportato["ok"]:
        riparsato = list(csv.reader(io.StringIO(esportato["value"])))
        s.assert_("export csv riparsato", len(riparsato) == 5)
    fatt = fattura(stato, "O3")
    s.assert_("fattura ok", fatt["ok"] and len(fatt["value"]) > 100)
    s.assert_("report generale", len(report_generale(stato, "")) > 200)
    s.assert_("report stats", len(report_stats(stato)) > 200)
    return s.summary()
