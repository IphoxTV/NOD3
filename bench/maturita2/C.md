# Blocco C — token/ergonomia: helper result, gestionale idiomatico, esempi allineati

Data: 2026-12-12. Solo locale, nessun push. Perimetro rispettato:
`std/idiom.n3` (+ righe in `std/README.md`), `examples/general/**`,
`bench/maturita/gestionale.n3` + `moduli/*.n3`,
`bench/maturita2/test_c.py`, questo report. Nessun tocco a
src/include/tools/LLM_SPEC (proposte spec in fondo). Token = regex di
`misura.py` (`\w+|[^\w\s]`), stessa per NOD3 e Python.

## Numeri prima/dopo

Gestionale (7 file, gemello Python invariato 1.970 righe / 1.669
codice / 18.299 token):

| | righe | righe codice | token | token vs Python |
|---|---:|---:|---:|---:|
| prima | 2.163 | 1.959 | 21.988 | +20,2% |
| dopo | 1.878 | 1.676 | 19.860 | +8,5% |
| delta | −285 (−13,2%) | −283 | −2.128 (−9,7%) | −11,7 punti |

Righe totali ora *sotto* Python (1.878 < 1.970), righe di codice a
parità (+7, +0,4%). Boilerplate (misura.py): `["ok"]` 77→48 (Python
48: parità), `["value"]` 75→52 (Python 45), `ris_ok/err` 56→42
(Python 70), `push` 201→94 (Python `append` 127), `set(` 18→0.
Autotest 72/72. Scenari misura.py: vedi Gate (frontend parallelo
in edit durante il blocco: 30/40 identici, 10 differenze tutte da
segfault del frontend corrente, riprodotto anche col gestionale
originale pre-blocco; da rimisurare a frontend fermo).

Esempi `examples/general` (35 file incl. `lib/`): token
16.381→15.278 (−6,7%), righe 1.529→1.467, `set(` 117→0,
`while (i < len(...))` 13→0. Output invariati file per file
(confronto prima/dopo, vedi Gate). Gli altri `examples/**`
(general_ir, gp*, typed_control, mobile, leve) sono fixture
native/stress: non toccati, dichiarati fuori dal proxy "codice
utente" come in ATTRITI-C.

Task idiomatici ATTRITI-C rimisurati (test_c.py, eseguiti):

| Task | prima N/P token | dopo | cura |
|---|---:|---:|---|
| T04 merge config | 1,49 | 1,05 | `merge_maps` (già in idiom, ora usato) |
| T06 quadrati pari | 1,76 | 1,75 | nessuna: comprehension assente |
| T07 propagazione errore | 2,04 | 1,69 | `ok_then` |
| T09 elenco numerato | 2,43 | 1,06 | `for i, x in xs` |

## idiom.n3: 39 → 52 funzioni (+126 righe)

Nuovi verbi, tutti puri/senza capability; idiom importa ora anche
`sort.n3` (5 fn, nessuna dipendenza) per `sorted_keys`:

- Result: `ok_map(r,f)` (trasforma il value), `ok_then(r,f)` (catena
  fallibile: leggi→parsa→valida), `err_prefix(r,prefix)` (contesto
  sull'errore), `first_err(rs)`, `all_ok(rs)` (raccolta valori).
  Semantica dichiarata: l'errore passa *inalterato* (stessa mappa),
  `f` non gira in caso di fallimento; `first_err`/`all_ok`
  valutano la lista eager — solo per chiamate indipendenti,
  documentato in codice e README. Niente return nascosto: è
  composizione, il chiamante decide cosa significa l'errore.
- Liste: `extend_list(a,b)`, `find_by(xs,f)`, `index_by(xs,f)`,
  `sort_with(xs,cmp)` (merge sort stabile O(n log n) con
  comparatore: multi-chiave/spareggi che `sort_by` non esprime),
  `cmp_num`/`cmp_str`, `sorted_keys(m)`, `sum_field(rows,key)`.
- `sort_by` generalizzato: chiave num *o* str (prima str = errore
  runtime "expected num"); chiavi miste = errore runtime dichiarato.
- Interno allineato allo zucchero: `set(` 19→0 (`a[i]=v`), `list()`
  → `[]`, `i = i + 1` → `i += 1`. `map()` resta (il literal mappa
  genera una fn sintetica per literal: tetto funzioni).
- Costo dichiarato: importare idiom porta 52 fn + text/list/sort
  (~76 fn totali). Il gestionale passa 353→432 funzioni totali
  (General; era già oltre il tetto PE64 256). Chi importa idiom per
  un solo verbo paga il pacchetto: valutare in futuro uno split
  `std/result.n3` leggero se il tetto funzioni diventa il vincolo.

## Gestionale: riscrittura idiomatica, stesso output

- `util.n3` non reinventa più la std: cancellate le copie locali di
  sort generico, concat, incrementa, contiene, unici, media, somma
  campo, chiavi ordinate, sottolista (→ `sort_with`, `extend_list`,
  `add_key`, `contains_value`, `unique`, `average_num`,
  `sum_field`, `sorted_keys`, `take`/`drop`); un solo
  `import idiom;` sostituisce text+list+sort.
- Propagazione: `err_prefix`/`ok_then`/`ok_map` in io_dati
  (leggi/scrivi/parse/salva/export), `first_err` per le tre letture
  indipendenti di `importa` (primo errore nell'ordine
  prodotti/clienti/ordini, come prima; le letture sono senza
  effetti), `con_stato(percorso, azione)` per il pattern
  carica-o-fallisci ripetuto in 9 handler CLI, `get_or` per
  opzioni/flag, `ok_or` per regex id e JSON report.
- Zucchero: `a[i]=v`/`m[k]=v` ovunque (`set(` 18→0), `m[k] += e` /
  `g[i] += e` nelle aggregazioni, `for i, riga in righe` in import
  CSV e converti_lista, literal lista per aiuto/report
  (`extend_list(righe, [...])` invece di sequenze di push).
- Verbi: `index_by`/`find_by` (indici e ricerche), `filter_list`/
  `map_list` (selezioni e conversioni record↔mappa), `sort_by`
  str/num con doppio passaggio stabile per gli spareggi SKU in
  `ordina_prodotti` (sostituisce 4 lambda comparatore),
  `merge_maps`+`count_by` per i conteggi stato, helper locale
  `segnala` per i 27 blocchi valida_* identici, `importa_lista_json`
  generico per clienti/ordini.

## Esempi: allineamento meccanico + idiom dove serve

Trasformazioni verificate a output invariato su `examples/general`:
`set(a,k,v);`/`x = set(x,k,v);` → `a[k] = v;` (116 siti),
`list(...)` → `[...]` (57), annotazioni `let/var` non-`int` rimosse
(229, come prescrive LLM_SPEC_CORE; `int` e firme fn restano),
`x = x + e;` → `x += e;` (40). Manuali: `for i, x`/`for x`
(agent_report, dashboard, breakout, snake, native_packs,
log_helpers), idiom in text_report (`inc_key`), dashboard
(`max_by`), snake (`find_by`). Non fatto, dichiarato: script mode
al posto di `fn main()` (27 file; rischio exit-code/capability,
guadagno ~9 token/file) e literal mappa al posto di `map()`
(fn sintetica per literal).

## Residuo per categoria (gap token residuo: 1.561)

Il contenuto è a parità; il gap è quasi tutto sintassi strutturale:
`;` 899 (Python 1), `{` 495 vs 221, `let`/`var` 284 vs 0, `fn` 185
vs `def` 137 — eccesso lordo ~1.505 token ≈ l'intero gap, compensato
in parte da verbosità Python (f-string, `append`, `not`, `in`).
Per categoria funzionale:

- **Interpolazione assente**: `str(` 75 vs 15, `" +` 158 vs f-string
  127. Stima residuo ~250–350 token nel gestionale. È la singola
  cura sintattica con più guadagno rimasto; costo lexer/escape.
- **Comprehension/lambda corta assenti**: T06 fermo a 1,75×;
  48 lambda `fn(x) { return ...; }` nel gestionale (~5 token di
  overhead ciascuna vs `lambda`/comprehension). `fn(x) => expr`
  (desugaring esistente) chiuderebbe gran parte senza semantica.
- **Propagazione errore**: parità sui conteggi (`["ok"]` 48=48),
  ma T07 resta 1,69×: wrapper fn + if/else contro try/except.
  L'operatore `?` resta l'unica cura piena (semantica nuova,
  decisione già segnalata in ATTRITI-C #9); gli helper tagliano
  il boilerplate ripetuto, non il costo del primo anello.
- **Merge/enumerate**: chiusi (T04 1,05, T09 1,06). Residuo merge:
  niente unpacking `{**a, **b}` in espressione, `merge_maps` basta.
- **Ternario assente**: pattern if/return e var+if restano; non
  misurato separatamente, incluso nel residuo strutturale.
- **Niente globali/costanti**: liste costanti ricostruite da fn
  (`stati_ordine()` ecc.) — parità col Python che le definisce una
  volta; incluso nel residuo.

## Proposte righe spec (non applicate: fuori perimetro)

LLM_SPEC_CORE è indietro rispetto al frontend già presente:
dichiara assente `a[i]=v` e non cita `for i, x`. Sostituire la
clausola Sugar/Absent e la riga idiom con:

```text
Sugar (desugars to core): `[1,2]` list, `{"k":v}` map (str keys),
`for x in xs { }` (list only; chars(s) for bytes; continue
advances), `for i, x in xs { }`, `for k, v in m { }`, `x+=e;`
`-= *= /= %=` also `r.f+=e;` `a[k]+=e;`, `a[i]=v;` `m[k]=v;`
(=set, evaluated once). Absent: do/switch/ternary/++/interpolation/
'str'/null.
```

```text
idiom: chars lines words ints_in parse_int_or parse_num_or char_at
 join_str last pop_list take drop index_of copy_list unique
 zip_lists enumerate_list pairs_sort_by_key sort_by(num-or-str key)
 max_by min_by extend_list find_by index_by cmp_num cmp_str
 sort_with map_of get_or inc_key add_key merge_maps count_by ok_or
 ok_map ok_then err_prefix first_err all_ok sorted_keys sum_field
 col sum_by group_sum group_count rows_to_maps schema_of
 schema_check report_kv report_rows report_table stats_line
 (signatures std/README.md); also brings text+list+sort (...)
```

E nella riga Fallible: `Unwrap r["value"]/r["ok"]/r["error"],
ok_or(r,fallback), or chain ok_then(r,fn(v){...})/err_prefix(r,p).`

## Gate

- `bench/maturita2/test_c.py`: 16/16 (helper result/list, sort_by
  str, stabilità sort_with, budget token gestionale/esempi, T04/
  T06/T07/T09 eseguiti e rimisurati).
- Gestionale: autotest 72/72. `misura.py` (40 scenari): 30 identici
  a Python, 10 differenze: `evadi O3 --data` e 6 scenari medio
  segfaultano (exit -11) nel frontend corrente, 3 sono a cascata
  (stato non salvato dall'evadi crashato). Lo stesso segfault si
  riproduce buildando il gestionale *originale* pre-blocco e
  lanciando `report` sul dataset medio: regressione del blocco
  frontend parallelo, non di questa riscrittura. Rimisura 40/40 da
  rifare a frontend fermo (comando: `python3 bench/maturita/misura.py`).
- Esempi toccati eseguiti prima/dopo (27 file general, stessa
  invocazione senza argomenti): 25 output identici byte a byte;
  embedded_control/sensor differiscono solo in worst_ms/memory_used
  (campi tempo/memoria, carico parallelo), campi deterministici
  identici. breakout/web_app: timeout in entrambe le versioni senza
  argomenti (server/3600 frame); breakout headless 30 frame eseguito
  ok dopo, web_app check ok, text_report eseguito con fixture
  sample.txt ok (`red=3, blue=2`).
- Regressione General: 90/90 PASS (`tests/general_regression.py`).
- Parità General: 68/69 PASS, native SKIPPED (Linux). L'unico FAIL
  è `std_db` in compilazione C (array-bounds in
  `include/nod3_general_runtime.h`/`std/db.n3`, file non toccati da
  questo blocco; runtime in edit parallelo durante la corsa). Consistency: FAIL 1 voce del blocco
  parallelo (`N3IR31_MAX_FUNCTIONS=1024` in src vs TARGETS 256),
  nessuna voce di questo blocco.

Nota frontend parallelo: durante il blocco, `src/` era in edit da
un altro blocco (commento rotto a metà, poi `N3IR31_MAX_FUNCTIONS`
1024 vs TARGETS 256). Con quel frontend anche il gestionale
*originale* segfaulta su `report` medio e consistency fallisce per
il limite non allineato: non sono regressioni di questo blocco.
I gate vanno letti sull'esito finale qui sotto, a frontend fermo.
