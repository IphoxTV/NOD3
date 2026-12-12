# Leva 3 — Rappresentazione canonica N3C1

Forma binaria canonica e verificabile per dati NOD3, manifest di
pacchetto e (a token) sorgenti di programma. Stesso valore → stessi
byte → stesso SHA-256, in Python e in NOD3 puro.

- `tools/nod3canon.py` — implementazione di riferimento + CLI
  (`hash-json`, `encode-json`, `decode`, `verify`, `manifest`,
  `source`; exit 0 ok, 1 rifiuto definito, 2 uso).
- `std/canon.n3` — stessa forma in NOD3 puro, byte come lista di
  valori 0..255 (le stringhe NOD3 non contengono ogni byte):
  `canon_encode`, `canon_encode_budget`, `canon_encode_record`,
  `canon_decode`, `canon_decode_budget`, `canon_hash`,
  `canon_hash_bytes`, `canon_hex`, `canon_from_hex`. Result map
  `{"ok","value","error"}` come i `try_*`.
- `tests/leve_canon.py`, `tests/leve_canon_nod3.py` — gate e
  cross-check byte-per-byte tra le due implementazioni.
- `bench/leve/canon_bench.py` (+ `canon_bench.n3`, `canon_results.json`).
- `examples/general/canon_demo.n3`.

Non sostituisce nulla: il JSON compatto ordinato usato per le firme
in `tools/nod3pkg.py`/`nod3proof.py` resta com'è; N3C1 è un'identità
di contenuto tipizzata e decodificabile in modo stretto, disponibile
anche dentro un programma NOD3. Nessun documento condiviso toccato.

## Formato

Header `N3C` + versione `0x01`, poi un valore:

| tag | tipo | payload |
|---|---|---|
| `0x00` | nil | — |
| `0x01`/`0x02` | false/true | — |
| `0x03` | int | sLEB128, \|x\| ≤ 2^53−1 (dominio intero esatto NOD3) |
| `0x04` | float | 8 byte big-endian IEEE-754, finito; gli integrali nel dominio int usano il tag int |
| `0x05` | str | uvarint lunghezza in byte + UTF-8 stretto |
| `0x06` | list | uvarint conteggio + elementi |
| `0x07` | map | uvarint conteggio + entry ordinate per byte UTF-8 della chiave (lunghezza + chiave + valore) |
| `0x08` | record | nome (lunghezza + byte) + conteggio campi + campi come entry map |

Scelte di canonicità:

- `1`, `1.0` e `-0.0`/`0` hanno la stessa forma (tag int): l'identità
  non dipende da come il numero è stato scritto. Un float integrale
  fuori dal dominio int (es. `1e20`) usa il tag float e si decodifica
  bit-esatto, subnormali inclusi.
- Chiavi map ordinate per byte UTF-8: ordine totale, indipendente
  dall'ordine di inserimento e dal locale. Duplicati impossibili in
  forma valida.
- Varint minimali obbligatori; nome record `[A-Za-z_][A-Za-z0-9_]{0,63}`.
- **Punto fisso**: ogni input accettato dal decode si ri-codifica
  esattamente in se stesso. È la proprietà verificata dal fuzz.

## Errori definiti (mai crash, mai hang)

Encode: `unsupported_type`/`unsupported_value` (fn, record nominale
senza helper, set, bytes Python), `non_finite`, `int_out_of_range`,
`invalid_key`, `invalid_string`, `invalid_record_name`, `too_deep`,
`budget_exceeded`, `cycle`, `unsupported_byte` (lato NOD3).
Decode: `bad_magic`, `unsupported_version`, `truncated`,
`trailing_bytes`, `unknown_tag`, `non_canonical_varint`,
`varint_too_long`, `int_out_of_range`, `non_finite` (bit Inf/NaN),
`non_canonical_float` (float integrale nel dominio int),
`invalid_utf8` (overlong, surrogati, > U+10FFFF, continuazioni
rotte), `keys_not_sorted` (duplicati inclusi),
`invalid_record_name`, `too_deep`, `budget_exceeded`,
`unsupported_byte` (lato NOD3), `invalid_bytes`, `invalid_hex`.

Limiti di default, entrambi i lati: profondità contenitori ≤ 64
(come `std/json.n3`; 65 livelli annidati ok, il 66° è `too_deep`),
≤ 1.000.000 nodi, ≤ 16 MiB. Le lunghezze/conteggi dichiarati sono
controllati contro l'input residuo prima di allocare o iterare: un
conteggio ostile è `budget_exceeded`, non un'allocazione.

Asimmetrie dichiarate:

- Record nominali NOD3: `type(p)` dà il nome ma non c'è reflection
  sui campi, quindi `canon_encode(p)` è `unsupported_value` e si usa
  `canon_encode_record("Player", fields)`. In decode lato NOD3 un
  record diventa la map `{"record": nome, "fields": {...}}` (non
  distinguibile da una map uguale); lato Python è un `Record`
  distinto. I byte sono identici.
- Una stringa canonica con NUL o altri byte non rappresentabili
  (`std/bytes.n3`) si decodifica in Python, lato NOD3 è
  `unsupported_byte`; byte e hash restano verificabili lato NOD3.
- Python rifiuta `bytes`/`set`/chiavi non-str in encode: la forma
  copre i tipi NOD3, non tipi Python extra.

## Manifest e sorgente

- `manifest_hash(dict)` / CLI `manifest nod3-package.json`: identità
  di contenuto del manifest indipendente da formattazione e ordine
  chiavi JSON. La validazione della forma resta di `nod3pkg.py`.
- `source_hash(sorgente)` / CLI `source file.n3`: hash del flusso di
  token semplificato `[kinds, values]` (kind `i/n/s/p` per token).
  Whitespace e commenti (`#`, `//`) cadono, le stringhe sono
  decodificate (escape `\n \r \t \\ \"`), `1`/`1.0`/`1e0` coincidono.
  Non è un AST: niente alpha-renaming, niente desugaring, il testo
  degli identificatori conta.

## Misure (bench/leve, VM condivisa: tempi indicativi)

Dimensione vs JSON compatto ordinato (il "canonical" esistente) e
pretty; tempo encode/decode Python puro vs modulo `json` C.

| dataset | canon B | JSON B | pretty B | risparmio |
|---|---:|---:|---:|---:|
| manifest 20 file | 1.612 | 1.689 | 1.852 | 4,6% |
| records 10k | 521.488 | 708.707 | 1.068.708 | 26,4% |
| ints 100k | 399.181 | 738.888 | 1.038.889 | 46,0% |
| floats 10k | 89.953 | 116.763 | 146.764 | 23,0% |
| strings 1k | 48.897 | 49.891 | 52.892 | 2,0% |
| wide map 5k | 64.943 | 83.891 | 103.892 | 22,6% |
| nested config | 17.316 | 23.071 | 37.212 | 24,9% |
| sorgente `std/json.n3` a token | 18.242 | 15.913 (testo) | — | **−14,6%** |

Tempo, scarto dichiarato lato Python: l'implementazione pura è
molto più lenta del `json` C (records 10k: encode ~0,39 s vs
~0,02–0,09 s a seconda del carico VM, decode ~0,40–0,48 s vs
~0,08 s; ints 100k decode ~0,42–0,50 s vs ~0,015 s). Se serve
velocità lato host, la strada è un builtin nativo, non questa
implementazione di riferimento.

Lato NOD3 (500 record, entrambi puri, due run sotto carico
parallelo): encode comparabile a `to_json` (0,024–0,094 s vs
0,028–0,089 s); **decode un ordine di grandezza più veloce di
`parse_json` (0,011–0,070 s vs 0,39–0,68 s)**; dimensione
25.241 B vs 33.124 B (−24%). Hash SHA-256
puro NOD3: ~2,5 s per 25 KB — caro, è il costo dichiarato di
`std/hash.n3` (~25k passi per blocco da 64 B); per payload grandi
l'hash va calcolato lato host o con un builtin futuro.

Guadagno misurato: dimensione −2%…−46% su dati (manifest quasi
pari: dominano gli hash hex), decode NOD3 ~10–35×, identità
deterministica tipizzata (record/int/float distinti dove JSON li
confonde) con decode stretto e budget. Scarti dichiarati: tempo
Python, hash NOD3 su payload grandi, forma sorgente più grande
del testo (+15%: vale come identità invariante alla
formattazione, non come compressione).

## Verifica

- `tests/leve_canon.py`: vettori golden, round-trip casuale seedato
  (3.000 valori, bit-esatto sui float), tabella ostile, ogni
  prefisso proprio rifiutato, fuzz mutazioni seedato 30.000 casi
  (2.298 accettati, tutti punto fisso; 27.702 rifiuti definiti;
  0 crash) + 5.000 input casuali, manifest, sorgente, CLI.
- `tests/leve_canon_nod3.py`: 23 valori encode/decode/hash
  byte-identici tra NOD3 e Python, 5 float limite in decode,
  20 input ostili con stesso nome d'errore, record, ciclo,
  budget, profondità.
- Gate esistenti: vedi report della leva (consistency,
  regressione, parità, fuzz parser).

SHA-256 qui è integrità/identità di contenuto, non una firma:
chi può scrivere i byte può ricalcolare l'hash.
