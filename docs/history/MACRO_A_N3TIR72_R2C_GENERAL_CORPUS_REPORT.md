# NOD3 — N3TIR72 / R2.C: qualificazione del corpus General sul PE64

**Data:** 19 novembre 2026  
**Workspace verificato:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decisione:** **GO limitato per 7 applicazioni General senza graph**, con verifica runtime/effetti file rispetto alla ricevuta storica dei due backend C11. **NO-GO Full General nativo e NO-GO NOD3 1.0**.

## Perché 36/36 builtin non erano sufficienti

Il precedente R2.B4 aveva implementato nominalmente tutti i 36 builtin General. Tuttavia **solo 1 dei 10 programmi storici** veniva accettato inizialmente dal PE64. L'audit sulle sorgenti `examples/general/*.n3`, senza alcuna modifica dei campioni, ha isolato i motivi:

- `print` con 2, 3 o 4 argomenti, già supportato in General C11 ma rifiutato dalla whitelist PE64.
- `assert(bool, messaggio)`, accettato dal frontend ma rifiutato dal PE64.
- Tre programmi dipendono da `graph`, il cui interprete/ottimizzatore vive nel runtime numerico C11, non nel backend nativo PE64.

Questa distinzione è un requisito di prodotto: **copertura del catalogo builtin** e **compatibilità esecutiva del linguaggio** sono misure indipendenti.

## Implementazione N3TIR72

Aggiunto `src/nod3_ir72_native_multi_print.h` e integrato in `src/nod3_ir43_tagged_emit.h`, con due helper di basso livello in `src/nod3_ir35_native_text.h` e una modalità senza newline per `src/nod3_ir53_collection_print.h`.

**`print(a,b,...)`** ora supporta la cardinalità ammessa dal catalogo General: carica gli argomenti nell'ordine originale della loro valutazione, stampa uno spazio singolo tra i valori e una sola newline finale. Le stringhe vengono emesse con `WriteFile` e la lunghezza effettiva (senza richiedere NUL); liste/mappe presentano `<list:N>` e `<map:N>`; record il nome nominale e numeri il formatter x64 `str` a 15 cifre significative. I valori originali restano sullo stack come radici fino al completamento; ogni percorso lascia un unico `nil`. I percorsi storici `print()` e `print(valore)` sono **immutati nella generazione del codice**.

**`assert(condizione,messaggio)`** ora accetta il secondo parametro; sul successo non forza il tipo dinamico del messaggio (semantica lazy equivalente a General); sul fallimento scrive `[NOD3 runtime] messaggio` su **stderr** tramite WinAPI e termina con exit 2. La prima riga diagnostica coincide con entrambi i C11. Resta una differenza: **l'EXE nativo non produce ancora lo stacktrace dinamico General C11**.

**`graph` non è stato simulato o hardcodificato.** Il validatore rifiuta esplicitamente gli IR con graph importato, indica il numero di moduli e suggerisce `--general-ir` per produrre il programma C11. Il PE di destinazione non viene sovrascritto quando il compilatore rifiuta il programma.

## Risultato: compilazione 1/10 → 7/10 e runtime verificato 7/7

| Programma storico | Compilazione PE64 | Runtime rispetto all'oracolo storico duale C11 |
|---|---|---|
| `cli_summary` | PASS | EXIT 0, stdout identico e file identici |
| `evaluation_order` | PASS | EXIT 0, stdout identico, no side effect |
| `log_audit` | PASS | EXIT 0, stdout identico e `audit.txt` identico |
| `mod_main` | PASS | EXIT 0, stdout identico, import annidati |
| `records` | PASS | EXIT 0, stdout identico, record nominali |
| `recursive_and_collection` | PASS | EXIT 0, stdout identico, ricorsione/collezioni/assert con messaggio |
| `text_report` | PASS | EXIT 0, stdout identico e `result.txt` identico |
| `graph_bridge` | REJECTED | Non eseguito nel PE64; graph in C11 |
| `graph_gc_bridge` | REJECTED | Non eseguito nel PE64; graph e GC in C11 |
| `hybrid_program` | REJECTED | Non eseguito nel PE64; graph + linguaggio General |

Per i sette programmi eseguiti, i confronti sono basati sulla ricevuta `build_general/unified/MACRO_A_GENERAL_CORPUS_RUNTIME_GATE.json`, che aveva verificato **10/10** programmi usando *entrambi* i backend General C11 reali. Il nuovo gate native esegue e confronta `exit_code`, SHA-256 di stdout normalizzato e SHA-256/nome/dimensione dei file nella directory di esecuzione isolata. **Questa prova riusa l'oracolo C11 storico; non ricompila i 14 eseguibili C11 nel gate R2.C stesso.** I due nuovi gate specifici di stampa/asserzioni eseguono invece due nuove compilazioni C11 ciascuno.

## Gate e ricevute Windows

| Gate | Stato | Cosa dimostra |
|---|---|---|
| `MACRO_A_R2C_NATIVE_CORPUS_AUDIT.test.cjs` | **PASS — audit** | 10 sorgenti autentiche immutate, 7 PE prodotti, 3 rifiuti fail-closed, nessun EXE preesistente sovrascritto |
| `MACRO_A_R2C_NATIVE_RUNTIME_SURVEY.test.cjs` | **PASS — 7/7 parity** | 7 PE64 realmente avviati con fixture isolate, exit/stdout/file effects concordi con il dual-C11 |
| `MACRO_A_R2C_NATIVE_MULTI_PRINT_GATE.test.cjs` | **PASS** | stampa 7 valori eterogenei, lista/mappa/record, `1e-07`, `-0`, stampa vuota/singola, `assert` positivo; doppio C11 e vecchio PE tagged identico |
| `MACRO_A_R2C_NATIVE_ASSERT_MESSAGE_GATE.test.cjs` | **PASS** | fallimento con messaggio su stderr, exit 2, success `assert(true, any)`, entrambi i C11 concordi sulla prima riga e stdout; GP36/vecchio PE preservati |

Ricevute con compiler hash/GP36 hash e rapporti dettagliati: `build_general/unified/MACRO_A_R2C_NATIVE_*.json`.

## Rischi e gap di prodotto

- **Tre applicazioni graph** non sono eseguibili in PE64. Il file graph originale `examples/general/graphs/parabola.n3` usa `in!`, `v!`, `prove` e `seek`: non è sufficiente emettere un polinomio hardcodificato. Occorre abbassare nel PE64 il **modello di nodi numerici**, i predicati, la ricerca `seek` e costruire dinamicamente mappe risultato compatibili con General C11.
- `print(valore)` mantiene deliberatamente il formatter storico, con dominio inferiore rispetto al nuovo `print(a,b,...)` e a `str`; questo resta un gap per numeri esotici/singoli.
- La stampa multipla converte alcuni valori in stringhe managed temporanee: costo heap evitabile, da misurare prima di ottimizzare. Le radici rimangono conservate sullo stack; il collector automatico è ancora opt-in.
- L'output delle asserzioni native non include tutto il callstack dinamico C11.
- Il PE64 manca ancora ASLR/reloc, unwind x64 e root maps formalmente qualificate; file oltre 32 KiB, path Unicode/longpath, durabilità power-loss e distribuzione standalone rimangono incompleti.

## Checklist successiva (R2.C → R2.D / R3)

- [x] Audit 10/10 sorgenti senza modificarli.
- [x] Correzione multi-print e assert message direttamente nel codice macchina nativo.
- [x] 7/10 compilazioni PE64 su General storico.
- [x] 7/7 esecuzioni con EXIT/stdout/effetti file equivalenti all'oracolo storico duale C11.
- [x] Diagnostica esplicita per `graph` non implementato, output EXE protetto.
- [x] Gate aggiuntivi mix tipi/numeri, assert falso e GP36 storico.
- [ ] **R2.D:** progettare e implementare lowering nativo del grafo generale (nodi, prove, `seek`) senza hardcoding del campione `parabola`; dimostrare almeno i tre programmi graph del corpus.
- [ ] **R3:** prove di sicurezza PE64, GC roots, ASLR/reloc/unwind, input/file avversari.
- [ ] **R4:** confezionamento e avvio a freddo dell'EXE standalone.

**Conclusione:** il PE64 General non-graph è utilizzabile per i sette campioni qualificati. L'intero linguaggio General in PE64 resta **NO-GO**, e NOD3 1.0 resta **NO-GO**. Non confondere un audit PASS con una certificazione runtime totale.
