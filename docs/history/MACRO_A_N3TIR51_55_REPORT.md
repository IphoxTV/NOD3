# NOD3 — consolidamento nativo N3TIR51–N3TIR55

**Data:** 18 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Stato:** GO limitato al sottoinsieme PE64 tagged verificato; **NOD3 1.0 HOLD**.

## Cosa è stato implementato

Il target opt-in `--ir43-native-tagged` genera eseguibili **Windows PE32+ AMD64** direttamente dalla IR tipizzata di NOD3, senza invocare un linker, assembler o compilatore C per **emettere** il programma. La toolchain C Microsoft serve per ricompilare il compilatore e per costruire gli oracoli C11 dei test, non per generare l'EXE di un programma NOD3.

### N3TIR51 — indice hash nativo per le mappe

`src/nod3_ir51_hash_map.h` è ora il modulo mappe realmente incluso dall'emettitore. L'identità della mappa e dei suoi segmenti non cambia. La radice mantiene **256 bucket hash**, ognuno con una catena di collisioni di puntatori agli slot di chiavi esistenti nei segmenti. Si usa un hash DJB2 a 32 bit, ma **la correttezza non dipende dall'hash**: dopo la selezione del bucket, le chiavi sono confrontate per lunghezza e byte. La chiave esistente viene sovrascritta senza duplicare la voce. Il GC continua a seguire la catena proprietaria `tagged_next`; i puntatori del bucket non costituiscono radici di proprietà.

**Limite importante:** 256 bucket fissi, hash non crittografico; con collisioni scelte deliberatamente il lookup è ancora O(n). Non è una protezione dal flooding.

### N3TIR52 — `keys(map)`

`src/nod3_ir52_map_enumeration.h` costruisce una lista nativa espandibile con le chiavi **nell'ordine di inserimento**, anziché nell'ordine dei bucket. Copia riferimenti stringa tagged, non i dati delle chiavi. Le chiavi restano vive nel GC anche se la lista risultante sopravvive alla propria mappa; la lista ha la propria catena di segmenti gestita.

### N3TIR53 — stampa di liste e mappe

`src/nod3_ir53_collection_print.h` implementa `print(list)` e `print(map)`, inclusi oggetti passati attraverso variabili `any`, record o funzioni. Produce il formato General `<list:N>` e `<map:N>` con terminazione a nuova riga. I byte sono composti temporaneamente nello stack e inviati tramite il precedente `WriteFile` Win64; **nessuna allocazione heap aggiuntiva** viene richiesta dalla sola stampa. Usa i contatori totali della radice.

### N3TIR54 — `range(start,end)`

`src/nod3_ir54_native_range.h` costruisce una lista nativa di valori interi dal limite iniziale incluso al finale escluso. Rispetta i limiti del runtime General: estremi interi tra -10 milioni e +10 milioni, intervallo non invertito, **massimo 100.000 valori**. In caso di argomento non intero o intervallo non valido, il PE64 termina con exit code 2. Gli elementi usano la rappresentazione numerica IEEE754 e le liste segmentate già implementate; nessuna toolchain C a runtime.

### N3TIR55 — programma integrato

`examples/general_ir/native_tagged_integrated.n3` usa nello stesso EXE: record nominali, liste generate con `range`, mappe hash, `keys`, stampa diretta delle collezioni, variabili `any`, alias, cicli, `gc()` e memoria tracciata. Questo programma integrato costituisce il checkpoint principale, non sostituisce i test negativi delle singole funzioni.

## Evidenze Windows già eseguite

| Gate | Risultato | Evidenza specifica |
|---|---|---|
| N3TIR51 mappe | PASS | 2.051 chiavi, collisione forzata `aa/hz`, 2 oracoli General C11 |
| N3TIR52 enumerazione | PASS | 142 chiavi ordinate, GC, 2 oracoli C11 |
| N3TIR53 stampa | PASS | PE64 51.712 byte, variabili dinamiche e contenitori multi-segmento |
| N3TIR54 range | PASS | PE64 50.688 byte, parità C11 su 4.097 elementi, **stress nativo 100.000 elementi**, 6 errori attesi |
| N3TIR55 integrazione | PASS | PE64 **52.736 byte**, stessa uscita dei due General C11 e batch byte-identico |

Le ricevute si trovano in `build_general/unified/MACRO_A_NATIVE_*_GATE.json`, in particolare `MACRO_A_NATIVE_INTEGRATED_GATE.json`. Contengono gli SHA-256 effettivi degli eseguibili e dei sorgenti qualificati.

La prova di compatibilità `MACRO_A_DUAL_BACKEND_GATE` è ancora **PASS**: quattro programmi GP36 generano PE64 **byte-identici** alla baseline congelata. Il corpus pubblico General resta **10/10**, con 20 eseguibili C11 e parità verificata di stdout, exit code ed effetti su file.

SHA-256 del compilatore GP36 congelato:
`edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`.

SHA-256 del release ZIP GP36:
`2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`.

## Evidenza prestazionale N3TIR50

Matrice riproducibile `tests/MACRO_A_NATIVE_PERF_SURVEY.test.cjs`, programma Windows e dimensioni uguali prima/dopo l'indice:

| Carico con 8.192 chiavi | Preindice N3TIR49 | N3TIR51 indicizzato |
|---|---:|---:|
| Inserimento | 694,22 ms | 41,48 ms |
| Inserimento + lettura | 1.353,38 ms | 52,66 ms |

Nell'ultimo ricontrollo del 18 novembre, con il compilatore consolidato
N3TIR55, gli stessi 8.192 elementi hanno prodotto **40,67 ms**
(inserimenti) e **49,47 ms** (inserimenti più letture).
Le variazioni fra le due acquisizioni rafforzano la necessità di
non usare questo protocollo come benchmark isolato.

Questi sono **tempi wall-clock dell'intero processo**, compresi avvio Windows, generazione delle chiavi e stdout. La matrice usa warmup e poche ripetizioni, non un profiler isolato; il risultato dimostra un miglioramento nel carico osservato, non una garanzia di speedup per ogni programma. Serve un protocollo prestazionale più rigoroso prima di introdurre obblighi di performance per 1.0.

## Come eseguirlo

```bat
cd /d D:\PROJECTS\NOD3_GP22_WIN
BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_integrated_demo.exe
```

Il batch predefinito emette la fixture integrata. Per compilare un programma differente:

```bat
build_general\unified\nod3c_unified.exe --ir43-native-tagged esempio.n3 programma.exe
```

## Limiti ancora bloccanti per 1.0

- Collector PE64 **esplicito e conservativo**, con marcatura in iterazioni e ricerche ripetute nella lista allocazioni. Nessun GC automatico a safepoint o garanzia di latenza.
- La superficie del backend tagged è un **sottoinsieme del General**: graph e diversi builtin stringa, matematici e I/O non sono disponibili o non hanno ancora piena parità.
- PE64 senza hardening production-grade: mancano ASLR/rilocazioni e metadati unwind; non è un EXE da distribuire a utenti come toolchain sicura.
- Limiti compilatore target tagged: 16 funzioni, 4 argomenti, 64 locali/funzione, 32 voci statiche complessive fra letterali e nomi record, codice macchina massimo 64 KiB.
- Runtime heap tracciato massimo **64 MiB**; un numero elevato di chiavi o record può saturarlo anche se le singole collezioni supportano segmenti multipli.
- Mappe con hash fisso non protetto da flooding; worst case lineare nelle collisioni.
- `print(num)` ha un dominio nativo deliberatamente più ristretto rispetto al formatter C11 General.
- Non sono stati eseguiti stress multi-processo, fuzzer prolungati, fault injection estesa o verifiche di sicurezza del writer PE.

**Decisione:** il prossimo investimento non è un altro builtin isolato. Dare priorità a collector più efficiente e automatico con safepoint sicuri, poi convergenza dei builtin General e hardening degli eseguibili; il dettaglio dei criteri è in `NOD3_1_0_RELEASE_GATES.md`.
