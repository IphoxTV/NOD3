# NOD3 1.0 — piano di prodotto e gate di rilascio

## Stato di rilascio corrente R4.2 — 20 novembre 2026

**GO limitato per preview privata Windows x64. NOD3 stabile 1.0 = NO-GO.**

| Gate | Stato | Evidenza |
| --- | --- | --- |
| Nomi UTF-8 non ASCII in IR79 con API WinAPI-A | PASS fail-closed, non Unicode supportato | 3 filename reali, `invalid_path` per `try_*`, no nomi sbagliati, file originali intatti |
| Contenuti UTF-8 e I/O a 32KiB | PASS limitato | roundtrip atomico byte-correct, 32.768 accettati, 32.769→`too_large`, NUL→`binary_unsupported` |
| Retrocompatibilità IR43/GP36 | PASS | binario IR43 storico byte-identico, GP36 EXE/ZIP hash invariati |
| Compiler Release dalla revisione sorgente corrente | PASS | CMake/MSVC x64, candidato indipendente verificato, copia di rollback disponibile |
| Corpus General 10/10 e ABI/IR79 regression | PASS selettivo | 10 app dual C11; 8 PE corrotti rifiutati; 26 unwind + 60 INT3 reali; OOM con exit2 |
| ZIP portabile privata R4.2 | PASS ristretto | ZIP deterministica estratta, compilatore + IR76/IR79 + guard eseguiti con PATH senza MSVC |
| Matrice di accettazione R4.2 | PASS 14 ricevute | stesso SHA del compiler, sorgenti confrontati, storico preservato |
| API wide WinAPI-W per Unicode filename | **NO-GO** | IR79 deve ancora rifiutare i path non ASCII |
| Native I/O >32KiB e resilience su filesystem ostile | **NO-GO** | limiti attuali documentati; nessuna nuova qualifica |
| Full Win64 ABI/SEH e completezza GC roots | **NO-GO** | siti campionati, non copertura universale |
| Windows pulito, General C11 GCC/Clang Linux/macOS stesso codice | **NO-GO** | test non eseguiti |
| API/versioning/licenza e benchmark di prodotto | **NO-GO** | nessun contratto stabile pubblico |

**Compilatore SHA-256:** `cef7c53f4c390c1f9c40995273ab4461ab1cfc64e224a8727c7b5b171f5f8c13`. **ZIP R4.2:** `build_general/release/NOD3_R4_2_NATIVE_PREVIEW_WIN64.zip`, SHA-256 `8faccd18e4df40a503ef7de4dad43c3216e481b9effd77864f52caa126718370`.

**Fonte di verità:** `MACRO_A_R42_UNICODE_FILE_IO_REPORT.md` e `build_general/unified/NOD3_R42_RELEASE_READINESS_MATRIX.json`. Non usare la matrice storica R4.1 per validare il compiler corrente.

---

## Archivio storico — R4.1 e precedenti

## Checkpoint attuale R3.F2 / R3.G3 / R4.1 — 20 novembre 2026

**Decisione:** preview Windows **GO limitato**, **NOD3 1.0 NO-GO**.

| Gate | Stato | Evidenza |
| --- | --- | --- |
| R3.E PE64 metadata | PASS ristretto | 54/54 e 55/55 Windows lookup/rebase |
| R3.F e F2 ABI | PASS ristretto | 3 PE validi, 8 PE corrotti rifiutati; 96 unwind frame sintetici e **60 INT3 reali** prologo/epilogo |
| R3.G3 memoria | PASS ristretto | 145 liste vive oltre 45 MB, 12k temporanei; OOM richiesta >64MiB termina con exit2 senza crash |
| IR79 GC+ASLR+unwind | PASS sperimentale | 26/26 lookup; 2 GC, 2 graph e 4 formatter INT3 su siti mirati |
| R4.1 distribuzione | PASS preview | ZIP byte-identica su due build stesso ambiente, estratta, compilatore IR76/IR79 senza MSVC PATH |
| Matrice accettazione | PASS ristretto | 15 ricevute stesso SHA compilatore; `--verify` PASS |
| ABI/SEH su ogni percorso e DIR64 futuro | **NO-GO** | nessuna certificazione su ogni sito/helper |
| GC root all-path e OOM recuperabile | **NO-GO** | exit2 è rifiuto controllato, non recupero in-process |
| I/O Unicode/grandi, filesystem ostile | **NO-GO** | backend native ancora limitato |
| Windows pulito esterno, GCC/Clang Linux e macOS stessa revisione | **NO-GO** | non testati |
| Versione, contratto pubblico, licenza e benchmark | **NO-GO** | non qualificati |

**Pacchetto corrente:** `build_general/release/NOD3_R4_1_NATIVE_PREVIEW_WIN64.zip`, SHA-256 `88c80274c67aa9afc876da34695a84a7f4c140993e548b2cd1b51dc8417dfbf7`.
**Report:** `MACRO_A_R3F2_R3G3_R4_1_REPORT.md`. **Ricevute:** `build_general/unified/NOD3_R4_RELEASE_READINESS_MATRIX.json`.

---

## Archivio checkpoint precedente — R3.G2 / IR79

## Gate corrente R3.G2 / IR79 / R4 — 20 novembre 2026

**Decisione:** **Native Preview Windows GO limitato**; **stable 1.0 NO-GO**.

| Gate di release | Stato | Evidenza |
| --- | --- | --- |
| R3.E metadata dinamici | PASS ristretto | 54/54 e 55/55 Win64 lookup e rebase |
| R3.F integrità PE64 | PASS ristretto | controllo fail-closed emitter; 3 PE legittimi + 8 corrotti |
| R3.G e IR79 insieme ad ASLR+unwind | PASS sperimentale | 26/26 lookup + 2 GC INT3 + 2 graph INT3 + 4 formatter INT3; 88k allocazioni |
| Parità limitata C11 e corpus General | PASS ristretto | IR79 3 casi argv, corpus storico 10/10 |
| R4 preview privata | PASS ristretto | archivio estratto, compilazioni IR76 e IR79 con PATH senza MSVC |
| Matrice di accettazione | PASS ristretto | 11 ricevute sulla stessa SHA del compiler, runner verificato |
| Full Win64 ABI/SEH e future VA DIR64 | **NO-GO** | non qualificati tutti i punti di fault/fixup |
| Tutti i GC root/safepoint, near-budget, fault | **NO-GO** | IR79 rimane opt-in, default non certificato |
| I/O UTF-8/Unicode, grandi e ostili | **NO-GO** | limitazioni native documentate |
| Windows davvero pulito, Linux/macOS stessa revisione | **NO-GO** | prove mancanti |
| Versione, licenza e contratto pubblico | **NO-GO** | non dichiarare stable 1.0 |

Pacchetto attuale: `build_general/release/NOD3_R3G2_NATIVE_PREVIEW_WIN64.zip` SHA-256 `ae0abf3954b7416aca1b2ea34aacc03d7c11c0ad353c9b49a7a5af1987da7a9f`. Rapporto completo `MACRO_A_R3G2_IR79_COMBINED_REPORT.md`; matrice `build_general/unified/NOD3_R4_RELEASE_READINESS_MATRIX.json`.

---

## Archivio storico R3.F/R3.G e precedenti

## Nuovo checkpoint R3.F / R3.G / R4 (20 novembre 2026)

**Decisione:** Preview PE64 Win64 GO LIMITATO; **release NOD3 1.0 NO-GO**.

| Criterio | Stato | Evidenza |
| --- | --- | --- |
| Compiler PE64 diretto e 54/55 unwind metadata | PASS ristretto | R3.E Win64 lookup/rebase |
| Integrità PE64 e fail-closed su metadata | PASS ristretto | 3 immagini reali / 8 PE mutati respinti, controllo emitter |
| Runtime C11/tagged parità storica | PASS ristretto | corpus originale 10/10 |
| Safepoint CFG, GC roots, recursion/graph | PASS ristretto | 3 nuove matrici più 88k/24 frame e mutazione CFG |
| Archivio ZIP e smoke da estrazione | PASS ristretto | ZIP R3.F, 3 CLI run, PATH senza MSVC |
| Evidenza stessa SHA e runner | PASS ristretto | 10 ricevute coerenti, smoke --verify |
| ABI/SEH su ogni percorso e DIR64 | NO-GO | manca qualifica sistematica |
| GC auto con ASLR+unwind e completezza roots | NO-GO | profili separati, limiti delle prove |
| I/O Unicode/grandi, fault ostili | NO-GO | profilo native limitato |
| Reale Windows pulito e Linux/macOS stessa revisione | NO-GO | non eseguiti |
| Versione/API stabile, licenza e benchmark | NO-GO | manca criterio di pubblicazione |

**Pacchetto privato corrente:** `build_general/release/NOD3_R3F_NATIVE_PREVIEW_WIN64.zip`; SHA-256 `c6ec98db4603bb800464826bc0912fe92fc5cda23e656eef155cfe56be7a46d1`.

**Per promuovere 1.0:** chiudere i NO-GO indicati, non soltanto aumentare il numero dei gate PASS. Rapporto `MACRO_A_R3F_R3G_R4_ENGINEERING_REPORT.md`. Matrice `build_general/unified/NOD3_R4_RELEASE_READINESS_MATRIX.json`.

---

## Archivio storico — R3.E e precedenti

**Stato aggiornato al 20 novembre 2026: NO-GO per NOD3 1.0.**  
**Baseline congelata:** GP36 e programmi storici --ir43-native-tagged immutati.

### R3.E — N3TIR78: PE64 con unwind metadata dinamici (GO limitato)

**PASS sul nuovo codice sperimentale**, non rilascio 1.0: immagini .pdata/.xdata fisicamente maggiori di 512 byte. 31 funzioni General + graph + GC + args + 19 formatter COFF producono 54 record; una variante al massimo frontend di 32 funzioni arriva a 55. Il loader Windows realmente rilocato riconosce **54/54 e 55/55 RUNTIME_FUNCTION**, con C11 General runtime parity e corrette sezioni file/virtuali. Un 25° record ora compila, il vecchio IR43 resta limitato a 16 funzioni e la sorgente con 34 funzioni viene rifiutata senza sovrascrivere l'eseguibile.

**Regressioni realmente eseguite PASS:** IR75 ricorsivo, IR76 ASLR+INT3 nello stesso processo, R3.D formatter/GC INT3, IR43 multistampa con doppio C11 e PE byte-identico, General corpus 10/10, GP36 compiler/ZIP frozen. La suite completa dei 132 test non è stata eseguita in un unico run. L'helper del compiler --help ora dichiara fino a 32 funzioni nel profilo unwind.

**NO-GO NOD3 1.0:** il test 54/55 conferma lookup di Windows, non 55 eccezioni reali indipendenti. Restano: root maps auto-GC, full SEH e ABI lungo ogni path, eventuali VA assoluti/fixup DIR64, I/O Unicode/grandi, contratto C11 vs PE64, cold-start della preview Windows e matrice cross-platform della stessa revisione. La versione CLI indica ancora development/1.0 HOLD.

Fonti: MACRO_A_N3TIR78_R3E_DYNAMIC_UNWIND_REPORT.md, NOD3_FULL_PROJECT_AUDIT_2026-11-20.md e ricevuta MACRO_A_R3E_IR78_DYNAMIC_UNWIND_GATE.json.

### Archivio R3.D — N3TIR77 (stato storico, limite 24 ora superato)

### R3.D — N3TIR77: helper runtime unwind qualificati (GO limitato)

**Windows PASS** sul target opt-in `--ir76-native-aslr-unwind`: ora **args(), collector GC esplicito e formatter n63** hanno informazioni unwind compatibili con i loro veri prologhi. Per formatter: codice esistente byte-identico, 19 RUNTIME_FUNCTION provenienti dal COFF originale MSVC, inclusi record di unwind concatenati e fixup RVA. **Eccezioni reali INT3:** 2 nel parser, 2 nel GC, 4 nel formatter (incluso CHAININFO), tutte con ripresa e verifica RtlVirtualUnwind.

Un unico PE64 contenente **General + graph/seek + GC + args + formatter** è **PASS 24/24 record** con RtlLookupFunctionEntry dopo rebase forzato dell'immagine nello stesso processo. Quattro esecuzioni con argomenti e output decimali coincidono con IR43. Il 25° record viene rifiutato preservando l'eseguibile. Corretto anche il precedente test negativo che pretendeva il rifiuto del formatter (ora supportato). Le regressioni IR43 corpus **10/10**, IR75 ricorsivo, IR76 ASLR/graph, dual C11 e GP36 congelato restano PASS.

**Release 1.0 ancora NO-GO:** il limite 24 record è proprio dell'attuale emissione (non di Windows); non sono certificate tutte le posizioni di eccezione, SEH completa e ABI all-path; `.reloc` non contiene fixup DIR64 per futuri VA assoluti. Il GC automatico IR59, I/O grandi Unicode e cold packaging sono aperti.

Rapporto: MACRO_A_N3TIR77_R3D_RUNTIME_HELPERS_REPORT.md. Ricevute: build_general/unified/MACRO_A_R3D_*.json.

### R3.C — N3TIR76: ASLR + unwind nella stessa istanza Windows (GO limitato)

**PASS sul nuovo target opt-in \`--ir76-native-aslr-unwind\`**, senza cambi dei default storici. Il compilatore emette cinque sezioni PE64, directory .reloc, .pdata e .xdata non sovrapposte, metadata per funzioni General e thunk graph. Nel programma di prova 2 funzioni + 2 graph, il loader Windows lo riloca realmente fuori dall'ImageBase su disco, graph/seek funziona, RtlVirtualUnwind qualifica i quattro frame.

**Gate rafforzato PASS:** la sonda legge l'ImageBase dal **file PE originale su disco** (non dall'header già modificato dal loader), occupa l'indirizzo preferito con VirtualAlloc, forza il rebase nella propria istanza e provoca due veri INT3 con operandi RPN vivi sullo stack. Dal CONTEXT Windows reale, RtlVirtualUnwind recupera il chiamante e riprende. Un INT3 reale in funzione General del nuovo IR76 passa. Quattro programmi fuori profilo rifiutati senza sovrascrivere eseguibili esistenti. Regressioni IR43 10/10, IR74 3 rebase, IR75 ricorsione/graph, PE tagged e GP36 invariati.

**NOD3 1.0 NO-GO persistente:** .reloc contiene sole entry ABSOLUTE padding, non fixup generici per VA assolute future; helper formatter, arg parser e auto-GC out-of-line non coperti dalle tabelle unwind e rifiutati; root maps, full SEH, ABI all-path, grandi I/O Unicode e cold-start packaging non qualificati. Non abilitare IR76 di default.

Rapporto MACRO_A_N3TIR76_R3C_ASLR_UNWIND_REPORT.md; ricevute build_general/unified/MACRO_A_R3C_*.json.

### R3.B — N3TIR75: Win64 unwind vero (GO limitato, release NO-GO)

Creato il target sperimentale --ir75-native-unwind, separato da default tagged IR43, ASLR IR74 e GC opt-in IR59. Genera descrittori .pdata/.xdata per ogni funzione General e graph thunk. Prologhi canonici con RBP o R13 stabile; espressioni RPN graph inline nel solo IR75 per evitare routine interne senza descrittore. Fino a 24 funzioni/thunk e frame General <=240 byte.

**Gate Windows PASS:** (1) quattro frame General con RtlVirtualUnwind, (2) quattro funzioni ricorsive con unwind per ciascuna, (3) evaluate+seek graph, (4) **eccezione reale INT3** in funzione General e recupero del CONTEXT Windows, (5) **due eccezioni reali** all'ingresso del corpo graph, (6) **due breakpoint reali** durante il calcolo graph con un operando RPN temporaneo ancora sullo stack, ripresa al chiamante, (7) rifiuti fail-closed, (8) regressioni IR43 corpus 10/10, IR74 tre rebase Windows e GP36/PE storico immutati. Ricevute: build_general/unified/MACRO_A_R3B_*.json.

**NOD3 1.0 resta NO-GO:** questo non qualifica il full stackwalk/SEH, ogni helper e tutti i punti di fault. Blob formatter, args e auto-GC esterni al corpo funzione non hanno ancora UNWIND_INFO e IR75 li rifiuta; non esiste ancora ASLR+unwind nello stesso target. Mancano garanzie complete ABI, root maps, I/O Unicode, cold packaging.

Rapporto MACRO_A_N3TIR75_R3B_WINDOWS_UNWIND_REPORT.md.

### R3.B — N3TIR75: baseline unwind Windows reale (AUDIT PASS, HARDENING NO-GO)

Il gate MACRO_A_R3B_UNWIND_FRAME_AUDIT.test.cjs ha estratto signature x64 dai PE del compiler reale, con registro RVA e frame allocation: **core 2 funzioni**, **graph 1 funzione + 2 thunk**, **graph-ASLR 1 funzione + 2 thunk**. Tutti presentano una directory eccezioni PE64 con RVA e dimensione a zero. Il controllo è intenzionalmente un inventario, non un disassembler completo o una prova di unwind. **NO-GO** per stackwalk, SEH, crash handling e affidabilità della gestione eccezioni: richiede UNWIND_INFO per tutte le entrypoint rilevanti e test vero RtlVirtualUnwind. Ricevuta: build_general/unified/MACRO_A_R3B_UNWIND_FRAME_AUDIT.json.

### R3.A — N3TIR74: ASLR opt-in verificato (GO limitato)

Implementato il target --ir74-native-aslr senza modificarne il default: genera sezione .reloc, DYNAMIC_BASE/HIGH_ENTROPY_VA e conserva .text e .data identiche al PE tagged stabile. **Tre rebase reali** sono stati osservati sul loader Windows, con core, graph/seek, lock/atomic ed output equivalenti. Il **corpus 10/10** risulta PASS in modalità ASLR su exit, stdout SHA-256 e file effects rispetto alla ricevuta dual C11; tutte le nuove immagini hanno .reloc e dichiarano NX, senza dichiarare unwind. Tre errori graph invalidi rifiutati senza sovrascrivere l'EXE. In regressione: vecchio PE tagged byte-identico, GP36/ZIP congelati.

**NO-GO sicurezza/release:** la relocation table contiene soltanto entry ABSOLUTE di padding; l'assenza di VA assoluti nei campioni non è prova completa per ogni istruzione/emitter futuro. Manca la directory eccezioni x64 e non esistono .pdata/.xdata; gestione unwind/SEH/stackwalk non qualificata. GC automatico resta opt-in in una modalità diversa; nessuna promozione implicita. Mancano root maps formalmente complete, input/I/O grandi/Unicode, crash recovery e packaging su Windows pulito.

Ricevute distinte: MACRO_A_R3_IR74_ASLR_LOADER_GATE.json, MACRO_A_R3_IR74_GENERAL_10_RUNTIME_GATE.json e MACRO_A_R3_IR74_FAIL_CLOSED_GATE.json in build_general/unified. Rapporto MACRO_A_N3TIR74_R3A_ASLR_REPORT.md. Prossimo gate R3.B unwind reale: non basta produrre un header .pdata con valori fittizi.



### R2.D — N3TIR73: il corpus storico General è 10/10 in PE64 (GO limitato)

Il motore PE64 ha acquisito supporto numerico `graph` tramite parser/RPN originale, valori IEEE x64, vincoli `prove`, ricerca campionata `seek`, `/?` e `?:`. Le mappe native contengono tutti i nodi e `proofs_ok`/`seek_found`. Kernel condiviso per modulo e modalita', code buffer tagged 128 KiB; oltre 4 graph / 16 nodi / 4 input o seek assi / 64 literal viene emesso errore senza corrompere output EXE.

**Gate Windows PASS:**
- `MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE`: **10/10 EXE PE64 avviati** con exit, SHA-256 stdout e file effects identici al precedente oracolo con due compilatori General C11. I dieci sorgenti originali non sono stati modificati.
- `MACRO_A_R2D_NATIVE_GRAPH_RUNTIME_GATE`: tre programmi `graph_bridge`, `graph_gc_bridge`, `hybrid_program` in parita' sullo stesso oracolo.
- `MACRO_A_R2D_GRAPH_INDEPENDENT_VARIANTS_GATE`: due nuovi graph min1D/max2D con vincoli letterali e variabile-variabile, confrontati contro due **nuovi C11**.
- `MACRO_A_R2D_GRAPH_SAFE_DIV_GATE`: zero, near-threshold, boundary e signed divide con fallback `/?`/`?:` in parita' con due **nuovi C11**.
- `MACRO_A_R2D_GRAPH_NONFINITE_RUNTIME_GATE`: nodo graph con NaN esposto fallisce exit 2 e stesso prefisso stdout come i due C11; stderr dettagliato non ancora in parita'.
- `MACRO_A_R2D_GRAPH_AUTO_GC_STRESS_GATE`: 88.000 allocazioni e mappe graph conservate con `--ir59-native-auto-gc` opt-in, graph riutilizzabile, doppio C11 sul carico ridotto.
- `MACRO_A_R2D_GRAPH_FAIL_CLOSED_GATE`: 17 nodi, 5 input o 5 moduli rifiutati senza sovrascrivere l'EXE.
- Regressione `MACRO_A_R2C_NATIVE_MULTI_PRINT_GATE`: PASS, GP36 e storico PE conservati.

**R2.D GO limitato, non release 1.0:** 10/10 verifica **un corpus specifico**, non certifica tutti i programmi General. `seek` e' un solver campionato che non dimostra ottimo globale; il test con vincoli accoppiati si arresta su candidato subottimale anche in C11. M1 auto-GC default **NO-GO**; M3 PE64 ASLR/reloc/unwind/root maps **NO-GO**; M4 packaging Windows indipendente **NO-GO**. I/O grande/Unicode e diagnostica stacktrace non completi.

Rapporto `MACRO_A_N3TIR73_R2D_NATIVE_GRAPH_REPORT.md`.



### R2.C — N3TIR72: qualificazione nativa del corpus General storico

L'audit sui 10 esempi General **non modificati** ha trovato che il PE64 iniziale accettava **1/10** sorgenti, pur dichiarando 36/36 builtin nominalmente presenti. Implementati `print(a,b,...)` (spazi corretti, un'unica newline, liste/mappe/record/numeri) e `assert(bool,messaggio)` con prima riga diagnostica su stderr.

**Gate Windows PASS:**
- `MACRO_A_R2C_NATIVE_CORPUS_AUDIT.test.cjs`: 7/10 compilazioni PE64 native, 3 rifiuti graph espliciti; compilazione rifiutata non altera l'EXE esistente.
- `MACRO_A_R2C_NATIVE_RUNTIME_SURVEY.test.cjs`: tutte le **7/7** app General compilate in native sono state realmente eseguite; stessi exit 0, SHA256 stdout ed effetti file rispetto alla ricevuta storica dei **due C11**. Quest'ultimo gate usa l'oracolo storico invece di ricompilare tutti gli eseguibili C11 nel medesimo test.
- `MACRO_A_R2C_NATIVE_MULTI_PRINT_GATE.test.cjs`: 7 valori di tipi diversi, esponente, `-0`, lista/mappa/record, output vuoto/singolo, confronto nuovo con due C11, GP36 e PE storico invariati.
- `MACRO_A_R2C_NATIVE_ASSERT_MESSAGE_GATE.test.cjs`: assert falso con messaggio visibile su stderr, exit 2, prima riga concorde con due C11, `assert(true, any)` non forza conversione del messaggio.

**M2 Full General PE64 rimane NO-GO:** `graph_bridge`, `graph_gc_bridge`, `hybrid_program` dipendono dal runtime graph attualmente solo C11. `assert` nativo non emette stacktrace dinamico; `print(x)` conserva limiti storici; il nuovo multi-print ha costo di stringhe temporanee da qualificare. M1 auto-GC default, M3 sicurezza PE64/GC e M4 packaging restano NO-GO. **36/36 builtin non dimostra interoperabilita' Full General.**

Rapporto `MACRO_A_N3TIR72_R2C_GENERAL_CORPUS_REPORT.md`.


### R2.B4 — N3TIR70–71: lock e scrittura atomica PE64 (GO limitato)

La whitelist native tagged comprende nominalmente **36/36 builtin General**: `try_claim_file_lock` acquisisce un handle `CreateFileA` esclusivo con attesa misurata 0..5000 ms e una sola acquisizione per processo; `try_write_text_atomic` usa un temporaneo privato in stessa directory (`CREATE_NEW`, 64 tentativi), scrive+verifica, `FlushFileBuffers`, chiude e soltanto poi sostituisce tramite `MoveFileExA` con replace+write-through. Errori attesi: mappa `ok/value/error`.

**Gate Windows R2.B4 PASS:**
- Unico lock per processo, file conservato e due C11 concordi.
- Proprietario Windows vivo e **tre concorrenti** (native + 2 C11) tutti bloccati; lock acquisito dopo uscita del proprietario.
- Timeout negativi, frazionari, >5000 ms e path invalido, attesa reale 50 ms, due C11.
- Atomic write reali, due C11 concordi, file precedente e temporanei verificati su successi/errori.
- **Otto scrittori concorrenti** senza byte mescolati; **64/64 temporanei preesistenti** mantenuti intatti e nessuna sostituzione in caso di esaurimento; destinazione bloccata e `replace_failed` con file precedente integro; commit riuscito dopo rilascio.
- Le mappe `lock` e `atomic` restano corrette dopo **88000 allocazioni auto-GC opt-in**, e due C11 sono in parita' sul carico ridotto.
- Correzione collisione degli **ID di rilocazione** `F35_LITERAL`/newline, con check di disgiunzione statico nel compilatore, GP36/ZIP e PE tagged storico preservati.

**NO-GO persistenti:** 36/36 non implica parita' Full General; il read nativo rimane limitato a 32 KiB, gli I/O sono ANSI e il pathname atomic max239 byte. Non provata durabilita' fisica post power-loss, possibilita' di temp orfani se crash/cleanup fallisce, nessuna serializzazione automatica per transazioni read-modify-write. M1 default auto-GC NO-GO; M2 corpus General PE64 10/10/graph NO-GO; M3 ASLR/unwind/root maps NO-GO; M4 distribuzione standalone NO-GO.

Rapporto `MACRO_A_N3TIR71_R2B4_ATOMIC_LOCK_REPORT.md`.


### R2.B3 — N3TIR66–69: input/ambiente nativi PE64 (GO limitato)

Quattro ulteriori builtin General implementati: `try_parse_int`, `read_stdin`, `env`, `args`. `read_stdin` arriva al limite General di 1 MiB con letture a blocchi e controllo overflow, `try_parse_int` ritorna una mappa rigorosa (interi sicuri ±2^53−1). `env` distingue valori presenti, mancanti e vuoti. `args` costruisce liste managed da `GetCommandLineA` con parser di quote/backslash; corretto il precedente rischio stack guard page con probing ogni 4096 byte.

**Gate Windows PASS:**
- `try_parse_int`: 13 casi, due C11, signed zero e overflow, nessun import superfluo.
- `read_stdin`: stdin vuoto/UTF-8/EOF ripetuto, 1048576 byte ammessi, 1048577/NUL respinti, due C11.
- `env`: dinamico, presente, stringa vuota, mancante, doppio C11, import condizionale.
- `args`: 7 argv confrontati a MSVC, 7 programmi nativi con due C11, **301 argomenti** multi-segmento e pathname EXE con spazi; 698 byte codice x64 reloc-free.
- Integrazione completa delle quattro API con **88000 allocazioni auto-GC opt-in**, valore heap misurato **3080855 byte** (tetto gate 4 MiB), risultato C11 duale sul carico ridotto, GP36/ZIP e PE tagged storico invariati.

**Whitelist native: 34/36 builtin General.** Mancano `try_write_text_atomic` e `try_claim_file_lock`; il supporto nominale non equivale a parita' completa: persiste max file read 32 KiB, `env/args` ANSI, `print(num)` parziale, graph non nativo e limite env name 259 byte. M1 auto-GC default e M2/3/4 corpus/hardening/package restano NO-GO. Rapporto `MACRO_A_N3TIR69_R2B3_INPUT_ENV_REPORT.md`.


### R2.B2 — N3TIR65: `try_read_text` / `try_write_text` nativi (GO limitato)

I due builtin fallibili ora restituiscono mappe canoniche `{ok,value,error}` in PE64, senza exit per errori file ordinari. `GetLastError` e' importata da KERNEL32 solo per programmi che usano questi builtin. Corretto il path managed: verifica dei byte effettivi e copia con terminatore esplicito nel frame Win64; nessuna lettura oltre la stringa allocata.

**Gate Windows PASS:**
- Roundtrip con errori `not_found` e `open_failed`, mappe e file identici nei due General C11; import condizionale e PE storico invariato.
- 9 casi fallibili di errore/boundary: binary NUL, file mancante, file vuoto, esattamente 32768 byte letti, 32769 byte `too_large`, path invalido, recupero dopo errore e compilazione errata che non sovrascrive l'EXE; C11 duale sul binario.
- Tre mappe annidate in lista preservate dopo **88000 allocazioni** con GC opt-in; carico ridotto in parita' con i due C11, incluso il file scritto.
- Vicino al budget heap di 64 MiB `try_read_text` restituisce `memory_budget` senza exit e lascia intatto il file.
- Regressioni R2.B1, matematica N3TIR63 e safepoint CFG N3TIR59 nuovamente PASS.

**30/36 builtin native**. M2 ancora **NO-GO** per i 6 mancanti, letture oltre 32 KiB, pathname Unicode/longpath e non parita' completa. `try_write_text` non e' atomico; manca test approfondito degli errori rarissimi GetFileSize/read/close e la garanzia di memoria su OOM totale. M1 auto-GC default e M3/M4 hardening/package ancora NO-GO.

Rapporto `MACRO_A_N3TIR65_R2B2_TRY_FILE_IO_REPORT.md`.


### R2.B1 — N3TIR64: file I/O WinAPI nativo (GO limitato)

Il PE64 native tagged implementa i quattro builtin General `read_text`, `write_text`, `append_text` e `file_exists`. **Gate Windows PASS:** roundtrip reale con path dinamici e UTF-8 e confronto stdout/file con due C11; 12 casi di errore/capacita' con file 32768 byte letto interamente e 32769 respinto, binary NUL e path invalidi; file restituito da 24 frame ricorsivi conservato durante 88000 allocazioni auto-GC opt-in; percorso letterale di GP35 storico, native tagged e entrambi i C11 con side effects identici.

**28/36 builtin nella whitelist native**. M2 NON PASS: il read native e' limitato a 32 KiB contro i 4 MiB di General C11; percorsi `CreateFileA` ANSI di massimo 259 byte, scritture non atomiche; le 8 funzioni fallibili/ingresso/ambiente sono assenti. Completamento di graph, print(num), corpus native 10/10 e hardening PE restano NO-GO; auto-GC default ancora non qualificato. Rapporto `MACRO_A_N3TIR64_R2B1_NATIVE_FILE_IO_REPORT.md`.


### R2.A3 — N3TIR63: str(value) e formatter a 15 cifre (GO limitato)

Il PE64 native tagged offre `str(value)` per numeri, stringhe, bool, nil, liste, mappe, record e `any`. Le rappresentazioni numeriche usano algoritmo razionale esatto che produce output come C11 `%.15g` e viene inserito nell'EXE come blob x64 senza chiamate al CRT. **Gate reali PASS:** 20.016 campioni C11, 100.000 campioni eseguiti direttamente dal blob x64 con 0 mismatch, 22 conversioni su PE64 concordi con due General C11, fail-closed su errore di compilazione, compatibilita' GP36/PE storico, 88.000 allocazioni auto-GC con stringhe vive.

**24/36 builtin General nella whitelist nativa**. Gli altri 12 sono I/O/ambiente. `print(num)` NON e' stato ancora aggiornato al formatter `%.15g`; graph, corpus 10/10 PE64 e hardening restano aperti. M2 ancora NO-GO e M1 non qualifica GC automatico default. Rapporto `MACRO_A_N3TIR63_R2A3_EXACT_STR_REPORT.md`.


### R2.A2 — N3TIR62: split/join nativi PE64 (GO limitato)

`split(str,delimiter)` e `join(list,separator)` sono stati implementati e verificati su Windows con liste segmentate del runtime N3TIR49 e stringhe GC-managed. Sono PASS: 301 campi, campi vuoti, due backend General C11, controlli runtime/statici, input UTF-8 e 88.000 allocazioni con auto-GC opt-in; 32.768 byte di output ammessi, 65.536 rifiutati con exit 2. I gate hanno preservato GP36/ZIP e il PE tagged integrato storico.

**Whitelist attuale: 23/36 builtin General.** `str(value)` non e' abilitato: richiede conversione numerica generale `%.15g` e non e' corretto riutilizzare un formatter con dominio ristretto. Ancora NO-GO M2: I/O, graph, corpus General 10/10 PE64 e hardening; NO-GO M1 per GC automatico default. Rapporto `MACRO_A_N3TIR62_R2A2_SPLIT_JOIN_REPORT.md`.


### R2.A — N3TIR61: nuovi builtin native General (GO limitato)

Il PE64 tagged native implementa **21/36 builtin General** dopo 7 nuovi: `sqrt`, `abs`, `floor`, `ceil`, `lower`, `contains`, `slice`. Tutte le nuove funzioni sono state compilate ed eseguite in PE64, confrontate con due backend General C11, sottoposte a negativi runtime/compilazione e regressioni GP36. Le stringhe create da `lower/slice` sopravvivono alla raccolta automatica sperimentale in un carico da 88.000 liste.

**Vincoli:** max stringa native 32 KiB, formatter numerico non generale, 15 builtin non ancora portati, I/O/graph assenti, PE hardening e safepoint macchina incompleti. Non dichiarare M2 PASS. Rapporto `MACRO_A_N3TIR61_R2A_MATH_STRINGS_REPORT.md`.


### Aggiornamento R1.2 / N3TIR60 — GO limitato, M1 ancora NO-GO

Sono stati integrati nel solo `--ir59-native-auto-gc`: verifica post-GP32 dell'arita' minima per opcode, rifiuto dei percorsi con fallthrough e soglia di raccolta anticipata quando diminuisce il budget disponibile. Gate Windows PASS: IR avversario respinto e destinazione preservata; 88.000 allocazioni senza GC esplicito, parita' con due General C11, 24 frame ricorsivi, 1.250.000 elementi vivi in liste segmentate. Tagged storico byte-identico nelle regressioni; GP36 e ZIP congelati.

**Non qualificati:** carico 7,4 milioni di elementi (timeout 33 s); A/B della soglia 8 MiB (nessun vantaggio affidabile, successivo timeout di compilazione). Il test A/B e' SKIP, non PASS. Mancano prova delle radici machine-level, intervallo di allocazioni massimo fra safepoint, OOM/fault injection sistematico, hardening PE e General nativo completo. **NO-GO per abilitare l'auto-GC come default.**

Rapporto e checklist: `MACRO_A_N3TIR60_R12_SAFETY_REPORT.md`.


## Obiettivo di lungo periodo

Fornire un linguaggio NOD3 che generi eseguibili Windows x64 nativi,
autonomi e utilizzabili senza runtime C installato né linker esterno,
con comportamento definito, memoria gestita e toolchain verificabile.
Separare rigorosamente:

1. **GP36**: release storica congelata, non modificarla.
2. **General C11**: riferimento semantico e corpus di regressione.
3. **Native tagged PE64**: percorso di convergenza del prodotto 1.0.

Una funzionalità è **completata** solo se: implementata,
compilata nel PE64, realmente eseguita, confrontata con il General
C11 dove applicabile, verificata sui fallimenti, e conservata in
una regressione automatizzata. Un singolo test positivo non è GO.

## Gate M0 — convergenza minima del linguaggio — PASS limitato

La baseline N3TIR55 copre: numeri finiti nel dominio nativo,
interi e booleani, nil, stringhe, liste/mappe espandibili,
record nominali, identità, funzioni e controlli, allocazione
tracciata con GC esplicito; `keys(map)`, `range(start,end)`
e stampa delle collezioni. Prova integrata, due C11 indipendenti,
negative tests e GP36 congelato: **PASS**.

**Non** equiparare M0 alla parità completa con General. L'IR e
i limiti di risorse del PE tagged restano un sottoinsieme.

## Gate M1 — runtime e gestione memoria — NO-GO

**N3TIR59 — progresso sperimentale qualificato (18 novembre 2026).**
Il nuovo target opt-in `--ir59-native-auto-gc` attiva una raccolta
automatica soltanto nei label con stack di valutazione vuoto,
certificati dal parser e verificati da un'analisi CFG
**post-ottimizzazione**. Il frontend non marca le giunzioni `and/or`
con operandi vivi. Gli slot locali vengono inizializzati a nil.
Trigger iniziale 1 MiB, poi 2 MiB sopra la memoria usata dopo GC.

**Gate reali PASS:** 88.000 liste senza chiamate esplicite a
`gc()`: il vecchio tagged esaurisce 64 MiB (exit 2),
l'opt-in termina con successo, preservando record/mappe/liste
e un temporaneo di chiamata annidata. Due General C11 producono
output identici sul carico ridotto. Un compilatore isolato con
etichetta booleana volutamente segnata come sicura viene
**respinto dal verificatore** senza sovrascrivere il PE esistente.
Il vecchio tagged è byte-identico e GP36 è invariato.

**Stato:** GO per il prototipo opt-in, **NO-GO per abilitarlo
come default o considerarlo collector completo**: nessun
GC durante allocazione e nessuna prova formale di completezza
delle radici machine-level su ogni CFG/opcode. Sorgente ed
evidenze: `MACRO_A_N3TIR59_AUTO_GC_REPORT.md`.

**Progressi N3TIR56/57 (18 novembre 2026): GO parziale, M1 non concluso.**
Il collector PE64 visita ogni contenitore al massimo una volta
per raccolta, poi usa una tabella temporanea di puntatori esatti
per 4.096–262.144 allocazioni, con capacità proporzionata e
fallback lineare quando non disponibile. I confronti A/B usano
due compilatori isolati; provati 769 oggetti ciclici,
10.000 temporanei, 12 cicli con 6.000 iterazioni ciascuno,
270.000 allocazioni con fallback e saturazione dei 64 MiB
terminata con exit 2. Parità con due General C11 e GP36
immutato. Fonte: `MACRO_A_N3TIR56_57_GC_REPORT.md`.

**Blocco principale:** non esistono ancora stack map e radici
precise degli oggetti temporanei in costruzione; il GC
**non è automatico**. La tabella temporanea usa fino a
4 MiB di memoria di processo non contabilizzata da
`memory_used()`. L'analisi prestazionale è wall-clock,
non latenza CPU GC isolata. Questi limiti impediscono GO M1.

**Esperimento N3TIR58: NO-GO.** La scansione indicizzata delle
radici dello stack è stata esclusa dal codice definitivo:
la parità funzionale è stata confermata, ma i tempi A/B non hanno
mostrato benefici riproducibili. Resta qualificato il lookup
indicizzato N3TIR57 per i riferimenti figli. Decisione:
`MACRO_A_NATIVE_GC_ROOT_DECISION.json`.

**Priorità residua:** radici complete ai safepoint, poi raccolta
automatica verificata e prestazioni/stress su carichi grandi.

Criteri GO:
- Ottenere profili e benchmark riproducibili su 1k, 10k, 100k
  oggetti, separando tempo di compilazione, processo e GC.
- Migliorare la ricerca dei destinatari nella marcatura con un
  indice per indirizzo/oggetto, senza usare una seconda ownership
  graph né introdurre dipendenze esterne al programma.
- GC automatico **solo in safepoint con radici complete e stabili**;
  mai durante `HeapAlloc` di un oggetto in costruzione.
- Testare GC fra chiamate, dopo blocchi, su cicli, alias e
  contenitori multi-segmento, confrontando `memory_used()` e output
  con i backend General sui programmi comuni.
- Stabilire budget/policy quando l'heap resta quasi pieno e il GC
  non libera abbastanza; errore chiaro anziché corruzione o loop.
- Stress 10.000 cicli allocazione/GC con memoria bounded,
  nessuna use-after-free osservata e controlli negativi.
- Verificare la conservatività dello stack e i falsi positivi
  senza chiamarli recupero perfetto.

**NO-GO** se la raccolta è attivabile in mezzo a espressioni non
completamente radicate o se il nuovo indice crea puntatori pendenti.

## Gate M2 — completezza di General — NO-GO

Definire una matrice per ogni builtin General, con:
`supportato/limitato/assente`, contratto input/output,
lato nativo, test positivi, errori e confronto C11.

Obiettivi minimi prima del GO:
- `str`, `split`, `join`, `lower`, `contains`, `slice`
  (UTF-8 byte semantics coerenti con General).
- `sqrt`, `abs`, `floor`, `ceil` e formatter numerico che
  non rifiuti silenziosamente valori validi in General.
- Runtime I/O per `read_text`, `write_text`, `try_* `,
  `append_text`, `read_stdin`, presenza file,
  `args` ed `env` con controlli path e errori Windows reali.
- Graph: scegliere una rappresentazione nativa con semantica,
  memory management e controllo di budget, oppure separare
  esplicitamente un'edizione ridotta dalla 1.0 General; non
  dichiarare parità completa se graph resta escluso.
- Portare **tutti e dieci** i programmi del corpus storico a
  esecuzione **nativa PE64**, mantenendo stdout, exit code e
  effetti su file pari al General. Attualmente il corpus
  10/10 riguarda due backend C11, **non** il PE tagged.
- Rimuovere o documentare come limiti di linguaggio i tetti
  16 funzioni, 4 parametri, 32 letterali, 64 locali e 64 KiB
  di codice, evitando il superamento silenzioso.

**NO-GO** per builtin che differiscono nel risultato, nel tipo,
negli errori o nei side effect senza esplicita scelta di spec.

## Gate M3 — sicurezza e integrità PE64 — NO-GO

- Sezioni PE con permessi minimi (code RX, data RW; nessuna W+X),
  controlli di integrità del formato e nessuna scrittura oltre
  i buffer di generazione. Import table, thunk, entrypoint,
  dimensioni e allineamenti con test di validità.
- Relocazioni base e ASLR (`DYNAMIC_BASE`) funzionanti, non flag
  impostato senza relocation table.
- Stack x64 unwind metadata coerenti con i prologhi generati;
  ABI Win64 preservata su chiamate, ricorsione, GC e I/O.
- NX/DEP e controlli di limite per codice/dati, fallimento
  atomico se la generazione fallisce (nessun PE parziale).
- Fuzzing di input .n3 malformati, profondità, file/path,
  heap exhaustion e fallimenti WinAPI. Nessuna scrittura fuori
  scope; nessun crash non gestito nel compilatore per input.
- Controllare degrado patologico sulle collisioni mappe:
  256 bucket DJB2 è vulnerabile a collisioni avversarie.
  Misurare e ridurre il worst-case prima dell'uso su input esterni.
- Se non è possibile generare una binaria Windows correttamente
  hardenizzata senza toolchain esterne, rendere questo limite
  visibile e scegliere un taglio di release più ristretto.

## Gate M4 — qualità, distribuzione e riproducibilità — NO-GO

- Build pulita da checkout/archivio, prova Windows 11 senza
  compilatori C installati per **compilare programmi .n3**,
  documentando l'eventuale bootstrap per costruire NOD3 stesso.
- Esempi e script di avvio funzionanti, output di errore chiaro,
  opzioni `--help` aggiornate e manuale del linguaggio.
- Test da percorso con spazi e caratteri Unicode; nessun
  hardcode di `D:\PROJECTS` nei binari distribuiti.
- Suite automatica: compiler, General C11, PE native, 10/10
  corpus storico nativo, negativi, heap/GC, Windows I/O,
  sicurezza PE e performance misurate.
- Baseline di benchmark con regressioni, warmup, isolamento
  CPU/processo e soglie dichiarate **prima** delle modifiche.
- Hash SHA-256 degli artefatti, inventario completo dei
  sorgenti, changelog e package 1.0 verificato dopo estrazione.

**NO-GO** se un programma del corpus cambia risultato,
un EXE storico GP36 cambia bytes, il package manca di file,
o un test su sistema pulito fallisce.

## Sequenza suggerita senza microversioni infinite

1. **Macrofase R1 — GC efficiente e safepoints robusti.**
   Profilo → nuova struttura → stress → verifiche A/B.
2. **Macrofase R2 — completa semantica General per Windows.**
   Builtin stringhe e matematici insieme, poi file I/O,
   poi graph, con corpus nativo e oracoli.
3. **Macrofase R3 — PE64 robusto e sicurezza.**
   Writer, ASLR, unwind, crash/fuzzing e import/section audit.
4. **Macrofase R4 — 1.0 release candidate.**
   Full matrix, benchmark, packaging, smoke test su PC pulito,
   verifica ZIP, criteri GO/NO-GO e rilascio.

**Regola di progetto:** un intervento si effettua solo quando
riduce un rischio o chiude una lacuna reale della release.
GP36 resta congelato come oracolo e la 1.0 non viene anticipata
perché la sola demo integrata è riuscita.
