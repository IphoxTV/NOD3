# NOD3 — historical README archive

> Archived 2026-12-13. This is the pre-adoption README: a chronological
> checkpoint log (newest first, November 2026 previews at the top). It is
> kept verbatim below for provenance; statements in it describe the
> revision of their date, not the current one. For the current entry
> point see `README.md`; for current ceilings/divergences `TARGETS.md`;
> for zone coverage `COVERAGE.md`.

---

# NOD3 — Compilatore General C11 + Native PE64 (Windows AMD64)

## Preview Windows R4.2 — contratto attuale (20 novembre 2026)

**NOD3 è un compilatore CLI reale; questa è una preview privata Windows x64, non una release 1.0.** La correzione R4.2 impedisce ai programmi IR79 di usare filename Unicode UTF-8 con API Windows ANSI: i path con byte non ASCII sono rifiutati prima dell'I/O, evitando file con nomi sbagliati. Il comportamento del vecchio IR43 non cambia, e con `CreateFileA` può ancora creare filename alterati: non usarlo con nomi non ASCII.

**Distinzione fondamentale:** filename Unicode **non supportati** in IR79 (errore `invalid_path` sulle operazioni fallibili), ma **contenuti di testo UTF-8 sì**, usando nomi ASCII. Lettura nativa limitata a 32.768 byte; 32.769 rifiutati con `too_large`. Errore su NUL incorporato: `binary_unsupported`. Non estendere questo contratto al backend General C11, che ha limiti e comportamento propri.

**Distribuzione privata:** `build_general/release/NOD3_R4_2_NATIVE_PREVIEW_WIN64.zip` (330.894 byte, SHA-256 `8faccd18e4df40a503ef7de4dad43c3216e481b9effd77864f52caa126718370`). Compiler MSVC Release costruito dai sorgenti correnti SHA-256 `cef7c53f4c390c1f9c40995273ab4461ab1cfc64e224a8727c7b5b171f5f8c13`; build verificata e archivio estratto, compilatore e programmi eseguiti senza MSVC nel PATH.

**Accettazione:** `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat --verify` controlla 14 ricevute correnti; `--quick` ne ripete concretamente i gate principali; default e `--deep` eseguono un percorso più ampio. Report `MACRO_A_R42_UNICODE_FILE_IO_REPORT.md`. GP36/IR43 storici preservati. **1.0 NO-GO**: WinAPI-W Unicode, file >32KiB, full ABI/GC safety, Windows pulito, Linux/macOS C11 stessa revisione, licenza/versione/contratto pubblico ancora aperti.

---

## Archivio storico — R4.1 e precedenti

## Preview corrente R4.1 — Windows AMD64 (20 novembre 2026)

**NOD3 è un vero compilatore CLI nativo; la preview privata Windows è GO limitato, la 1.0 stable resta NO-GO.** Target `--ir79-native-auto-gc-aslr-unwind` sperimentale e opt-in: auto-GC a safepoint, ASLR e unwind. General C11 resta il percorso più portabile, ma non è automaticamente identico al sottoinsieme PE64.

**Nuovi gate:** 96/96 unwind su frame simulati di 32 funzioni e 60/60 INT3 reali nei prologhi/epiloghi su quattro classi di frame; test auto-GC con oltre 45 MB di dati trattenuti e OOM oltre 64 MiB con rifiuto controllato. **15/15 ricevute** di accettazione coerenti con la stessa SHA del compilatore.

**ZIP portabile:** `build_general/release/NOD3_R4_1_NATIVE_PREVIEW_WIN64.zip`, 329.353 byte, SHA-256 `88c80274c67aa9afc876da34695a84a7f4c140993e548b2cd1b51dc8417dfbf7`. Confronto byte-identico su due generazioni nello stesso ambiente Node/zlib, estrazione/compilazione/esecuzione IR76 e IR79 verificati senza MSVC nel PATH.

Per verificare i risultati registrati: `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat --verify`. Per rieseguire i gate selezionati: `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat`. Per dettagli e limiti: `MACRO_A_R3F2_R3G3_R4_1_REPORT.md`.

**Non ancora certificati:** full SEH/ABI, root maps universali, recupero OOM dentro il programma, fixup DIR64, I/O Unicode/grandi, esecuzione su Windows indipendente pulito, GCC/Clang Linux e macOS sulla stessa revisione, release/versione/licenza pubblica.

---

## Archivio del checkpoint IR79 precedente

## Preview corrente IR79 — R3.G2 / R4 (20 novembre 2026)

**Nuovo target Windows opt-in:** `--ir79-native-auto-gc-aslr-unwind` combina GC automatico a safepoint verificati, ASLR e metadata unwind Win64 nello stesso PE64. **GO sperimentale ristretto**, non modalità predefinita, NOD3 1.0 NO-GO.

**Verifiche reali:** 88k allocazioni in programmi ricorsivi, booleani e graph; 26/26 metadata riconosciuti da Windows dopo rebase; eccezioni INT3 reali nel GC (2), graph (2) e formatter (4); confronto C11 ridotto (3 casi), rifiuto senza overwrite. R3.E 54/55, R3.F PE integrity e regressioni storiche restano PASS.

**ZIP privata:** `build_general/release/NOD3_R3G2_NATIVE_PREVIEW_WIN64.zip`. Include compiler, esempio General+graph e nuovo esempio auto-GC. Verificata l'esecuzione dopo estrazione con PATH privo di MSVC; test su Windows pulito non eseguito.

**Accettazione:** `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat` oppure `--verify` per controllare soltanto le 11 ricevute correnti. Rapporto `MACRO_A_R3G2_IR79_COMBINED_REPORT.md`. Restano da qualificare full ABI/SEH, ogni safepoint/GC root, Unicode/I/O grandi, Windows pulito, portabilità Linux/macOS della revisione attuale, licenza/versione pubblica.

---

## Archivio: stato precedente R3.F/R3.G/R4

## Stato operativo più recente — Preview Windows R3.F/R3.G/R4 (20 novembre 2026)

**GO limitato per la preview nativa, NOD3 1.0 ancora NO-GO.** Il compilatore e gli EXE generati sono programmi Windows AMD64 nativi, senza runtime web. Il frontend General C11 rimane il percorso più portabile, non semanticamente identico al sottoinsieme PE64.

**Nuovo:** controllo fail-closed dei record unwind nell'emitter; validatore PE64 con 3 profili PASS e 8 PE corrotti rifiutati; tre nuovi scenari GC con riferimenti vivi PASS; ZIP privata estratta e usata per compilare/eseguire senza toolchain nel PATH. I gate chiave sono raccolti in una matrice di **10 ricevute sul medesimo compilatore**.

**Preview sul PC:** `build_general/release/NOD3_R3F_NATIVE_PREVIEW_WIN64.zip`.
**Esecuzione gate:** `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat` (intera selezione), oppure `--verify` (sole ricevute).
**Rapporto:** `MACRO_A_R3F_R3G_R4_ENGINEERING_REPORT.md`.
**Rischi:** nessuna qualifica completa ABI/SEH, DIR64, auto-GC con unwind, Unicode, cold Windows esterno, Linux/macOS sulla revisione attuale. Distribuzione pubblica/licenza e stable 1.0 non approvate.

---

## Checkpoint storico precedente — R3.E / N3TIR78

## Stato corrente — R3.E / N3TIR78 (20 novembre 2026)

**Il progetto è un vero compilatore CLI. Nuovo target PE64 con unwind metadata dinamici: GO limitato. NOD3 1.0 NO-GO.**

Il target Windows opt-in --ir76-native-aslr-unwind genera eseguibili PE64 con cinque sezioni (.text, .data, .reloc, .pdata, .xdata), funzioni typed, graph/seek, gc() esplicito, args() e formatter numerico. R3.E ha eliminato il limite precedente di 24 RUNTIME_FUNCTION e la dimensione raw fissa di 512 byte: la generazione dimensiona ora .pdata/.xdata secondo i record reali.

**Windows PASS:** 54/54 metadata (31 funzioni e helper) e 55/55 metadata (32 funzioni, massimo frontend typed) riconosciuti da RtlLookupFunctionEntry dopo rebase vero. Nel caso da 54: .pdata 648 byte utili/1024 raw, .xdata 1048 byte utili/1536 raw. Quattro run equivalenti al C11 General. Il 25° metadata è ora supportato; oltre 32 funzioni il frontend rifiuta la sorgente senza alterare l'EXE. GP36 e IR43 storici invariati. Anche i gate di ricorsione, graph, GC e formatter con breakpoint reali sono PASS.

**Due linee da non confondere:**
- General C11: strada già disponibile per produrre un programma C compilabile con GCC/Clang/MSVC, per la portabilità del linguaggio.
- PE64 nativo: compila direttamente l'eseguibile Windows, senza toolchain C richiesta all'utente che lo esegue, ma con limiti specifici (frontend typed massimo 32 funzioni, IR43 storico 16, graph bounded, file ANSI 32KiB e protezioni runtime ancora da completare).

Esempio Windows documentato e verificato:

    cd /d D:\PROJECTS\NOD3_GP22_WIN
    build_general\unified\nod3c_unified.exe --ir76-native-aslr-unwind examples\general_ir\ir77_formatter_unwind.n3 build_general\unified\formatter_preview.exe
    build_general\unified\formatter_preview.exe

**Ancora NO-GO per stable 1.0:** CLI --version in sviluppo, target native non Full General C11, GC automatico e SEH/ABI/reloc non qualificati in ogni path, letture Unicode e I/O estesi incompleti, nessun ZIP IR78 con cold-start Windows dimostrato. Una prova di lookup per 55 frame non dimostra 55 eccezioni reali: queste sono verificate soltanto su percorsi specifici.

Report attuali: MACRO_A_N3TIR78_R3E_DYNAMIC_UNWIND_REPORT.md, NOD3_FULL_PROJECT_AUDIT_2026-11-20.md, PROJECT_CURRENT_STATUS.md. La roadmap corrente è ROADMAP_NOD3_POST_GP36.md.

---

## Cronologia (seguono stati storici superati)

## Stato corrente — R3.D / N3TIR77 (20 novembre 2026)

**Helper runtime con unwind Windows x64 verificato su vere eccezioni; NOD3 1.0 resta NO-GO.**

Il comando sperimentale `--ir76-native-aslr-unwind` ora supporta anche i tre helper critici: `args()`, `gc()` esplicito e formatter decimale (`str(num)`). Il PE64 contiene `.text/.data/.reloc/.pdata/.xdata`, con metadati dedicati alle funzioni General, ai thunk graph, al parser, al collector e alle 19 routine/regioni COFF del formatter, comprese le descrizioni concatenate.

Esempio verificato sul PC:

    cd /d D:\PROJECTS\NOD3_GP22_WIN
    build_general\unified\nod3c_unified.exe --ir76-native-aslr-unwind examples\general_ir\ir77_formatter_unwind.n3 build_general\unified\ir77_formatter.exe
    build_general\unified\ir77_formatter.exe

**Prove Windows PASS:** 4 breakpoint reali nel formatter, 2 in `args()`, 2 nel GC, 2 in graph/seek. Il programma combinato General+graph+GC+args+formatter mantiene il comportamento di IR43 e usa esattamente **24 record unwind**; una sonda obbliga il loader a rilocare il modulo e conferma `RtlLookupFunctionEntry` **24/24**. Il tentativo di usare un 25° record fallisce senza sovrascrivere l'EXE esistente. Regressioni IR43 corpus 10/10, IR75 ricorsione, IR76 ASLR e GP36 PASS.

**Limiti:** 24 è una capacità fissa dell'emitter corrente, non del sistema Windows; non sono certificati ogni possibile punto di fault, SEH completa e tutte le convenzioni ABI. La tabella .reloc non ha fixup DIR64 per futuri indirizzi assoluti. L'auto-GC IR59 resta separato e sperimentale; I/O grandi/Unicode e pacchetto 1.0 indipendente dal PC di sviluppo sono aperti. Non attivare IR76 di default.

Rapporto: `MACRO_A_N3TIR77_R3D_RUNTIME_HELPERS_REPORT.md`. Stato: `PROJECT_CURRENT_STATUS.md`. Gate rilascio: `NOD3_1_0_RELEASE_GATES.md`.

---

## Archivio checkpoint

## Stato corrente — R3.C / N3TIR76 (20 novembre 2026)

**ASLR e unwind Windows x64 verificati insieme in un PE64 sperimentale. NOD3 1.0 NO-GO.**

Nuovo comando opt-in: \`--ir76-native-aslr-unwind\`. Produce un EXE Windows con cinque sezioni (.text, .data, .reloc, .pdata, .xdata), rendendo possibile sia il caricamento a una base diversa sia il recupero dei frame delle funzioni General e graph. Il programma resta nativo, senza Python o browser e senza richiedere un compilatore C sul sistema che lo esegue.

    cd /d D:\PROJECTS\NOD3_GP22_WIN
    build_general\unified\nod3c_unified.exe --ir76-native-aslr-unwind examples\general_ir\ir75_recursive_unwind.n3 build_general\unified\ir76_demo.exe
    build_general\unified\ir76_demo.exe

**Test Windows R3.C PASS:** programma con 2 funzioni General e 2 thunk graph caricato a una base rilocata ed eseguito con output corretto; RtlVirtualUnwind sui 4 frame. La prova più forte obbliga il rebase nella stessa istanza occupando l'ImageBase letto sul disco, quindi genera **due vere eccezioni INT3 nel calcolo RPN con un operando ancora sullo stack**: Windows ripristina il chiamante e riprende. Un breakpoint reale nella funzione General passa. Quattro input non supportati sono rifiutati senza sovrascrivere l'EXE esistente. IR43 corpus 10/10, IR74 tre rebase, IR75 ricorsione/graph e GP36 congelato sono in regressione PASS.

**Limitazioni da non ignorare:** la directory .reloc attuale ha due entry ABSOLUTE di padding; i campioni funzionano perché emettono riferimenti RIP-relative, non c'è una certificazione dei futuri VA assoluti. Formatter decimale, parser argomenti e GC helper out-of-line non hanno metadata unwind e il compilatore IR76 li rifiuta. Non sono completi SEH, GC root maps, stack ABI all-path, Unicode/grandi I/O e packaging 1.0. **Il nuovo flag è sperimentale, NON predefinito.**

Rapporto: MACRO_A_N3TIR76_R3C_ASLR_UNWIND_REPORT.md. Stato operativo: PROJECT_CURRENT_STATUS.md. Gate rilascio: NOD3_1_0_RELEASE_GATES.md.

---

## Archivio checkpoint

## Stato corrente — R3.B / N3TIR75 (20 novembre 2026)

**Win64 unwind sperimentale verificato con vere eccezioni Windows. NOD3 1.0 NO-GO.**

Il nuovo target opt-in --ir75-native-unwind genera .pdata/.xdata per funzioni General (fino a 240 byte di frame) e per thunk graph evaluate/seek (2304 byte scratch), massimo 24 descrittori per PE. Il codice RPN graph è inline solo in IR75 per consentire a Windows di recuperare il caller con R13 stabile anche quando lo stack temporaneo contiene operandi.

    cd /d D:\PROJECTS\NOD3_GP22_WIN
    build_general\unified\nod3c_unified.exe --ir75-native-unwind examples\general_ir\ir75_recursive_unwind.n3 build_general\unified\recursive_unwind.exe
    build_general\unified\recursive_unwind.exe

**Verifiche Windows reali PASS:** quattro frame di dimensioni diverse, quattro funzioni ricorsive con descrittori distinti e stesso risultato del tagged, due thunk graph con evaluate/seek, un breakpoint reale in funzione General con RtlVirtualUnwind, due breakpoint reali nei graph e due con un operando RPN ancora sullo stack. Il contesto Windows viene ricostruito e il processo di test riprende al chiamante. Le regressioni del corpus General originale sono ancora 10/10 e il backend ASLR IR74 3/3 caricamenti rilocati. GP36 e vecchio PE tagged invariati.

**Limiti:** questo profilo non include formatter decimale, parser argomenti o auto-GC quando emessi come helper esterni privi di unwind metadata; non è Full General. --ir75-native-unwind e --ir74-native-aslr sono separati, nessun target combinato qualificato. Full SEH, root maps, ABI completa, file Unicode e release autonoma restano NO-GO.

Rapporto: MACRO_A_N3TIR75_R3B_WINDOWS_UNWIND_REPORT.md. Stato: PROJECT_CURRENT_STATUS.md. Gate prodotto: NOD3_1_0_RELEASE_GATES.md.

---

## Archivio checkpoint

## Stato corrente — R3.A / N3TIR74 (19 novembre 2026)

**GO limitato per ASLR opt-in, NOD3 1.0 ancora NO-GO.** Il nuovo target --ir74-native-aslr produce un EXE Windows AMD64 con sezione .reloc e flag DYNAMIC_BASE/HIGH_ENTROPY_VA, senza modificare il default --ir43-native-tagged o il GC sperimentale --ir59-native-auto-gc.

    cd /d D:\PROJECTS\NOD3_GP22_WIN
    build_general\unified\nod3c_unified.exe --ir74-native-aslr examples\general\graph_bridge.n3 build_general\unified\graph_aslr.exe
    build_general\unified\graph_aslr.exe

**Verificato sul PC Windows:** 3 programmi con core, graph/seek e lock/atomic sono stati caricati dal loader a indirizzi casualizzati diversi dalla base preferita, con output equivalenti. **Tutti i 10/10 programmi General originali** compilano ed eseguono anche con il nuovo flag, confrontati su exit, hash stdout ed effetti file con l'oracolo storico dual C11. Nei campioni, .text e .data sono byte-identiche ai PE stabili. GP36 e PE storico preservati, compilazione non valida fail-closed.

**Limiti:** la .reloc attuale contiene solo due voci ABSOLUTE di padding, non fixup DIR64; il codice emesso negli esempi usa RIP-relative, ma non è garantito che ogni helper futuro faccia altrettanto. Non sono presenti le tabelle unwind Windows .pdata/.xdata: stackwalk, eccezioni e SEH non qualificati. Auto-GC rimane disattivato di default e separato da IR74; altri limiti includono Unicode, file grandi e packaging standalone verificato. **NOD3 1.0 NO-GO.**

Rapporto: MACRO_A_N3TIR74_R3A_ASLR_REPORT.md. Stato completo: PROJECT_CURRENT_STATUS.md. Gate 1.0: NOD3_1_0_RELEASE_GATES.md.

---

## Archivio checkpoint

## Stato corrente — R2.D / N3TIR73 (19 novembre 2026)

**GO limitato: i dieci programmi General originali di `examples/general` compilano in PE64 nativo e tutti e dieci sono stati realmente eseguiti con exit, stdout SHA-256 ed effetti file equivalenti all'oracolo General dual-C11.**

Il nuovo emitter `src/nod3_ir73_native_graph.h` usa il **parser e l'IR numerico originali** dei grafi per produrre direttamente codice x64/SSE2. `graph` ora supporta nodi input/derivati, vincoli `prove`, valori `/?` e `?:`, `seek` campionato 5 giri × 101 passi e risultati come mappe General con `proofs_ok` e `seek_found`. Le routine di calcolo e ricerca sono condivise per ogni modulo graph, senza duplicazione per chiamata.

**Prove Windows R2.D PASS:** corpus originale 10/10 PE64 vs ricevuta storica dual C11; due grafi nuovi in un unico programma (min 1D, max 2D e vincoli tra variabili) verificati con due C11 ricompilati; divisione protetta/fallback zero/soglia/signed con due C11; nonfinito esposto produce exit 2 come C11; mappe graph persistono dopo **88.000 allocazioni** auto-GC sperimentali; 17 nodi, 5 input e 5 moduli rifiutati senza sovrascrivere l'EXE.

```bat
cd /d D:\PROJECTS\NOD3_GP22_WIN
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general\graph_bridge.n3 build_general\unified\graph_native.exe
build_general\unified\graph_native.exe
```

Il programma generato e' un EXE Windows AMD64 e non richiede Python, browser, toolchain o runtime C esterno sulla macchina dove viene eseguito.

**Limiti effettivi:** graph massimo 4 moduli / 16 nodi / 4 ingressi / 4 assi seek / 64 slot stringa; `seek` trova candidati campionati **senza prova di ottimo globale**. Un test con vincoli accoppiati ha dimostrato una soluzione ammissibile subottimale anche nel C11. `--ir59-native-auto-gc` resta sperimentale e opt-in; file oltre 32 KiB, Unicode, ASLR/unwind/root maps e packaging richiedono R3/R4. **NOD3 Full General non limitato e NOD3 1.0: NO-GO.**

Rapporto: `MACRO_A_N3TIR73_R2D_NATIVE_GRAPH_REPORT.md`.
Stato corrente: `PROJECT_CURRENT_STATUS.md`.
Gate rilascio: `NOD3_1_0_RELEASE_GATES.md`.

---

## Archivio checkpoint

## Stato corrente — R2.C / N3TIR72 (19 novembre 2026)

**GO limitato per General senza graph: 7/10 programmi storici compilano PE64 nativo, 7/7 funzionano con exit, stdout ed effetti file identici alla ricevuta storica dei due backend General C11.**

L'audit iniziale del codice nativo compilava solo **1/10** applicazioni,
nonostante la whitelist di 36/36 builtin: mancavano le arita' General
di `print` e di `assert`. Ora `print(a,b,...)` unisce valori nello
stesso ordine di valutazione, con spazi e un'unica newline, lista/mappa
con cardinalita', record nominale e numeri con formatter a 15 cifre.
`assert(condizione,messaggio)` visualizza il messaggio su stderr
quando la condizione e' falsa; il callstack completo C11 non e' ancora
riprodotto. `print()` e `print(x)` conservano il vecchio codice PE.

**Quattro gate R2.C Windows PASS:** audit 10 applicazioni,
7 PE64 nativi realmente eseguiti contro SHA-256 di output e file
del vecchio oracolo dual C11, prova multi-print con due C11 nuovi,
prova di assert falso/diagnostica con due C11 nuovi. I tre programmi
rimanenti sono `graph_bridge`, `graph_gc_bridge` e
`hybrid_program`: usano moduli `graph` che il PE64 rifiuta
esplicitamente, senza sovrascrivere un EXE gia' presente.

```bat
cd /d D:\PROJECTS\NOD3_GP22_WIN
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general\evaluation_order.n3 build_general\unified\evaluation_native.exe
build_general\unified\evaluation_native.exe
```

Gli EXE risultanti sono nativi Win64 e non dipendono da Python,
browser, toolchain o CRT di terze parti sul computer destinatario.

**36/36 builtin resta soltanto una copertura nominale.** Full General
PE64 e NOD3 1.0 sono **NO-GO**: il runtime graph non e' nativo,
l'output di `print(x)` ha un dominio numerico storico piu' piccolo,
gli I/O sono limitati, l'auto-GC e' ancora opt-in e mancano ASLR/unwind,
root maps qualificate e confezionamento standalone testato a freddo.

Rapporto `MACRO_A_N3TIR72_R2C_GENERAL_CORPUS_REPORT.md`.
Matrice `R2_NATIVE_GENERAL_GAP_MATRIX.md`.
Gate `NOD3_1_0_RELEASE_GATES.md`.

---

## Archivio checkpoint

## Stato corrente — R2.B4 / N3TIR70–71 (19 novembre 2026)

**36/36 builtin General nominalmente implementati nel PE64 native tagged; GO limitato, NON parita' Full General e NON release 1.0.**

Aggiunti due strumenti di persistenza senza CRT o librerie esterne
negli EXE generati:

- `try_claim_file_lock(path,wait_ms)`: un lock esclusivo Windows per
  processo, acquisito con `CreateFileA` e mantenuto fino alla chiusura;
  attesa 0..5000 ms con `Sleep`, errori strutturati `lock_busy`,
  `invalid_timeout`, `invalid_path`, `lock_already_held`.
- `try_write_text_atomic(path,text)`: crea un temporaneo esclusivo
  nella directory di destinazione (nome PID+tentativo, max 64),
  verifica `WriteFile`, esegue `FlushFileBuffers`, chiude, quindi
  `MoveFileExA(REPLACE_EXISTING|WRITE_THROUGH)`. In caso di
  fallimenti gestiti tenta di pulire soltanto il temporaneo privato
  e non tocca il target precedente.

**Sei gate Windows R2.B4 PASS:** due C11 sui casi comuni, lock
realmente conteso fra tre processi, attesa 50 ms, **8 scrittori
contemporanei**, **64 collisioni preesistenti** preservate, destinazione
bloccata con replace rifiutato senza danno e successo dopo il rilascio,
mappe lock/atomic sopravvissute a **88000 allocazioni** auto-GC opt-in.

Il compilatore ha ricevuto anche un fix critico: i simboli
interni di rilocazione per fino a 64 stringhe erano entrati
nell'intervallo della newline; il risultato era output corrotto.
Gli intervalli sono ora separati e verificati staticamente.
GP36 e vecchio PE tagged sono risultati invariati nelle regressioni.

```bat
cd /d D:\PROJECTS\NOD3_GP22_WIN
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_atomic_roundtrip.n3 build_general\unified\atomic_demo.exe
build_general\unified\atomic_demo.exe
```

L'esempio scrive unicamente file nella directory da cui viene
eseguito: usarlo in una directory di prova isolata, non su dati reali.

**Limiti:** native file read max 32 KiB, atomic path ANSI max 239 byte,
lock path max 259, possibili temporanei residui dopo crash, nessuna
garanzia dimostrata di power-loss durability. Per transazioni che
leggono e riscrivono stato condiviso acquisire prima un lock stabile.
`print(num)` e graph non coprono ancora tutto General; l'auto-GC
rimane opt-in e mancano root maps certificate, hardening ASLR/unwind,
corpus Full General PE64 e packaging 1.0.

**NOD3 1.0: NO-GO.**

Rapporto: `MACRO_A_N3TIR71_R2B4_ATOMIC_LOCK_REPORT.md`.
Matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`.
Gate: `NOD3_1_0_RELEASE_GATES.md`.

---

## Archivio checkpoint

## Stato corrente — R2.B3 / N3TIR66–69 (19 novembre 2026)

**GO limitato: 34/36 builtin General disponibili nel PE64 native tagged.**
Nuove primitive eseguibili senza runtime C: `try_parse_int(s)` rigoroso
fino a ±2^53−1, `read_stdin()` via pipe/console Windows (max **1 MiB**),
`env(name)` con valori presenti/vuoti/assenti e `args()` con parser
di command line MSVC incorporato (698 byte x64 reloc-free).

**Gate Windows PASS:** 13 conversioni intere confrontate con 2 C11;
stdin vuoto/UTF-8/EOF e confine esatto 1048576/1048577 byte con 2 C11;
env dinamico/vuoto/mancante; 7 casi di virgolette/backslash e
**301 argomenti** oltre i segmenti della lista, con EXE in un
percorso contenente spazi e doppio C11. Le quattro primitive
insieme sono PASS dopo **88000 allocazioni con GC opt-in**.
Heap misurato **3080855 byte**, sotto il tetto 4 MiB del gate.

Il primo `args()` aveva un access violation per stack probing
mancante su un buffer di ~32 KiB: corretto con probe progressivi
delle guard page Windows, verificati poi su casi ripetuti.
Gli import delle nuove funzioni restano condizionali ed
esclusivamente KERNEL32. GP36/ZIP e PE tagged storico invariati
nei gate pertinenti.

```bat
cd /d D:\PROJECTS\NOD3_GP22_WIN
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_args_windows.n3 build_general\unified\args_demo.exe
build_general\unified\args_demo.exe uno "due parole"
```

**Limiti:** `read_stdin()` riserva ~1 MiB managed per chiamata;
`env()` accetta nomi fino a 259 byte, `args/env` usano la code
page ANSI Windows. I file native restano max 32 KiB in lettura,
`print(num)` ha un dominio storico limitato, graph e corpus
Full General PE64 restano aperti. Mancano solo **2 builtin**
(`try_write_text_atomic`, `try_claim_file_lock`) nella whitelist,
ma questo non implica parita' completa del linguaggio.
**NOD3 1.0: NO-GO**, GC automatico ancora opt-in.

Rapporto: `MACRO_A_N3TIR69_R2B3_INPUT_ENV_REPORT.md`.
Matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`.
Gate: `NOD3_1_0_RELEASE_GATES.md`.

---

## Archivio checkpoint

## Stato corrente — R2.B2 / N3TIR65 (19 novembre 2026)

**GO limitato: 30/36 builtin General disponibili nel PE64 native tagged.**

I nuovi `try_read_text(path)` e `try_write_text(path,data)` restituiscono
mappe `{ok: bool, value: any, error: str|nil}` e non terminano il processo
per errori ordinari di apertura, lettura, scrittura o budget di lettura.
`GetLastError` viene importata da KERNEL32 solo negli EXE che usano
i builtin fallibili. Non esiste dipendenza da runtime C o linker sul
PC destinatario.

Il percorso file ora viene copiato in un buffer Win64 NUL-terminated:
non accediamo piu' a un byte esterno alla stringa managed. Restano
i limiti **32 KiB per file letto**, **259 byte per pathname ANSI**,
scrittura non atomica, heap gestito 64 MiB.

**Quattro gate N3TIR65 Windows PASS:** risultati e file reali identici
a due General C11, nove scenari di errore e capienza, mappe annidate
in lista conservate dopo 88.000 allocazioni GC opt-in, e prova
`memory_budget` vicino a 64 MiB con processo ancora operativo.
Test storici N3TIR64, N3TIR63 e N3TIR59 nuovamente PASS.

```bat
cd /d D:\PROJECTS\NOD3_GP22_WIN
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_try_file_io_roundtrip.n3 build_general\unified\try_io_demo.exe
build_general\unified\try_io_demo.exe
```

Restano **6 builtin** di stdin, parser, ambiente e persistenza atomica/
lock; inoltre `print(num)` completo, graph, corpus General native
10/10, radici GC e hardening PE64. Il GC automatico e' ancora opt-in.
**NOD3 1.0 resta NO-GO.**

Rapporto: `MACRO_A_N3TIR65_R2B2_TRY_FILE_IO_REPORT.md`.
Matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`.
Gate: `NOD3_1_0_RELEASE_GATES.md`.

---

## Archivio checkpoint

## Stato corrente — R2.B1 / N3TIR64 (19 novembre 2026)

**GO limitato: 28/36 builtin General disponibili in PE64 native tagged.**
Quattro nuove funzioni I/O Windows — `read_text`, `write_text`,
`append_text`, `file_exists` — sono emesse direttamente in codice
macchina x64 usando gli import di KERNEL32 gia' presenti, senza
runtime C o linker nell'eseguibile prodotto.

**Quattro gate Windows PASS:** lettura/scrittura/append reali con
percorsi dinamici e byte UTF-8; confronto completo del risultato e
del file finale con due backend General C11; 12 casi di errore e
boundary (32 KiB letti esattamente, oversize respinto, binary NUL,
file/dir mancanti); ricorsione 24 frame + 88.000 allocazioni GC
opt-in; compatibilita' del vecchio GP35 per istruzioni con path
letterale. GP36 e PE tagged storico invariati nelle regressioni.

```bat
cd /d D:\PROJECTS\NOD3_GP22_WIN
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_file_io_roundtrip.n3 build_general\unified\file_demo.exe
build_general\unified\file_demo.exe
```

**Limiti reali:** `read_text` native max 32768 byte, non 4 MiB
come General C11. `CreateFileA` accetta percorsi ANSI fino a
259 byte, senza NUL incorporati; file_exists su path vuoto/lungo
restituisce false. Scritture e append non sono atomiche. Non e'
stata implementata una garanzia di ripristino dopo power loss.

Restano 8 builtin General di I/O fallibile/ambiente/ingressi,
`print(num)` a dominio completo, graph e i gate di hardening
ASLR/unwind/GC root maps. **NOD3 1.0: NO-GO**, auto-GC ancora
sperimentale opt-in.

Rapporto: `MACRO_A_N3TIR64_R2B1_NATIVE_FILE_IO_REPORT.md`.
Matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`.
Gate: `NOD3_1_0_RELEASE_GATES.md`.

---

## Archivio checkpoint

## Stato corrente — R2.A3 / N3TIR63 (19 novembre 2026)

**GO limitato: 24/36 builtin General disponibili nel PE64 native tagged.**
`str(value)` funziona per tutti i tipi di valore del sottoinsieme nativo,
inclusi numeri IEEE-754 finiti, stringhe, booleani, nil, liste,
mappe e record nominali.

La conversione `str(num)` ora segue General C11 `%.15g` attraverso
**aritmetica razionale intera esatta**, emessa nell'EXE come codice x64
autonomo. Il binario prodotto non richiede C runtime, linker o MASM.
Il vecchio `print(num)` conserva invece il formatter a sei decimali
con limiti di dominio: e' una funzionalita' distinta.

**Gate Windows PASS:** 20.016 casi del formatter C11 e 100.000
valori eseguiti direttamente dal blocco di codice x64 (zero mismatch),
22 esempi nativi confrontati con due General C11, negativi di
compilazione e GP36/PE storico immutati. Le stringhe numeriche
sopravvivono a 88.000 allocazioni con GC automatico **opt-in**.

```bat
cd /d D:\PROJECTS\NOD3_GP22_WIN
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_str_exact15_integrated.n3 build_general\unified\str_demo.exe
build_general\unified\str_demo.exe
```

Restano 12 builtin General di I/O/ambiente, il percorso graph,
parita' di `print(num)` e la sicurezza completa di PE64/GC.
**NOD3 1.0: NO-GO.** `--ir59-native-auto-gc` resta sperimentale.

Rapporto: `MACRO_A_N3TIR63_R2A3_EXACT_STR_REPORT.md`.
Matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`.
Gate prodotto: `NOD3_1_0_RELEASE_GATES.md`.

---

## Archivio checkpoint

## Stato corrente — R2.A2 / N3TIR62 (19 novembre 2026)

**GO limitato: 23/36 builtin General implementati nel PE64 native tagged.**
Nuovi `split(str, delimiter)` e `join(list, separator)` funzionano
senza C runtime/linker: risultati in liste segmentate e stringhe
GC-managed del backend esistente. `split` preserva i campi vuoti,
`join` rifiuta elementi non stringa e risultati oltre 32 KiB.
UTF-8 e trattato come sequenza di byte.

**Tre gate Windows PASS:** 301 parti in piu' segmenti, output uguale
a due General C11, casi negativi, stringhe UTF-8 con 88.000
allocazioni e auto-GC opt-in, `join` esatto a 32768 byte,
`split` in 32769 parti e risultato da 65536 byte respinto
con exit code 2. PE storico/GP36 invariati nei gate.

```bat
cd /d D:\PROJECTS\NOD3_GP22_WIN
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_split_join_integrated.n3 build_general\unified\split_join_demo.exe
build_general\unified\split_join_demo.exe
```

**Manca ancora `str(value)`**: serve un formatter numerico generale
come General C11 (`%.15g`); quello PE64 attuale non ne riproduce
l'intero dominio. Rimangono I/O, graph, hardening PE64, corpus
General nativo 10/10 e prove complete delle radici macchina.
NOD3 1.0 e GC automatico default: **NO-GO**.

Rapporto: `MACRO_A_N3TIR62_R2A2_SPLIT_JOIN_REPORT.md`.
Matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`.

---

## Archivio checkpoint

## Stato corrente — R2.A / N3TIR61 (19 novembre 2026)

**GO limitato per 7 nuovi builtin del compilatore PE64 nativo**:
`sqrt`, `abs`, `floor`, `ceil`, `lower`, `contains`, `slice`.
Il target `--ir43-native-tagged` ora supporta **21/36 builtin General**
entro i limiti dell'edizione native; non e' ancora parita' completa.

Il math usa SSE2/x87 con control word ripristinata; le stringhe
sono byte-oriented e allocano nel GC managed esistente (risultati
fino a **32 KiB**). Il compilatore produce PE64 autonomi senza
richiedere linker o librerie C sul PC destinatario.

**Gate Windows PASS:** compilazione ed esecuzione reale PE64,
parita' stdout con **2 backend General C11** per matematica e
stringhe, errori runtime/statically invalid, ripristino output
su errore, GP36 congelato e PE storico byte-identico.
La prova integrata conserva le stringhe prodotte durante
**88.000 allocazioni** con `--ir59-native-auto-gc`, ancora opt-in.

Comandi:
```bat
cd /d D:\PROJECTS\NOD3_GP22_WIN
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_math_builtin_bridge.n3 build_general\unified\math_demo.exe
build_general\unified\math_demo.exe
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_string_builtin_bridge.n3 build_general\unified\strings_demo.exe
build_general\unified\strings_demo.exe
```

Rapporto: `MACRO_A_N3TIR61_R2A_MATH_STRINGS_REPORT.md`.
Matrice: `R2_NATIVE_GENERAL_GAP_MATRIX.md`.
Checklist di release: `NOD3_1_0_RELEASE_GATES.md`.

**NO-GO per NOD3 1.0 e GC automatico default:** mancano
`str/split/join`, I/O General, graph, formatter numerico completo,
copertura delle radici machine-level, relocazioni/ASLR e unwind.

---

## Archivio checkpoint

## Stato più recente — N3TIR59: GC automatico opt-in (18 novembre 2026)

**GO solo sul prototipo sperimentale** `--ir59-native-auto-gc`.
Il compilatore emette safepoint soltanto sulle etichette IR che il
frontend certifica con stack di valutazione vuoto. Un verificatore CFG
indipendente ricalcola le profondità **dopo l'ottimizzazione**, mentre
le giunzioni `and/or` con operandi vivi non ricevono safepoint.
Gli slot locali vengono inizializzati e il collector N3TIR56/57 si
attiva da 1 MiB, poi a intervalli di 2 MiB di crescita netta.

**Gate Windows PASS:** 88.000 liste senza `gc()` esplicito:
`--ir43-native-tagged` fallisce correttamente per 64 MiB,
`--ir59-native-auto-gc` completa e preserva record, liste,
mappe, temporanei attraverso chiamate annidate. Parità con
due General C11 sul carico comune; compilatore mutato
intenzionalmente per certificare un join insicuro **respinto**
prima di sovrascrivere il file. Il vecchio tagged produce lo
**stesso PE64 byte per byte** e GP36 rimane congelato.

```bat
BUILD_NOD3_AUTO_GC_WINDOWS.bat
build_general\unified\nod3_auto_gc_demo.exe
```

**Rapporto:** `MACRO_A_N3TIR59_AUTO_GC_REPORT.md`.  
**Gate di release:** `NOD3_1_0_RELEASE_GATES.md`.

**NO-GO 1.0:** non è un GC in `HeapAlloc`; una singola
espressione può ancora esaurire l'heap, radici conservative
non sempre precise, funzioni General mancanti, ASLR/unwind
e sicurezza PE da completare. Il default `--ir43` resta con GC
esplicito. Il batch tagged preesistente non è cambiato.

---

## Archivio dei checkpoint precedenti

## Stato corrente — N3TIR57, R1 gestione della memoria (18 novembre 2026)

Implementate due ottimizzazioni nel PE64 tagged:
**N3TIR56**, ogni contenitore vivo è scandito al massimo una volta per
`gc()`; **N3TIR57**, lookup delle allocazioni mediante tabella
temporanea di hash per **4.096–262.144 oggetti**, dimensione
adattiva fra circa **64 KiB e 4 MiB**, liberata dopo la raccolta.
Fuori soglia o se `HeapAlloc` fallisce, lookup lineare sicuro.
La tabella non cambia identità, ownership né il budget gestito 64 MiB.

**PASS reali Windows:** ciclo di 769 oggetti e 10.000 temporanei;
confronti A/B con compilatori isolati; 12 raccolte con 6.000
iterazioni di lista/stringa ciascuna; fallback a 270.000 oggetti;
saturazione heap con errore 2; due backend General C11 concordi.
Regressioni GP36 byte-identiche e corpus General 10/10.

Rapporto `MACRO_A_N3TIR56_57_GC_REPORT.md`.  
Ricevute `build_general/unified/MACRO_A_NATIVE_GC_*_GATE.json`.

**N3TIR58 — NO-GO:** la successiva prova di scansione indicizzata
dello stack non ha migliorato stabilmente le prestazioni. Il codice
sperimentale è stato escluso dal backend attivo; restano il collector
N3TIR56 e l'indice per i figli N3TIR57. Decisione documentata in
`MACRO_A_NATIVE_GC_ROOT_DECISION.json` e nel rapporto GC.

**Importante:** il GC resta **esplicito e conservativo**; non
è stata implementata raccolta automatica durante allocazioni.
NOD3 1.0 rimane **NO-GO** finché safepoint, parity General, PE
hardening e release gates non sono qualificati.

---

## Checkpoint funzionale precedente


## Stato attuale — N3TIR55, 18 novembre 2026

Il compilatore unificato mantiene GP36 congelato e offre il target
**`--ir43-native-tagged`**: emissione diretta Windows PE64 con
stringhe, numeri/booleani/nil, liste e mappe espandibili,
record nominali, `keys(map)`, `range(start,end)`,
`print(list/map)` e GC esplicito transitivo.
Le mappe usano un **indice hash a 256 bucket**, con verifica esatta
delle chiavi, non più una scansione globale per ogni lookup.
Il test N3TIR55 con tutte queste funzioni nello stesso EXE è **PASS**,
confrontato con **due backend General C11 indipendenti**.
Il PE64 integrato qualificato misura **52.736 byte**.
GP36 mantiene quattro PE64 storici byte-identici;
corpus General C11 **10/10** ancora PASS.

**Generazione diretta:** `BUILD_NOD3_TAGGED_PE_WINDOWS.bat`
produce `build_general/unified/nod3_tagged_integrated_demo.exe`
dal sorgente `examples/general_ir/native_tagged_integrated.n3`.

**Rapporto:** `MACRO_A_N3TIR51_55_REPORT.md`.  
**Gate di release:** `NOD3_1_0_RELEASE_GATES.md`.

**NOD3 1.0: NO-GO.** Mancano GC automatico ed efficiente,
diversi builtin General e graph/I/O nativi, hardening PE64
(ASLR/unwind), copertura corpus direttamente nel PE64 e
verifiche sicurezza/packaging. I checkpoint sottostanti sono
storici e non descrivono il target nativo più recente.

---

## Checkpoint storici


> **N3TIR49 / 18 novembre 2026 — cache di coda e lunghezza nel PE64 tagged.**
> Liste segmentate: `push` usa direttamente l'ultimo segmento,
> `len` legge la lunghezza totale dalla radice. Le mappe memorizzano
> lunghezza e coda nella radice: `len(map)` è costante, **la ricerca
> delle chiavi rimane lineare**. Nessun cambiamento al tracing GC:
> la proprietà dei segmenti continua attraverso `tagged_next`.
> **Gate PASS:** PE64 diretto **39.936B**, 8.194 valori lista,
> 130 coppie mappa, alias/cicli/GC, tre errori controllati,
> output identico ai due General C11. Regresioni N3TIR48,
> N3TIR47, N3TIR46 e GP36 (4 PE64 identici) PASS.
> **Demo:** `BUILD_NOD3_TAGGED_PE_WINDOWS.bat` crea
> `build_general/unified/nod3_tagged_cached_demo.exe`.
> **Rapporto:** `MACRO_A_NATIVE_CACHED_REPORT.md`.
> **NOD3 1.0 HOLD:** GC esplicito conservativo, mappe senza indice hash,
> graph/I/O incompleti e PE senza hardening ASLR/unwind.


> **N3TIR48 — 17 novembre 2026: liste e mappe PE64 espandibili.**
> Il nuovo backend `--ir43-native-tagged` usa segmenti heap
> collegati da **128 elementi per lista / 32 coppie per mappa**,
> superando i precedenti limiti complessivi senza muovere
> l'oggetto iniziale né invalidare gli alias. Il GC esplicito
> attraversa segmenti, record, mappe e liste.
> **Gate PASS:** lista **311 elementi**, mappa **91 coppie**,
> PE64 diretto **57.856 byte**, due oracoli General C11 con
> identico stdout, 3 errori runtime controllati, batch/CLI
> byte-identici senza linker. Regresioni liste, mappe, record,
> GC stringhe e GP36 (**4 PE64 identici**) PASS.
> **Comando:** `BUILD_NOD3_TAGGED_PE_WINDOWS.bat`
> genera `build_general/unified/nod3_tagged_growable_demo.exe`.
> **Rapporto:** `MACRO_A_NATIVE_GROWABLE_REPORT.md`.
> **HOLD 1.0:** crescita segmentata ma lookup e push
> lineari nel numero di segmenti, heap 64 MiB, GC
> non automatico, graph/I/O General e PE hardening incompleti.

---


> **N3TIR47 — record nominali nativi PE64 (17 novembre 2026).**
> Il backend `--ir43-native-tagged` ora emette direttamente AMD64 per
> `type Person {...}`, `Person(...)`, accesso/modifica dei campi,
> controlli nominali di parametri/ritorni, `type(record)` e
> stampa `<Person>`. Il GC mark/sweep esplicito segue
> **stringhe, liste, mappe e record**, anche con alias e cicli.
> **Gate PASS:** PE64 realmente eseguito e confrontato con
> General-IR e General storico; verificata anche la vecchia fixture
> N3TIR39. **10 errori attesi qualificati**, batch/CLI
> PE byte-identici. Le regressioni N3TIR46, N3TIR39 e
> GP36 (quattro PE64 byte-identici alla release) sono PASS.
> Per usare il percorso: `BUILD_NOD3_TAGGED_PE_WINDOWS.bat`.
> Report: `MACRO_A_NATIVE_RECORD_REPORT.md`.
> **NOD3 1.0 HOLD:** liste/mappe a capienza fissa,
> GC non automatico, graph/I/O General nativi incompleti,
> writer PE64 non hardenizzato.


> **N3TIR46 / 17 novembre 2026 — mappe native PE64 e GC transitivo.**
> `--ir43-native-tagged` supporta adesso stringhe, liste e mappe
> nativamente: `map/get/set/has/len/[]`, chiavi confrontate per byte,
> sostituzioni senza duplicati, alias e contenitori ciclici.
> Il GC esplicito `gc()` visita **chiavi, valori e liste annidate**
> prima di liberare i blocchi heap non raggiungibili.
> **PASS:** PE64 **34.304 byte**, stesso output dei due backend
> General C11, **70 mappe temporanee**, recupero memoria,
> sei casi negativi, emissione batch/CLI byte-identica
> senza linker esterno. Regressioni N3TIR45, N3TIR43 e
> GP36 (**quattro PE64 byte-identici**) PASS.
> Avvia: `BUILD_NOD3_TAGGED_PE_WINDOWS.bat`.
> Rapporto: `MACRO_A_NATIVE_MAP_REPORT.md`.
> **HOLD NOD3 1.0:** mappe massimo 32 coppie, liste massimo
> 128 elementi, no record/graph nativi, GC non automatico
> e nessun hardening PE di produzione.


> **N3TIR45 / 17 novembre 2026 — nuovo PE64 con liste e GC transitivo.**
> `--ir43-native-tagged` ora emette direttamente codice macchina
> per `list, push, get, set, len, []`, contenitori annidati,
> alias e cicli, oltre agli scalari/stringhe. `gc()` marca
> lo stack e segue transitivamente i riferimenti nelle liste
> prima di liberare i blocchi con `HeapFree`.
> **Gate N3TIR45 PASS:** PE64 **25.088 byte**, output concorde
> con `--general-ir` e General storico, 80 liste temporanee,
> stringhe vive preservate, memoria recuperata, sei negativi,
> batch senza linker byte-identico. GP36 originale preservato,
> compreso il limite di 16 stringhe letterali.
> **Usa:** `BUILD_NOD3_TAGGED_PE_WINDOWS.bat`, demo
> `examples/general_ir/native_list_transitive_gc.n3`.
> **Rapporto:** `MACRO_A_NATIVE_LIST_REPORT.md`.
> **HOLD 1.0:** liste cap 128 senza crescita, mappe/record/graph
> nativi mancanti, GC conservativo esplicito, PE non hardened.


> **N3TIR44 — 17 novembre 2026: PE64 tagged nativo + GC stringhe.**
> Nuovo codice in `src/nod3_ir43_tagged_core.h`,
> `src/nod3_ir43_tagged_emit.h` e `src/nod3_ir44_gc.h`.
> Il PE64 diretto ora rappresenta `int/num/bool/nil/str/any` con
> NaN-boxing a 64 bit, concatena stringhe nell'heap Windows e puo'
> recuperare gli oggetti non raggiungibili con `gc()` esplicito,
> tracciando riferimenti tagged nello stack attivo.
> **Gate PASS:** ABI stringhe/any (PE64 16.384B, 6 invalidi) e GC
> (PE64 9.216B, 180 allocazioni, reclaim verificato,
> stringhe vive preservate, due oracoli General C11 equivalenti);
> script batch senza linker byte-identico alla CLI.
> Regresioni PASS: N3TIR42, GP36 (4 PE64 identici), General 10/10.
> **Avvio:** `BUILD_NOD3_TAGGED_PE_WINDOWS.bat`.
> **Rapporto:** `MACRO_A_NATIVE_GC_REPORT.md`.
> **HOLD NOD3 1.0:** GC solo stringhe, esplicito e conservativo;
> liste/mappe/record/graph nativi e hardening ancora mancanti.


> **N3TIR42 — nuovo backend numerico PE64 diretto, 17 novembre 2026.**
> `--ir42-native-num` emette codice macchina x86-64 SSE2 dal body IR,
> **senza C, assembler o linker esterno nella generazione dell'EXE**.
> Supporta `int/bool/num`, IEEE-754, funzioni/ricorsione, rami,
> cicli, resto firmato, conversioni esatte a `int` e stampa numerica
> con limite dichiarato di sei decimali esatti.
> **Gate PASS:** PE64 da **8.192 byte** con output pari al General C11,
> otto errori qualificati; **6 ulteriori PE64 diretti** equivalenti ai
> rispettivi General C11 su ricorsione, rami, modulo e notazione
> scientifica. Il bat di generazione senza MSVC produce lo stesso EXE
> byte-identico del comando diretto.
> Per usarlo: `BUILD_NOD3_NUMERIC_PE_WINDOWS.bat`.
> Report `MACRO_A_NATIVE_NUMERIC_REPORT.md`; compilatore:
> `build_general/unified/nod3c_unified.exe`.
> GP36 e ZIP congelati non sono cambiati. **NOD3 1.0 HOLD**:
> il PE64 numerico non e' un runtime General tagged/GC.


> **Qualificazione aggiuntiva N3TIR41:** tutti i **10 esempi General**
> esistenti compilano tramite IR condiviso, senza fallback; **20 C11
> compilati ed eseguiti**, con stdout, codici d'uscita e contenuti dei
> file identici al General storico. **Nove gate PASS complessivi**.
> Ricevute `build_general/unified/MACRO_A_GENERAL_CORPUS_COVERAGE.json`
> e `build_general/unified/MACRO_A_GENERAL_CORPUS_RUNTIME_GATE.json`.
> Questo prova la parita' del corpus, **non del linguaggio intero**.


> **N3TIR41 / Macro A — 17 novembre 2026.** L'IR condiviso ora
> integra graph numerici importati (`eval` e `seek`) riusando
> il compilatore numerico originale, e mantiene gli argomenti delle
> chiamate come radici GC fino al loro ritorno.
> Nuova opzione `--general-auto`: seleziona `--general-ir` oppure
> General storico con **fallback dichiarato**; `--general` resta
> invariato, `--general-legacy` rende esplicito l'oracolo storico.
> **Sette gate PASS**: graph+GC su tre programmi/six C11 (203,33,137
> op IR), routing, 36 builtin/407 op, record/159 op, dinamico/156 op,
> quattro percorsi/308 op e quattro PE64 GP36 byte-identici.
> Report: `MACRO_A_GRAPH_ROUTING_REPORT.md`, fixture:
> `examples/general/graph_gc_bridge.n3`; compiler:
> `build_general/unified/nod3c_unified.exe`.
> **NOD3 1.0 HOLD:** il PE64 non dispone di graph tagged/GC e il
> General storico non e' ancora migrato integralmente su IR.


> **Macro A, fase 40 — 17 novembre 2026, ultimo stato verificato.**
> `--general-ir` condivide lexer/firme/body IR e ora copre tutti i
> **36 builtin di General**, postfix su chiamate/costruttori,
> `else if`, espressioni standalone, `print` a piu' argomenti,
> 32 funzioni / 24 parametri e fino a 128 literal sul target tagged.
> **Gate PASS:** 23 funzioni, 407 operazioni IR, esecuzione reale
> concorde al General storico; record estesi 159 op, dinamico 156,
> programma PE/C11 comune 308 e quattro PE64 GP36 byte-identici.
> Compiler: `build_general/unified/nod3c_unified.exe`.
> Report: `MACRO_A_FULL_BUILTIN_REPORT.md`.
> **NOD3 1.0 HOLD:** il General completo e il PE64 tagged/GC
> non sono ancora unificati/implementati.

> Le sezioni che seguono descrivono checkpoint precedenti.


> **Ultimo avanzamento — 17 novembre 2026: N3TIR39-v1.** Record nominali, costruttori, campi, mutazioni, firme tipizzate e radici GC a fine scope / break / continue nel backend C11 tagged. **Gate record PASS**: 146 op IR, 13 root-clear, output uguale a General storico, 8 errori respinti. **Regressioni PASS**: GP36 (4 PE64 byte-identici), N3TIR36 (308 op su quattro percorsi), N3TIR38 (156 op). Fonte `MACRO_A_NOMINAL_RECORD_REPORT.md`; fixture `examples/general_ir/records_and_gc.n3`; compilatore `build_general/unified/nod3c_unified.exe`. **Record e GC non sono nativi PE64; NOD3 1.0 HOLD.**


> **17/11/2026 — ultimo avanzamento verificato:** N3TIR38-v1 introduce
> `num`, `nil`, `any`, `list`, `map`, indicizzazione e builtin per
> collezioni nello stesso lowering tipizzato. `--general-ir` produce C11
> tagged con il runtime General esistente. **146 op IR; output identico a
> General storico; 7 programmi invalidi respinti; native/C11 bounded
> fail-closed e file destinazione intatti**. Il corpus e'
> `examples/general_ir/dynamic_values.n3`; ricevuta
> `build_general/unified/MACRO_A_DYNAMIC_IR_GATE.json`; rapporto
> `MACRO_A_DYNAMIC_IR_REPORT.md`. GP36 originale e ZIP invariati.
> **NOD3 1.0 HOLD**: collezioni e GC non sono ancora nativi PE64.

> **Macro A — ultimo stato (17/11/2026):** compilatore `build_general/unified/nod3c_unified.exe`.
> Parsing/IR/ottimizzazione condivisi per PE64, C11 bounded, C11 tagged General e JSON.
> **Quattro backend eseguiti con parita' del programma comune (308 IR op)**; stress
> GC tagged e prova divisione frazionaria verificati. 5 input invalidi respinti.
> GP36 e ZIP di release invariati; 4 EXE PE64 di regressione byte-identici.
> Comando `--general-ir`; esempi `examples/general_ir`; rapporto
> `MACRO_A_TAGGED_RUNTIME_REPORT.md`. **NOD3 1.0 HOLD; General completo non ancora
> unificato e GC nativo non implementato.**

> **17 novembre 2026 — Sviluppo attivo Macro A:** `build_general/unified/nod3c_unified.exe`
> ora implementa scope lessicali, shadowing, `break`/`continue`, `and`/`or`
> con cortocircuito, inferenza locale dei tipi, bool stampabili e moduli con alias.
> Gate PE64/IR->C11/General->C11: **PASS su 300 operazioni IR**; regressione GP36
> **PASS, quattro PE64 byte-identici**. Esempio in `examples/typed_control` con
> `RUN_NATIVE_WINDOWS.bat`. Rapporto: `MACRO_A_CONTROL_FLOW_REPORT.md`.
> **General completo e NOD3 1.0 rimangono HOLD.**

> **Sviluppo successivo separato:** la macrofase A include ora `build_general/unified/nod3c_unified.exe`, con emissione `--ir36-native`, `--ir36-c11` ed export `--ir36-ir` da uno stesso IR tipizzato. Il gate di confronto C11/PE64 e' PASS sul sottoinsieme GP36; General completo e NOD3 1.0 rimangono HOLD. Dettagli in `MACRO_A_IMPLEMENTATION.md`. La release GP36 e il relativo ZIP sono conservati invariati.

Checkpoint corrente: GP36, 17 novembre 2026. Workspace: D:\PROJECTS\NOD3_GP22_WIN.

## Compilazione e CLI

Da Visual Studio x64 Developer Command Prompt: BUILD_GP36_WINDOWS.bat
Compilatore: build_general\gp36_ir\nod3c_gp36.exe

    nod3c_gp36.exe --ir36-native examples\gp36_native\stable_strings.n3 stable_strings.exe
    nod3c_gp36.exe --ir36-json examples\gp36_native\stable_strings.n3

La generazione del PE64 AMD64 e' diretta: nessun compilatore C, assembler o linker esterno per il programma target. MSVC costruisce inizialmente il compilatore GP36: non e' self-hosted. Le modalita' GP35/GP34/GP33/GP32/GP31/GP30 restano e --general continua a generare C11 per General completo.

## Novita' nativa

- In GP36 le stringhe prodotte da read_stdin, read_text e concatenazione ricevono ciascuna una allocazione heap indipendente, GetProcessHeap/HeapAlloc (HEAP_ZERO_MEMORY).
- Rappresentazione [uint64 byte length][bytes], stringhe allocate immutabili e stabili fino alla fine del processo; i letterali sono immutabili in .data.
- Parametri e valori restituiti str dalle funzioni. Main rimane int.
- len restituisce il numero di byte, il confronto str usa il contenuto e non il puntatore.
- Massimo 32767 byte per lettura/concatenazione; limite totale nominale di allocazioni 64 MiB per processo, errore esplicito con exit code 2.
- Il budget riguarda le dimensioni richieste, non gli overhead interni dell'heap.
- File locali .txt con basename ASCII; write_text sostituisce via file temporaneo e MoveFileExA; append non e' una transazione multiwriter.

Esempio: examples\gp36_native\stable_strings.n3. Due letture dello stesso callsite, ciclo di concatenazioni, ritorni str e preservazione di snapshot.

## Gate e distribuzione

tests\GP36_HEAP_GATE.test.cjs: PASS, 150 valutazioni dinamiche, due letture indipendenti, argomenti/ritorni str, budget memoria esaurito con exit 2, modalita' GP35 byte-identica sul programma note. Compiler 470528 byte, PE test 5120 byte.
Rapporto GP36_RELEASE_REPORT.md. Stato PROJECT_CURRENT_STATUS.md.
Distribuzione riproducibile: NOD3_GP36_HEAP_STRINGS_WINDOWS.zip, manifest SHA256SUMS.txt.

## Limiti non risolti

Nessuna liberazione in-process, nessun GC, ownership o compattazione: le allocazioni rimangono fino all'uscita del processo. Non esistono ancora list/map native, streaming general purpose, semantica Unicode, transazioni multiwriter o recovery da power-loss. I PE restano senza relocazioni/ASLR e metadata Win64 unwind qualificati, con code buffer da 32 KiB; niente Linux ELF64, sicurezza di produzione o superiorita' prestazionale dimostrata sul C ottimizzato.

NOD3 1.0: HOLD.
