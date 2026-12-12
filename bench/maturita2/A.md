# Blocco A — runtime: posizione errori, stringhe con lunghezza, mappe hash

Perimetro rispettato: `include/nod3_general_runtime.h`,
`src/nod3_general_frontend.h` solo per emissione tick/posizione,
`bench/maturita2/test_a.py` (nuovo), questo report. Nessun push.
`std/`, `tools/`, esempi, `LLM_SPEC.md` non toccati; le righe di spec
necessarie sono elencate in fondo.

Metodo di misura: stesso harness (`bench/maturita2/test_a.py --bench`)
compilato da due alberi identici tranne runtime+frontend tick
(prima = backup-maturita2, dopo = attuale), esecuzioni interlacciate
prima/dopo con ordine alternato, mediana di 5 giri, tempo CPU del
processo figlio (`getrusage`), non wall: la VM era condivisa con gli
altri blocchi (load 1.8–3.4 su ~1.5 CPU) e i wall sono inquinati.
I numeri assoluti variano tra giri; i rapporti CPU interlacciati sono
la misura.

## 1. Posizione errori runtime (file:linea)

### Attrito
Audit maturita': 0/25 errori runtime con file:linea; trace annidato con
soli nomi di funzione; ricorsione con 12 frame senza conteggio; main
che ritorna stringa senza stack. Design tick_at gia' stimato in
ATTRITI (+2.8/3.5% sul tick esistente, +12–16% forzando gli statement
nativi), rimandato per costo.

### Cura
- Frame con `name`+`file` (costanti per funzione, scritti all'ingresso
  con `n3g_enter_at`/`n3g_enter_native_at`/`n3g_enter_depth_at`) e
  linea dello statement corrente in un array separato
  `n3g_frame_line[256]`: lo store caldo e' `base+depth*4`, niente
  moltiplicazione per stride del frame.
- `n3g_stmt_tick_at(line)` per statement boxed/agent (store linea +
  tick GC/agent esistente, percorso veloce: store + un load/branch);
  `n3g_tick_at(line)` / `n3g_tick_at_depth(depth,line)` per statement
  nativi (solo store linea); `n3g_stmt_tick_at_depth` per boxed in
  funzioni a firma nativa (il safepoint GC non si perde).
- Frontend `gp_block`: linea catturata prima del parse, uno store per
  statement; posizionamento dei tick GC/agent invariato. Condizione
  `while` nativa che puo' dare errore/chiamare (`( [ . / %`): store
  per iterazione, cosi' l'errore non e' imputato all'ultimo statement
  del corpo; condizione confronto semplice: nessuno store per
  iterazione. Else-if: store prima dello statement.
- Stampa: `[NOD3 runtime] <msg>` poi ` at fn() (/path/file.n3:3)` per
  frame, massimo 12 frame poi `... (N frames total)`; frame senza
  posizione ricadono su ` at fn()`. I return azzerano solo le radici
  GC: il controllo sul tipo di ritorno di `main` stampa il frame 0
  residuo con la linea del return.

### Misura
Probe in `test_a.py`: **25/25 errori runtime con file:linea esatta**
(exit 2, messaggio, `err_<nome>.n3:<linea>`), piu' trace annidato
(inner/middle/main ognuno con la propria linea) e modulo importato
(errore nel file del modulo + linea del chiamante).

Costo tick, CPU mediana, N da argv:

| programma | prima | dopo | delta |
|---|---|---|---|
| loop10M idioma count | 6.80 ms | 6.73 ms | −1.1% (rumore; l'idioma salta gli store per prova) |
| fib25 | 1.52 ms | 1.75 ms | +15.7% su 1.5 ms totali, dominato da startup/rumore (giri precedenti: −2.7%, +0.8%) |
| loop nativo non-idioma 10M | 13.84 ms | 18.99 ms | **+37.2%**, ~0.52 ns/iterazione per 2 store linea |

### Residuo / eccezioni dichiarate
- Il loop nativo artificiale senza idioma paga piu' della stima
  +12–16% dell'audit: il corpo e' minuscolo e gli store non sono
  eliminabili (il branch di bound-check chiama `n3g_error`, che legge
  la linea). Idioma count e fib non regrediscono in modo misurabile.
  Ottimizzazione possibile non fatta: elidere lo store per statement
  nativi provabilmente senza errore/chiamata (prova nel frontend,
  delicata; priorita' alla linea esatta).
- Approssimazioni di posizione: fallback del count-loop imputa alla
  linea del `while`; funzioni graph non hanno frame proprio (linea del
  chiamante); frame sintetici dispatch/closure possono mostrare
  nomi/linee da desugaring; return mancante usa ultima linea eseguita
  o linea di ingresso; conversione parametri: linea di definizione
  nel callee + linea di chiamata nel caller.
- **Follow-up fuori perimetro (obbligatorio):** `tools/nod3_embedded.py
  build-freestanding` scambia il runtime con
  `include/nod3_freestanding_runtime.h` e rifiuta simboli `n3g_*`
  sconosciuti: i nuovi `n3g_tick_at`, `n3g_stmt_tick_at`, varianti
  depth e `n3g_enter_*_at` non esistono li'. Il checker rifiuta in
  modo dichiarato (non rompe in silenzio), ma vanno aggiunti
  stub/equivalenti nel header freestanding.
- Test esistenti con stderr esatto ` at main()` (es.
  `tests/superare2_int64_integration.py`) vanno aggiornati al nuovo
  formato; non erano nella lista gate di questo blocco.

## 2. Stringhe con lunghezza memorizzata

### Attrito
Stringhe runtime senza lunghezza: `len`/`slice` O(n) sul sorgente,
confronti e concat con `strlen` ripetuti; lo std JSON aggirava con
chunking.

### Cura
- Ogni `N3G_STRING` punta a byte preceduti da header 8 byte nella
  stessa allocazione (`uint32 len` + `uint32 hash` lazy, FNV-1a con
  mix finale, bit alto = calcolato). `as.str` resta `char*`
  NUL-terminato: pack e codice generato intatti.
- `n3g_str(s)` e' l'unico costruttore pubblico e **copia** i buffer
  estranei (letterali C, buffer dei pack) in storage con header; non
  legge mai prima di `s` (la prima versione che sondava l'header
  prima del puntatore e' stata bocciata da GCC `-Werror=array-bounds`
  con fortify su letterale corto in `std_db`: UB vero, rimosso).
  I costruttori interni con storage gia' headed usano `n3g_str_wrap`.
- Letterali ripetuti: cache puntatore 2048 entry 4-way (512 set),
  hash Fibonacci sui bit alti (i letterali corti si impacchettano
  nello stesso chunk rodata da 16 byte: hash sui bit bassi li
  collideva tutti — misurato +3.3M allocazioni in parse_json),
  contenuto verificato all'hit (un puntatore heap riusato dopo free
  non ritorna mai una stringa stantia), solo stringhe ≤1024 byte
  trattenute; entry come radici GC, marcate solo quelle usate.
- `len` O(1), `slice` O(k) con bounds O(1), concat/join/split/lower/
  uguaglianza/confronto/print su lunghezza memorizzata (`memcmp` +
  tie-break lunghezza, ordine byte unsigned invariato). GC marca
  `ptr-sizeof(header)` per valori stringa e chiavi mappa.

### Misura
Stringa 550.000 byte, 2000 ripetizioni (fasi in-programma):

| | prima | dopo |
|---|---|---|
| len | 0.0402 s | 3.5 µs |
| slice | 0.0119 s | 66 µs |
| programma len_slice, CPU totale | 26.70 ms | 2.02 ms (−92.4%) |

Differenziale vs oracolo Python in `test_a.py`: 500 stringhe generate,
len/slice/lower/concat/uguaglianza/contains/confronto, piu' lunghezza
in byte di `città` (UTF-8): OK.

### Residuo
- +8 byte addebitati per allocazione stringa e copie letterali
  addebitate una volta: i valori esatti di `memory_used()` cambiano e
  il budget agent puo' scattare un filo prima su programmi
  letterali/stringhe-intensivi.
- `n3g_str(n3g_copy(x))` (ritorno stringa nativa, buffer pack come
  testo SQLite/TLS) ora copia due volte: prezzo della sicurezza
  no-wrap.
- Interning letterali nel frontend (struct headed statiche emesse dal
  compilatore) eliminerebbe probe di cache e copie; fuori perimetro
  (frontend qui e' solo tick_at): segnalato come follow-up.

## 3. Mappe hash

### Attrito
Mappe a scansione lineare: oggetto con k chiavi O(k²) in insert e
lookup; residuo principale di parse_json dopo la cura std.

### Cura
- Entry sempre negli array `keys`/`values` in ordine di inserimento:
  `keys()` invariato, overwrite mantiene posizione, chiave mancante
  ritorna `nil`, nessuna cancellazione nel linguaggio quindi niente
  tombstone.
- Indice open-addressing (capacita' potenza di 2, slot = indice
  entry+1) costruito solo da 16 entry in su; mappe piccole restano
  lineari con fast-path uguaglianza puntatore. Rebuild/doppio sopra
  carico 0.7, reindex su hash chiave cachati. Header mappa impacchettato
  a 40 byte (len/cap/icap `uint32`). GC marca il blocco indice; il
  vecchio indice dopo reindex e' raccoglibile.
- `get`/`set`/`has` su `n3g_map_find`; uguaglianza chiave: puntatore,
  poi lunghezza+hash+`memcmp` (loop inline per chiavi ≤8 byte).

### Misura
30.000 operazioni per fase, fasi in-programma (wall, inquinate dal
carico parallelo: valgono ordini di grandezza e scaling), CPU totale
programma interlacciata:

| k | fase | prima ns/op | dopo ns/op |
|---|---|---|---|
| 100 | insert / lookup / overwrite / missing_has | 247 / 206 / 226 / 853 | 51 / 15 / 16 / 414 |
| 1000 | insert / lookup / overwrite / missing_has | 2449 / 2251 / 2191 / 5274 | 49 / 16 / 20 / 448 |
| 10000 | insert / lookup / overwrite / missing_has | 22718 / 20768 / 20386 / 64744 | 1056* / 36 / 36 / 544 |

\* insert k=10000 include reindex/crescita/GC e wall inquinato.
`missing_has` include allocazione+concat di `"assente_"+str(i)` a ogni
op. Lookup/overwrite piatti al crescere di k: O(k²) eliminato.

CPU totale programma mappa: k=100 48.50→17.89 ms (−63.1%),
k=1000 380.75→19.29 ms (−94.9%), k=10000 3423.51→32.09 ms (−99.1%).

Differenziale vs oracolo Python: LCG deterministico, 3000 operazioni
su 400 chiavi (get/has/set/overwrite/len/ordine keys), mappa 5000
chiavi con overwrite/append/posizioni keys/mancante/has e sopravvivenza
dopo `gc()`, JSON 200 oggetti checksum vs Python: OK.

Memoria trattenuta mappa (`memory_used`): k=100 8438→10720,
k=1000 68578→85228, k=10000 934978→1080972 byte (header stringa,
header mappa, indice, cache letterali).

## 4. parse_json, GC, localita'

### Misura
JSON sintetico 1.490.048 byte, 5 parse per processo, CPU/parse;
`grande_ordini.json` 682.105 byte idem. Python `json.loads` sullo
stesso sintetico: ~9.5–23 ms wall tra giri (carico variabile).

| | prima CPU/parse | dopo CPU/parse | delta |
|---|---|---|---|
| sintetico 1.49 MB | 578 ms | 675 ms | **+16.6%** |
| grande_ordini | 305 ms | 383 ms | **+25.7%** |

Profilo (gprof, 5 parse): allocazioni identiche (8.899M), collezioni
GC 120→139, `n3g_str` ~8M chiamate/parse (prima wrap nudo, ora probe
cache), `n3g_stmt_tick_at` ~7.5M/parse (store in piu' rispetto al tick
precedente), oggetti addebitati piu' grandi → piu' GC.

Churn 20k mappe da 20 entry poi `gc()`: CPU 483.76→434.52 ms
(−10.2%); memoria trattenuta dopo GC 2293→2996 byte. RSS picco
(processo fresco, `ru_maxrss`): parse_json 21.2→23.3 MB (+12%),
churn 11.7→11.4 MB (invariato).

### Residuo (onesto)
Il runtime da solo **non** ha reso parse_json piu' veloce: ha rimosso
le cause radice O(n) len/slice e O(k²) oggetti grandi, ma lo std
parser continua a fare chunking per-carattere con slice/letterali/
mappe a ogni carattere, e tick_at + probe cache letterali + oggetti
piu' grandi/GC mangiano il guadagno finche' lo std non viene
semplificato dal blocco proprietario (de-chunking ora possibile con
len O(1); interning letterali nel frontend rimuoverebbe il probe).
Verso Python resta ~30–70× sul sintetico a seconda del carico; il
numero audit precedente era 729 ms contro ~66 ms Python stimati.
GC/localita': churn migliora in CPU e RSS invariato; parse RSS +12%
e collezioni +16% per oggetti addebitati piu' grandi.

## Gate

- `bench/maturita2/test_a.py`: probe errori 25/25 + trace + import OK;
  differenziale mappe/stringhe/JSON vs Python OK.
- Regressione General 90/90 GCC e 90/90 Clang (`-Werror`), albero
  isolato con runtime+frontend correnti.
- Parita' General **69/69 PASS** (nativo IR79 SKIPPED su Linux, non
  PASS).
- Fuzz parser 600 casi seed 20261211: 0 crash/timeout, PASS.
- Consistency: **FAIL 1 voce non di questo blocco** —
  `N3IR31_MAX_FUNCTIONS=1024` nel codice vs 256 dichiarato in
  TARGETS.md (modifica di un blocco parallelo; nel backup era 256).
  Builtin 92/92 coerenti.
- Nessun push.

## Righe spec necessarie (LLM_SPEC non toccata)

1. Formato trace errori runtime: ogni frame ` at fn() (file:linea)`,
   massimo 12 frame poi `... (N frames total)`; frame sintetici/
   graph possono mostrare la linea del chiamante.
2. `memory_used()`: valori esatti cambiati (header stringa 8 byte,
   indice mappa, copie letterali cachate); semantica invariata.
3. Nessun cambiamento semantico da dichiarare per ordine chiavi
   mappa, chiave mancante `nil`, lunghezza stringa in byte: invariati
   e coperti dal differenziale.
