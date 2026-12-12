# Leva2 — Località memoria (runtime General)

Intervento mirato sul layout, senza cambio di semantica: gli oggetti
piccoli erano frammentati in più allocazioni separate, ognuna con il
suo header da 32 byte e la sua entry nell'indice del GC.

## Profilo (prima)

`bench/leve/` (programmi NOD3 deterministici + runner A/B interleaved
corrente-vs-baseline, mediana appaiata e min su 7–9 run, RSS via
`wait4`; la macchina è condivisa, il rumore sui tempi è ±20%, quindi
contano ratio appaiati/min e le metriche deterministiche
`memory_used`/RSS):

| programma | mem_live/mem_churn baseline | RSS baseline |
|---|---|---|
| record_live (60k record, 40 passate) | 16,888,720 | 23.2 MiB |
| record_churn (400k record effimeri) | 214,952 | 10.8 MiB |
| map_live (60k mappe 3 chiavi, 30 passate) | 20,248,720 | 25.6 MiB |
| list_map_churn (250k list+map piccole) | 258,944 | 11.0 MiB |
| rows_vs_cols (50k righe-lista + colonne) | 16,043,376 | 18.1 MiB |
| gc_pause (40k mappe vive, 100× gc()) | 15,704,975 | 25.2 MiB |
| string_churn (300k concat/slice) | 260,205 | 11.0 MiB |

Cause: un record era 4 allocazioni (header, fields, types, values),
una mappa costruita con `set` era 3 (header, keys cap-8, values
cap-8), una lista 2; ogni allocazione pagava un header GC da 32 byte
(`ptr` derivabile + `size_t bytes`) e una entry nella hash table
costruita a ogni raccolta. L'auto-GC era già adattivo (soglia
512 KiB, gap `live/4`, SUPERARE2 blocco 3): non era la soglia il
problema, era il numero di blocchi.

## Intervento (3 passi, ognuno misurato A/B prima di tenerlo)

1. **Record fuso** (`n3g_record_create`): un solo blocco
   `[header|fields|types|values]` invece di 4 allocazioni.
   record_churn ratio appaiato **0.497** (min 0.494), record_live
   mem_live 16.9→11.1 MB (−34%), RSS 23.2→13.3 MiB.
2. **List/map fuse + capacità inline 4** (`n3g_list_cap`/
   `n3g_map_cap` un blocco `[header|data]` / `[header|keys|values]`;
   `list()`/`map()` partono con cap inline 4, la forma comune
   result-map/lista piccola; la crescita oltre alloca array separati
   come prima e lo spazio inline viene abbandonato nel blocco).
   list_map_churn ratio **0.654** (min 0.531), map_live ratio
   **0.740**, mem_live 20.2→10.6 MB (−47%), RSS 25.6→13.3 MiB;
   rows_vs_cols mem −30%; gc_pause ratio **0.764**, mem −41%,
   RSS 25.2→15.2 MiB.
3. **Header allocatore 32→16 byte** (`N3GAlloc{bytes:u32,mark:u32}`,
   body derivabile `header+1`, guardia `charged ≤ UINT32_MAX`,
   `_Static_assert` 16 anche su 32-bit via padding esplicito).
   map_live mem 10.65→9.69 MB, RSS 13.3→12.6 MiB, ratio vs step2
   0.800; string_churn ratio vs step2 0.917 appaiato (min ~1.0:
   effetto piccolo, dentro il rumore; il guadagno certo è il
   footprint −16 byte/allocazione).
4. **Registro allocazioni ad array + mark a generazione**: il
   profilo per fasi del GC su 60k oggetti piccoli vivi ha mostrato
   che index-build e sweep dominavano la pausa inseguendo la lista
   collegata attraverso header sparsi (un cache miss per
   allocazione). Ora il registro è un array compatto (scan
   sequenziali, compattazione in place) e `mark` contiene la
   generazione della raccolta: lo sweep non tocca mai l'header di
   un sopravvissuto. 20× `gc()` su 30k liste vuote + 30k mappe
   vuote vive: da ~40–100 ms/raccolta a ~6–15 ms, in linea o sotto
   la baseline nonostante il footprint inline maggiore. I
   puntatori interni fusi non vengono più sondati nell'indice
   (miss garantita). L'array è scratch del collettore come
   l'indice: non addebitato, capacità trattenuta al picco; il
   profilo arena embedded non appende mai (non traccia).

## Risultato finale vs baseline (A/B, mediana appaiata / min)

| programma | ratio tempo | mem | RSS |
|---|---|---|---|
| record_churn | 0.61 / 0.62 | — | 10.8 MiB |
| list_map_churn | 0.50 / 0.51 | — | 10.8 MiB |
| map_live | 0.59 / 0.60 | 20.2→9.7 MB (−52%) | 25.7→13.1 MiB |
| record_live | 0.76 / 0.76 | 16.9→10.2 MB (−40%) | 23.2→13.0 MiB |
| rows_vs_cols | 0.85 / 0.85 | 16.0→10.4 MB (−35%) | 18.2→11.6 MiB |
| gc_pause | 0.37 / 0.38 | 15.7→7.9 MB (−50%) | 25.3→14.4 MiB |
| string_churn | 0.91 / 0.93 | — | 10.8 MiB |
| empty_live | 1.26 / 1.29 | 4.6→8.5 MB (+83%) | 10.8→12.2 MiB |

### Pausa GC rimisurata con protocollo riproducibile (2026-12-12)

La prima stesura riportava "pausa totale 976→297 ms, massima
28→3 ms (mediana di 5 run a macchina scarica)": numero non
archiviato e non riprodotto sotto carico, quindi rimisurato e
corretto. Protocollo in `bench/leve/gc_pause_bench.py` (riusabile:
stesso C generato, variante corrente vs baseline pre-leva da
`backup-leve/leva2/include-baseline`, 15 run per variante
interleaved A/B + 2 warmup, pin CPU 0, ogni pausa registrata in
µs da `bench/leve/gc_pause_dist.n3`, workload identico a
`gc_pause.n3`; dati grezzi in `bench/leve/gc_pause_results.json`
e `gc_pause_results_session1.json`, con loadavg prima/dopo).
Due sessioni su VM condivisa 4 core (loadavg 0,9–4,7, lavoro
parallelo in corso: gli assoluti sono di questa macchina sotto
questo carico, i rapporti appaiati sono la parte stabile):

| sessione | variante | pausa mediana | p95 pooled | max pooled | somma pause (mediana run) | wall programma (mediana) |
|---|---|---|---|---|---|---|
| 1 | baseline | 11,02 ms | 59,5 ms | 277,9 ms | 2161 ms | 2509 ms |
| 1 | corrente | 3,23 ms | 37,5 ms | 69,2 ms | 583 ms | 881 ms |
| 2 | baseline | 9,79 ms | 54,5 ms | 71,4 ms | 1650 ms | 1919 ms |
| 2 | corrente | 2,98 ms | 30,0 ms | 65,0 ms | 491 ms | 693 ms |

Lettura onesta: il rapporto regge (pausa mediana e somma pause
corrente/baseline ≈ 0,29–0,30 in entrambe le sessioni, wall
≈ 0,35–0,36, RSS 25,2→14,5 MiB, mem_live 15,7→7,9 MB), ma gli
assoluti originali no: su questa macchina la somma è
1650→491 ms nella sessione più scarica, non 976→297. E la
"pausa massima 3 ms" era sbagliata: 3 ms è la pausa tipica
(mediana) della variante corrente, non il massimo. Esistono
picchi periodici da 40–65 ms in entrambe le varianti (mediana
17–22 pause >20 ms per run baseline, 5–6 corrente): magnitudine
simile prima/dopo, frequenza ridotta dopo; sono compatibili con
ritorno pagine dell'allocatore/scheduling sotto carico, non con
il mark del GC, e dominano p95/max. Quindi: pausa tipica e
totale ~3,4× meglio, coda lunga ridotta in frequenza ma non
eliminata; max pooled 71→65 ms nella sessione 2. Somma pause e
wall sono distinti: la somma conta solo i 100 `gc()` espliciti,
il wall include costruzione heap vivo e churn.

I puntatori interni (data/keys/values/fields/types dentro il blocco
fuso) non vengono trovati dal lookup a puntatore esatto del
collettore: non sono marcati né liberati separatamente, il blocco
vive e muore con l'header. Semantica, determinismo ed errori
invariati; cambia solo l'accounting osservabile di
`memory_used()`/`gc()` (byte addebitati reali, più bassi) e il
momento in cui l'auto-GC scatta.

Prezzo dichiarato: una lista/mappa che resta vuota addebita la
capacità inline (88/128 byte invece di 24/32). Misurato su
`bench/leve/empty_live.n3` (30k liste vuote + 30k mappe vuote
vive): mem_live 4.6→8.5 MB, RSS +1 MiB, tempo peggiore nel min
(la costruzione paga footprint e raccolte più frequenti in byte;
la pausa per raccolta è invece rientrata con il passo 4). È il
caso peggiore sintetico: collezioni che restano vuote in massa.
Una collezione che cresce oltre cap 4 conserva lo spazio inline
abbandonato nel blocco header.

## Scartati (con motivo)

- **Pool/freelist oggetti piccoli**: glibc tcache è già una freelist
  per size-class; un pool nostro tratterrebbe RSS, aggirerebbe le
  redzone ASan (nascondendo UAF) e duplicherebbe l'allocatore. Il
  churn è già sceso ~2× riducendo il numero di allocazioni.
- **String interning**: le chiavi mappa sono già condivise per
  puntatore; internare le stringhe utente tratterrebbe memoria per
  sempre (tabella mai liberata) e tasserebbe con un hash le stringhe
  uniche, il caso comune.
- **Arena temporanei / GC adattivo nuovo**: il runtime non ha
  informazioni di lifetime per un'arena sicura; la soglia auto-GC è
  già adattiva sul live heap. La pausa è scesa riducendo le entry
  nell'indice (blocchi fusi), non spostando la soglia.
- **Scratch GC riusato oltre il registro** (index/queue statici):
  tratterrebbe RSS tra una raccolta e l'altra; con le allocazioni
  fuse l'indice è già ~3× più piccolo e viene liberato a ogni
  raccolta come prima.
- **Colonne/pack**: il pack array è già denso f64 contiguo; nessuna
  modifica a `std/data.n3` necessaria (rows_vs_cols migliora dal
  lato righe grazie alla fusione).

## Gate

- `tests/leve_locality.py` 10/10 (crescita oltre inline, aliasing,
  cicli attraverso storage fuso, sopravvivenza/reclaim GC,
  determinismo ×2), anche con `NOD3_LEVE_ASAN=1` (ASan+UBSan).
- Regressione General, parità General 69/69, consistency, fuzz:
  vedi report della leva. Nucleo/frontend invariati: solo
  `include/nod3_general_runtime.h` (+ bench/test/doc nuovi).
  Il runtime freestanding ha una sua copia del layout e non è
  stato toccato (il suo accounting `memory_used` già differiva,
  dichiarato in `docs/embedded.md`).
