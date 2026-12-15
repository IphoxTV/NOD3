# NOD3 — Audit tecnico e strategico dell'intero checkout

**Eseguito il 20 novembre 2026** su D:\PROJECTS\NOD3_GP22_WIN, dopo R3.E / N3TIR78.  
**Metodo:** inventario effettivo dei file, lettura dei principali frontend/backends e contratti, compilazioni Windows, esecuzioni PE64, gate di confronto con General C11, test del vero loader Windows e verifica delle ricevute. Non sono stati provati tutti i test storici né Linux/macOS in questo audit.

## Verdetto operativo

**NOD3 è già un compilatore CLI reale con due percorsi di prodotto significativi:**
1. General verso C11, più portabile e con runtime semantico storico, ottenuto da frontend General legacy o dal frontend typed con fallback esplicito.
2. Target sperimentali PE64 Windows nativi che producono eseguibili diretti, senza obbligare il destinatario a compilare codice C, con un sottoinsieme di General sempre più ampio.

**Non è ancora una release generale 1.0 qualificata.** Il problema più importante non è la mancanza di altre istruzioni: è la distanza fra le promesse globali del linguaggio, le limitazioni diverse di ogni backend e la verificabilità di un pacchetto indipendente dal PC di sviluppo.

## Inventario fisico misurato

| Componente | Inventario |
|---|---|
| Sorgenti src | 55 file .c/.h, circa 15.961 righe di testo complessive (non LOC logiche) |
| File di test JavaScript | 132 suite .test.cjs al momento dell'audit CLI; non tutte eseguite in questa sessione |
| Esempi sorgente NOD3 | 97 file .n3 |
| Report Markdown nella radice | 40 prima della redazione dei nuovi report R3.E |
| File .obj rimasti nella radice | 44, circa 3.3 MiB |
| Compilatore Windows unificato | 910.336 byte dopo le build verificate; SHA corrente in MACRO_A_R3E_IR78_DYNAMIC_UNWIND_GATE.json |
| Compilatore GP36 congelato | 470.528 byte, SHA256 edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798 |
| ZIP GP36 congelata | 355.197 byte, SHA256 2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a |

Ricevuta d'inventario: build_general/unified/NOD3_R3E_ONDISK_PROJECT_INVENTORY.json. Il progetto è leggero in termini di compilatore e sorgenti; i 44 object in radice sono un debito di ordine, non il principale ostacolo prestazionale. Nessun file di build o utente è stato cancellato.

## Architettura verificata

- src/nod3c.c + src/nod3_general_frontend.h: percorso General storico, produzione C11 e runtime include/nod3_general_runtime.h.
- src/nod3c_unified_entry.c: ingresso Windows unificato; seleziona PE64 GP36, tagged IR43, ASLR IR74, unwind IR75, combinato IR76, auto-GC IR59, C11 typed, General IR e compatibilità storica.
- src/nod3_ir37_control_core.h + src/nod3_ir36_c11_emit.h: parser typed, IR e selezione dei backend, con limiti e semantiche proprie.
- src/nod3_ir43_tagged_emit.h + src/nod3_native_pe64_gp29.c: codegen macchina x64 e scrittura diretta del file PE64, senza linker C per l'eseguibile finale.
- src/nod3_ir73_native_graph.h: backend graph evaluate/seek condiviso da più chiamate NOD3, con limiti statici e ricerca campionata.
- src/nod3_ir45_gc.h e correlati: GC esplicito; IR59 auto-GC separato e non default.
- src/nod3_ir63_decimal15_blob.h e src/nod3_ir77_decimal15_unwind.h: formatter freestanding originale e metadati COFF MSVC verificati sulla stessa immagine macchina.

L'architettura conserva molte versioni e modalità nello stesso compilatore tramite flag e include condizionali. Questo garantisce retrocompatibilità, ma rende rischioso ogni cambiamento trasversale in emitter, ABI o runtime. I file più grandi sono src/nod3c.c, src/nod3_native_pe64_gp29.c, src/nod3_general_frontend.h e src/nod3_ir37_control_core.h. Un refactor enorme ora non sarebbe conveniente; serve prima un contratto di regressione stabile.

## Copertura funzionale: cosa è reale e cosa no

**Verificato:**
- 36/36 builtin General nominalmente implementati nel PE64 tagged, con i limiti specifici descritti in R2_NATIVE_GENERAL_GAP_MATRIX.md.
- Corpus di 10/10 applicazioni General originali compilate ed eseguite in PE64 tagged, parità rispetto alla ricevuta dual-C11 per exit, stdout e file effects.
- Liste, mappe, record, file I/O, lock cooperativi, scrittura atomica, formatter e graph evaluate/seek su Windows con gate mirati.
- R3.D: INT3 reali in funzione General, graph, formatter, parser args e collector esplicito, con verifica RtlVirtualUnwind sui percorsi scelti.
- R3.E: 54 e 55 record unwind in immagini PE64 native con sezioni .pdata/.xdata realmente maggiori di 512 byte e RtlLookupFunctionEntry Windows PASS dopo un rebase forzato.
- Errori di compilazione rifiutati senza sovrascrivere l'eseguibile in più gate negativi.

**Limitazioni concrete:**
- General C11 storico non è identico al subset typed-native: frontend typed al massimo 32 funzioni, IR43 storico 16; parametri native al massimo 4, contro un contratto General C11 più ampio. Nessun diritto a dichiarare parità Full General da 36/36 builtin o 10/10 esempi.
- Nativo Windows: stringhe e letture file generalmente limitate a 32 KiB, percorsi WinAPI ANSI di lunghezza limitata; testo a byte invece di Unicode casefold/grapheme completo. Il General C11 supporta limiti diversi: specificarli per target.
- Graph: fino a 4 moduli, 16 nodi/modulo, 4 input/assi seek; seek è campionamento e può restituire un candidato ammissibile subottimale. Non è un solver che garantisce l'ottimo globale.
- GC esplicito verificato, auto-GC IR59 ancora opt-in con root maps macchina e fault injection non qualificate per ogni path.
- R3.E prova riconoscimento Windows di tutti i record, ma non reali eccezioni in ogni istruzione, prologo, epilogo o frame nested: full SEH e ABI all-path NON certificati.
- ASLR: la .reloc attuale ha entry ABSOLUTE di padding; i casi testati funzionano con codice RIP-relative, ma futuri indirizzi VA assoluti richiederebbero vero auditing/fixup DIR64.
- Crash/power loss, I/O ostile e lock non cooperativi non offrono automaticamente transazioni ACID. Nessun sandbox per programmi che usano API di filesystem.

## Portabilità e distribuzione

- Un percorso Linux GCC esiste (RUN_GENERAL_LINUX.sh) e usa sorgente C11. La sua esecuzione sulla revisione R3.E **non è stata verificata oggi**.
- Non è presente un target macchina ELF64 o Mach-O comparabile al PE64; macOS rimane un obiettivo futuro, non un target certificato.
- BUILD_NOD3_UNIFIED_WINDOWS.bat compila con MSVC /MT, /W4 /WX e /Brepro e produce nod3c_unified.exe, ma il pacchetto verificato congelato è ancora la ZIP GP36, non una release IR78 portabile con test di avvio su Windows pulito.
- La CLI --version restituisce uno stato di sviluppo generico e non un identificativo semantico di release. --help ora descrive correttamente la nuova soglia del profilo unwind.
- Nel checkout non sono presenti package.json, CMakeLists.txt, directory .github, LICENSE o LICENSE.md. Ciò non prova l'assenza di CI, licenza o distribuzione altrove; significa solo che non sono riproducibili/verificabili da questa cartella. Una vecchia guida cita BUILD_GENERAL_WINDOWS_MSVC.bat, che qui non esiste: la guida è marcata storica, ma può confondere chi cerca l'accesso operativo attuale.

## Qualità test e manutenzione

L'ampia raccolta di test è un vantaggio solo se separiamo gate evergreen da fixture diagnostiche temporanee. I 132 script non sono equivalenti a 132 specifiche indipendenti, né sono tutti passati in un unico run. I gate eseguiti in R3.E comprendono C11 runtime, regressioni GP36/IR43, IR75/IR76, formatter/GC e metadata Windows. Manca un aggregatore di release che stampi un'unica matrice verificabile e collegata alla SHA del compiler in modo sistematico.

La documentazione ha oltre quaranta report cronologici nella radice, alcuni con affermazioni corrette al momento ma oggi obsolete (ad esempio limite di 24 record o helper non supportati in IR76). Le sezioni archivio devono restare leggibili come storia, ma solo un file di stato, una matrice dei target e un report di release devono essere autorevoli.

## Rischi in ordine di gravità

1. **P0 — Contratto di prodotto ambiguo.** Se il rilascio promette Full General ma l'utente seleziona un backend che accetta meno funzioni, I/O e semantiche, il danno è operativo anche se i test locali sono tutti verdi.
2. **P0 — Qualificazione runtime/ABI incompleta.** Eccezioni, allineamento stack, root maps auto-GC, reloc future e I/O avversario sono temi di affidabilità reali, non ulteriori micro-ottimizzazioni.
3. **P1 — Release non riproducibile per l'utente finale.** Mancano una preview IR78 packaged/cold-tested, manifest coerente, versione semantica e istruzioni di installazione dal risultato verificato.
4. **P1 — Divergenza frontend/emitter e documentazione.** Regressioni diventano facili quando i limiti e l'oracolo cambiano, come dimostrato dai test che aspettavano erroneamente il rifiuto del 25° record.
5. **P2 — Portabilità native e prestazioni.** Per ora il tragitto economico verso Linux/macOS è General C11; replicare l'emitter x64 in altri formati prima di avere un target Windows utilizzabile moltiplicherebbe la manutenzione.

## Piano consigliato: non continuare ad aggiungere opzioni

**Fase A — Contratto e due linee esplicite.** Congelare un NOD3 General C11 Candidate, con linguaggio documentato e runner cross-platform, e un NOD3 PE64 Native Preview, con matrice delle limitazioni verificata dal compiler. Un solo --help e --version per release, i flag storici restano compatibili ma fuori dalla UX principale.

**Fase B — Prodotto Windows realmente utilizzabile.** Creare ZIP portabile IR78 con compiler, esempi, guida, checksums, script build riproducibile e smoke in directory senza toolchain MSVC. La baseline GP36 va conservata fuori dalla preview senza sovrascriverla.

**Fase C — Gate robustezza.** Test end-to-end reale su un programma che combina files, maps, graph, GC, args e formatter; suite compatta di release con oracle C11, failure atomico e PE/loader/unwind; fuzzing/sanitizer del parser C11 e fault injection su I/O/heap; verifica di alignment ABI e referenze VA assolute.

**Fase D — Uscita 1.0.** Definire soglie pass/fail (crash, memoria, output, diagnosi, distribuzione) e compatibilità. Eseguire una matrice Windows/Linux sui medesimi sorgenti. macOS e target machine-code alternativi sono incrementi successivi, non prerequisiti automatici per il C11.

**Fase E — Igiene senza rischi.** Consolidare i test diagnostici ridondanti, archiviare i report storici e pulire i 44 oggetti temporanei della radice solo dopo inventario e autorizzazione a rimuoverli. Non è urgente rispetto alle fasi A-C.

## Decisione finale

**GO per continuare la costruzione del prodotto**, **NO-GO per chiamarlo NOD3 General 1.0 stabile**. L'ingegneria del backend nativo è ormai un asset concreto; concentrare ora il lavoro su un pacchetto usabile, un contratto chiaro e gate di affidabilità produrrebbe più valore dell'aggiunta di un ulteriore backend o di nuove opzioni.
