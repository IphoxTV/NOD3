"""Helper generici del gestionale (nessuna logica di dominio).

Convenzione errori: dict {"ok", "value", "error"} come la std NOD3,
per mantenere identici messaggi e flussi tra le due implementazioni.
"""
import math
import re
from datetime import datetime, timezone
from functools import cmp_to_key


def ris_ok(valore):
    return {"ok": True, "value": valore, "error": None}


def ris_err(messaggio):
    return {"ok": False, "value": None, "error": messaggio}


def e_intero(x):
    return isinstance(x, int) and not isinstance(x, bool) or (
        isinstance(x, float) and x.is_integer())


def intero_da_str(s):
    t = s.strip(" \t\n\r")
    if t == "":
        return ris_err("intero vuoto")
    if not re.fullmatch(r"[+-]?[0-9]+", t):
        return ris_err("intero non valido: " + s)
    return ris_ok(int(t))


def bool_da_str(s):
    t = minuscolo(s.strip(" \t\n\r"))
    if t in ("si", "true", "1"):
        return ris_ok(True)
    if t in ("no", "false", "0"):
        return ris_ok(False)
    return ris_err("booleano non valido: " + s)


def bool_a_str(b):
    return "si" if b else "no"


def quota_pct(importo, pct):
    segno = -1 if importo < 0 else 1
    return segno * ((abs(importo) * pct + 50) // 100)


def _raggruppa(n):
    s = str(n)
    parti = []
    while len(s) > 3:
        parti.append(s[-3:])
        s = s[:-3]
    parti.append(s)
    return ".".join(reversed(parti))


def soldi(centesimi):
    segno = "-" if centesimi < 0 else ""
    c = abs(centesimi)
    return f"{segno}{_raggruppa(c // 100)},{c % 100:02d}"


def soldi_euro(centesimi):
    return soldi(centesimi) + " EUR"


def percentuale(parte, totale):
    if totale == 0:
        return "0,0%"
    decimi = math.floor((parte * 1000) / totale + 0.5)
    return f"{decimi // 10},{decimi % 10}%"


def _len_byte(s):
    return len(s.encode("utf-8", "surrogateescape"))


def pad_destra(s, larghezza):
    mancano = larghezza - _len_byte(s)
    return s + " " * mancano if mancano > 0 else s


def tronca(s, larghezza):
    b = s.encode("utf-8", "surrogateescape")
    if len(b) <= larghezza:
        return s
    if larghezza <= 2:
        return b[:larghezza].decode("utf-8", "surrogateescape")
    return b[:larghezza - 2].decode("utf-8", "surrogateescape") + ".."


def minuscolo(s):
    # lower() di NOD3 e solo ASCII: replica esatta.
    return "".join(chr(ord(c) + 32) if "A" <= c <= "Z" else c for c in s)


def contiene_ci(testo, ago):
    return ago == "" or minuscolo(ago) in minuscolo(testo)


def vuoto(s):
    return s.strip(" \t\n\r") == ""


def unisci_righe(righe):
    return "\n".join(righe)


def riga_tabella(celle, larghezze):
    parti = []
    for i, cella in enumerate(celle):
        if i < len(larghezze):
            parti.append(pad_destra(tronca(cella, larghezze[i]), larghezze[i]))
        else:
            parti.append(cella)
    return "  ".join(parti).strip(" \t\n\r")


def separatore(larghezza):
    return "-" * larghezza


def ordina_copia(xs, cmp):
    return sorted(xs, key=cmp_to_key(cmp))


def cmp_str(a, b):
    # Ordine per byte UTF-8, come le stringhe NOD3.
    ba, bb = a.encode(), b.encode()
    return (ba > bb) - (ba < bb)


def cmp_num(a, b):
    return (a > b) - (a < b)


def chiavi_ordinate(m):
    return sorted(m.keys(), key=lambda s: s.encode())


def incrementa(m, chiave, delta):
    m[chiave] = m.get(chiave, 0) + delta
    return m


def somma_campo(righe, campo):
    return sum(r[campo] for r in righe)


def media_num(xs):
    return sum(xs) / len(xs) if xs else 0


def mediana_num(xs):
    if not xs:
        return 0
    ordinati = sorted(xs)
    n = len(ordinati)
    meta = n // 2
    if n % 2 == 1:
        return ordinati[meta]
    return (ordinati[meta - 1] + ordinati[meta]) / 2


def format_iso(epoch):
    return datetime.fromtimestamp(epoch, timezone.utc).strftime(
        "%Y-%m-%dT%H:%M:%SZ")


def parse_iso(testo):
    for formato in ("%Y-%m-%d", "%Y-%m-%dT%H:%M:%SZ", "%Y-%m-%dT%H:%M:%S"):
        try:
            dt = datetime.strptime(testo, formato).replace(
                tzinfo=timezone.utc)
            return ris_ok(int(dt.timestamp()))
        except ValueError:
            continue
    return ris_err("invalid_date")


def data_breve(epoch):
    return format_iso(epoch)[:10]


def mese_chiave(epoch):
    return format_iso(epoch)[:7]


def giorni_tra(epoch_a, epoch_b):
    return math.floor((epoch_b - epoch_a) / 86400)


def contiene_str(xs, valore):
    return valore in xs


def unici_str(xs):
    visti, out = set(), []
    for x in xs:
        if x not in visti:
            visti.add(x)
            out.append(x)
    return out


def cli_parse(argv, value_opts, flag_opts):
    """Replica di std/cli.n3: --name v | --name=v | --flag | -- ."""
    opzioni, flags, posizionali = {}, {}, []
    i, solo_posizionali = 0, False
    while i < len(argv):
        arg = argv[i]
        if solo_posizionali or not arg.startswith("--") or arg == "--":
            if arg == "--" and not solo_posizionali:
                solo_posizionali = True
            else:
                posizionali.append(arg)
            i += 1
            continue
        corpo = arg[2:]
        if "=" in corpo:
            nome, valore = corpo.split("=", 1)
            if nome in flag_opts:
                return ris_err("unexpected_value:--" + nome)
            if nome not in value_opts:
                return ris_err("unknown_option:--" + nome)
            opzioni[nome] = valore
            i += 1
        elif corpo in flag_opts:
            flags[corpo] = True
            i += 1
        elif corpo in value_opts:
            if i + 1 >= len(argv):
                return ris_err("missing_value:--" + corpo)
            opzioni[corpo] = argv[i + 1]
            i += 2
        else:
            return ris_err("unknown_option:--" + corpo)
    return ris_ok({"options": opzioni, "flags": flags,
                   "positional": posizionali})
