# NOD3 — R3.G2 / IR79 — Profilo combinato e preview portabile

**Data:** 20 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Verdetto:** **IR79 GO sperimentale ristretto; preview privata Windows GO limitato; NOD3 1.0 NO-GO.**

## Modifiche reali ai sorgenti

- In `src/nod3_ir36_c11_emit.h` il nuovo flag opt-in `--ir79-native-auto-gc-aslr-unwind` configura **insieme** il frontend con safepoint verificati di IR59 e l'emitter PE64 ASLR+unwind di IR76/R3.F.
- In `src/nod3c_unified_entry.c` sono aggiunti il routing e la guida `--help`. Nessun profilo legacy è diventato automaticamente IR79.
- La verifica finale R3.F nell'emitter PE64 resta attiva per il nuovo profilo: intervalli unwind validi, ordinati, non sovrapposti, e RVA in `.xdata` coerenti.
- Il rilevamento del formatter nei probe IR79 non assume più 20 record o un'unica funzione General. Un probe separato ricerca le routine MSVC mediante RVA relativi verificati del blob, evitando di modificare il gate storico R3.D.

## Prove eseguite su Windows

| Verifica | Esito | Cosa è stato effettivamente eseguito |
| --- | --- | --- |
| Auto-GC con 24 frame ricorsivi | PASS | 88.000 allocazioni, riferimento a record/map/list ancora valido |
| Short-circuit e safepoint CFG | PASS | 88.000 allocazioni, uscite attese, 4 join non certificati esclusi |
| Graph con auto-GC | PASS | graph, risultati e mappe conservate durante 88.000 allocazioni |
| Immagine completa `all_helpers` | PASS | General, graph/seek, GC esplicito, auto-GC, `args()`, formatter, 88k oggetti |
| Loader reale con rebase | **PASS 26/26** | `RtlLookupFunctionEntry` per tutte le funzioni/helper presenti nell'immagine |
| INT3 reali dentro il collector | **PASS 2/2** | ripresa e recupero degli otto nonvolatili con `RtlVirtualUnwind` |
| INT3 graph con operando RPN vivo | **PASS 2/2** | due thunk dopo rebase forzato nello stesso processo |
| INT3 formatter e CHAININFO | **PASS 4/4** | tre routine e un sito COFF con unwind concatenato |
| General C11 contro IR79 (fixture ridotta) | **PASS 3 casi** | stdout e exit equivalenti con tre combinazioni argv |
| Rifiuto sorgente sopra 32 funzioni | PASS | errore controllato, EXE sentinella preesistente preservato |

**Importante:** le 26 voci trovate da Windows non rappresentano 26 fault reali indipendenti. Non sono stati certificati ogni istruzione dei prologhi/epiloghi, SEH completo o tutti i safepoint possibili. Il nuovo profilo è **opt-in e sperimentale**.

## Regressioni sul compilatore aggiornato

Sono nuovamente PASS i gate R3.E 54/55 record, R3.C ASLR+INT3, R3.D 24 record e 25° supportato, R3.F tre immagini PE reali e otto immagini corrotte rifiutate, R2.D corpus storico General 10/10, R3.G tre nuovi scenari e i tre gate di stress/CFG GC. GP36 EXE e ZIP non sono stati modificati.

**Compilatore unificato corrente SHA-256:** `eb5de435a2937ec29beb1b9863443f35b1556dbec2d439e6468731b287507e59`.  
**GP36 EXE SHA-256:** `edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`.  
**GP36 ZIP SHA-256:** `2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`.

## Nuovo artefatto privato R4

`build_general/release/NOD3_R3G2_NATIVE_PREVIEW_WIN64.zip`

Dimensione: **324.683 byte**.  
SHA-256: `ae0abf3954b7416aca1b2ea34aacc03d7c11c0ad353c9b49a7a5af1987da7a9f`.

Include il compilatore unificato, manifest checksum, istruzioni, esempio General/graph e il nuovo esempio auto-GC. Il test R4 ha estratto l'archivio in una directory isolata e, **senza MSVC nel PATH**, ha compilato ed eseguito sia il programma IR76 sia il nuovo esempio IR79. Non è ancora una prova su una installazione Windows pulita indipendente dal PC di sviluppo; non è stata scelta alcuna licenza di ridistribuzione pubblica.

La matrice aggiornata `build_general/unified/NOD3_R4_RELEASE_READINESS_MATRIX.json` valida **11 ricevute tecniche con la stessa SHA del compilatore** e mantiene il verdetto di **stable 1.0 NO-GO**. Il runner `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat` include IR79 insieme ai gate preesistenti.

## Bloccanti ancora aperti

1. Win64 ABI/SEH per **tutti** i punti di fault, prologhi/epiloghi annidati e allineamento su ogni chiamata.
2. Qualifica completa dei safepoint/roots automatici IR79, stress vicino ai limiti di memoria, fault injection e policy di default: **non attivare IR79 di default**.
3. Policy completa di futuri riferimenti VA assoluti e `DIR64`; l'attuale codegen verificato usa RIP-relative e la `.reloc` contiene solo entry ABSOLUTE di padding.
4. I/O grandi, percorsi Unicode, filesystem avversari; nessuna sandbox per sorgenti non fidati.
5. Contratto di linguaggio pubblico C11 vs PE64, versione e licenza pubblica, artefatti riproducibili/cold-start su Windows pulito.
6. Matrice Linux e macOS sullo stesso codice, benchmark su vere app e criteri quantitativi di release.

**Prossima fase prioritaria:** R3.F2 (fault/ABI all-path), R3.G3 (GC roots/fault tolerance), R4.1 (release candidate con contratto, Windows pulito e portabilità C11). Non aggiungere nuovi backend prima di chiudere questi rischi.

**Decisione finale: IR79 GO sperimentale, preview Windows GO limitato, NOD3 1.0 NO-GO.**
