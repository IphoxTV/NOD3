# NOD3 — Compilatore General C11 e PE64 Windows

## Stato operativo corrente R4.2 — 20 novembre 2026

**Preview Windows GO ristretto / NOD3 stable 1.0 NO-GO.** La correzione prioritaria è la protezione contro la corruzione silenziosa dei filename Unicode: in IR79 le API `try_read_text`, `try_write_text`, `try_write_text_atomic`, `try_claim_file_lock` rifiutano i path non ASCII con `invalid_path`; `file_exists` restituisce `false`; read/write/append dirette terminano con exit 2, senza creare filename mojibake. Il vecchio IR43 resta intenzionalmente inalterato e **non è sicuro per filename UTF-8 non ASCII**.

**Verifiche reali:** 3 nomi Unicode (accenti, kanji, emoji), file originali intatti, nessun filename alterato. I **contenuti UTF-8** su nomi ASCII sono supportati: scrittura atomica e lettura PASS. `try_read_text` accetta 32.768 byte; 32.769 → `too_large`, NUL embedded → `binary_unsupported`, senza troncamento. General 10/10, PE R3.F integrità, 60 INT3 reali, 26 unwind IR79, OOM controllato e vecchio binario IR43 identico: regressioni selezionate PASS.

**Build Release Windows da sorgenti correnti:** CMake/MSVC isolato PASS; compilatore promosso con backup. SHA-256 corrente `cef7c53f4c390c1f9c40995273ab4461ab1cfc64e224a8727c7b5b171f5f8c13`. Rollback del compilatore precedente: `build_general/rollback/nod3c_unified_pre_R42_df8395109d868569.exe`. GP36 EXE/ZIP invariati. Compilazioni concorrenti degli altri progetti non interrotte.

**Preview privata R4.2:** `build_general/release/NOD3_R4_2_NATIVE_PREVIEW_WIN64.zip`, **330.894 byte**, SHA-256 `8faccd18e4df40a503ef7de4dad43c3216e481b9effd77864f52caa126718370`. Estratta e provata senza MSVC nel PATH, checksum dei pacchetti storici preservati.

**Accettazione corrente:** `build_general/unified/NOD3_R42_RELEASE_READINESS_MATRIX.json` → **14/14 ricevute coerenti** col compilatore attuale; `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat --verify` verifica receipt; `--quick` riesegue realmente Unicode, I/O 32 KiB, binario IR43, corpus 10/10 e packaging (PASS). La vecchia matrice R4.1 è storica e non qualifica questa revisione.

**Bloccanti stable:** supporto filename UTF-8 tramite WinAPI-W, I/O >32 KiB, full Win64 ABI/SEH e GC root completeness, Windows realmente pulito, verifica C11 Linux/macOS sulla stessa revisione, versione/API/licenza. **Non dichiarare NOD3 1.0 pronto**.

Report: `MACRO_A_R42_UNICODE_FILE_IO_REPORT.md`. La sezione R4.1 che segue è storica.

---

## Archivio operativo precedente — R4.1

## Checkpoint autorevole R3.F2 / R3.G3 / R4.1 — 20 novembre 2026

**PREVIEW WIN64 GO limitato; NOD3 1.0 NO-GO.** Compilatore IR79 e GP36 invariati in questa fase; nuova copertura ABI/GC e pacchetto ZIP riproducibile.

- **R3.F2:** un PE64 con 32 funzioni General supera **96/96** verifiche Win64 `RtlVirtualUnwind` su tre profondità simulate e frame effettivi 64/96/144/240 byte; quattro funzioni leaf reali con gli stessi frame superano **60/60 INT3** (32 nei prologhi, 28 negli epiloghi), ripresa e output verificati. Non è una certificazione SEH globale.
- **R3.G3:** **145 liste × 50.000 valori**, più 12.000 temporanei, mantengono riferimenti vivi oltre 45 MB di heap gestito sia in IR59 sia in IR79. Su un carico di allocazione richiesto oltre 64 MiB, IR79 termina con **exit 2**, senza crash, falsi successi o effetti su file: nessun recupero in-process è ancora previsto. Il carico live-heap impiega circa 15,96 s (IR59) e 17,62 s (IR79), prove singole non qualificabili come benchmark comparativo.
- **R4.1:** nuovo ZIP32 deterministico senza pacchetti terzi; due generazioni successive byte-identiche con SHA-256 `88c80274c67aa9afc876da34695a84a7f4c140993e548b2cd1b51dc8417dfbf7`. Archivio `build_general/release/NOD3_R4_1_NATIVE_PREVIEW_WIN64.zip` (**329.353 byte**) estratto ed eseguito con PATH senza MSVC; compilazione ed esecuzione IR76 e IR79 PASS. Non è un test su un Windows pulito fisicamente separato.
- **Release readiness:** `build_general/unified/NOD3_R4_RELEASE_READINESS_MATRIX.json` **PASS ristretto 15/15 ricevute** col medesimo SHA compilatore `eb5de435a2937ec29beb1b9863443f35b1556dbec2d439e6468731b287507e59`; `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat --verify` PASS, verifica ricevute anziché rieseguire i gate. GP36 EXE/ZIP intatti.
- **Bloccanti stable:** ABI/SEH all-path, root maps e recupero OOM, relocation futura DIR64, Unicode/I/O grandi, Windows realmente pulito, Linux/macOS della revisione attuale, contratto API e licenza pubblica.

Rapporto unico: `MACRO_A_R3F2_R3G3_R4_1_REPORT.md`. Gli stati sottostanti sono archivi storici.

---

## Archivio precedente — R3.G2 / IR79

## Checkpoint autorevole R3.G2 / IR79 — 20 novembre 2026

**PREVIEW WIN64 GO limitato; NOD3 1.0 NO-GO.** Nuovo profilo `--ir79-native-auto-gc-aslr-unwind`, selezionabile solo esplicitamente: safepoint CFG IR59, ASLR reale e unwind Win64 nella stessa immagine PE64. **Non è attivo di default.**

**Windows PASS:** programmi ricorsivi, short-circuit, graph e 88.000 allocazioni; all-helpers General/graph/GC/args/formatter con 26/26 lookup dopo vero rebase, 2 INT3 collector, 2 INT3 graph con RPN vivo, 4 INT3 formatter incl. CHAININFO. Confronto IR79 vs General C11 ridotto PASS 3 casi argv. Sorgente fuori limite rifiutata senza sovrascrivere EXE. Vecchi R3.E 54/55 e R3.F PE integrity 3 immagini/8 corruzioni PASS, corpus General 10/10 PASS; GP36 invariato.

**R4 preview privata:** `build_general/release/NOD3_R3G2_NATIVE_PREVIEW_WIN64.zip`, **324.683 byte**, SHA-256 `ae0abf3954b7416aca1b2ea34aacc03d7c11c0ad353c9b49a7a5af1987da7a9f`; archivio estratto, compiler IR76 e IR79 eseguiti senza MSVC nel PATH. **11 ricevute** della matrice release con SHA compilatore `eb5de435a2937ec29beb1b9863443f35b1556dbec2d439e6468731b287507e59`. Runner `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat`.

**NO-GO stable 1.0:** all-path ABI/SEH, completezza roots/safepoint e fault injection IR79, DIR64 se in futuro appariranno VA assoluti, I/O Unicode/grandi, Windows realmente pulito, Linux/macOS stessa revisione, versioning/licenza pubblica. Il 26/26 lookup non equivale a 26 fault reali indipendenti.

**Rapporto:** `MACRO_A_R3G2_IR79_COMBINED_REPORT.md`. Matrice: `build_general/unified/NOD3_R4_RELEASE_READINESS_MATRIX.json`.

---

## Archivio dei checkpoint precedenti

## Checkpoint operativo R3.F / R3.G / R4 — 20 novembre 2026

**NOD3 Native Preview Windows: GO limitato; NOD3 stable 1.0: NO-GO.**

- **R3.F:** validazione finale nel backend PE64 delle directory unwind per tutti i profili (intervalli, ordine, code/xdata RVA) prima della sostituzione degli EXE; validatore esterno per sezioni, alignment, IAT, relocation, PE metadata. Tre immagini PE64 eseguite e otto corruzioni intenzionali respinte: **PASS**. Restano DIR64/ABI/SEH all-path non certificati.
- **R3.G:** tre casi addizionali di riferimenti vivi record→map→list (8k/26k/64k allocazioni con 3/8/16 frame), più gate storici safepoint CFG/ricorsione/graph a 88k allocazioni: **PASS**. Auto-GC ancora opt-in separato da ASLR+unwind, non attivato per default.
- **R4:** ZIP portabile privata `build_general/release/NOD3_R3F_NATIVE_PREVIEW_WIN64.zip` (324.008 byte, SHA-256 `c6ec98db4603bb800464826bc0912fe92fc5cda23e656eef155cfe56be7a46d1`). Archivio estratto, compilatore eseguito in ambiente con PATH privo di MSVC, tre casi di EXE generato PASS. Non ancora testato su Windows pulito.
- **Gate operativo:** 10 ricevute verificate con la **stessa SHA-256 del compilatore**, `9057aed42736cbee001528f58b4771bef9ba50d5dd5734bc0981b92d816b4192`. Invariati hash GP36 EXE e ZIP. Runner `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat`; smoke `--verify` PASS. Matrice `build_general/unified/NOD3_R4_RELEASE_READINESS_MATRIX.json`.
- **Blocchi rilascio:** Win64 all-path ABI/SEH e absolute fixups, auto-GC integrato, Unicode/I/O, contratto stabile/LICENZA, reale Windows cold, matrice C11 Linux/macOS stessa revisione.

Rapporto completo: `MACRO_A_R3F_R3G_R4_ENGINEERING_REPORT.md`. Questo checkpoint prevale sui limiti storici nei capitoli archivio qui sotto.

---

## Checkpoint storico precedente — R3.E / N3TIR78

## Checkpoint autorevole R3.E / N3TIR78 — 20 novembre 2026

**R3.E GO limitato: tolto il limite fisso di 24 voci unwind nelle immagini PE64 sperimentali. NOD3 1.0 resta NO-GO.**

Nel generatore PE64, .pdata e .xdata ora occupano la dimensione reale arrotondata a 512 byte e gli RVA rimangono allineati a 4096. Il percorso unwind opt-in consente **fino a 32 funzioni frontend** (IR43 storico rimane a 16), con tracking bounded e budget metadati di 64 KiB. Non cambia la modalità predefinita.

**Windows PASS:** PE64 con 54 RUNTIME_FUNCTION (31 General, 2 graph, GC, args, 19 formatter COFF) e variante con **55 voci** a 32 funzioni. Su vera immagine rilocata, Windows riconosce tutti i 54/54 e 55/55 record. In un programma reale .pdata è 648 B di dati / 1024 B raw e .xdata è 1048 B / 1536 B raw. Quattro runtime in parità con General C11. Il 25° record ora funziona; sorgenti sopra 32 funzioni sono rifiutate senza sovrascrivere l'EXE.

**Regressioni PASS:** IR43 multistampa dual C11 e vecchio PE, corpus General 10/10, IR75 ricorsivo, IR76 rebase+INT3, GC e formatter con eccezioni reali. GP36 compiler e ZIP congelati restano invariati. --help aggiornato al limite effettivo; --version resta sviluppo e dichiara 1.0 HOLD.

**Audit integrale:** 55 sorgenti C/header, circa 15.961 righe, 132 test JavaScript presenti, 97 programmi NOD3 di esempio. È un compilatore CLI reale con percorso General C11 e target Windows PE64, ma non una 1.0 stabile. Mancano contratto target completo, all-path ABI/SEH e root maps di auto-GC, I/O Unicode/grandi, ZIP preview IR78 avviabile su Windows pulito, matrice cross-platform sulla stessa revisione e versione di release.

**Fonte di verità corrente:** MACRO_A_N3TIR78_R3E_DYNAMIC_UNWIND_REPORT.md e NOD3_FULL_PROJECT_AUDIT_2026-11-20.md. Evidenza generata in build_general/unified/MACRO_A_R3E_IR78_DYNAMIC_UNWIND_GATE.json e NOD3_R3E_ONDISK_PROJECT_INVENTORY.json. Prossima priorità: prodotto e release gate; non aggiungere altri backend senza necessità.

---

## Archivio checkpoint precedenti (affermazioni storiche, non stato corrente)

## Checkpoint autorevole R3.D / N3TIR77 — 20 novembre 2026

**GO limitato per gli helper unwind di --ir76-native-aslr-unwind; NOD3 1.0 resta NO-GO.**

Implementato e verificato il recupero dei frame dei tre helper principali: **N69 args(), GC esplicito e formatter numerico n63**. Il parser usa UWOP_SAVE_NONVOL nei due home slot; il GC usa RBP stabile e descrive otto registri salvati; il formatter conserva byte-identici i 6754 byte macchina esistenti e importa i **19 record originali MSVC** (.pdata/.xdata e CHAININFO) con rilocazioni COFF. Tutto resta opt-in, senza cambiare GP36 o i percorsi default.

**Evidenza reale:** 2 breakpoint INT3 nel parser, 2 nel collector, **4 nel formatter** (incluso un record chained), tutti con recupero Windows e ripresa. Un singolo PE64 con **General + graph/seek + GC + args() + formatter** usa **24/24 record**; il vero loader Windows lo riloca e riconosce **24/24 RtlLookupFunctionEntry**. Quattro casi di esecuzione identici a IR43. Il 25° frame viene rifiutato senza sovrascrivere l'eseguibile. Il diagnostico ora indica correttamente l'esaurimento della capacità.

**Regressioni:** IR43 corpus General originale **10/10**, dual C11 multi-print, IR75 quattro funzioni ricorsive, IR76 rebase+unwind nella stessa istanza e stress storico GC **PASS**. GP36 compiler/ZIP e vecchio PE storico verificati nei gate.

**Limiti:** 24 record è ancora un limite statico della rappresentazione corrente (non di Windows); non abbiamo certificato ogni sito di eccezione o la semantica SEH completa. La relocation table resta senza DIR64 per futuri indirizzi VA assoluti. Auto-GC IR59 rimane separato e non predefinito. ABI completa, I/O grandi/Unicode, hardening e distribuzione standalone rimangono NO-GO.

Rapporto tecnico: MACRO_A_N3TIR77_R3D_RUNTIME_HELPERS_REPORT.md. Ricevute: build_general/unified/MACRO_A_R3D_*.json. Prossima macrofase R3.E: metadata unwind con dimensione dinamica e audit rilocazioni/ABI.

---

## Archivio

## Checkpoint autorevole R3.C / N3TIR76 — 20 novembre 2026

**GO limitato per --ir76-native-aslr-unwind: ASLR e unwind Windows x64 verificati nella STESSA immagine rilocata. NOD3 1.0 NO-GO.**

Il nuovo target PE64 opt-in integra .text/.data/.reloc/.pdata/.xdata con RVA e raw offsets distinti, PE header 1024 byte, DYNAMIC_BASE/HIGH_ENTROPY_VA e metadati RUNTIME_FUNCTION/UNWIND_INFO individuali per funzioni General e thunk graph. La sezione .text e .data del programma IR76 sono byte-identiche al precedente IR75. IR43 e IR74 restano byte-identici e il GP36 compiler/ZIP congelati sono stati nuovamente verificati.

**Windows R3.C PASS:** il loader carica il programma con graph/seek a un indirizzo diverso dalla preferita, output corretto; RtlVirtualUnwind recupera **4/4 frame** (2 General e 2 graph). La sonda di verifica legge l'ImageBase dal PE **su disco**, occupa quella regione e forza un rebase: nella **stessa istanza di modulo rilocato** due INT3 reali colpiscono i thunk graph mentre valori RPN sono presenti sullo stack, quindi Windows ricostruisce il chiamante e l'esecuzione riprende. INT3 reale su funzione leaf IR76 PASS. **Quattro rifiuti fail-closed**, EXE esistenti preservati. Regressioni IR75 ricorsione/graph, IR74 tre rebase, IR43 corpus General 10/10, multi-print dual C11 PASS.

**Limiti sostanziali:** IR76 rifiuta programmi con formatter decimale, arg parser o GC helper out-of-line non descritti da unwind metadata. .reloc usa ancora sole entry ABSOLUTE di padding, non fixup DIR64; perciò nuovi riferimenti VA assoluti non sono qualificati. Manca SEH completo, root maps certificate, ABI/fault-injection e packaging cold-start. IR76 è sperimentale e non predefinito; auto-GC rimane separato.

Rapporto: MACRO_A_N3TIR76_R3C_ASLR_UNWIND_REPORT.md. Ricevute: build_general/unified/MACRO_A_R3C_*.json. Prossimo macrostep R3.D: metadata unwind REALI per gli helper numerici/I/O/GC.

---

## Archivio

## Checkpoint autorevole R3.B / N3TIR75 — 20 novembre 2026

**GO limitato su --ir75-native-unwind: PE64 con .pdata/.xdata verificati tramite RtlVirtualUnwind e breakpoint Windows reali. NOD3 1.0 NO-GO.**

Implementato direttamente il nuovo profilo native tagged IR75, separato da IR43, IR74 ASLR e IR59 auto-GC. Ogni funzione General (frame <=240 byte) e ogni thunk graph (frame 2304 byte) ha descrittori RUNTIME_FUNCTION/UNWIND_INFO dedicati; fino a 24 entry per immagine. L'RPN graph è inline **solo in IR75**, eliminando una sottoroutine interna il cui frame non era descritto. Non sono stati cambiati PE e compiler GP36 congelati.

**Gate Windows PASS:** quattro taglie di frame; quattro funzioni ricorsive Fibonacci con exit 64 e unwind di tutti i frame; graph evaluate/seek in parità con IR43; breakpoint INT3 reale su funzione General con VEH+RtlVirtualUnwind e ripresa (return 7); due breakpoint reali nei thunk graph; due interruzioni graph **mentre un operando RPN è ancora su RSP**, con recupero del chiamante tramite R13. Fuori profilo: rifiuto fail-closed e nessuna sovrascrittura dell'EXE. **Regressioni IR43 10/10, multi-print dual C11 e ASLR IR74 3/3 PASS.**

**Limiti:** formatter decimale, arg parser e blob GC esterni al corpo delle funzioni non hanno ancora metadata unwind e sono rifiutati; IR75 non è Full General. Non è stata certificata la gestione SEH completa e non esiste ancora il target combinato ASLR+unwind. Auto-GC rimane opt-in separato. Root maps, ABI completo, Unicode e packaging 1.0 NO-GO.

Rapporto operativo: MACRO_A_N3TIR75_R3B_WINDOWS_UNWIND_REPORT.md. Ricevute: build_general/unified/MACRO_A_R3B_*.json. Prossima macrofase: R3.C combinazione ASLR+unwind **in un nuovo target opt-in**.

---

## Archivio

## R3.B — Prima baseline di unwind Windows x64, 19 novembre 2026

**Audit delle funzioni reali PASS; unwind di produzione ancora NO-GO.** Il nuovo gate MACRO_A_R3B_UNWIND_FRAME_AUDIT.test.cjs ha analizzato i byte x64 di tre PE effettivamente generati. Risultato: core con 2 prologhi di funzione, graph con 1 prologo e 2 thunk graph, graph-ASLR con 1 prologo e 2 thunk. Tutti hanno directory eccezioni RVA/size **0/0**, nessun unwind dichiarato. Il gate confronta signature note delle istruzioni e salva RVA/stack allocation nel JSON: non equivale a un disassembler completo o a un test RtlVirtualUnwind. Serve produrre informazioni di unwind corrette PER FUNZIONE e verificarle su Windows prima del GO.

Ricevuta: build_general/unified/MACRO_A_R3B_UNWIND_FRAME_AUDIT.json. Stato R3.A sottostante invariato.

---

## Checkpoint autorevole R3.A / N3TIR74 — 19 novembre 2026

**GO limitato: modalità ASLR opt-in Windows PE64 verificata, NOD3 1.0 NO-GO.** Il nuovo target --ir74-native-aslr genera direttamente una sezione .reloc (12 byte significativi, 512 byte raw), DYNAMIC_BASE e HIGH_ENTROPY_VA e non modifica --ir43-native-tagged, --ir59-native-auto-gc o GP36.

**Gate Windows:** 3/3 EXE reali caricati a indirizzi diversi da 0x140000000 (core, graph/seek, lock/atomic), stessi output e stessi byte nelle sezioni .text/.data rispetto ai PE tagged stabili. **10/10 programmi General originali** compilati ed eseguiti nel nuovo target, con exit, stdout SHA-256 e file effects equivalenti all'oracolo dual-C11. I limiti graph sono rifiutati senza sovrascrivere l'EXE. La ricevuta IR74 10/10 è separata da quella storica R2.D, entrambe rigenerate e verificate PASS. GP36 compiler, GP36 ZIP e PE storico preservati nei gate.

**Limiti:** la .reloc contiene solo due entry ABSOLUTE di padding: i percorsi verificati usano RIP-relative, ma non abbiamo qualificato ogni futuro possibile riferimento VA assoluto. Nessun unwind x64 (.pdata/.xdata). GC automatico opt-in in una modalità separata. ASLR non attivo nel default. Root maps e release hardening non qualificati.

Rapporto: MACRO_A_N3TIR74_R3A_ASLR_REPORT.md. Ricevute: build_general/unified/MACRO_A_R3_*.json. Prossima macrofase R3.B: unwind Windows x64 e audit delle entrypoint delle funzioni native.

---

## Archivio

## Checkpoint autorevole R2.D / N3TIR73 — 19 novembre 2026

**GO limitato sul corpus General storico: 10/10 programmi compilati in PE64 diretto e 10/10 eseguiti con exit, SHA-256 stdout e file effects equivalenti all'oracolo dual General C11. NOD3 1.0 NO-GO.**

La differenza rispetto a R2.C e' architetturale: `graph` ora dispone di **emitter numerico nativo** che usa il parser NOD3 esistente, abbassa RPN in x64/SSE2, verifica `prove`, campiona `seek` a coordinate 5×101 e produce vere mappe managed con i nodi, `proofs_ok` e `seek_found`. Il codice graph viene condiviso in thunk per modulo/modalita', senza duplicarlo a ogni chiamata General. Fino a 4 moduli, 16 nodi, 4 input e 4 variabili seek; la capacita' code buffer del solo backend tagged e' 128 KiB. `/?` e `?:` sono ora qualificati contro due C11 su casi di soglia/zero; nodi non finiti esposti producono exit 2, come General C11.

**Gate Windows verificati:** `MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE` (PASS 10/10), `MACRO_A_R2D_NATIVE_GRAPH_RUNTIME_GATE` (3/3 originali graph), `MACRO_A_R2D_GRAPH_INDEPENDENT_VARIANTS_GATE` (2 nuovi graph min 1D/max 2D con due C11 ricompilati), `MACRO_A_R2D_GRAPH_SAFE_DIV_GATE` (5 casi /? e ?: con due C11), `MACRO_A_R2D_GRAPH_NONFINITE_RUNTIME_GATE` (exit 2 in native e due C11), `MACRO_A_R2D_GRAPH_AUTO_GC_STRESS_GATE` (88.000 allocazioni e risultati graph conservati), `MACRO_A_R2D_GRAPH_FAIL_CLOSED_GATE` (17 nodi/5 input/5 moduli rifiutati senza sovrascrivere EXE) e regressione N3TIR72 `MULTI_PRINT` (PASS, PE storico byte-identico).

**Limiti confermati:** `seek` offre candidati campionati, **non** ottimi globali: il caso con vincoli tra due coordinate converge a score ~5,101 pur avendo candidati migliori, coerentemente con C11. Native `assert`/errori non forniscono ancora stacktrace completo C11. Sono aperti ASLR/reloc, unwind Win64, sicurezza root maps, I/O grande/Unicode, default auto-GC e packaging Windows 1.0. GP36 e la ZIP restano congelati e controllati tramite SHA nei gate.

Rapporto: `MACRO_A_N3TIR73_R2D_NATIVE_GRAPH_REPORT.md`. Ricevute: `build_general/unified/MACRO_A_R2D_*.json`. Prossima macrofase: **R3 PE64/GC hardening**, con decisioni GO/NO-GO indipendenti dalle percentuali del corpus.

---

## Archivio

## Checkpoint autorevole R2.C / N3TIR72 — 19 novembre 2026

**GO limitato non-graph: 7/10 applicazioni General storiche realmente compilate nel PE64, 7/7 delle compilabili in parita' runtime con l'oracolo precedente dual-C11. NOD3 1.0 NO-GO.**

Il corpus `examples/general` include 10 programmi. Al primo audit diretto PE64 solo **1/10** veniva compilato: la whitelist 36/36 builtin non copriva `print` con piu' argomenti e `assert(bool,messaggio)`. N3TIR72 ha aggiunto `src/nod3_ir72_native_multi_print.h`, stampa a piu' argomenti con ordine, spazi e unica newline, liste/mappe con cardinalita' e numeri con formatter x64 esatto; ha implementato anche il messaggio di errore di `assert` su stderr. Il vecchio PE storico resta byte-identico.

**R2.C: 7/10 compilazioni native PASS; 7/7 esecuzioni native verificate con exit, SHA-256 di stdout e file effects identici alla precedente ricevuta dei due backend General C11.** I tre rimanenti (`graph_bridge`, `graph_gc_bridge`, `hybrid_program`) richiedono l'esecuzione di `graph`, non ancora implementata nel PE64: sono rifiutati con diagnosi esplicita e senza sovrascrivere l'EXE preesistente. I due gate N3TIR72 (print eterogeneo e assert falso) compilano anche due C11 nuovi ciascuno; passati. La prima riga stderr di assert concorda, il callstack dinamico C11 nativo manca.

**Non considerare il rapporto 36/36 come Full General:** l'esecuzione graph, `print(num)` con formatter storico nel caso a un argomento, input oltre 32 KiB, Unicode path, ASLR/unwind, GC root maps qualificate, crash recovery e packaging restano incompleti. GC automatico continua opt-in. GP36 e ZIP protetti da hash nei gate.

Rapporto: `MACRO_A_N3TIR72_R2C_GENERAL_CORPUS_REPORT.md`. Ricevute: `build_general/unified/MACRO_A_R2C_NATIVE_*.json`. Roadmap successiva: lowering dei graph nativi, poi R3 hardening.

---

## Archivio

## Checkpoint autorevole R2.B4 / N3TIR70–71 — 19 novembre 2026

**GO limitato: 36/36 builtin General nominalmente presenti nel backend PE64 native tagged. NOD3 1.0 NO-GO.**

Nuovo `try_claim_file_lock(path,wait_ms)`: lock WinAPI esclusivo da 0 a 5000 ms, unico per processo e detenuto fino alla chiusura. Nuovo `try_write_text_atomic(path,data)`: file privato `CREATE_NEW` in stessa directory, tentativi 0..63 su nomi PID+indice, WriteFile con conteggio verificato, FlushFileBuffers, CloseHandle e MoveFileExA con REPLACE_EXISTING|WRITE_THROUGH. Restituiscono mappe `ok/value/error` senza terminazione sugli errori normali di filesystem.

**Sei gate Windows R2.B4 PASS:** lock nativo vs due C11 e durata fino a exit; contesa di 3 processi con rilascio e riacquisizione; timeout invalidi e 50 ms effettivi; sostituzione atomica e file UTF-8 vs due C11; **8 scrittori contemporanei**, **64 temporanei preesistenti** e vecchia destinazione protetta quando bloccata; lock+atomic insieme con **88000 allocazioni auto-GC opt-in**, risultati mappe conservati e due C11 sul caso ridotto. GP36, ZIP e PE tagged storico verificati invariati nei gate pertinenti.

**Correzione di regressione:** ampliando la tabella dei letterali erano entrati in collisione identificatori di rilocazione PE interni (ID newline storico 290 contro literal slot 50). Ora i buffer e newline occupano intervalli separati, e un controllo statico di disgiunzione impedisce riutilizzi accidentali. Nessun cambiamento nel formato storico delle sezioni PE.

**Limiti espliciti:** path ANSI max259 byte per lock e max239 per atomic, scritture di Text nativo max32 KiB, `try_write_text_atomic` non prova durabilita' dopo power loss e non serializza read-modify-write senza lock; cleanup temporanei non garantito dopo crash o errore di DeleteFileA. Corpus General 10/10 PE64, graph, `print(num)` full-domain, file >32 KiB, ASLR/unwind, GC root maps e packaging qualificato restano aperti. Auto-GC ancora opt-in.

Rapporto: `MACRO_A_N3TIR71_R2B4_ATOMIC_LOCK_REPORT.md`. Matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`. Ricevute `build_general/unified/MACRO_A_NATIVE_*R2B4*.json`.

---

## Archivio

## Checkpoint autorevole R2.B3 / N3TIR66–69 — 19 novembre 2026

**GO limitato per le quattro funzioni input/ambiente `try_parse_int`, `read_stdin`, `env`, `args` in PE64 native tagged; whitelist 34/36 builtin General. NOD3 1.0 NO-GO.**

N3TIR66 implementa parser ASCII interi rigoroso con mappe `ok/value/error` e limite ±(2^53−1); N3TIR67 legge stdin via WinAPI fino a 1 MiB senza troncamenti; N3TIR68 legge variabili d'ambiente con `GetEnvironmentVariableA`; N3TIR69 incorpora un parser MSVC di command line in 698 byte di x64 freestanding e costruisce una lista managed di argomenti. Import KERNEL32 condizionali. Corretto il probing delle pagine di guardia Windows per il buffer temporaneo da 32864 byte usato da `args()`.

**Gate Windows PASS:** 13 casi parse con doppio C11; stdin vuoto/UTF-8/EOF/limite 1 MiB/NUL e due C11; env presente/assente/vuota e due C11; argv MSVC in 7 casi, PE64 args in 7 casi con doppio C11 e 301 argomenti su liste segmentate; programma integrato delle quattro primitive valido dopo 88000 allocazioni auto-GC opt-in. Heap auto-GC misurato **3080855 byte** dopo 88000 allocazioni, sotto il tetto di gate **4 MiB**; tagged manuale heavy OOM controllato. GP36/ZIP ed EXE tagged storico conservati.

**Vincoli:** due builtin del catalogo General ancora non nativi (`try_write_text_atomic`, `try_claim_file_lock`); lettura file nativa max 32 KiB, pathname ANSI, `env` nome max 259 byte, `args` ANSI, `read_stdin` riserva 1 MiB per chiamata. `print(num)` completo, graph, corpus Full General PE64, ASLR/unwind, root maps e release standalone qualificata restano NO-GO. Auto-GC ancora solo opt-in.

Rapporto: `MACRO_A_N3TIR69_R2B3_INPUT_ENV_REPORT.md`. Matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`. Ricevute `build_general/unified/MACRO_A_NATIVE_*_R2B3_*.json`.

---

## Archivio

## Checkpoint autorevole R2.B2 / N3TIR65 — 19 novembre 2026

**GO limitato per `try_read_text` e `try_write_text` con mappa `ok/value/error` nel PE64 nativo. Whitelist 30/36 builtin General. NOD3 1.0 NO-GO.**

Nuovo `src/nod3_ir65_try_file_io.h`: fallimenti file attesi diventano mappe strutturate senza exit; `GetLastError` e' importata da KERNEL32 **solo** quando occorrono le API fallibili. R2.B1 riceve inoltre una correzione di sicurezza: percorsi con stringhe managed non sono piu' letti un byte oltre il payload, ma copiati in un buffer Win64 con terminatore esplicito. GP35/GP36 e PE tagged storico preservati.

**Quattro gate N3TIR65 Windows PASS:** file reali UTF-8 e confronto con due C11; 9 confini/errori (file mancanti, NUL, vuoti, esatti 32 KiB, oltre limite, percorsi invalidi, recupero dopo errore), mappe annidate valide dopo 88000 allocazioni GC opt-in e doppio C11 sul carico ridotto; vicino a 64 MiB `memory_budget` restituito senza interruzione. Regessioni N3TIR64, N3TIR63 e N3TIR59 PASS. Il vecchio PE e GP36/ZIP conservano i rispettivi hash.

**Non qualificati:** restano 6 builtin General (`read_stdin`, `try_parse_int`, `try_write_text_atomic`, `try_claim_file_lock`, `args`, `env`), letture native oltre 32 KiB, percorsi Unicode/long path, `print(num)` completo, graph, corpus General 10/10 PE64, ASLR/unwind e GC root maps. `try_write_text` non e' atomica. Con `try_*` file il backend dispone di 48 slot stringa totali, inclusi 10 privati; senza `try_*` il limite resta 32. Auto-GC ancora opt-in.

Rapporto: `MACRO_A_N3TIR65_R2B2_TRY_FILE_IO_REPORT.md`; matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`. Ricevute: `build_general/unified/MACRO_A_NATIVE_TRY_FILE_R2B2_*.json`.

---

## Archivio

## Checkpoint autorevole R2.B1 / N3TIR64 — 19 novembre 2026

**GO limitato per I/O file Windows native PE64: `read_text`, `write_text`, `append_text`, `file_exists`. Whitelist 28/36 builtin General; NOD3 1.0 NO-GO.**

Il nuovo `src/nod3_ir64_native_file_io.h` emette x64 con gli import KERNEL32 gia' esistenti, usa stringhe managed e restituisce il conteggio dei byte per write/append. Il frontend `src/nod3_ir37_control_core.h` distingue il vecchio percorso GP35 letterale da quello General native tagged anche per i nomi file letterali. Nessuna dipendenza runtime nuova, GP36 e i target storici conservati.

**Quattro gate Windows PASS:** roundtrip reale (path dinamico, UTF-8, doppio General C11, contenuti identici), 12 negativi e limiti (read 32768 bytes, rifiuto a 32769, NUL, file/dir mancanti e file vuoti), ricorsione 24 frame + 88000 allocazioni con auto-GC opt-in e doppio C11 sul carico ridotto, parita' delle istruzioni letterali tra GP35, tagged nativo e i due C11. Hash GP36/ZIP e PE tagged precedente invariati nei gate pertinenti.

**Vincoli di prodotto:** letture native max 32 KiB (General C11 4 MiB), percorsi non vuoti 1..259 byte ANSI `CreateFileA` senza NUL, scritture **non atomiche**. `file_exists` path vuoto/lungo risponde false. Restano 8 builtin General non nativi (`try_*`, `read_stdin`, `try_parse_int`, `args`, `env`), graph, `print(num)` completo, GC machine roots/ASLR/unwind e corpus 10/10 PE64. GC automatico ancora opt-in.

Rapporto: `MACRO_A_N3TIR64_R2B1_NATIVE_FILE_IO_REPORT.md`. Matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`. Ricevute in `build_general/unified/MACRO_A_NATIVE_FILE_IO_R2B_*.json`.

---

## Archivio

## Checkpoint autorevole R2.A3 / N3TIR63 — 19 novembre 2026

**GO limitato per `str(value)` nativo PE64 e formatter IEEE-754 esatto; whitelist 24/36 builtin General. NOD3 1.0 NO-GO.**

`str(num)` usa un convertitore razionale intero `%.15g` incorporato in un blob x64 (6754 byte, 16 riferimenti locali risolti, nessuna chiamata CRT nel PE prodotto). Il dispatch di `str()` gestisce anche stringhe, bool, nil, liste, mappe, record e `any`, con output allocato nell'heap managed esistente. Il vecchio `print(num)` conserva ancora il dominio limitato precedente.

**Gate Windows PASS:** 20.016 casi formatter C11; 100.000 casi dal blob x64 con **zero mismatch**; PE64 standalone `str` a 22 risultati concorde con due General C11, errore statico fail-closed, PE tagged storico byte-identico e GP36 congelato; stringhe `str(num)` preservate dopo 88.000 allocazioni con auto-GC opt-in, C11 duale sul carico ridotto.

**Non qualificati:** 12 builtin I/O/ambiente, graph, corpus General 10/10 su native PE64, `print(num)` completo, prova formale radici macchina, ASLR/unwind e pacchetto 1.0. Auto-GC ancora esclusivamente opt-in.

Rapporto: `MACRO_A_N3TIR63_R2A3_EXACT_STR_REPORT.md`. Matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`.
Ricevute: `MACRO_A_NATIVE_STR_R2A3_GATE.json`, `MACRO_A_NATIVE_STR_R2A3_BLOB_GATE.json`, `MACRO_A_NATIVE_STR_R2A3_AUTO_GC_GATE.json`.

---

## Archivio

## Checkpoint autorevole R2.A2 / N3TIR62 — 19 novembre 2026

**GO limitato per `split` e `join` nativi PE64; copertura whitelist 23/36 builtin General. NOD3 1.0 NO-GO.**

`src/nod3_ir62_native_split_join.h` implementa `split(str,delimiter)` e `join(list,separator)` con liste segmentate GC managed, stringhe length-prefixed e controllo preventivo del risultato. I dati UTF-8 sono trattati come byte, come nel General C11. No linker o runtime C negli EXE prodotti.

**Gate Windows PASS:** 301 parti con segmenti multipli e vuoti, due General C11 e negativi; stringhe Unicode e conservazione dopo 88.000 allocazioni con auto-GC opt-in (confronto ridotto con due C11); risultato `join` esatto 32.768 byte, `split` in 32.769 campi e rifiuto a 65.536 byte. GP36/ZIP e vecchio PE tagged hanno mantenuto gli hash nei gate pertinenti.

**Ancora aperti:** `str(value)` richiede formatter numerico compatibile `%.15g`, non basta il formatter storico a 6 cifre decimali; I/O General, graph, radici machine-level, ASLR/unwind e corpus 10/10 PE64 restano NO-GO. GC automatico rimane opt-in.

Rapporto: `MACRO_A_N3TIR62_R2A2_SPLIT_JOIN_REPORT.md`; matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`.
Ricevute in `build_general/unified` con prefisso `MACRO_A_NATIVE_SPLIT_JOIN_R2A2_`.

---

## Archivio

## Checkpoint autorevole R2.A / N3TIR61 — 19 novembre 2026

**GO limitato sui 7 nuovi builtin General native PE64; NOD3 1.0 NO-GO.**

Il target `--ir43-native-tagged` ora accetta i builtin matematici `sqrt`, `abs`, `floor`, `ceil` e le operazioni su stringhe `lower`, `contains`, `slice`. Il codice genera direttamente x64 senza linker o runtime C per gli eseguibili prodotti. Il frontend tipizzato e' condiviso con i due backend General C11.

**Gate Windows PASS:** suite matematica e suite stringhe hanno eseguito PE64 veri, confrontati stdout/exit con entrambi gli oracoli General C11, verificato errori runtime e compilazione atomica; integrazione stringhe+auto-GC ha conservato riferimenti vivi durante 88.000 allocazioni. GP36 e ZIP frozen mantengono hash storico; il PE integrato tagged precedente resta byte-identico nei due gate.

**Copertura statica: 21/36 builtin General** (14 precedenti +7 nuovi), non parita' completa. Stringhe native limitate a 32KiB, formatter numerico ancora parziale, `str/split/join`, I/O, graph e hardening PE64 mancanti. GC automatico ancora opt-in sperimentale, nessuna promozione default.

Rapporto: `MACRO_A_N3TIR61_R2A_MATH_STRINGS_REPORT.md`. Matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`.
Ricevute: `MACRO_A_NATIVE_MATH_R2A_GATE.json`, `MACRO_A_NATIVE_STRINGS_R2A_GATE.json`, `MACRO_A_NATIVE_STRINGS_R2A_AUTO_GC_GATE.json` in `build_general/unified`.

---

## Archivio

## Checkpoint autorevole R1.2 / N3TIR60 — 19 novembre 2026

**PASS limitato: robustezza GC automatico opt-in. GC default NO-GO. NOD3 1.0 NO-GO.**

Due header opt-in sono stati corretti sul PC: `nod3_ir59_safepoint_verify.h` richiede gli operandi minimi per opcode e respinge fallthrough raggiungibili; `nod3_ir59_auto_gc.h` usa una soglia dipendente dal budget residuo. Il percorso `--ir43-native-tagged` e GP36 non sono stati modificati.

**Gate reali PASS:** compilatore mutante con underflow IR respinto prima di sovrascrivere l'EXE; 88.000 allocazioni automatiche, due General C11; 24 frame ricorsivi con radici vive e 88.000 allocazioni; 1.250.000 elementi in liste segmentate e 12.000 temporanei; regressione short-circuit. GP36 e ZIP rimangono con gli hash congelati e il tagged storico mantiene il PE byte-identico nelle regressioni eseguite.

**Esperimenti non qualificati:** scenario 7,4 milioni di elementi supera timeout 33 s; A/B sulla nuova soglia non mostra un vantaggio verificabile e resta SKIP. La completezza machine-level delle radici, la distanza massima tra safepoint, OOM vicino al limite e hardening PE64 sono ancora aperti.

Rapporto: `MACRO_A_N3TIR60_R12_SAFETY_REPORT.md`. 
Prossimo obiettivo: chiusura sicurezza delle radici, poi R2 General PE64; non riaprire micro-ottimizzazioni GC senza prova A/B.

---

## Archivio

## Checkpoint autorevole N3TIR59 — 18 novembre 2026

**GO sperimentale per GC automatico opt-in; NOD3 1.0 NO-GO.**

Il nuovo `--ir59-native-auto-gc` riusa il collector
N3TIR56/57, ma invoca `gc()` solo nei label il cui stack
di valutazione è vuoto secondo il parser e il controllo CFG
**post-ottimizzazione**. Le giunzioni `and/or` possono avere
operandi vivi e vengono saltate. L'heap managed resta 64 MiB;
trigger iniziale 1 MiB, poi 2 MiB sopra l'uso dopo GC.

**Evidenze Windows PASS:** 88.000 liste senza `gc()`,
successo opt-in contro exit 2 del vecchio backend;
conservazione di record/mappe/liste e di una stringa
temporanea nel chiamante; due General C11 equivalenti
sul carico ridotto. Verificatore **fail-closed** su copia
intenzionalmente mutata del compilatore. Batch opt-in
byte-identico a CLI, EXE realmente eseguito.
Il target `--ir43-native-tagged` resta byte-identico
al checkpoint N3TIR55 e GP36 non cambia.

Script `BUILD_NOD3_AUTO_GC_WINDOWS.bat`, rapporto
`MACRO_A_N3TIR59_AUTO_GC_REPORT.md`, ricevute
`MACRO_A_NATIVE_AUTO_GC_GATE.json` e
`MACRO_A_NATIVE_AUTO_GC_CFG_GATE.json`.

**NO-GO default:** nessun collector durante allocazione,
safepoint non garantiti a intervalli fissi, radici conservative,
mancata prova per tutti i percorsi assembler e limitazioni PE64.
La suite non abilita automaticamente N3TIR59 sui progetti esistenti.

---

## Archivio dei checkpoint precedenti

## Checkpoint autorevole N3TIR57 — 18 novembre 2026

**GO limitato: GC esplicito nativo ottimizzato. NOD3 1.0 NO-GO.**

`src/nod3_ir45_gc.h`: bit59 di oggetto già scandito, azzerato
insieme al mark nella sweep; chiusura transitiva su liste, mappe
e record senza ripercorrere gli stessi payload per ogni passaggio.
`src/nod3_ir57_gc_index.h`: indice temporaneo su indirizzi
di payload esatti, allocazione power-of-two di almeno 2 slot per
oggetto, 8 byte/slot, valido da **4.096 a 262.144 allocazioni**.
Viene liberato prima del ritorno di `gc()`; fallback lineare
quando fuori range o in caso di mancata allocazione.
Nessun GC automatico né cambio di ABI/ownership.

**PASS:** grafi profondi/ciclici (769 nodi) e 10.000 temporanei,
A/B isolati N56 e N57, 12 cicli di 6.000 iterazioni temporanee,
270.000 stringhe con fallback, 64 MiB saturati con exit2.
Due backend General C11 e regressioni GP36 invariati.
`MACRO_A_N3TIR56_57_GC_REPORT.md` contiene evidenze e limiti.

**N3TIR58 — NO-GO.** Testata e poi rimossa la scansione
indicizzata dello stack: parità funzionale sì, vantaggio
prestazionale non riproducibile. La scansione conservativa
tradizionale delle radici resta attiva. Decisione verificata da
`MACRO_A_NATIVE_GC_ROOT_DECISION.json`.

**Prossima priorità:** radici complete e safepoint verificabili
prima di qualsiasi recupero automatico; poi corpus General
nativo e PE hardening. `NOD3_1_0_RELEASE_GATES.md`.

---

## Archivio delle qualifiche precedenti


## Stato autorevole N3TIR55 — 18 novembre 2026

**GO limitato per il PE64 tagged integrato; NOD3 1.0 HOLD.**

La fonte corrente del target PE64 include
`src/nod3_ir51_hash_map.h`, non il vecchio emettitore lineare.
Le mappe hanno 256 bucket hash DJB2 e confronto byte per byte,
con worst-case O(n) sulle collisioni intenzionali.
`src/nod3_ir52_map_enumeration.h` implementa `keys(map)`
nell'ordine di inserimento. Il formatter stack-only
`src/nod3_ir53_collection_print.h` stampa `<list:N>`
e `<map:N>`; `src/nod3_ir54_native_range.h` implementa
`range(start,end)` con limite 100.000 valori.
`src/nod3_ir45_gc.h` traccia stringhe, liste segmentate,
mappe e record, esplicitamente e in maniera conservativa.

**PASS:** gate integrato N3TIR55 (PE64 **52.736B**,
parità con due eseguibili General C11, emissione batch/CLI
byte-identica); N3TIR51 collisioni mappe, N3TIR52 keys,
N3TIR53 stampa e N3TIR54 range **100.000 valori nativi**
qualificati. Quattro PE64 GP36 byte-identici, corpus General
10/10 su 20 programmi C11 concordi anche per side effect.
Report `MACRO_A_N3TIR51_55_REPORT.md` e checklist
`NOD3_1_0_RELEASE_GATES.md`.

**NO-GO 1.0:** GC automatico e performance GC, hash flooding,
funzioni General/graph/I/O nativo, PE hardening ASLR/unwind,
fuzzing e smoke test di distribuzione.

---

## Archivio checkpoint precedenti


## Stato più recente — N3TIR49 (18 novembre 2026)

**GO limitato per le cache di radice delle collezioni PE64.
NOD3 1.0 HOLD.**

`src/nod3_ir45_list.h` usa ora `tail_raw` e
`total_length` nella radice della lista: append e
lunghezza non attraversano più la catena dei segmenti.
`src/nod3_ir46_map.h` ha cache di `total_pairs`
e `tail_raw`; `len(map)` è diretto, ma la ricerca
delle chiavi resta lineare. Il GC segue ancora
i collegamenti tagged e preserva alias, record e cicli.

**Gate N3TIR49 PASS:** PE64 39.936B, lista 8.194 valori,
mappa 130 coppie, GC esplicito/reclaim verificato, due
oracoli General C11 identici, tre runtime negatives,
batch/CLI byte-identici. Regressioni N3TIR48, N3TIR47,
N3TIR46 e GP36 (quattro PE64 congelati identici) PASS.
Report `MACRO_A_NATIVE_CACHED_REPORT.md`; ricevuta
`build_general/unified/MACRO_A_NATIVE_CACHED_GATE.json`.

Non risultano benchmark indipendenti di speedup. Heap 64 MiB,
GC non automatico, mappe con scansione lineare, I/O/graph
nativi e hardening PE incompleti.

---

## Archivio dei checkpoint precedenti


## Stato corrente N3TIR48 — 17 novembre 2026
**GO limitato per la crescita segmentata PE64 native.
NOD3 1.0 HOLD.**

Le liste `list/push/get/set/len/[]` ora superano
128 elementi, le mappe `map/get/set/has/len/[]`
superano 32 coppie. Ogni segmento conserva la sua
capienza interna, ma quelli nuovi sono allocati e
collegati automaticamente. **L'oggetto iniziale
resta stabile**, preservando identità, alias e
puntatori presenti in record o altri contenitori.
Il mark/sweep conservativo attraversa anche le
celle tagged di collegamento fra segmenti.

**Gate N3TIR48 PASS:** PE64 nativo **57.856 byte**,
311 elementi e 91 coppie, ricerca/mutazione oltre
i segmenti, cicli preservati e memoria recuperata
dopo `gc()`, 3 runtime negatives; output identico
ai due General C11, batch/CLI byte-identici.
Regressioni N3TIR45, N3TIR46, N3TIR47,
N3TIR44 GC e GP36 (4 PE64 congelati) PASS.
Rapporto `MACRO_A_NATIVE_GROWABLE_REPORT.md`.
Ricevuta `build_general/unified/MACRO_A_NATIVE_GROWABLE_GATE.json`.

Limiti: budget heap 64 MiB, push e lookup lineari
per numero di segmenti o elementi, nessun benchmark
di scala, GC esplicito/non automatico, subset
General non completo, PE ASLR/unwind assenti.

---

## Archivio delle qualifiche precedenti


## Stato corrente — N3TIR47: record nominali nativi (17 novembre 2026)
**GO limitato sul sottoinsieme nativo record/list/map/string;
NOD3 1.0 HOLD.**

Il backend `--ir43-native-tagged` ha una sola IR condivisa
con General C11 e supporta ora record nominali oltre
ai precedenti `int/num/bool/nil/str/list/map/any`.
Il nuovo `src/nod3_ir47_record.h` produce costruttori,
get/set di campi, controllo dei tipi nominali e dei
campi, funzioni con record e `type()/print()` nominali.
Il collector esplicito segue **record, mappe e liste**
con ricerca transitiva fino a chiusura, poi `HeapFree`.

**Gate N3TIR47 PASS:** PE64 eseguito e output identico a
due General C11 indipendenti, fixture storica N3TIR39
eseguita nel PE64, 10 casi negativi, batch e CLI
byte-identici, GP36 EXE/ZIP congelati integri.
**Regressioni PASS:** mappe N3TIR46, record General
N3TIR39 e quattro eseguibili GP36 byte-identici.
Report `MACRO_A_NATIVE_RECORD_REPORT.md`;
ricevuta `build_general/unified/MACRO_A_NATIVE_RECORD_GATE.json`.

Limiti: massimo 16 funzioni e 4 parametri, 24 campi/record,
32 simboli statici totali (letterali e etichette),
liste 128, mappe 32, GC esplicito conservativo,
writer tagged fino a 64 KiB di codice; i target
storici mantengono il limite di 32 KiB.
Non sono implementati il runtime General completo,
l'hardening PE e il GC automatico.


## Stato aggiornato N3TIR46 — 17 novembre 2026
**GO limitato per mappe native tagged PE64, NOD3 1.0 HOLD.**

Backend `--ir43-native-tagged` ora supporta
`int/num/bool/nil/str/list/map/any`: mappe heap con
chiavi stringa (confronto per contenuto), alias stabili,
`map/get/set/has/len/[]` e contenitori nidificati.
Collector mark/sweep esplicito con chiusura transitiva
attraverso lista e mappa (inclusi chiavi/valori),
utile per stringhe raggiungibili soltanto dai contenitori.
Mappe limitate a **32 coppie**, liste a **128 elementi**;
nessuna ricrescita, GC non automatico.

**Gate N3TIR46 PASS:** PE64 **34.304 byte**,
due eseguibili oracolo General C11 con stesso stdout e status,
70 mappe temporanee, recupero memoria verificato,
cicli/alias/mutazioni verificati, sei negativi.
Batch di compilazione e CLI byte-identici, nessun linker
per emettere l'eseguibile nativo.
Regressioni N3TIR45 liste e N3TIR43 tagged PASS;
GP36 congelato, con quattro PE64 byte-identici,
PASS. Rapporto `MACRO_A_NATIVE_MAP_REPORT.md`.
Ricevuta `build_general/unified/MACRO_A_NATIVE_MAP_GATE.json`.

**Restano fuori:** record nominali PE64, graph, I/O General
completo, strutture heap dinamicamente ridimensionabili,
GC automatico, hardening ASLR/unwind e benchmark indipendenti.


## Stato corrente — N3TIR45: liste PE64 e GC transitivo (17 novembre 2026)
**GO limitato: liste native e stringhe nell'ABI tagged PE64. HOLD NOD3 1.0.**

Backend `--ir43-native-tagged` esteso con liste heap
non mobili, identità stabile, `list/push/get/set/len/[]`,
contenuti arbitrari di tipo scalar/string/list e
garbage collection esplicita **con fase di marcatura
transitiva** su liste annidate/cicliche prima della
liberazione degli oggetti non marcati.
Capienza lista **128 elementi**, senza ricrescita;
il GC conservativo può conservare temporaneamente oggetti
morti, e non è qualificato per carichi molto grandi.

**Gate N3TIR45 PASS:** PE64 **25.088B**, due General C11
oracolo con output concorde; alias, ciclo, nested list,
stringhe vive solo via lista dopo GC, 80 temporanei,
`memory_used` decrescente, sei negativi, batch/CLI
byte-identici. Vecchio limite GP36 di 16 letterali
esplicitamente verificato, GP36 e ZIP congelati immutati.
Regressioni N3TIR44, N3TIR43, N3TIR42 e corpus General
10/10 PASS.

Report: `MACRO_A_NATIVE_LIST_REPORT.md`.
Ricevuta `build_general/unified/MACRO_A_NATIVE_LIST_GATE.json`.
Compilatore `build_general/unified/nod3c_unified.exe`.
Mancano mappe/record/graph nativi, liste dinamiche,
GC automatico, I/O completo, sicurezza PE e benchmark.


## Stato corrente — N3TIR44, 17 novembre 2026
**GO limitato per PE64 tagged scalare/stringhe con GC esplicito.
HOLD per General nativo completo e NOD3 1.0.**

Il nuovo backend `--ir43-native-tagged` supporta
`num/int/bool/nil/str/any`, stringhe heap, concatenazioni,
funzioni, confronti, `len/type/assert` selezionati,
`memory_used()` e `gc()` nativi. ABI NaN-boxed a 64 bit;
collector conservativo mark/sweep sullo stack attivo,
stringhe allocate tramite `HeapAlloc` e liberate con `HeapFree`.
Niente C/linker esterno per generare il PE64 una volta creato
il compilatore NOD3.

**Gate N3TIR44 PASS:** 180 stringhe temporanee,
byte recuperati > 0, memoria contabilizzata diminuita,
riferimenti vivi preservati attraverso chiamate a funzioni,
General-IR e General storico concordi. PE64 da **9.216B**.
**Gate N3TIR43 PASS:** PE64 **16.384B**, 6 negativi.
Script `BUILD_NOD3_TAGGED_PE_WINDOWS.bat` byte-identico al
comando CLI; export IR identifica `pe64-tagged` come target opt-in.
Regressioni N3TIR42, quattro PE64 GP36 identici e General
10/10 tutte PASS.

Limiti: GC conservativo e solo esplicito, attualmente traccia
stringhe (nessun grafo di contenitori), massimo 16 funzioni,
4 parametri, 10 stringhe sorgente, heap 64 MiB, output numerico
limitato. **NOD3 1.0 HOLD.**
Rapporto `MACRO_A_NATIVE_GC_REPORT.md`;
ricevute `build_general/unified/MACRO_A_NATIVE_TAGGED_GATE.json`
e `build_general/unified/MACRO_A_NATIVE_GC_GATE.json`.


## Stato verificato piu' recente — N3TIR42 (17 novembre 2026)
**GO limitato per PE64 numerico diretto IEEE-754. HOLD per General
nativo completo, tagged values/GC, sicurezza e versione NOD3 1.0.**

Implementato `src/nod3_ir42_native_num.h`: emettitore SSE2 dal
body IR comune che scrive PE32+ AMD64 tramite il writer gia' esistente;
no compilatore/linker C richiesto per produrre l'EXE.
`--ir42-native-num` supporta `int/bool/num`, funzioni e ricorsione,
confronti, `if/while`, divisione frazionaria, modulo intero con segno,
trappole per non-finiti, interi non esatti/zero-divisore e numeri
non stampabili nel contratto di sei decimali esatti.
Il PE64 numerico non possiede GC, heap, stringhe, mappe, record o graph.
Gli input non supportati sono rifiutati prima di toccare l'output.

**Gate N3TIR42 principale PASS**: PE64 da **8.192 byte** vs General C11
da **203.264 byte** per la sola fixture, output/exit identici,
8 casi negativi. **Matrice numerica PASS**: sei PE64 diretti contro
sei C11 storici, tutte le esecuzioni confrontate. Script
`BUILD_NOD3_NUMERIC_PE_WINDOWS.bat` verificato: PE byte-identico.
**Regressioni PASS**: N3TIR38, compatibilita' GP36
(quattro PE64 byte-identici) e corpus General 10/10 su C11.

Compilatore `build_general/unified/nod3c_unified.exe`;
rapporti/receipt `MACRO_A_NATIVE_NUMERIC_REPORT.md`,
`build_general/unified/MACRO_A_NATIVE_NUMERIC_GATE.json` e
`build_general/unified/MACRO_A_NUMERIC_MATRIX_GATE.json`.
**Prossima macrofase**: modello tagged/GC PE64, poi estensione
del dominio General e hardening; non confondere la versione 42
numeric-only con la release 1.0.


## Stato corrente — N3TIR41 / General-auto (17 novembre 2026)
**Nuova qualificazione corpus reale: 10/10 esempi General compilati
con backend condiviso, senza fallback; 20 eseguibili C11 compilati ed
eseguiti con output, codici e file SHA-256 concordi tra IR e General
storico.** Gate di copertura e runtime PASS; ricevute
`build_general/unified/MACRO_A_GENERAL_CORPUS_COVERAGE.json` e
`build_general/unified/MACRO_A_GENERAL_CORPUS_RUNTIME_GATE.json`.
**Totale nove gate PASS.** Non prova equivalenza universale né copertura
PE64 tagged; `--general` resta storico.

**GO limitato per graph+GC nel General-IR tagged C11 e routing esplicito. HOLD per intero General, PE64 tagged e release NOD3 1.0.**

Il body IR condiviso include ora i graph numerici importati, valutazione
e `seek`, con metadata schema `N3TIR41-v1` e output compatibile con il
runtime General storico. La generazione del kernel graph riutilizza
`emit_c11_app_stream`, non un secondo interprete. Corretto il bug di
durata delle radici GC: gli argomenti di chiamate a funzioni, builtin e
costruttori rimangono sullo stack registrato anche se la funzione
chiamata esegue `gc()`.

Nuove CLI: `--general-auto` (IR preferito, fallback **esplicitamente
segnalato** quando il lowering non riesce) e `--general-legacy`
(oracolo storico). `--general` resta storico, invariato.
**Sette gate PASS**: graph/GC (203/33/137 op, sei binari C11);
routing (shared IR e fallback con C byte-identico ai rispettivi
percorsi rigorosi); builtin General (407 op, 36 builtin);
record (159 op); dinamico (156 op); quadruplice (308 op);
GP36 (quattro PE64 byte-identici).
Receipt `build_general/unified/MACRO_A_GRAPH_GC_GATE.json`,
`build_general/unified/MACRO_A_AUTO_ROUTING_GATE.json`.
Rapporto `MACRO_A_GRAPH_ROUTING_REPORT.md`.
**Manca** unificazione piena del body parser storico e runtime
`N3GValue`/GC/graph nativo PE64. GP36 e ZIP congelati invariati.
NOD3 1.0 HOLD.


## Stato attivo — Macro A, fase 40 (17 novembre 2026)
**GO limitato per General-IR C11; HOLD per tutto General, PE64 dinamico,
garbage collector nativo e rilascio NOD3 1.0.**
Aggiunta copertura dei 36 builtin pubblici, chiamate fino a 24 argomenti
di builtin e 24 parametri su 32 funzioni nel percorso tagged,
`main` non obbligatoriamente ultimo, `else if`, stampa multipla,
ritorno `nil`, postfix universale e espressioni standalone.
Aumento a 128 stringhe letterali nel solo target General-IR/export;
nel PE64 il limite resta 16 e gli input eccedenti sono rifiutati.
**Gate esteso PASS**: 23 funzioni, 407 operazioni IR, due esecutori
C11 concordi e file/I-O realmente confrontati. Gate record PASS:
159 operazioni; N3TIR38 PASS: 156; quadro comune su 4 target PASS:
308; GP36 PASS con 4 binari nativi byte-identici.
Ricevuta `build_general/unified/MACRO_A_FULL_BUILTIN_GATE.json`;
report `MACRO_A_FULL_BUILTIN_REPORT.md`.
Mancano ancora parser storico `--general` migrato a body IR,
supporto graph nell'IR, PE64 tagged/GC, hardening e benchmark seri.
Le sezioni seguenti sono checkpoint storici.


## Stato attuale — N3TIR39, 17 novembre 2026
**GO limitato per record nominali e radici GC nel General-IR tagged C11. HOLD per General completo e PE64 dinamico.**
La pipeline comune accetta dichiarazioni record, costruttori, campi, mutazioni, record annidati, parametri/ritorni nominali e `root-clear` al confine degli scope e sui salti `break/continue`. Lo storico GP36 rimane intatto.
Gate N3TIR39 PASS: **146 IR op, 13 root-clear**, due record, output identico al General storico, 8 invalidi rifiutati. I tre gate di regressione PASS: **N3TIR38 156 op**, programma N3TIR36 da **308 op** su quattro target, **4 PE64 GP36 byte-identici**.
File: `examples/general_ir/records_and_gc.n3`; ricevuta `build_general/unified/MACRO_A_RECORD_SCOPE_GATE.json`; rapporto `MACRO_A_NOMINAL_RECORD_REPORT.md`.
**Restano da fare:** General storico ancora con body parser separato, altre operazioni General assenti, ABI tagged/GC PE64 non implementati, ASLR/unwind qualificati e release 1.0.


## Stato corrente — N3TIR38 dinamico, 17 novembre 2026
**GO limitato per General-IR dinamico; HOLD per native tagged e per 1.0.**
Lo stesso parser tipizzato/CFG ora abbassa `num`, `nil`, `any`,
`list`, `map`, `list[index]` e `map[key]`, più builtin collection
(`list/map/push/get/set/has/len/str/type/assert`) verso C11 `N3GValue`.
Schema per estensioni: `N3TIR38-v1`, `supported_targets: [general-ir]`.
**Gate dinamico PASS**: 146 op IR, 2 compilazioni/esecuzioni reali
General-IR tagged vs General storico concordi; sette input negativi
respinti; PE64/C11 bounded rifiutano conservando file di destinazione.
Baseline GP36/compiler e ZIP originali invariati. Rapporto
`MACRO_A_DYNAMIC_IR_REPORT.md`, fixture
`examples/general_ir/dynamic_values.n3`, ricevuta
`build_general/unified/MACRO_A_DYNAMIC_IR_GATE.json`.
Restano separati i corpi del parser General storico; nessun GC, list/map,
record o numeri frazionari **nativi PE64**. NOD3 1.0 HOLD.

## Ultimo avanzamento verificato — 17 novembre 2026
**Macro A typed runtime bridge: GO sul sottoinsieme, HOLD sull'intero General.**
Un solo driver `n3ir37_unified_cli` produce PE64 diretto, C11 bounded, C11 tagged
General e JSON dal medesimo body IR/optimizer. `--general-ir` usa il runtime
esistente `N3GValue`, con radici registrate e GC ai safepoint.
Gate quadruplice PASS: 308 op IR, stdout e file identici; 5 invalidi respinti;
prova divisione 7/2 = 3.5 solo nei backend General, e 17.000 concatenazioni
completate con GC General (17001 caratteri), mentre PE nativo termina con 2.
Regressione GP36 PASS, quattro EXE byte-identici; originale e ZIP invariati.
Compiler `build_general/unified/nod3c_unified.exe`, nuovi esempi
`examples/general_ir`, rapporto `MACRO_A_TAGGED_RUNTIME_REPORT.md`.
**Blocco residuo:** `--general` completo usa ancora proprio body parser;
niente tagged/GC nativo, list/map/record native, hardening PE64 o release 1.0.

## Macro A — 17 novembre 2026, stato attivo piu' recente
Nuovo `src/nod3_ir37_control_core.h`, usato **solo** dal compiler di sviluppo:
scope annidati, shadowing, `break`/`continue` nidificati, cortocircuito booleano,
inferenza locale, ritorni/stampa bool, chiamate statement e import alias.
Il programma reale `examples/typed_control/control.n3` (+ helper) ha prodotto 300
op IR e passa l'esecuzione PE64 diretto, C11 IR e General C11, con effetti file
concordi e cinque invalidi respinti. La regressione GP36 ha nuovamente passato
quattro confronti PE64 byte-identici. Build e ricevute in
`build_general/unified`; rapporto `MACRO_A_CONTROL_FLOW_REPORT.md`.
**Macrofase A completa HOLD**, dato che General mantiene un parser/emitter
indipendente per il corpo e non tutti i suoi tipi sono nativi. NOD3 1.0 HOLD.

## Sviluppo separato, dopo GP36 — 17 novembre 2026
Unificato il sottoinsieme GP36 su due emettitori (PE64 diretto e C11) e aggiunto export `N3TIR36-v1`. `build_general/unified/nod3c_unified.exe` con gate PASS (stringhe, ricorsione, file, stdin, budget, una fixture condivisa con General C11). Per quattro fixture il PE64 nuovo e' byte-identico al GP36 originale; GP36 e ZIP non modificati. Macro A completa HOLD: General utilizza ancora un parser del corpo separato. Rapporto: `MACRO_A_IMPLEMENTATION.md`. Prossima priorita': lowering di General in un IR semantico unico e runtime dinamico, non microottimizzazioni.

17 novembre 2026; workspace Windows D:\PROJECTS\NOD3_GP22_WIN.

GP36 aggiunge valori stringa nativi stabili fino a fine processo, tramite allocazioni HeapAlloc indipendenti per ogni lettura e concatenazione, e consente parametri/ritorni str da funzioni. Rimangono il parser General, N3TIR-body-v2, GP32 liveness, GP33 RAX cache, GP34 binary state e GP35 text I/O.

Gate integrato PASS: 150 concatenazioni dallo stesso sito senza sovrascrittura degli snapshot, letture dello stesso callsite che preservano entrambe le versioni, parametri/ritorni str, budget nominale 64 MiB esaurito con errore 2, compilazione GP35 precedente byte-identica. Compiler GP36 470528 byte, EXE principale 5120 byte alla verifica.

Il compilatore richiede MSVC per il bootstrap; il PE target viene generato direttamente, senza compilatore C o linker esterno.

Limiti: HeapAlloc senza HeapFree/GC, massimo 32767 byte per singola stringa generata, budget nominale 64 MiB per processo, I/O limitato, niente list/map native o runtime General completo. PE senza ASLR/relocs/unwind qualificati; no Linux ELF64; code buffer 32 KiB; no leadership prestazionale su C.

Rapporto: GP36_RELEASE_REPORT.md. NOD3 1.0 HOLD.
