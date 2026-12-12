#!/usr/bin/env python3
"""Gestionale magazzino/ordini: CLI multi-modulo in Python.

Gemello di bench/maturita/gestionale.n3, stesso comportamento:
  python3 bench/maturita/python/gestionale.py aiuto
"""
import sys

from moduli.autotest import esegui_autotest
from moduli.io_dati import (carica_stato, importa_clienti_json,
                            importa_ordini_json, importa_prodotti_csv,
                            prodotti_a_csv, salva_stato,
                            scrivi_testo_atomico)
from moduli.logica import (avvisi_stato, errori_referenziali,
                           evadi_ordine, trova_ordine)
from moduli.modelli import STATI_ORDINE
from moduli.report import (dettaglio_cliente, elenco_ordini,
                           elenco_prodotti, fattura, report_generale,
                           report_generale_json, report_movimenti,
                           report_riordino, report_stats, report_valida)
from moduli.util import (cli_parse, data_breve, intero_da_str, parse_iso,
                         ris_err, ris_ok, soldi_euro, unisci_righe)


def testo_aiuto():
    return unisci_righe([
        "GESTIONALE MAGAZZINO/ORDINI",
        "Uso: gestionale <comando> [opzioni]",
        "",
        "Comandi:",
        "  aiuto                          questo testo",
        "  importa --prodotti P.csv --clienti C.json --ordini O.json --stato S.json",
        "  valida --stato S.json          validazione completa dello stato",
        "  report --stato S.json [--categoria X] [--json]",
        "  elenco --stato S.json [--cerca T] [--solo-attivi]",
        "         [--ordina sku|nome|prezzo|scorta|valore] [--limite N]",
        "  ordini --stato S.json [--stato-ordine nuovo|confermato|evaso|annullato]",
        "  cliente --stato S.json --id C1",
        "  fattura --stato S.json --ordine O1",
        "  evadi --stato S.json --ordine O1 [--simula] [--data AAAA-MM-GG]",
        "  riordino --stato S.json",
        "  stats --stato S.json",
        "  movimenti --stato S.json [--limite N]",
        "  export --stato S.json --out prodotti.csv",
        "  autotest                       test interni",
        "",
        "Codici di uscita: 0 ok, 1 errore applicativo, 2 uso errato.",
    ])


def opzione(opzioni, nome, predefinita=""):
    return opzioni.get(nome, predefinita)


def opzione_intera(opzioni, nome, predefinita):
    if nome not in opzioni:
        return ris_ok(predefinita)
    r = intero_da_str(opzioni[nome])
    if not r["ok"]:
        return ris_err(f"opzione --{nome}: {r['error']}")
    return r


def errore(messaggio):
    print("ERRORE: " + messaggio)
    return 1


def errore_uso(messaggio):
    print("ERRORE: " + messaggio)
    print("Prova: gestionale aiuto")
    return 2


def comando_importa(opzioni):
    percorso_prodotti = opzione(opzioni, "prodotti")
    percorso_clienti = opzione(opzioni, "clienti")
    percorso_ordini = opzione(opzioni, "ordini")
    percorso_stato = opzione(opzioni, "stato")
    if not all([percorso_prodotti, percorso_clienti, percorso_ordini,
                percorso_stato]):
        return errore_uso("importa richiede --prodotti, --clienti, "
                          "--ordini e --stato")
    prodotti = importa_prodotti_csv(percorso_prodotti)
    if not prodotti["ok"]:
        return errore(prodotti["error"])
    clienti = importa_clienti_json(percorso_clienti)
    if not clienti["ok"]:
        return errore(clienti["error"])
    ordini = importa_ordini_json(percorso_ordini)
    if not ordini["ok"]:
        return errore(ordini["error"])
    stato = {"prodotti": prodotti["value"]["prodotti"],
             "clienti": clienti["value"]["clienti"],
             "ordini": ordini["value"]["ordini"], "movimenti": []}
    errori = (prodotti["value"]["errori"] + clienti["value"]["errori"]
              + ordini["value"]["errori"] + errori_referenziali(stato))
    if errori:
        print(f"Importazione rifiutata, {len(errori)} errori:")
        for e in errori:
            print("  ERRORE " + e)
        return 1
    salvato = salva_stato(percorso_stato, stato)
    if not salvato["ok"]:
        return errore(salvato["error"])
    print(f"Importati {len(stato['prodotti'])} prodotti, "
          f"{len(stato['clienti'])} clienti, "
          f"{len(stato['ordini'])} ordini")
    print("Stato scritto in " + percorso_stato)
    avvisi = avvisi_stato(stato)
    print(f"Avvisi: {len(avvisi)}")
    for a in avvisi:
        print("  AVVISO " + a)
    return 0


def _carica(percorso_stato):
    caricato = carica_stato(percorso_stato)
    if not caricato["ok"]:
        return None, errore(caricato["error"])
    return caricato["value"], None


def comando_valida(percorso_stato):
    caricato, codice = _carica(percorso_stato)
    if codice is not None:
        return codice
    esito = report_valida(caricato["stato"], caricato["errori"])
    print(esito["testo"])
    return 1 if esito["errori"] > 0 else 0


def comando_report(percorso_stato, opzioni, flags):
    caricato, codice = _carica(percorso_stato)
    if codice is not None:
        return codice
    if flags.get("json"):
        print(report_generale_json(caricato["stato"]))
    else:
        print(report_generale(caricato["stato"],
                              opzione(opzioni, "categoria")))
    return 0


def comando_elenco(percorso_stato, opzioni, flags):
    caricato, codice = _carica(percorso_stato)
    if codice is not None:
        return codice
    limite = opzione_intera(opzioni, "limite", 0)
    if not limite["ok"]:
        return errore_uso(limite["error"])
    criterio = opzione(opzioni, "ordina", "sku")
    if criterio not in ("sku", "nome", "prezzo", "scorta", "valore"):
        return errore_uso("criterio di ordinamento sconosciuto: "
                          + criterio)
    print(elenco_prodotti(caricato["stato"], opzione(opzioni, "cerca"),
                          bool(flags.get("solo-attivi")), criterio,
                          limite["value"]))
    return 0


def comando_ordini(percorso_stato, opzioni):
    caricato, codice = _carica(percorso_stato)
    if codice is not None:
        return codice
    filtro = opzione(opzioni, "stato-ordine")
    if filtro != "" and filtro not in STATI_ORDINE:
        return errore_uso("stato ordine sconosciuto: " + filtro)
    print(elenco_ordini(caricato["stato"], filtro))
    return 0


def comando_cliente(percorso_stato, opzioni):
    id_ = opzione(opzioni, "id")
    if id_ == "":
        return errore_uso("cliente richiede --id")
    caricato, codice = _carica(percorso_stato)
    if codice is not None:
        return codice
    esito = dettaglio_cliente(caricato["stato"], id_)
    if not esito["ok"]:
        return errore(esito["error"])
    print(esito["value"])
    return 0


def comando_fattura(percorso_stato, opzioni):
    id_ = opzione(opzioni, "ordine")
    if id_ == "":
        return errore_uso("fattura richiede --ordine")
    caricato, codice = _carica(percorso_stato)
    if codice is not None:
        return codice
    esito = fattura(caricato["stato"], id_)
    if not esito["ok"]:
        return errore(esito["error"])
    print(esito["value"])
    return 0


def comando_evadi(percorso_stato, opzioni, flags):
    id_ = opzione(opzioni, "ordine")
    if id_ == "":
        return errore_uso("evadi richiede --ordine")
    caricato, codice = _carica(percorso_stato)
    if codice is not None:
        return codice
    stato = caricato["stato"]
    ordine = trova_ordine(stato["ordini"], id_)
    data_movimento = ordine.data if ordine is not None else 0
    data_testo = opzione(opzioni, "data")
    if data_testo != "":
        parsed = parse_iso(data_testo)
        if not parsed["ok"]:
            return errore_uso("data non valida: " + data_testo)
        data_movimento = parsed["value"]
    simula = bool(flags.get("simula"))
    esito = evadi_ordine(stato, id_, simula, data_movimento)
    if not esito["ok"]:
        return errore(f"evasione {id_} rifiutata: {esito['error']}")
    if simula:
        print(f"Simulazione evasione {id_} (nessuna modifica):")
    else:
        salvato = salva_stato(percorso_stato, stato)
        if not salvato["ok"]:
            return errore(salvato["error"])
        print(f"Ordine {id_} evaso il {data_breve(data_movimento)}:")
    for messaggio in esito["value"]["messaggi"]:
        print("  " + messaggio)
    print(f"Pezzi: {esito['value']['pezzi']}  "
          f"Totale fattura: {soldi_euro(esito['value']['totale'])}")
    return 0


def comando_semplice(comando, percorso_stato, opzioni):
    caricato, codice = _carica(percorso_stato)
    if codice is not None:
        return codice
    stato = caricato["stato"]
    if comando == "riordino":
        print(report_riordino(stato))
        return 0
    if comando == "stats":
        print(report_stats(stato))
        return 0
    if comando == "movimenti":
        limite = opzione_intera(opzioni, "limite", 0)
        if not limite["ok"]:
            return errore_uso(limite["error"])
        print(report_movimenti(stato, limite["value"]))
        return 0
    return errore_uso("comando sconosciuto: " + comando)


def comando_export(percorso_stato, opzioni):
    out = opzione(opzioni, "out")
    if out == "":
        return errore_uso("export richiede --out")
    caricato, codice = _carica(percorso_stato)
    if codice is not None:
        return codice
    csv_testo = prodotti_a_csv(caricato["stato"]["prodotti"])
    if not csv_testo["ok"]:
        return errore(csv_testo["error"])
    scritto = scrivi_testo_atomico(out, csv_testo["value"])
    if not scritto["ok"]:
        return errore(scritto["error"])
    print(f"Esportati {len(caricato['stato']['prodotti'])} "
          f"prodotti in {out}")
    return 0


def main(argv):
    sys.stdout.reconfigure(encoding="utf-8", errors="surrogateescape")
    parsed = cli_parse(argv,
                       ["stato", "prodotti", "clienti", "ordini",
                        "categoria", "cerca", "ordina", "limite", "id",
                        "ordine", "out", "data", "stato-ordine"],
                       ["json", "simula", "solo-attivi"])
    if not parsed["ok"]:
        return errore_uso("argomenti non validi: " + parsed["error"])
    opzioni = parsed["value"]["options"]
    flags = parsed["value"]["flags"]
    posizionali = parsed["value"]["positional"]
    if not posizionali:
        print(testo_aiuto())
        return 2
    comando = posizionali[0]
    if len(posizionali) > 1:
        return errore_uso("argomenti extra: " + posizionali[1])
    if comando == "aiuto":
        print(testo_aiuto())
        return 0
    if comando == "autotest":
        falliti = esegui_autotest(
            "bench/maturita/lavoro/autotest_stato.json")
        return 1 if falliti > 0 else 0
    if comando == "importa":
        return comando_importa(opzioni)
    percorso_stato = opzione(opzioni, "stato")
    if percorso_stato == "":
        return errore_uso(f"il comando {comando} richiede --stato")
    if comando == "valida":
        return comando_valida(percorso_stato)
    if comando == "report":
        return comando_report(percorso_stato, opzioni, flags)
    if comando == "elenco":
        return comando_elenco(percorso_stato, opzioni, flags)
    if comando == "ordini":
        return comando_ordini(percorso_stato, opzioni)
    if comando == "cliente":
        return comando_cliente(percorso_stato, opzioni)
    if comando == "fattura":
        return comando_fattura(percorso_stato, opzioni)
    if comando == "evadi":
        return comando_evadi(percorso_stato, opzioni, flags)
    if comando == "export":
        return comando_export(percorso_stato, opzioni)
    if comando in ("riordino", "stats", "movimenti"):
        return comando_semplice(comando, percorso_stato, opzioni)
    return errore_uso("comando sconosciuto: " + comando)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
