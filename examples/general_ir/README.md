# General-IR: IR tipizzato con runtime tagged e garbage collector

## N3TIR59 — demo GC automatico sperimentale

- `native_auto_gc_pressure.n3`: 88.000 liste senza
  chiamare `gc()`, preservando record, mappe e una stringa
  temporanea attraverso una funzione annidata.
- `native_auto_gc_boolean_join.n3`: `and/or` con operandi
  vivi nel chiamante; i label con profondità stack non
  certificata **non** devono attivare raccolta.

```bat
tools/legacy-windows/BUILD_NOD3_AUTO_GC_WINDOWS.bat
build_general\unified\nod3_auto_gc_demo.exe
```

Il vecchio tagged `--ir43-native-tagged` usa ancora
GC esplicito e conserva il formato PE byte-identico.
La nuova modalità `--ir59-native-auto-gc` è opt-in e
**non è pronta per la distribuzione NOD3 1.0**.

Prove:
`tests/MACRO_A_NATIVE_AUTO_GC_GATE.test.cjs` e
`tests/MACRO_A_NATIVE_AUTO_GC_CFG_GATE.test.cjs`.
Rapporto `docs/history/MACRO_A_N3TIR59_AUTO_GC_REPORT.md`.

---

## Archivio degli esempi precedenti

## R1 — N3TIR56/57: radici, grafi profondi e pressione heap

Due esempi qualificati come programmi nativi PE64 reali:
`native_gc_deep_graph.n3` (769 elementi collegati, ciclo,
10.000 temporanei e `gc()` ripetuti) e
`native_gc_repeated_cycles.n3` (12 raccolte, 6.000
iterazioni di lista+stringa per ciclo, alias/cicli preservati).

I gate `MACRO_A_NATIVE_GC_DEEP_GATE.test.cjs`,
`MACRO_A_NATIVE_GC_AB_GATE.test.cjs`,
`MACRO_A_NATIVE_GC_INDEX_GATE.test.cjs` e
`MACRO_A_NATIVE_GC_REPEATED_GATE.test.cjs`
qualificano comportamento e costi con due oracoli C11.

L'indice temporaneo degli oggetti è un'ottimizzazione
di `gc()`, non GC automatico. Rapporto
`docs/history/MACRO_A_N3TIR56_57_GC_REPORT.md`.

---

## Qualifiche e demo precedenti


## N3TIR55 — demo nativa integrata (18 novembre 2026)

`native_tagged_integrated.n3` verifica in un solo
programma: record nominali, `range`, liste segmentate,
mappe con hash, `keys(map)` in ordine d'inserimento,
stampa di liste/mappe e GC con alias e cicli.
**PASS** in PE64 nativo e in due General C11 indipendenti.

```bat
cd /d D:\PROJECTS\NOD3_GP22_WIN
tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_integrated_demo.exe
```

Nuovi esempi separati:
- `native_indexed_map_gc.n3` — collisioni e 2.051 chiavi;
- `native_map_enumeration_gc.n3` — 142 chiavi ordinate;
- `native_collection_print_gc.n3` — stampa di contenitori;
- `native_range_gc.n3` — range, limiti, record e GC.

Gate principale: `tests/MACRO_A_NATIVE_INTEGRATED_GATE.test.cjs`.  
Rapporto: `docs/history/MACRO_A_N3TIR51_55_REPORT.md`.  
Il target PE64 è ancora sperimentale; NOD3 1.0 HOLD.

---

## Esempi e checkpoint precedenti


## N3TIR49 — Collezioni PE64 con cache di coda e lunghezza

Esempio `native_cached_collections_gc.n3`: lista **8.194
elementi** e mappa **130 coppie**, accessi e aggiornamenti
oltre i segmenti, alias, record, ciclo e `gc()`.
Il backend nativo ora emette `push(list)` e `len(list/map)`
senza scansione dei segmenti. La ricerca delle mappe resta
lineare. Gate PASS con due General C11 indipendenti.

```bat
tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_cached_demo.exe
```

Rapporto `docs/history/MACRO_A_NATIVE_CACHED_REPORT.md`,
gate `tests/MACRO_A_NATIVE_CACHED_GATE.test.cjs`.
Il batch genera direttamente il PE64 senza linker esterno
dopo la costruzione iniziale del compilatore NOD3.

---

## Archivio degli esempi precedenti


## N3TIR48 — Liste e mappe PE64 native espandibili

Nuova fixture `native_growable_containers_gc.n3`:
record nominale `Vault` contenente una lista di
**311 elementi** e mappa di **91 coppie**,
accessi/modifiche oltre i confini dei segmenti,
alias, ciclo di record e contenitori, e `gc()`
che preserva i valori vivi e libera quelli morti.
**PASS** su PE64 nativo e su due General C11.
Il limite per segmento resta 128/32, non un
limite totale. Budget heap 64 MiB.

```bat
tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_growable_demo.exe
```

Il batch costruisce il PE64 direttamente dal
compilatore NOD3 già disponibile, senza passare
da MSVC/assembler/linker; emissione byte-identica
alla CLI qualificata.
Test: `tests/MACRO_A_NATIVE_GROWABLE_GATE.test.cjs`.
Rapporto: `docs/history/MACRO_A_NATIVE_GROWABLE_REPORT.md`.

---

## Archivio degli esempi precedenti


## N3TIR47 — Record nominali e GC transitivo PE64

Nuova fixture `native_nominal_record_gc.n3`:
tre tipi `Person/Envelope/Other`, costruttori,
lettura e modifica dei campi, nominalità nel
passaggio fra funzioni, `any`, `type()` e
stampa dei record. Un record entra in un grafo
record→lista→mappa→record; dopo `gc()` le
stringhe ancora raggiungibili restano valide.
Verificato anche `records_and_gc.n3` nel PE64.

Genera e avvia il programma nativo dal progetto:

```bat
tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_record_demo.exe
```

Oppure:

```bat
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_nominal_record_gc.n3 record.exe
record.exe
```

La generazione PE64 non richiede MSVC o linker dopo
aver costruito una volta `nod3c_unified.exe`.
Il batch genera lo stesso PE byte-per-byte della CLI.
Gate `tests/MACRO_A_NATIVE_RECORD_GATE.test.cjs`,
report `docs/history/MACRO_A_NATIVE_RECORD_REPORT.md`.
Il limite 1.0 rimane HOLD per GC automatico,
liste/mappe dinamiche, graph e hardening.


## N3TIR46 — PE64 nativo con mappe e GC transitivo

`native_map_transitive_gc.n3` verifica mappe native:
`set/get/has/len/[]`, chiavi create concatenando stringhe,
identità e alias, mutazioni, liste dentro mappe e viceversa,
cicli, chiamate a `gc()`, 70 mappe transitorie e valori
vivi conservati nel GC. Confronto con General-IR C11
e General storico superato. Le mappe hanno capacità
**32 coppie** e lookup lineare; le liste **128 elementi**.

Da `D:\PROJECTS\NOD3_GP22_WIN`:

```bat
tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_map_demo.exe
```

Oppure:
```bat
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_map_transitive_gc.n3 my_map.exe
my_map.exe
```

Il batch utilizza il compilatore NOD3 già costruito e
non invoca il linker o il compilatore C. Lo stesso
sorgente produce un PE64 byte-identico via batch e CLI.
Gate: `tests/MACRO_A_NATIVE_MAP_GATE.test.cjs`.
Rapporto: `docs/history/MACRO_A_NATIVE_MAP_REPORT.md`.


## N3TIR45 — Liste native PE64 e GC transitivo

Esempio `native_list_transitive_gc.n3`: crea
liste di stringhe, numeri e altre liste, le passa
a funzioni, verifica alias e cicli, modifica elementi
e attiva `gc()` per recuperare 80 liste temporanee.
La fixture passa sul PE64 nativo e su due backend
General C11. **Limite esplicito:** liste da massimo
128 elementi, senza crescita; mappe/record/graph
ancora non disponibili nel PE64.

Da `D:\PROJECTS\NOD3_GP22_WIN`:

```bat
tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_list_demo.exe
```

Oppure:

```bat
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_list_transitive_gc.n3 list_example.exe
list_example.exe
```

Il batch predefinito ora crea `nod3_tagged_list_demo.exe`
senza MSVC/linker (compilatore NOD3 già costruito).
Gate `tests/MACRO_A_NATIVE_LIST_GATE.test.cjs`
e rapporto `docs/history/MACRO_A_NATIVE_LIST_REPORT.md`.


## N3TIR44: compilazione diretta PE64 con GC stringhe

`native_tagged_scalars.n3` qualifica l'ABI per scalari,
`nil/any`, concatenazioni e confronti di stringhe.
`native_tagged_gc.n3` esercita `gc()` nativo,
`memory_used()`, 180 allocazioni temporanee, riferimenti
vivi attraverso funzioni annidate. In entrambi i casi
l'EXE e' prodotto **direttamente in PE64** e confrontato
contro General C11.

Dal progetto, con `nod3c_unified.exe` gia' costruito:

```bat
tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_gc_demo.exe
```

Oppure:
```bat
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_tagged_gc.n3 custom.exe
custom.exe
```

Il batch non invoca MSVC/assembler/linker ed e' stato
verificato byte-identico all'emissione CLI. Il GC recupera
**solo stringhe**, esplicitamente con `gc()`; non supporta
ancora il tracing di liste/mappe/record, ne' la raccolta
automatica. Gate `MACRO_A_NATIVE_TAGGED_GATE.test.cjs` e
`MACRO_A_NATIVE_GC_GATE.test.cjs`, rapporto
`docs/history/MACRO_A_NATIVE_GC_REPORT.md`.


## N3TIR42 — Build PE64 numerico senza linker
Esempio `native_num_ieee754.n3`: divisioni IEEE-754, funzioni,
ricorsione/cicli, confronti, modulo negativo, stampante decimale.
Il nuovo target `--ir42-native-num` **non** compila General completo;
accetta solo `int/bool/num`, massimo 16 funzioni e 4 parametri per
funzione, senza heap/GC o tipi dinamici. `print(num)` si limita ai
numeri esatti con al massimo 6 cifre frazionarie e `|num| <= 1e9`;
i valori non rappresentabili vengono respinti a runtime con codice 2.

Da `D:\PROJECTS\NOD3_GP22_WIN` (compiler `nod3c_unified.exe`
gia' creato una volta, **nessun MSVC richiesto per il PE**):

```bat
tools/legacy-windows/BUILD_NOD3_NUMERIC_PE_WINDOWS.bat
build_general\unified\nod3_numeric_demo.exe
```

Oppure:
```bat
build_general\unified\nod3c_unified.exe --ir42-native-num examples\general_ir\native_num_ieee754.n3 my_numeric.exe
my_numeric.exe
```

Gate `tests/MACRO_A_NATIVE_NUMERIC_GATE.test.cjs` (output C11 storico,
8 errori e script .bat byte-identico) e
`tests/MACRO_A_NUMERIC_MATRIX_GATE.test.cjs` (sei native PE vs sei
General C11); rapporto `docs/history/MACRO_A_NATIVE_NUMERIC_REPORT.md`.


## N3TIR41 — Graph, radici GC e router General
**Corpus General: 10 esempi su 10 compilati ed eseguiti su entrambi
i backend C11**, con stesso stdout, codice d'uscita e file.
Test: `MACRO_A_GENERAL_CORPUS_COVERAGE.test.cjs` (solo compilazione) e
`MACRO_A_GENERAL_CORPUS_RUNTIME_GATE.test.cjs` (20 eseguibili,
10 confronti runtime). Non qualifica ancora il linguaggio intero.

Il nuovo `--general-ir` accetta i graph di `examples/general`
e usa l'emettitore numerico gia' presente; non gestisce graph nativi
PE64. L'esempio `examples/general/graph_gc_bridge.n3` combina
graph seek/eval, record, chiamate annidate e `gc()` dentro funzioni.
**Gate graph PASS**: 203 IR op per la fixture, 33 per graph_bridge
storico, 137 per hybrid_program; **sei eseguibili C11**
con output identico a General. `--general-auto` preferisce IR ma
dichiara esplicitamente un eventuale fallback al vecchio compiler;
`--general-legacy` usa sempre il parser storico.

```bat
build_general\unified\nod3c_unified.exe --general-auto examples\general\graph_gc_bridge.n3 graph_gc.c
cl /nologo /O2 /std:c11 /D_CRT_SECURE_NO_WARNINGS /Iinclude /Fe:graph_gc.exe graph_gc.c
graph_gc.exe
```

Rapporto `docs/history/MACRO_A_GRAPH_ROUTING_REPORT.md`; gate
`tests/MACRO_A_GRAPH_GC_GATE.test.cjs` e
`tests/MACRO_A_AUTO_ROUTING_GATE.test.cjs`.


## Macro A, fase 40 — corpus integrato corrente
`full_builtin_bridge.n3`: tutti i 36 builtin General in un
unico programma. Il gate `tests/MACRO_A_FULL_BUILTIN_GATE.test.cjs`
esegue MSVC x64 su entrambi i backend, confronta stdout e file I/O,
passa stdin, verifica arita' dei parametri/argomenti e rifiuto PE64.
**PASS: 23 funzioni, 407 IR ops, 24 argomenti.**
`records_and_gc.n3` e' stato ampliato con accesso ai record
costruiti da espressioni e risultati funzione; gate PASS con
**159 IR ops** e 8 invalidi. `dynamic_values.n3`: PASS
**156 IR ops** e 7 invalidi.

```bat
build_general\unified\nod3c_unified.exe --general-ir examples\general_ir\full_builtin_bridge.n3 full_general.c
cl /nologo /O2 /std:c11 /Iinclude /Fe:full_general.exe full_general.c
full_general.exe
```

La fixture di sopra usa anche stdin e crea file nella directory
corrente: per eseguirla manualmente scegliere una cartella temporanea,
non la cartella dati di un progetto. In tutte le qualificazioni i file
sono stati prodotti solo nella directory temporanea del test.
I nuovi valori, i record e GC richiedono il backend tagged C11:
**non sono disponibili nel PE64 GP36**.
Rapporto `docs/history/MACRO_A_FULL_BUILTIN_REPORT.md`.


**N3TIR39:** `records_and_gc.n3` include record nominali, record annidati, lettura e mutazione dei campi, funzioni nominali e cicli con recupero degli oggetti temporanei. Gate `MACRO_A_RECORD_SCOPE_GATE.test.cjs`: **146 op IR, 13 root-clear, 8 invalidi respinti**, stdout pari al General storico.

```bat
build_general\unified\nod3c_unified.exe --general-ir examples\general_ir\records_and_gc.n3 records.c
cl /nologo /O2 /std:c11 /Iinclude /Fe:records.exe records.c
records.exe
```

Gli oggetti record e il collector sono disponibili in questo percorso **solo su C11 tagged**, non in PE64. Lo storico compiler General completo resta distinto. Rapporto `docs/history/MACRO_A_NOMINAL_RECORD_REPORT.md`.


**Aggiornamento N3TIR38-v1:** `dynamic_values.n3` esercita `num`,
`nil`, `any`, `list`, `map`, indicizzazione, builtin, mutazioni
e funzioni. E' la fixture reale del gate
`tests/MACRO_A_DYNAMIC_IR_GATE.test.cjs`: 146 operazioni IR,
stdout uguale a General storico, 7 invalidi respinti.
Compilazione in Visual Studio x64 Developer Command Prompt:

```bat
build_general\unified\nod3c_unified.exe --general-ir examples\general_ir\dynamic_values.n3 dynamic.c
cl /nologo /O2 /std:c11 /Iinclude /Fe:dynamic.exe dynamic.c
dynamic.exe
```

Solo General-IR supporta i valori dinamici; PE64 diretto e
C11 bounded rifiutano correttamente i programmi N3TIR38/39 prima
dell'emissione. I record sono disponibili da N3TIR39; graph e
parte degli altri builtin General restano esclusi dal body IR comune.
Rapporti: `docs/history/MACRO_A_DYNAMIC_IR_REPORT.md` e `docs/history/MACRO_A_NOMINAL_RECORD_REPORT.md`.

`--general-ir` riutilizza il parser tipizzato e l'ottimizzatore che
alimentano il PE64 diretto. Emette codice C11 per il **runtime General**
`include/nod3_general_runtime.h`, senza inventare un nuovo parser.

Esempi inclusi:

- `gc_cycle.n3`: 17.000 concatenazioni. Il C11 General tagged ha completato
  il test integrato con output `17001`. Il PE64 GP36 mantiene l'heap senza GC
  e termina con codice 2 quando supera il budget di 64 MiB.
- `fractional_division.n3`: stampa `3.5` nel runtime General.
  Il PE64 a divisione intera esatta termina con codice 2.

Per ricompilare ed eseguire gli esempi da Windows, usare
`RUN_TAGGED_WINDOWS.bat` da un prompt MSVC x64. Richiede il compilatore
`build_general/unified/nod3c_unified.exe` gia' costruito.

**Attenzione:** questo percorso non e' il General completo. I tipi
`num/nil/any/list/map` sono in N3TIR38, i record nominali in N3TIR39,
ma graph, alcuni builtin e altre istruzioni rimangono fuori dal body IR.
L'IR dinamico non e' supportato da PE64. Le annotazioni intere dell'IR
e il profilo numerico General non coincidono sempre: la divisione e'
backend-specifica e va verificata in `runtime_profiles` di `--ir36-ir`.
