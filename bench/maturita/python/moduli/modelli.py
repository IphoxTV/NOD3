"""Record di dominio, schemi JSON e validazione strutturale."""
import re
from dataclasses import dataclass

from .util import data_breve, parse_iso, ris_err, ris_ok, vuoto


@dataclass
class Prodotto:
    sku: str
    nome: str
    categoria: str
    prezzo: int
    iva: int
    scorta: int
    minimo: int
    fornitore: str
    attivo: bool


@dataclass
class Cliente:
    id: str
    nome: str
    citta: str
    sconto: int
    credito_max: int
    attivo: bool


@dataclass
class Riga:
    sku: str
    qta: int


@dataclass
class Ordine:
    id: str
    cliente: str
    data: int
    stato: str
    priorita: int
    righe: list


@dataclass
class Movimento:
    data: int
    ordine: str
    sku: str
    delta: int
    tipo: str


ALIQUOTE_IVA = [4, 10, 22]
STATI_ORDINE = ["nuovo", "confermato", "evaso", "annullato"]
STATI_APERTI = ["nuovo", "confermato"]
TIPI_MOVIMENTO = ["evasione", "carico", "rettifica"]


def aliquote_iva():
    return ALIQUOTE_IVA


def stati_ordine():
    return STATI_ORDINE


def stati_aperti():
    return STATI_APERTI


def _int_min(minimo, massimo=None):
    regola = {"type": "int", "min": minimo, "required": True}
    if massimo is not None:
        regola["max"] = massimo
    return regola


SCHEMA_PRODOTTO = {
    "sku": "str", "nome": "str", "categoria": "str",
    "prezzo": _int_min(0), "iva": _int_min(0), "scorta": _int_min(0),
    "minimo": _int_min(0), "fornitore": "str", "attivo": "bool",
}
SCHEMA_CLIENTE = {
    "id": "str", "nome": "str", "citta": "str",
    "sconto": _int_min(0, 60), "credito_max": _int_min(0), "attivo": "bool",
}
SCHEMA_RIGA = {"sku": "str", "qta": _int_min(1)}
SCHEMA_ORDINE = {
    "id": "str", "cliente": "str", "data": "str", "stato": "str",
    "priorita": _int_min(1, 5), "righe": "list",
}
SCHEMA_MOVIMENTO = {
    "data": "str", "ordine": "str", "sku": "str",
    "delta": {"type": "int", "required": True}, "tipo": "str",
}


def schema_validate(schema, dati):
    """Replica del contratto std/schema: ok/value/error, campi extra
    rifiutati, nessun dettaglio sul campo che ha fallito."""
    if not isinstance(dati, dict):
        return ris_err("schema_invalid")
    if set(dati) - set(schema):
        return ris_err("schema_invalid")
    for campo, regola in schema.items():
        if isinstance(regola, str):
            regola = {"type": regola}
        if campo not in dati:
            if regola.get("required"):
                return ris_err("schema_invalid")
            continue
        valore = dati[campo]
        tipo = regola["type"]
        if tipo == "str" and not isinstance(valore, str):
            return ris_err("schema_invalid")
        if tipo == "bool" and not isinstance(valore, bool):
            return ris_err("schema_invalid")
        if tipo == "list" and not isinstance(valore, list):
            return ris_err("schema_invalid")
        if tipo == "int":
            if not isinstance(valore, int) or isinstance(valore, bool):
                return ris_err("schema_invalid")
            if "min" in regola and valore < regola["min"]:
                return ris_err("schema_invalid")
            if "max" in regola and valore > regola["max"]:
                return ris_err("schema_invalid")
    return ris_ok(dati)


def sku_valido(sku):
    return re.fullmatch(r"[A-Z]{3}-[0-9]{3}", sku) is not None


def id_cliente_valido(id_):
    return re.fullmatch(r"C[0-9]+", id_) is not None


def id_ordine_valido(id_):
    return re.fullmatch(r"O[0-9]+", id_) is not None


def valida_prodotto(p, errori):
    n = 0
    prefisso = f"prodotto {p.sku}: "
    controlli = [
        (not sku_valido(p.sku), "SKU non valido (formato AAA-123)"),
        (vuoto(p.nome), "nome vuoto"),
        (len(p.nome.encode()) > 80, "nome troppo lungo"),
        (vuoto(p.categoria), "categoria vuota"),
        (vuoto(p.fornitore), "fornitore vuoto"),
        (p.prezzo <= 0,
         "prezzo deve essere un intero positivo (centesimi)"),
        (p.iva not in ALIQUOTE_IVA,
         f"aliquota IVA non ammessa: {p.iva}"),
        (p.scorta < 0, "scorta deve essere un intero >= 0"),
        (p.minimo < 0, "scorta minima deve essere un intero >= 0"),
        (p.minimo > 100000, "scorta minima irrealistica"),
    ]
    for fallito, messaggio in controlli:
        if fallito:
            errori.append(prefisso + messaggio)
            n += 1
    return n


def valida_cliente(c, errori):
    n = 0
    prefisso = f"cliente {c.id}: "
    controlli = [
        (not id_cliente_valido(c.id), "id non valido (formato C123)"),
        (vuoto(c.nome), "nome vuoto"),
        (vuoto(c.citta), "citta vuota"),
        (not 0 <= c.sconto <= 60,
         "sconto deve essere un intero tra 0 e 60"),
        (c.credito_max < 0,
         "credito massimo deve essere un intero >= 0"),
    ]
    for fallito, messaggio in controlli:
        if fallito:
            errori.append(prefisso + messaggio)
            n += 1
    return n


def valida_riga(r, prefisso, errori):
    n = 0
    controlli = [
        (not sku_valido(r.sku), f"SKU riga non valido: {r.sku}"),
        (r.qta <= 0, "quantita deve essere un intero positivo"),
        (r.qta > 10000, f"quantita irrealistica: {r.qta}"),
    ]
    for fallito, messaggio in controlli:
        if fallito:
            errori.append(prefisso + messaggio)
            n += 1
    return n


def valida_ordine(o, errori):
    n = 0
    prefisso = f"ordine {o.id}: "
    controlli = [
        (not id_ordine_valido(o.id), "id non valido (formato O123)"),
        (not id_cliente_valido(o.cliente),
         f"cliente non valido: {o.cliente}"),
        (o.stato not in STATI_ORDINE, f"stato non ammesso: {o.stato}"),
        (not 1 <= o.priorita <= 5,
         "priorita deve essere un intero tra 1 e 5"),
        (len(o.righe) == 0, "nessuna riga"),
        (len(o.righe) > 200, "troppe righe"),
    ]
    for fallito, messaggio in controlli:
        if fallito:
            errori.append(prefisso + messaggio)
            n += 1
    for r in o.righe:
        n += valida_riga(r, prefisso, errori)
    return n


def valida_movimento(m, errori):
    n = 0
    prefisso = f"movimento {m.ordine}/{m.sku}: "
    controlli = [
        (not sku_valido(m.sku), "SKU non valido"),
        (m.tipo not in TIPI_MOVIMENTO, f"tipo non ammesso: {m.tipo}"),
        (m.delta == 0, "delta deve essere un intero diverso da 0"),
    ]
    for fallito, messaggio in controlli:
        if fallito:
            errori.append(prefisso + messaggio)
            n += 1
    return n


def prodotto_a_mappa(p):
    return {"sku": p.sku, "nome": p.nome, "categoria": p.categoria,
            "prezzo": p.prezzo, "iva": p.iva, "scorta": p.scorta,
            "minimo": p.minimo, "fornitore": p.fornitore,
            "attivo": p.attivo}


def prodotto_da_mappa(m):
    v = schema_validate(SCHEMA_PRODOTTO, m)
    if not v["ok"]:
        return ris_err("schema prodotto non valido")
    d = v["value"]
    return ris_ok(Prodotto(d["sku"], d["nome"], d["categoria"], d["prezzo"],
                           d["iva"], d["scorta"], d["minimo"],
                           d["fornitore"], d["attivo"]))


def cliente_a_mappa(c):
    return {"id": c.id, "nome": c.nome, "citta": c.citta,
            "sconto": c.sconto, "credito_max": c.credito_max,
            "attivo": c.attivo}


def cliente_da_mappa(m):
    v = schema_validate(SCHEMA_CLIENTE, m)
    if not v["ok"]:
        return ris_err("schema cliente non valido")
    d = v["value"]
    return ris_ok(Cliente(d["id"], d["nome"], d["citta"], d["sconto"],
                          d["credito_max"], d["attivo"]))


def riga_a_mappa(r):
    return {"sku": r.sku, "qta": r.qta}


def riga_da_mappa(m):
    v = schema_validate(SCHEMA_RIGA, m)
    if not v["ok"]:
        return ris_err("schema riga non valido")
    d = v["value"]
    return ris_ok(Riga(d["sku"], d["qta"]))


def ordine_a_mappa(o):
    return {"id": o.id, "cliente": o.cliente, "data": data_breve(o.data),
            "stato": o.stato, "priorita": o.priorita,
            "righe": [riga_a_mappa(r) for r in o.righe]}


def ordine_da_mappa(m):
    v = schema_validate(SCHEMA_ORDINE, m)
    if not v["ok"]:
        return ris_err("schema ordine non valido")
    d = v["value"]
    dp = parse_iso(d["data"])
    if not dp["ok"]:
        return ris_err("data ordine non valida: " + d["data"])
    righe = []
    for rm in d["righe"]:
        if not isinstance(rm, dict):
            return ris_err("riga ordine non e una mappa")
        rr = riga_da_mappa(rm)
        if not rr["ok"]:
            return rr
        righe.append(rr["value"])
    return ris_ok(Ordine(d["id"], d["cliente"], dp["value"], d["stato"],
                         d["priorita"], righe))


def movimento_a_mappa(m):
    return {"data": data_breve(m.data), "ordine": m.ordine, "sku": m.sku,
            "delta": m.delta, "tipo": m.tipo}


def movimento_da_mappa(m):
    v = schema_validate(SCHEMA_MOVIMENTO, m)
    if not v["ok"]:
        return ris_err("schema movimento non valido")
    d = v["value"]
    dp = parse_iso(d["data"])
    if not dp["ok"]:
        return ris_err("data movimento non valida: " + d["data"])
    return ris_ok(Movimento(dp["value"], d["ordine"], d["sku"],
                            d["delta"], d["tipo"]))
