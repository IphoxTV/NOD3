# NOD3 — R3.E / N3TIR78 — Audit tecnico dell'intero progetto

**Data:** 20 novembre 2026
**Percorso verificato:** D:\PROJECTS\NOD3_GP22_WIN
**Verdetto:** R3.E **GO limitato**; NOD3 **1.0 NO-GO**.
**Metodo:** lettura dei sorgenti, dei documenti e delle ricevute; inventario reale; riesecuzione dei gate indicati sotto su Windows. Non è una certificazione universale del runtime.

## 1. Risultato tecnico R3.E

- Il backend sperimentale `--ir76-native-aslr-unwind` calcola la dimensione raw di `.pdata` e `.xdata` dai record emessi, invece di riservare 512 byte fissi per ciascuna sezione.
- L'emitter mantiene `.text/.data/.reloc/.pdata/.xdata`, RVA e offset raw separati; controlla il budget di 64 KiB per ciascuna sezione di metadati.
- Verificato **54/54** `RtlLookupFunctionEntry` dopo vero rebase: 31 funzioni NOD3, 2 thunk graph, 1 GC, 1 parser args e 19 record COFF formatter. `.pdata` 648 byte / raw 1024, `.xdata` 1048 byte / raw 1536.
- Verificato il bordo **32 funzioni NOD3 / 55 voci unwind**, sempre con lookup Windows dopo rebase e output coerente.
- Quattro esecuzioni dell'EXE con combinazione di graph/seek, GC, args, formatter e liste in parità con General C11 sullo scenario testato.
- Il vecchio limite 24 record non esiste più per R3.E; resta la capacità di **32 funzioni** del percorso frontend/IR e un limite esplicito di tracking dei frame. IR43 conserva il suo limite storico 16.
- GP36 compilatore e archivio ZIP: SHA-256 invariati nei gate. Nessuna promozione a default.

## 2. Verifiche ripetute in questa sessione

| Test eseguito | Esito | Evidenza specifica |
| --- | --- | --- |
| `MACRO_A_R3E_IR78_DYNAMIC_UNWIND_GATE.test.cjs` | PASS | 54 e 55 record, rebase Windows, parity C11, SHA GP36 |
| `MACRO_A_R3D_IR77_ALL_HELPERS_GATE.test.cjs` | PASS | vecchio scenario 24/24 preservato; 25° ora ammesso, 34 funzioni rifiutate |
| `MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.test.cjs` | PASS 10/10 | 10 esempi originali, exit/stdout/file effects vs ricevette dual-C11 |
| `MACRO_A_R3C_IR76_FAIL_CLOSED_GATE.test.cjs` | PASS 4/4 | errori di ammissione, output EXE precedenti preservati |
| `MACRO_A_R3C_IR76_COMBINED_GATE.test.cjs` | PASS | rebase reale ed eccezioni INT3 in graph nella stessa immagine |
| `MACRO_A_R3B_IR75_MULTIFUNCTION_GATE.test.cjs` | PASS | 4 funzioni ricorsive, verifica unwind |
| `MACRO_A_NATIVE_GC_REPEATED_GATE.test.cjs` | PASS | 12 raccolte, 72k temporanei, fallback 270k, OOM 64 MiB |
| `MACRO_A_R3E_PROJECT_INVENTORY.test.cjs` | PASS | inventario disco e hash binari |
| `MACRO_A_R3E_CLI_RELEASE_AUDIT.test.cjs` | PASS (audit) | `--version` dichiara 1.0 HOLD; mancano artefatti di rilascio |
| `MACRO_A_R3E_SOURCE_CAPS_AUDIT.test.cjs` | PASS (audit) | fonti dei limiti 16/32 e tracking frame |

Un gate `PASS` di inventario o di audit non equivale a un gate funzionale del prodotto. Le ricevute storiche non elencate qui **non** sono state rieseguite in questa sessione.

## 3. Architettura effettiva

- Frontend General: parser/import/controllo degli scope e lowerer tipizzato; IR con funzioni, liste/mappe/record, controllo di flusso e built-in.
- Backend General C11: utile come oracolo semantico e percorso portabile, ma necessita di compilatore C sul sistema di build.
- PE64 diretto: genera EXE Windows AMD64 senza toolchain in esecuzione dell'app generata. Esistono profili storici IR43, IR59 (GC auto), IR74 (ASLR), IR75 (unwind) e IR76/R3.E (ASLR+unwind+helper).
- Runtime: heap managed con budget, collector esplicito e auto-GC sperimentale, I/O WinAPI, numeri IEEE/formatter, args/env, primitive di file atomico e lock.
- Graph: parser numerico originale, emitter SSE2/RPN, `prove` e `seek` campionato; `seek` **non** garantisce l'ottimo globale.

### Numeri controllati sul disco
- **55** file sorgente C/H; circa **15.961 LOC** (conteggio fisico, non misura di qualità).
- **132** file di test `.test.cjs` e **97** sorgenti esempio `.n3`.
- Il compilatore unificato compilato è di **910.336 byte**; GP36 EXE **470.528 byte**; ZIP storico **355.197 byte**.
- Hotspot di concentrazione: `src/nod3c.c`, `src/nod3_native_pe64_gp29.c`, `src/nod3_general_frontend.h`, `src/nod3_ir37_control_core.h`. L'inclusione di unità C tramite `#include` e i numerosi flag IR condizionali aumentano il costo della manutenzione.

## 4. Gap di prodotto, ordinati per rischio

**P0 — Sicurezza e affidabilità nativa (bloccante 1.0)**
1. La directory `.reloc` generata è ancora di padding IMAGE_REL_BASED_ABSOLUTE: le esecuzioni usano attualmente riferimenti RIP-relative, ma non esiste ancora inventario/fixup DIR64 globale. Non aggiungere VA assoluti senza rilevamento.
2. Le prove Win64 confermano il lookup dei metadata e eccezioni vere in siti selezionati, **non** la correttezza di tutti i prologhi, epiloghi, percorsi di fault/SEH, stack alignment e ABI.
3. Auto-GC IR59 è un percorso distinto e opt-in. Le root maps, i safepoint per tutti i percorsi e il comportamento su interruzioni non sono certificati per default.

**P1 — Semantica e limiti funzionali**
4. Il runtime PE64 ha limiti inferiori a General C11: 32 funzioni nell'IR76, 4 argomenti/funzione, tetti graph (4 moduli/16 nodi/4 input/4 assi), stringhe/file con limiti quantitativi e path ANSI. Il 10/10 copre il corpus storico, non programmi arbitrari.
5. Mancano verifiche esaustive su grandi I/O, path Unicode Windows, file concorrenti ostili, fault e gestione degli errori; `assert` nativo non riproduce ogni stack trace C11.
6. C11 e PE64 sono ancora due profili di compatibilità da documentare; evitare di chiamarli Full General equivalenti prima di una matrice ampia e riproducibile.

**P2 — Distribuzione e manutenzione**
7. La CLI unificata dichiara correttamente **development, 1.0 HOLD**, ma manca un pacchetto 1.0 verificato su Windows pulito; nella radice non sono presenti LICENSE, CMakeLists.txt, .github o il vecchio script BUILD_GENERAL_WINDOWS_MSVC.bat citato dai documenti storici.
8. Esiste `RUN_GENERAL_LINUX.sh`, ma la matrice Linux/macOS **non** è stata rieseguita sui byte correnti in questa sessione.
9. Molti documenti narrano checkpoint storici come "stato corrente"; occorre un solo indice autorevole e contrassegnare esplicitamente le sezioni archiviate.
10. File `.obj` nella radice: 44 per circa 3,3 MiB. Sono candidati a pulizia solo dopo verifica di provenance, dipendenze di build e rollback; **nessuna cancellazione eseguita**.

## 5. Piano di sviluppo consigliato

**R3.F — PE64/ABI e fault safety** (prima di ampliare funzioni o fare UI)
- Inventario sistematico delle emissioni con VA assoluti; introdurre o rifiutare esplicitamente fixup DIR64.
- Gate robusti su PE file/RVA/section bounds, import table, unwind directory ordinata, frame intervals e assenza di sovrapposizioni; fuzz degli input del compilatore e delle dimensioni record.
- Stress su stack alignment, eccezioni in prologhi/epiloghi, funzioni annidate, helper e WinAPI; zero output parziale e preservazione EXE su errore.

**R3.G — Runtime e auto-GC**
- Certificare root maps nei punti di raccolta: ricorsione, graph, collezioni, errori, valori temporanei, cancellazione e OOM.
- Confronto differenziale su programmi realistici C11 vs PE64, anche input avversari e random seed registrati; performance CPU/RAM misurate, non dedotte.
- Decidere se e quando abilitare auto-GC di default sulla base di test di affidabilità, non del solo throughput.

**R4 — Release di prodotto**
- Definire matrice di supporto: General C11 portabile come baseline/oracolo, PE64 diretto Windows come profilo nativo da qualificare; non promettere feature parity inesistente.
- CLI/versione diagnostiche coerenti; licenza scelta dal proprietario, pacchetto riproducibile con manifest e SHA, test Windows cold-start senza toolchain e regressioni su Linux GCC/Clang.
- Integrare un progetto reale piccolo end-to-end (file, stringhe, collezioni, graph, error recovery) e verificarne manutenzione, tempi di compilazione, dimensione e utilizzo reale.

**Gate di promozione:** R3.F, R3.G e R4 devono avere evidenze indipendenti. Non trasformare in PASS la release 1.0 per il solo successo del 10/10 storico o del lookup unwind.

## 6. Decisione

Il progetto possiede un compilatore reale e una base native Windows già funzionante; R3.E ha rimosso un limite strutturale senza rompere le regressioni selezionate. **Non è ancora un linguaggio 1.0 di produzione**: le priorità non sono nuovi builtin o più test ridondanti, ma integrità del PE, ABI/GC, profili di compatibilità e distribuzione verificata.

Rapporti collegati: `MACRO_A_N3TIR77_R3D_RUNTIME_HELPERS_REPORT.md`, `NOD3_1_0_RELEASE_GATES.md`, `PROJECT_CURRENT_STATUS.md`, `ROADMAP_NOD3_POST_GP36.md`.
