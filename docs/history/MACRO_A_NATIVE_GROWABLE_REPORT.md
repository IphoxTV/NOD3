# NOD3 — N3TIR48: liste e mappe native espandibili

Data: 17 novembre 2026.
Workspace: `D:\PROJECTS\NOD3_GP22_WIN`.
**GO limitato al sottoinsieme qualificato. NOD3 1.0: HOLD.**

## Obiettivo e soluzione effettivamente implementata

Le versioni N3TIR45/46 gestivano liste native di massimo 128
elementi e mappe native di massimo 32 coppie. Questi limiti
erano **totali**, non soltanto dimensioni dei blocchi di memoria.
N3TIR48 introduce **segmenti heap collegati**, senza cambiare
l'identità del primo segmento che rappresenta la collezione.

Una lista ora è una catena di segmenti con payload:

```text
[used_items:8][tagged_next:8][item0:8]...[item127:8]
```

Una mappa usa una struttura equivalente:

```text
[used_cells:8][tagged_next:8][key0:8][value0:8]...[key31:8][value31:8]
```

Ogni segmento è un oggetto heap gestito dal **medesimo
collector** del PE64 tagged, usando rispettivamente i tag
`0x7ffc` e `0x7ffd`. Quando un segmento diventa pieno,
`push` o `set` alloca un altro segmento con `HeapAlloc`,
lo collega a quello precedente e mantiene invariato
il puntatore iniziale. La crescita si arresta in modo
esplicito al budget heap ancora disponibile (64 MiB
contabilizzati), invece di scrivere fuori dal blocco.

Le modifiche ai file di codice sono:

- `src/nod3_ir45_list.h`: creazione dei segmenti,
  `push` che attraversa e amplia la catena, `get`,
  `set` e `[]` con indice assoluto attraverso
  i segmenti, e `len` che somma gli elementi.
- `src/nod3_ir46_map.h`: `set` che individua
  un'eventuale chiave già presente in qualunque
  segmento, aggiorna il valore senza duplicare,
  oppure aggiunge una coppia al segmento terminale
  (allocandone uno nuovo se necessario);
  `get`, `has`, `[]` e `len` lungo l'intera catena.
  Le chiavi sono stringhe confrontate per byte.
- `src/nod3_ir45_gc.h`: il mark/sweep conservativo
  ora scandisce per liste e mappe anche la cella
  `tagged_next`, prima delle celle occupate,
  preservando i segmenti raggiungibili indirettamente.
  I record nominali restano senza collegamento:
  la scansione dei loro campi è rimasta corretta.
- `src/nod3_ir36_c11_emit.h`: metadata
  `pe64_tagged` aggiornati per dichiarare
  `list_growth:true`, `map_growth:true`,
  segmenti da 128 elementi / 32 coppie e GC
  `transitive-list-map-record-segments`.
- Help del compilatore e script
  `BUILD_NOD3_TAGGED_PE_WINDOWS.bat`: demo
  predefinita ora `native_growable_containers_gc.n3`.

Le collezioni rimangono **non mobili**: il valore
tagged associato alla radice non cambia durante
`push`, `set`, `get`, `gc` e durante il passaggio
fra funzioni. Alias e confronti per identità
restano coerenti.

## Evidenze sul PC Windows

**Gate principale:** `tests/MACRO_A_NATIVE_GROWABLE_GATE.test.cjs`,
eseguito con successo sul PC reale dopo il cambiamento dello script.

Fixture: `examples/general_ir/native_growable_containers_gc.n3`.

La fixture costruisce dentro una funzione un record nominale
`Vault` che contiene una lista di **310** elementi e una
mappa con **90** chiavi distinte. Il chiamante aggiunge
un elemento alla lista (totale **311**) e una voce
alla mappa (totale **91**). Vengono esercitati:

- indici 0, 127, **128**, 129, 255, **256**, 309 e
  **310** oltre il confine di più segmenti;
- modifica degli indici 128 e 256 visibile
  da un alias della stessa lista;
- ricerca di una chiave al 64° inserimento;
  aggiornamento di una chiave già presente
  senza variazione della lunghezza della mappa;
- ciclo mappa → record → mappa e record
  restituito dalla funzione costruttrice;
- 90 coppie temporanee lista/mappa, poi
  `gc()`, liberazione effettiva di memoria e
  riduzione osservabile di `memory_used()`;
- conservazione dopo `gc()` di elementi e
  cicli raggiungibili **solo transitivamente**
  dal record e dai contenitori.
- Tre fallimenti runtime attesi: indice di
  lista oltre lunghezza dopo crescita,
  indice negativo dopo crescita, chiave mappa
  non stringa dopo il confine di 32 coppie.

È stato emesso ed eseguito un **PE32+ AMD64 vero**
da **57.856 byte** per questa fixture. L'output è
stato confrontato con **due eseguibili General C11**
compilati separatamente da `--general-ir` e
`--general-legacy`: stdout esatto ed exit code
coincidenti. Il batch predefinito, usando lo stesso
sorgente, ha prodotto **lo stesso PE64 byte-per-byte**
della CLI, senza compilatore C o linker nel percorso
di emissione PE.

La ricevuta è in
`build_general/unified/MACRO_A_NATIVE_GROWABLE_GATE.json`.

**Regressioni passate dopo N3TIR48:**

- `MACRO_A_NATIVE_LIST_GATE`: PASS,
  comparazione con General C11 e casi negativi
  aggiornati alla crescita segmentata.
- `MACRO_A_NATIVE_MAP_GATE`: PASS,
  ricerca/alias/GC e casi negativi aggiornati.
- `MACRO_A_NATIVE_RECORD_GATE`: PASS,
  compatibilità col runtime nominale e GC;
  10 casi negativi; confronto con General C11.
- `MACRO_A_NATIVE_GC_GATE`: PASS,
  collector sulle stringhe conservato.
- `MACRO_A_DUAL_BACKEND_GATE`: PASS,
  **quattro PE64 GP36 byte-identici** al compilatore
  storico, inclusi I/O, stdin e fallimento
  per budget memoria.

Il compilatore GP36 e lo ZIP congelati sono rimasti
immutati e il gate li controlla con SHA-256:

`edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`
`2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`.

## Utilizzo

Dalla cartella di progetto, con `nod3c_unified.exe`
già costruito:

```bat
BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_growable_demo.exe
```

Oppure:

```bat
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_growable_containers_gc.n3 prova_growable.exe
prova_growable.exe
```

Il compilatore di sviluppo iniziale richiede MSVC
per essere costruito. La compilazione di un
programma NOD3 nel nuovo PE64 **non** invoca
MSVC, assemblatori o linker esterni.

## Limiti non risolti

**La crescita non significa capacità infinita.**
Restano il budget di **64 MiB** per le allocazioni
heap gestite, limite 16 funzioni e 4 parametri
per funzione, 32 voci statiche totali fra stringhe
e metadata dei tipi, PE64 tagged fino a 64 KiB
di codice macchina ed esclusione di graph e vari
builtin General. Non è stata dimostrata
l'equivalenza del limite nominale di 1.000.000
elementi del runtime General per ogni programma.

**Prestazioni:** la struttura segmentata è corretta
nei casi verificati, ma `push`, `len`, gli accessi
per indice e la ricerca nelle mappe attraversano
segmenti in modo lineare. Un lungo flusso di
append alla stessa lista può avere costo totale
superlineare. Il collector usa ancora ricerca
di allocazioni e scansione conservativa del grafo
costose per oggetti numerosi. Nessun benchmark
indipendente è stato eseguito; non dichiarare
prestazioni adeguate a milioni di elementi.

Il GC è **esplicito** (`gc()`), non automatico,
conservativo e non concorrente. La raccolta non
viene attivata durante allocazioni perché valori
ancora in costruzione potrebbero non essere
radicati correttamente.

Il PE nativo non dispone di hardening completo:
rilocazioni/ASLR e unwind metadata assenti,
I/O e graph General incompleti.

## Decisione successiva

La prossima macrofase con il miglior rapporto
valore/complessità è **evitare l'attraversamento
della catena a ogni push**: memorizzare nel
contenitore radice un puntatore stabile all'ultimo
segmento e la lunghezza totale, senza nascondere
al GC i riferimenti di collegamento. Poi
misurare con benchmark congelati contro General
C11 e ottimizzare la ricerca mappa e il collector.

**N3TIR48: GO limitato sul sottoinsieme qualificato.
NOD3 1.0: HOLD.**
