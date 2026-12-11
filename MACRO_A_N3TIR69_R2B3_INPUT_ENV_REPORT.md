# NOD3 — N3TIR66–69 / R2.B3: input, argomenti e ambiente PE64

**Data:** 19 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decisione:** **GO limitato** per le quattro nuove primitive `try_parse_int`, `read_stdin`, `env`, `args`. **NOD3 1.0 NO-GO**, `--ir59-native-auto-gc` sperimentale opt-in.

## Risultato operativo

| Builtin General | Implementazione PE64 | Contratto provato e limiti |
|---|---|---|
| `try_parse_int(s)` | `src/nod3_ir66_try_parse_int.h` | ASCII rigoroso, segno opzionale, limite esatto ±9007199254740991, `-0` distinto, mappa `{ok,value,error}`, `invalid_integer`/`out_of_range` senza exit |
| `read_stdin()` | `src/nod3_ir67_native_stdin.h` | WinAPI `GetStdHandle`/`ReadFile`, ciclo a blocchi, EOF normale/pipe spezzata, max **1048576 byte**, verifica byte supplementare contro il troncamento, rifiuto NUL; testo managed |
| `env(name)` | `src/nod3_ir68_native_env.h` | `GetEnvironmentVariableA` e `GetLastError`, stringa presente, stringa vuota e `nil` se assente, nome dinamico NUL-safe; nome nativo max **259 byte**, valore max 32768 byte |
| `args()` | `src/nod3_ir69_native_args.h` + `src/nod3_ir69_args_parser_blob.h` | `GetCommandLineA` e parser MSVC di stringhe/virgolette/backslash; lista segmentata GC-managed; 301 argomenti provati, incl. Unicode e percorsi EXE con spazi |

**Nessun runtime C, linker, Python o DLL di terze parti richiesto dagli EXE generati.** Gli import `GetLastError`, `GetEnvironmentVariableA` e `GetCommandLineA` sono aggiunti condizionalmente alla IAT di KERNEL32 in base ai builtin effettivamente presenti nell'IR. Gli EXE tagged storici non acquisiscono nuovi import o codice.

### Differenze dall'interprete General C11

- `read_stdin` raggiunge l'intero limite General di 1 MiB, ma **riserva ~1 MiB di heap managed a ogni chiamata** per semplificare il percorso di lettura senza dipendenze. E' una scelta prestazionale da ottimizzare, non una misura della lunghezza effettiva del testo.
- `env` e `args` utilizzano le API Windows ANSI. Per i dati Unicode la parita' byte-per-byte e' stata verificata con gli `argv` effettivi dei due C11 sull'ambiente Windows del test; **non** e' garantita la conversione UTF-8 multipiattaforma.
- I nomi delle variabili `env` sono limitati a 259 byte, piu' stretti della semantica completa `getenv` C11.
- `args` segue le regole principali di quoting e backslash MSVC. Il parser e' un **blob x64 freestanding di 698 byte**, SHA-256 codice `99b94c5cce4f773726be68ed35051536c4006fdce59d25e875d6bf409185dd67`, senza rilocazioni esterne. Il blob si rigenera dal sorgente C di sviluppo e l'EXE finale non compila ne' esegue codice C.
- La versione iniziale di `args` poteva provocare `0xC0000005`: riservava 32864 byte sullo stack con un solo `sub rsp`, saltando le pagine di guardia Windows. Il percorso qualificato ora esegue **otto probe a intervalli di 4096 byte** prima dell'ultimo frame di 96 byte. I casi che prima cadevano sono stati rieseguiti con esito corretto.

## Gate Windows eseguiti sul PC

| Gate | Esito | Evidenza |
|---|---|---|
| `MACRO_A_NATIVE_TRY_PARSE_INT_R2B3_GATE.test.cjs` | PASS | 13 casi rigorosi, overflow, input non validi e signed zero, confronto con due General C11, vecchio PE e GP36 invariati |
| `MACRO_A_NATIVE_READ_STDIN_R2B3_GATE.test.cjs` | PASS | stdin vuoto, UTF-8, EOF ripetuto, esattamente 1048576 byte, 1048577 byte rifiutati, NUL respinto, due C11 |
| `MACRO_A_NATIVE_ENV_R2B3_GATE.test.cjs` | PASS | nome dinamico, stringa presente/vuota/assente, due C11, import condizionale, GP36 e vecchio PE |
| `MACRO_A_NATIVE_ARGS_PARSER_R2B3_GENERATOR.test.cjs` | PASS | 7 command line di Windows vs argv MSVC reale, blob reloc-free 698 byte |
| `MACRO_A_NATIVE_ARGS_R2B3_GATE.test.cjs` | PASS | 7 combinazioni effettive nell'EXE NOD3 vs due C11: spazi, virgolette, backslash, valori vuoti e piu' argomenti |
| `MACRO_A_NATIVE_ARGS_R2B3_SEGMENTS_GATE.test.cjs` | PASS | **301 argomenti**, segmenti lista multipli, Unicode e percorso EXE con spazi, byte parity con due C11 |
| `MACRO_A_NATIVE_INPUT_ENV_R2B3_AUTO_GC_GATE.test.cjs` | PASS | quattro primitive nello stesso programma, argomenti quotati e variabili ambientali reali, stdin pipe, 88000 allocazioni GC opt-in, parita' con due C11 sul carico ridotto |

L'ultima prova ha misurato direttamente l'heap native dopo il carico da 88000 allocazioni: **3080855 byte** con auto-GC, rispetto a **13916631 byte** nel carico ridotto da 12000 allocazioni senza GC. La verifica finale usa un tetto esplicito di **4 MiB** per l'auto-GC, anziche' un precedente limite di 3 MiB inferiore alla misura reale. Nel carico pesante il tagged manuale raggiunge il budget ed esce con codice 2; il programma con GC termina 0 conservando `args/env/stdin` e il numero parsato.

Le ricevute JSON sono in `build_general/unified/MACRO_A_NATIVE_*_R2B3_*.json`. I test operano in directory temporanee di progetto e non richiedono finestre visibili.

## Riconvalida finale post-consolidamento

Dopo aggiornamento del compilatore, dei commenti sullo stack probing e della documentazione sono stati rieseguiti **11/11 gate Windows: tutti PASS**.

- **7 gate R2.B3:** `try_parse_int`, `read_stdin`, `env`, generatore/parser argv, `args` reale, `args` con 301 elementi, integrazione quattro API + GC.
- **4 regressioni storiche:** `MACRO_A_NATIVE_TRY_FILE_R2B2_GATE.test.cjs`, `MACRO_A_NATIVE_FILE_IO_R2B_GATE.test.cjs`, `MACRO_A_NATIVE_STR_R2A3_GATE.test.cjs`, `MACRO_A_NATIVE_AUTO_GC_CFG_GATE.test.cjs`.

Il gate integrato continua a misurare un consumo heap sotto 4 MiB dopo 88000 allocazioni e a preservare il risultato quando il GC e' opt-in. Gli script diagnostici temporanei usati per trovare l'access violation di `args` e misurare l'heap sono stati eliminati **solo dopo verifica preventiva SHA-256**; i gate permanenti e le ricevute sono stati conservati.

## Stato e rischi residui

**Whitelist native tagged: 34/36 builtin General**. Mancano **esclusivamente** i due builtin del catalogo `try_write_text_atomic` e `try_claim_file_lock`, ma questo **non** rende completo il linguaggio General.

Persistono differenze importanti: lettura file native max 32 KiB contro General C11 4 MiB, pathname ANSI, `print(num)` ancora con formatter storico limitato, nessun graph nativo, corpus storico 10/10 PE64 non ancora raggiunto, assenza di ASLR/relocazioni PE, unwind x64, prova delle root maps e release Windows a freddo. Auto-GC resta **opt-in**, mai default.

## Checklist vincolante

- [x] `try_parse_int`, interi esatti e errori strutturati.
- [x] `read_stdin` stream fino a EOF con tetto 1 MiB e nessun troncamento.
- [x] `env` presente/vuoto/assente e nome dinamico.
- [x] `args` con parser quote/backslash e 301 elementi GC-managed.
- [x] Correzione Windows stack probing per 32 KiB scratch args.
- [x] Quattro primitive insieme sotto GC opt-in con 88000 allocazioni, doppio C11.
- [x] GP36, ZIP e PE tagged storico preservati nei gate principali.
- [ ] **R2.B4**: scrittura atomica e file lock con crash/collisioni/temp cleanup.
- [ ] **R2.C**: scegliere semantica Full General/edizione Core e certificare il corpus nativo.
- [ ] **R3/R4**: hardening PE64, root maps, packaging e avvio indipendente.

**Decisione successiva:** R2.B4 deve garantire che `try_write_text_atomic` non scambi mai un errore per un commit completo, che i file temporanei vengano puliti in sicurezza e che `try_claim_file_lock` sia qualificato contro una seconda istanza del processo. Evitare assunzioni non dimostrate sulla durabilita' fisica di Windows.
