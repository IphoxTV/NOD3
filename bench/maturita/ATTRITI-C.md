# Audit maturità NOD3 — Parte C: boilerplate e corpus

Data: 2026-12-12. Repo locale `~/workspace/nod3/NOD3-main`, nessun push,
nessun file esistente modificato. Solo analisi + 10 task di confronto
eseguiti in `/tmp` (output verificati identici NOD3/Python).

## Verdetto in una frase

Il linguaggio ha già quasi tutto lo zucchero che serve (`for x in xs`,
literal lista/mappa, `+=` anche su `a[k]`, script mode, `import idiom;`),
ma **il corpus non lo usa**: esempi e std sono scritti nello stile core
tipizzato pre-zucchero, quindi insegnano l'anti-idioma. Il guadagno
maggiore a costo spec zero è allineare esempi/guida allo stile che
`LLM_SPEC_CORE.md` già prescrive; i due buchi veri di linguaggio sono
`a[i]=v` e l'iterazione a coppie (`for k,v in m`, `for i,x in xs`);
`idiom.n3` copre bene conteggi/report/statistiche ma manca di
merge-default, accumulo con delta e max-by, ed è usato **zero volte**
nel corpus principale.

## Metodo e limiti

- Corpus: `std/*.n3`, `examples/**/*.n3`, `tests/parity/cases/**/*.n3`
  (+ `std/parity_*.n3`). Totale 224 file, 16.175 righe, 14.144 righe di
  codice (non vuote, non commento).
- Conteggi con regex su testo sorgente: ordini di grandezza affidabili,
  non AST. Alcuni pattern (es. `while_len`) variano di qualche unità
  secondo la regex; dove conta lo segnalo.
- Token = token lessicali con la stessa regex per NOD3 e Python
  (identificatori, numeri, stringhe come 1 token, operatori, punteggiatura).
  Non è un tokenizer LLM; è confrontabile tra i due linguaggi.
- Tre sottoinsiemi con nature diverse, mai mescolati nelle conclusioni:
  - **std interna** (36 file, esclusi `idiom.n3` e i 2 file graph-DSL
    `core_math`/`physics_kinematics`): 10.746 righe, 9.043 di codice,
    ~82.327 token. Stile core tipizzato *deliberato*: tetti nativi PE64
    (256 funzioni, 64 locali, 2048 literal slot non deduplicati) e
    moduli importabili singolarmente con dipendenze minime. Il suo
    boilerplate **non** è automaticamente attrito utente.
  - **examples/general** (35 file, 1.348 righe di codice, ~12.363 token):
    il miglior proxy di "codice utente" nel repo.
  - **parity** (73 file, 1.484 righe di codice, ~18.558 token): dominato
    da casi stress generati (`native_many_*`, lambda, literal); utile
    per copertura, fuorviante per stile. Escluso dalle stime di risparmio.

## Frequenze dei pattern

| Pattern | std interna (9.043 righe cod.) | examples/general (1.348) | Nota |
|---|---:|---:|---|
| `if (not r["ok"])` | 106 | 12 | di cui `return r;` diretto: 53 std |
| `r["ok"]` / `r["value"]` / `r["error"]` | 115 / 133 / 18* | 77 / 119 / 48† | *std incl. idiom; †examples tutti |
| `set(...)` come statement | 588 | 110 | + `x = set(x,...)`: 117 std |
| `set(m, "chiave", ...)` | 553 | 110 | chiavi più frequenti: `error` 52, `ok` 37, `value` 37 |
| `get(m, "chiave")` vs `m["chiave"]` | 127 vs 726 | 49 vs 288 | l'indice ha già vinto |
| `if (has(...))` / `if (not has(...))` | 54 / 29 | 4 / 0 | has→get entro 3 righe: 79 siti std |
| `get_or` / `inc_key` / `ok_or` fuori da idiom | 0 / 0 / 0 | 0 / 0 / 0 | esistono, nessuno li usa |
| `while (i < len(xs))` | ~202 | 14 | `for x in xs`: 0 e 0 (18 solo dentro idiom) |
| `var i: int = 0;` | 143 (sola riga più ripetuta) | — | `i = i + 1` e simili: accumuli `x = x + e` 575 std |
| `x += e` (già supportato) | 1 in tutto il corpus | 0 | |
| literal lista `[1,2]` / mappa `{"k":v}` | ~5 / 0 | ~2 / 0 | `list()` vuoto 164, `map()` vuoto 150 (std incl. idiom) |
| sequenze `m=map(); set(m,"k",..)×n` (n≥2) | 77 sequenze, 282 set | 18 sequenze, 56 set | convertibili in literal, vedi costi nascosti |
| `push(...)` statement / `x = push(x,...)` | 103 / 71 | 29 / — | semantica di mutazione ambigua, vedi sotto |
| `return out;` (accumulatore lista/mappa) | 58 | — | pattern build-and-return |
| `print(...)` con concatenazione `+` | 1 | 6 su 741 print (examples tutti) | print multi-arg: 366 siti totali — già risolto |
| `str(...)` in concatenazione | 34 | 13 (examples tutti) | interpolazione: domanda bassa nel corpus |
| `try_parse_int` / `parse_int_or` | 8 / 0 fuori idiom | 15 / 0 (examples tutti) | |
| `slice(s, i, i+1)` (1 byte) | 77 | ~0 | `byte_value(slice(...))`: 37 std |
| `type(x) == "..."` | 34 | 1 | `len(x) == 0` guard: 46 std |
| annotazioni `let x: T` / `var x: T` | 976 / 982 (su 978/982) | 214 / 114 (su 217/114) | parametri tipizzati 967 std, 44 ex/gen; `-> T` 529 std, 62 ex/gen |
| `fn main()` | 0 | 27 | script mode: mai usato negli esempi |
| righe di sola `}` | 1.456 (16% del codice) | 145 (11%) | formattazione, non linguaggio: non inseguire le righe |
| stato posizionale `st[0]`, `st[1]`… | 90 | 1 | `type` record dichiarati: 0 std, 5 ex/gen |

## Lettura per pattern, con risparmio stimato

### 1. Result map `try_*`: il boilerplate semantico più frequente
106 `if (not r["ok"])` in std: 53 sono propagazione pura
(`{ return r; }`), 21 `return altro`, il resto cleanup/print/branch su
`error`. Negli esempi generali 12, quasi tutti print dell'errore.
`ok_or(r, fallback)` copre il caso "valore o default" ma perde l'errore;
nessuno lo usa fuori da `bench/superare/llm2` (6 chiamate su 20 task,
il più usato di idiom insieme a `report_kv`).
Un operatore di propagazione (`let v = try_read_text(p)?;` che ritorna
la result map dal fn corrente) risparmierebbe ~2 righe × 53 siti std
(~106 righe, 1,2% del codice std) e renderebbe il task T07 sotto pari a
Python; ma è semantica nuova (return nascosto, vincolo "il fn ritorna
result map", budget agente) — costo spec medio, vedi classifica.
Alternativa a costo zero già disponibile: usare `ok_or`/`parse_int_or`
dove l'errore non serve, e dirlo negli esempi.

Costruzione manuale di result map: 37 `set(m,"ok",...)` + 52
`set(m,"error",...)` in std, e ~10 moduli definiscono la propria coppia
`x_ok`/`x_err` (~14 righe ciascuna; 7 coppie in moduli che non importano
`bytes.n3`, dove `result_ok/result_err` già esistono). Un `std/result.n3`
minimo (2 fn) risparmierebbe ~77 righe nette interne e centralizzerebbe
i literal slot; per l'utente, aggiungere `result_ok/result_err` a idiom
costa 2 nomi in spec. I wrapper `csv_err(codice_int)` ecc. invece sono
deliberati (risparmiano literal slot) e vanno lasciati.

### 2. `get` con default e conteggi
`has`+`get` è il pattern (79 siti std con get entro 3 righe), ma in std
spesso è validazione, non default: `get_or` non lo sostituisce lì.
Dove invece serve davvero — conteggi e accumuli su mappa — il corpus
utente scrive ancora il ramo completo (es. `examples/general/text_report.n3`:
`if (has) set(get+1) else set(1)`, 5 righe per `inc_key(counts, word)`).
Manca in idiom il generale **`add_key(m, k, delta)`** (inc_key è il caso
delta=1; `group_sum` dentro idiom stessa reimplementa get_or+set, e il
task CSV T02 sotto lo richiede). 4 righe di stdlib, 1 nome in spec.

### 3. Loop indicizzati
`for x in xs` esiste e desugara a core, ma fuori da idiom è usato 0
volte. Euristica sui `while (i < len(xs))`: ~109/176 in std e 11/13 in
examples/general sono iterazioni semplici convertibili (corpo usa
`xs[i]`, un solo incremento). Risparmio per conversione ~2 righe
(`var i=0;` + `i=i+1;`) e ~12 token: in examples/general ~22 righe
(1,6%), in std un tetto teorico ~218 righe — **ma** il desugaring
aggiunge 2 locali per loop (tetto nativo 64 locali/fn) e copia
l'elemento: in std interna conversione selettiva, in codice utente
sempre. Stesso discorso per `range`: 12 chiamate in examples, 0 in std,
`while (i < n)` non-len 110 in std (parser/macchine a stati: lì il
while è giusto).
Il buco vero è l'iterazione a coppie: niente `for i, x in xs` né
`for k, v in m`. `enumerate_list`/`zip_lists` restituiscono coppie-lista
da smontare con `p[0]`/`p[1]` (task T09: 8 righe/85 token contro 4/35
Python). Desugaring nello stesso pass di `for`: costo spec 1 riga.

### 4. Conversioni str/num
`str()` è già economico e `print` multi-arg ha ucciso la concatenazione
in stampa (21 print-concat su 1.029 print totali). L'interpolazione di
stringa risolverebbe un problema che il corpus non ha: rimandabile.
`floor` (130 std) è matematica interna, non boilerplate.
Vero attrito: `slice(s,i,i+1)` 77 siti std + `byte_value(slice(...))` 37.
`s[i]` è errore dichiarato in spec (byte vs carattere). Un `char_at(s,i)`
in idiom (3 righe) e `byte_at(s,i)` in `bytes.n3` risparmiano ~3 token a
sito e soprattutto l'errore LLM più probabile; oppure `s[i]` come sugar
runtime a 1 byte — semantica piccola ma tocca l'indicizzazione generica.
`parse_num_or` manca (solo `parse_int_or`): importi CSV/config float
richiedono `ok_or(parse_num(x), 0)` con import `format` separato.

### 5. Costruzione mappe e liste
`set` è il verbo più usato di std (785 chiamate incl. idiom, 8,4/100
righe). Il literal mappa esiste ma è usato 0 volte; 77 sequenze
straight-line `map()+set×n` in std (282 set) e 18 in examples/general
(56 set) sarebbero literal: risparmio utente ~5 token per set e fino a
282 righe teoriche in std. **Costo nascosto decisivo**: il desugaring
del literal mappa genera una fn sintetica per literal — in std interna
77 literal = 77 funzioni verso il tetto nativo di 256 per programma.
Quindi: literal mappa raccomandato in codice utente/script, sconsigliato
come refactor meccanico di std. Il literal lista invece desugara a
`list(...)`, costo zero: `list()`/`list(a,b)` (338 chiamate std) →
`[]`/`[a,b]` risparmia 1 token a sito, gratis ovunque.
L'assegnamento indicizzato `a[i]=v` / `m[k]=v` è l'assente dichiarato
in spec ("Absent: a[i]=v (set(a,i,v))") mentre `a[k]+=e` esiste già:
asimmetria che ogni utente Python/JS colpisce. Desugaring a `set(a,i,v)`
senza duplicazione di espressioni (a, i, v valutati una volta): risparmio
~1 token per gli ~700 `set` statement + 4 token per i 117 `x=set(x,...)`,
ma il guadagno vero è leggibilità/trasferimento da altri linguaggi.
Costo spec: sostituire una nota "Absent" con una clausola.

### 6. Liste "immutabili" e push
La spec dice "lists unmutated except push/inc_key" ma non dichiara che
`push`/`set` mutano in posto e ritornano la stessa lista/mappa — e il
corpus lo conferma in modo incoerente: `push(xs,v);` 103 siti std contro
`xs = push(xs,v);` 71; `set(...)` nudo 588 contro `x = set(x,...)` 117.
Una clausola esplicita in spec ("push/set mutate in place, return the
same list/map") elimina ~188 assegnamenti ridondanti in std e un dubbio
permanente per chi scrive (umano o LLM). Costo: ~10 parole.
Pattern build-and-return (`let out=[]; … push …; return out;`): 58
`return out;` in std; copie manuali `push(out, xs[i])` in loop: 35.
Manca `copy_list` (oggi: `take(xs, len(xs))` è l'hack) e mancano
`extend_list`/`remove_at`/`insert_at`: `pop_list` copre solo la coda,
con copia O(n) dichiarata. `unique` è O(n²) via `index_of` e `sort_by`
è insertion sort O(n²) che **ricalcola la chiave a ogni confronto**
(f chiamata O(n²) volte): trappole prestazionali silenziose in un modulo
pensato per programmi LLM che non le vedono. Almeno documentarle in
spec/README; meglio `sort_by` decorate-sort con chiavi precalcolate.

### 7. Annotazioni, main, graffe: il boilerplate degli esempi
`LLM_SPEC_CORE.md` dice "OMIT annotations except record fields, int hot
loops", ma examples/general annota 214/217 `let`, 114/114 `var`, e usa
`fn main()` in 27/35 file senza mai usare script mode né zucchero.
Stima di allineamento degli esempi allo stile prescritto: annotazioni
~434 × 2 token ≈ 868 token (7% dei token di examples/general), wrapper
main ~27 × 9 token ≈ 243, `+=` sugli accumuli ~100, `for`/literal
~150: totale **~10% dei token degli esempi a costo spec zero**, e gli
esempi smettono di insegnare l'anti-idioma. In std interna le
annotazioni sono documentazione e controllo: lasciarle, ma dichiarare
esplicitamente la distinzione "std interna tipizzata / codice utente
snello" in `std/README.md`, altrimenti chi legge std imita std.
Le righe di sola `}` (16% std) sono formattazione: ignorarle come
metrica, i token sono la misura onesta.

## idiom.n3: copertura contro bisogni

31 funzioni, 292 righe; importa solo text+list (che ri-esporta: trim,
starts_with, map_list, filter_list ecc. — elencate in spec core, bene).
Uso reale: **0 chiamate** in std+examples+parity (fuori dalla sua
definizione), 0 in `std_demo.n3`, 39 chiamate nei 20 task
`bench/superare/llm2` costruiti per lei (ok_or 6, report_kv 6, words 4,
count_by 2, schema_check 2, il resto 0–1; mai usate: index_of, map_of,
inc_key, col, sum_by, rows_to_maps, schema_of).

Copre bene: frequenze (`words`+`count_by`+`report_kv`), statistiche
(`ints_in`+`stats_line`), report (`report_table` batte Python stdlib,
vedi T10), dedup/take/drop/zip/enumerate, group_sum/group_count,
schema lite, unwrap con fallback.

Manca, in ordine di bisogno osservato (corpus + task sotto):
1. `merge_maps(defaults, cfg)` — config con default (T04: 6 righe/82 tok
   contro 4/55); nessun helper di merge/update in tutta std.
2. `add_key(m, k, delta)` — accumuli CSV/groupby (T02).
3. `max_by`/`min_by(xs, f)` — top-item senza ordinare tutto (oggi
   `reverse_list(sort_by(...))` O(n²), T08); anche `sort_by_desc`.
4. Report ordinato: `report_kv` è in ordine di inserimento; frequenze
   ordinate per valore/chiave richiedono sort separato + loop manuale.
   `sort_str` sta in `sort.n3`: T05 richiede 2 import per dedup+sort+join.
   Valutare `import sort` dentro idiom (5 fn, nessuna dipendenza) o
   `sorted_keys(m)`.
5. `copy_list`, `extend_list`, `remove_at` — gestione liste oltre push/pop.
6. `char_at`, `is_digit`/`is_alpha` — parsing byte (77+37 siti std).
7. `parse_num_or` — float con fallback (richiede format: valutare peso).
8. `result_ok`/`result_err` — costruzione result map per l'utente (T07).

Vincolo da non rompere: idiom è pura, senza capability. Aggiungerci
helper file (`read_lines`) la renderebbe inutilizzabile sotto
`capabilities` restrittive (il controllo include gli import): gli helper
I/O vanno in un modulo separato, non in idiom.

## Dieci task idiomatici: NOD3 (con idiom) contro Python

Stessi input e output verificati eseguendo entrambi (dettagli e codice
in appendice). Import contati in entrambi; righe = non vuote come
scritte; token lessicali stessa regex.

| Task | N righe | P righe | N token | P token | N/P token |
|---|---:|---:|---:|---:|---:|
| T01 frequenze parole → report | 2 | 3 | 20 | 31 | 0,65 |
| T02 CSV group-by somma | 8 | 7 | 78 | 67 | 1,16 |
| T03 interi da log → statistiche | 2 | 3 | 14 | 28 | 0,50 |
| T04 config: default + override | 6 | 4 | 82 | 55 | 1,49 |
| T05 dedup + sort + join | 3 | 1 | 30 | 23 | 1,30 |
| T06 quadrati dei pari, somma | 4 | 2 | 60 | 34 | 1,76 |
| T07 leggi file→int, errore propagato | 8 | 7 | 92 | 45 | 2,04 |
| T08 top-2 per prezzo | 3 | 3 | 64 | 61 | 1,05 |
| T09 elenco numerato nomi/punteggi | 8 | 4 | 85 | 35 | 2,43 |
| T10 tabella allineata | 2 | 4 | 29 | 99 | 0,29 |
| **Totale** | **46** | **38** | **554** | **478** | **1,16** |

Byte totali: 1.681 contro 1.597 (1,05×). Lettura: dove idiom ha il verbo
giusto NOD3 vince netto (T01, T03, T10: 0,29–0,65×); dove manca il verbo
o la sintassi (merge T04, comprehension T06, propagazione errore T07,
coppie+formattazione T09) perde 1,5–2,4×. Il divario aggregato 1,16× è
concentrato in 4 task, tutti indirizzabili dalla classifica sotto senza
nuovi builtin.

## Classifica proposte: guadagno / costo spec

Costo spec = variazione stimata a `LLM_SPEC_CORE.md` (oggi ~5 KB) +
superficie semantica nuova. Nessuna proposta richiede nuovi builtin.

| # | Proposta | Guadagno | Costo spec | Rischio |
|---|---|---|---|---|
| 1 | Allineare examples/general (e guida) allo stile già prescritto: script mode, niente annotazioni superflue, `for`, literal lista, `+=`, idiom dove serve; dichiarare in std/README la distinzione std-interna/utente | ~10% token esempi; smette di insegnare anti-idioma; 0 codice linguaggio | 0 | basso; non applicare meccanicamente a std (tetti nativi) |
| 2 | Clausola spec: `push`/`set` mutano in posto e ritornano la stessa lista/mappa | elimina 188 assegnamenti ridondanti std + dubbio permanente | ~10 parole | verificare che sia la semantica di entrambi i backend |
| 3 | Sugar `a[i]=v` / `m[k]=v` → `set(a,i,v)` (statement) | ~700 siti corpus più leggibili; parità Python/JS; chiude asimmetria con `a[k]+=e` | 1 clausola (sostituisce nota "Absent") | basso: nessuna duplicazione di espressioni |
| 4 | Sugar `for k, v in m {}` e `for i, x in xs {}` | T04/T09 e ogni report su mappa; sostituisce keys+get e p[0]/p[1] | 1 riga | +2 locali/loop (tetto 64): ok utente, selettivo in std |
| 5 | idiom: `merge_maps`, `add_key`, `max_by`/`min_by`, `copy_list`, `char_at`, `result_ok/err` (+ valutare import sort) | chiude T02/T04/T05/T08; ~30 righe stdlib totali | ~15 parole (nomi nella riga idiom) | nomi nuovi da imparare; tenere idiom pura/no-capability |
| 6 | Lambda corta `fn(x) => expr` → `fn(x){return expr;}` | map/filter/sort_by/handler: −3 token/lambda; T06/T08 | ~5 parole | basso, desugaring esistente |
| 7 | `std/result.n3` interno (2 fn) e adozione nei moduli senza bytes | ~77 righe nette std, literal slot centralizzati | 0 se interno, 1 riga se pubblico | dipendenza in più per modulo: valutare tetti |
| 8 | `sort_by` con chiavi precalcolate; documentare O(n²) di sort_by/unique/pop_list | elimina trappola prestazionale silenziosa | 0 (README/spec nota) | basso |
| 9 | Propagazione result `let v = expr?;` | 53 siti std (~106 righe), T07 a parità Python | 2–3 righe + semantica return nascosto, vincoli fn/agente | medio: è la prima vera aggiunta semantica; farla solo con evidenza errori LLM |
| 10 | Interpolazione stringa `"a={x}"` | corpus: domanda bassa (21 print-concat/1.029) | lexer + escape: medio | rimandare; print multi-arg/report già coprono |
| 11 | Comprehension `[e for x in xs if c]` | T06 a parità | frontend + fn sintetica (tetto funzioni) | rimandare dopo 4+6, che ne coprono gran parte |

## Appendice: i 10 task (codice contato ed eseguito)

T01 — NOD3: `import idiom; print(report_kv(count_by(words(lower("Red blue red GREEN blue red")))));`
Python: `Counter` + f-string. Output `red=3 blue=2 green=1`.

T02 — NOD3: import idiom+csv, `parse_csv`, loop su `drop(ok_or(r,[]),1)`
con `set(totals,row[0],get_or(...)+parse_int_or(row[1],0))`, `report_kv`.
Python: `csv`+`defaultdict`. Output `roma=15 milano=7`.

T03 — NOD3: `print(stats_line(ints_in("ok 12ms err -3 retry 40ms")));`
Python: `re.findall`+`statistics`. Output identico
`count=3 sum=49 mean=16.3333333333333 min=-3 max=40`.

T04 — NOD3: literal defaults/cfg, loop `for k in keys(defaults)` con
`get_or`, print dei tre valori. Python: `{**defaults, **cfg}`.

T05 — NOD3: import idiom+sort, `join_str(sort_str(unique([...])), ",")`.
Python: `",".join(sorted(set([...])))`.

T06 — NOD3: `sum_num(map_list(filter_list(xs, fn(x){return x%2==0;}), fn(x){return x*x;}))`.
Python: `sum(x*x for x in xs if x%2==0)`. Output 56.

T07 — NOD3: fn `load_int` con `try_read_text`, `if (not r["ok"]) return r;`,
result map costruita a mano, branch su ok/error. Python: try/except
`FileNotFoundError`. Output `errore: not_found`.

T08 — NOD3: `report_rows(take(reverse_list(sort_by(items, fn(r){return r[1];})), 2))`.
Python: `sorted(..., reverse=True)[:2]`.

T09 — NOD3: `enumerate_list` + accumulatore `parts` + concatenazioni
`str(...)` + `join`. Python: `enumerate` + f-string.

T10 — NOD3: `print(report_table(["name","score"], [["ana",9],["bob",7]]));`
Python: calcolo larghezze + `ljust` (nessun tabulate in stdlib).
