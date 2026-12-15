# NOD3 — N3TIR46: mappe native PE64 e GC transitivo unificato
Data: 17 novembre 2026.
Workspace: `D:\PROJECTS\NOD3_GP22_WIN`.
**GO limitato per il sottoinsieme mappe native; NOD3 1.0 HOLD.**

## Modifiche al prodotto reale

**Backend Windows PE64 diretto:** `--ir43-native-tagged` ora accetta
`map` oltre a `int/num/bool/nil/str/list/any`.
La stessa IR tipizzata General viene abbassata direttamente in
istruzioni AMD64. L'eseguibile risultante NON viene creato tramite
un compilatore C, un assembler esterno o un linker.

**ABI NaN-boxed in 64 bit:** il nuovo tag `0x7ffd` denota
un puntatore a mappa, distinto dai tag stringa `0x7ffb`,
lista `0x7ffc`, booleano `0x7ff9` e nil `0x7ffa`.
L'heap Windows usa una lista di oggetti con header
`[next][charged_size|kind|mark]`, con bit **61** per mappe,
**62** per liste e **63** per marcatura.
Un payload mappa usa `[len_cells][key0][value0]...[key31][value31]`.
Le chiavi e i valori sono entrambi valori tagged a 64 bit:
`len_cells=2*len(map)`. Questa organizzazione permette
al GC di visitare tutti i riferimenti senza un secondo collector.

**Nuovo codice:** `src/nod3_ir46_map.h` implementa
`map()`, `set(map,chiave,valore)`, `get(map,chiave)`,
`has(map,chiave)`, `len(map)` e `map[chiave]`.
Le chiavi devono essere stringhe. La ricerca confronta
**lunghezza e contenuto dei byte**, non l'indirizzo della stringa.
Un successivo `set` sulla stessa chiave sovrascrive il valore
senza aumentare la lunghezza; i riferimenti a mappe sono stabili
e conservano l'identita' degli alias. Le operazioni `get`,
`set`, `len` e indexing scelgono a runtime la semantica
di lista o mappa in base al tag del destinatario.

**GC esteso:** `src/nod3_ir45_gc.h` segue in fase
di marcatura sia liste sia mappe, includendo esplicitamente
le **chiavi**, prima di liberare qualunque oggetto.
La chiusura iterativa conserva stringhe annidate,
mappe nelle liste, liste nelle mappe e cicli.
Il collector resta **esplicito** con `gc()`,
conservativo rispetto allo stack, non concorrente e senza
compattazione. Può trattenere oggetti morti se parole residue
somigliano a riferimenti. Il percorso di lookup GC rimane
lineare nella lista degli oggetti e il fixpoint può essere
costoso: nessun claim di scalabilità.

## Risultati verificati sul PC

`tests/MACRO_A_NATIVE_MAP_GATE.test.cjs`: **PASS**.

- PE32+ AMD64 compilato direttamente, **34.304 byte** per
  `examples/general_ir/native_map_transitive_gc.n3`.
- Esecuzione nativa confrontata con due oracoli General C11
  compilati indipendentemente: `--general-ir` e
  `--general-legacy`. **Stessi output e status**.
- Verificati: chiavi stringa costruite dinamicamente,
  confronto per contenuto, aggiornamento senza duplicati,
  chiave mancante (`nil`), `has` vero/falso,
  `len(map)`, alias di mappa, mappe/liste annidate,
  riferimenti ciclici, `type(map)`, chiamata di
  funzione che esegue `gc()`, **70 mappe temporanee**,
  `gc()>0`, `memory_used()` che diminuisce, e
  stringhe ancora valide raggiungibili solo da contenitori.
- Sei casi negativi: chiave dinamica non stringa,
  `has` su lista, indice dinamico non valido, limite
  32 coppie, record non supportato, builtin `keys` escluso.
  I fallimenti avvengono con exit 2 oppure rifiuto
  di compilazione senza sovrascrivere la destinazione.
- Lo script `BUILD_NOD3_TAGGED_PE_WINDOWS.bat`
  produce lo stesso PE64 byte-per-byte della CLI:
  nessun compilatore C o linker necessario per creare il PE.
- Compilatore GP36 e ZIP congelati confermati invariati.

Ricevuta: `build_general/unified/MACRO_A_NATIVE_MAP_GATE.json`.

Regressioni qualificate anche dopo la modifica:
`MACRO_A_NATIVE_LIST_GATE` PASS,
`MACRO_A_NATIVE_TAGGED_GATE` PASS,
`MACRO_A_DUAL_BACKEND_GATE` PASS, inclusi **quattro
PE64 GP36 byte-identici** al compilatore originale.

SHA-256 GP36 congelato:
`edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`.

SHA-256 ZIP GP36:
`2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`.

## Avvio

Dal progetto, con `nod3c_unified.exe` gia' costruito:

```bat
BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_map_demo.exe
```

Oppure:

```bat
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_map_transitive_gc.n3 out.exe
out.exe
```

Il compilatore di sviluppo viene ricompilato con MSVC nella
qualificazione; e' diverso dall'emissione del PE nativo, che
non necessita di MSVC.

## Limiti e macrofase seguente

- **Mappe: 32 coppie fisse e lookup lineare.** Nessuna
  hash table o crescita dinamica.
- **Liste: 128 elementi fissi.** Non equivalenti alle liste
  General con capacità fino a 1 milione.
- Il PE64 non supporta ancora `print(map)` diretto,
  `print(list)` diretto, `keys` e diversi altri builtin General.
- **Record nominali, grafi e I/O General nativo** non
  sono stati implementati in questo blocco.
- GC esplicito conservativo, non automatico,
  budget contabilizzato 64 MiB, limite di 24 letterali
  sorgente per il PE64 tagged e limite 4 parametri/funzione.
- Writer PE64 ancora senza rilocazioni/ASLR e metadati
  di unwind. Non qualificato come binario hardenizzato.
- Nessun benchmark prestazionale indipendente o
  test di carico esteso; non equiparare il gate di parità
  a una certificazione completa del runtime.

**Prossima macrofase:** implementare record nominali nativi
con verifica tipo/campo, tracing GC sui loro valori e
confronto differenziale General. Poi affrontare la
crescita dinamica di liste/mappe e l'efficienza del
collector, prima dell'hardening PE e di NOD3 1.0.
