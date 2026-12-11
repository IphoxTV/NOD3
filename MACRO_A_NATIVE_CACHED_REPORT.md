# NOD3 — N3TIR49: cache di coda e dimensione delle collezioni PE64

**Data:** 18 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decisione:** GO limitato sul sottoinsieme verificato; **NOD3 1.0 HOLD**.

## Risultato implementato

Il backend sperimentale `--ir43-native-tagged` possiede già liste e mappe
espandibili tramite segmenti heap concatenati. In N3TIR48, però,
`push(list, value)` cercava ogni volta l'ultimo segmento e `len(list)`
e `len(map)` percorrevano l'intera catena.

N3TIR49 mantiene **nel primo segmento (radice stabile)** due campi
aggiuntivi per ciascun tipo di collezione:

- `tail_raw`: indirizzo non proprietario dell'ultimo segmento;
- `total_length` o `total_pairs`: conteggio totale aggiornato soltanto
  quando la collezione cresce.

Layout fisico dei segmenti lista:
```text
[used_items:8][tagged_next:8][128 valori tagged:1024]
[tail_raw:8][total_length:8]
```

Layout fisico dei segmenti mappa:
```text
[used_cells:8][tagged_next:8][32 coppie chiave/valore:512]
[tail_raw:8][total_pairs:8]
```

La **radice non cambia indirizzo** e conserva l'identità degli alias.
I collegamenti `tagged_next` restano l'unica catena proprietaria dei
segmenti. La cache `tail_raw` **non è un riferimento di proprietà per il
GC**, quindi non modifica la marcatura né introduce un secondo modo per
mantenere in vita un oggetto. Il GC esplicito continua a tracciare i
riferimenti nelle liste, nelle mappe, nei record e negli anelli ciclici.

### Complessità del percorso compilato

| Operazione | N3TIR48 | N3TIR49 |
|---|---|---|
| `push(list, x)` | O(numero segmenti) | **O(1) rispetto ai segmenti** |
| `len(list)` | O(numero segmenti) | **O(1)** |
| `len(map)` | O(numero segmenti) | **O(1)** |
| `set(map, key, value)` | ricerca lineare per chiave | **ancora ricerca lineare** |
| `get(map, key)` | ricerca lineare | **invariato** |
| `list[index]` | attraversamento segmenti | **invariato** |
| `gc()` | mark/sweep conservativo transitivo | **invariato** |

La crescita è controllata: liste al massimo **1.000.000 elementi**
come limite esplicito del backend, segmenti da 128;
mappe in segmenti da 32 coppie, limitate dal budget heap.
Le allocazioni sono contabilizzate entro **64 MiB**;
a budget esaurito il runtime fallisce anziché scrivere oltre il limite.
La dimensione non è infinita. L'aumento dei byte per segmento
è di 16, dedicati ai due campi cache.

## Modifiche effettive

- `src/nod3_ir45_list.h`: inizializzazione cache, aggiornamento della
  coda e della lunghezza in `push()`; lettura diretta in `len()`;
  limiti verificati prima di inserire; gestione segmenti senza scansione
  preliminare e senza spostare la radice.
- `src/nod3_ir46_map.h`: cache di coda e coppie totali; la lunghezza
  cresce **solo** con una chiave nuova, mai sostituendo una chiave;
  `len(map)` usa il contatore. `set` continua a cercare le chiavi
  esistenti per garantire l'assenza di duplicati.
- `src/nod3_ir36_c11_emit.h`: metadata della IR per `pe64_tagged`
  aggiornati in modo esplicito (`list_append`, `list_len`,
  `map_len`, `map_insert_search`).
- `src/nod3c_unified_entry.c`: help coerente con la differenza fra
  collezioni a coda cached e ricerca di mappe ancora lineare.
- `BUILD_NOD3_TAGGED_PE_WINDOWS.bat`: nuova demo predefinita
  `native_cached_collections_gc.n3`, destinazione
  `build_general\unified\nod3_tagged_cached_demo.exe`.
- `examples/general_ir/native_cached_collections_gc.n3`: fixture
  end-to-end dell'ottimizzazione; la grammatica General resta unica.
- `tests/MACRO_A_NATIVE_CACHED_GATE.test.cjs`: gate Windows reale
  con ricevuta `build_general/unified/MACRO_A_NATIVE_CACHED_GATE.json`.

## Risultati eseguiti sul PC

**Gate N3TIR49: PASS.** PE32+ AMD64 **39.936 byte**, generato
direttamente dal compilatore NOD3 senza usare C/assembler/linker
per emettere il PE. Stesso binario byte-per-byte tramite script batch
e invocazione CLI.

Fixture con **8.194 valori lista e 130 coppie mappa**;
verificati alias, accesso a segmenti successivi, sostituzione di
una chiave senza aumento di `len(map)`, presenza di un ciclo
mappa/record, `gc()` con memoria effettivamente recuperata,
riferimenti transitivi ancora validi e **tre errori runtime**.
Output e codice di uscita concordi con i due eseguibili di
riferimento `--general-ir` e `--general-legacy` compilati in
C11. Anche GP36 compiler e ZIP congelati invariati.

**Regressioni eseguite dopo N3TIR49:**
`MACRO_A_NATIVE_GROWABLE_GATE` PASS,
`MACRO_A_NATIVE_RECORD_GATE` PASS,
`MACRO_A_NATIVE_MAP_GATE` PASS,
`MACRO_A_DUAL_BACKEND_GATE` PASS (quattro PE64 storici
**byte-identici** alla baseline GP36).

Osservazioni di durata **di una sola esecuzione per processo**,
riportate in ricevuta: native circa 79 ms, General-IR circa
87 ms, General-legacy circa 158 ms. Includono overhead di avvio
e rumore ambientale; **non sono un benchmark** e non dimostrano
un miglioramento prestazionale rispetto a N3TIR48.
La riduzione di complessità dichiarata riguarda il codice di
append/len emesso, non il tempo totale del programma.

## Uso diretto

Dalla cartella del progetto, dopo avere costruito una volta
`nod3c_unified.exe`:

```bat
BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_cached_demo.exe
```

Oppure:

```bat
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_cached_collections_gc.n3 cached.exe
cached.exe
```

Lo script di generazione PE64 non richiede toolchain esterne;
la compilazione iniziale del **compilatore NOD3** usa MSVC.

## Limiti e scelta successiva

Il GC è ancora **esplicito e conservativo**, non automatico.
Le scansioni sullo heap possono diventare costose su catene
molto lunghe e numerose allocazioni. Le mappe non usano ancora
una hash table; per ogni ricerca scorrono coppie chiave/valore.
L'accesso casuale alle liste attraversa i segmenti. Il
sottoinsieme NOD3 General non include ancora tutto l'I/O e
i graph nel PE nativo. Mancano inoltre rilocazioni/ASLR,
metadata unwind e hardening di produzione.

**Prossima fase a maggior valore:** misurare con benchmark
congelati la scalabilità di `push/len/get/set/gc`, quindi
ottimizzare gli indici delle mappe e il collector senza
compromettere alias e GC; evitare infrastruttura aggiuntiva
non necessaria. Non dichiarare NOD3 1.0 pronta.

**NOD3 1.0: HOLD.**
