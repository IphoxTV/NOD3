# NOD3 — Macro A, fase 40: copertura dei builtin e grammatica General nell'IR unico

> Checkpoint storico precedente alla fase N3TIR41. La fase successiva
> porta i graph numerici nel body IR, rafforza le radici GC fra
> chiamate e aggiunge `--general-auto` con fallback dichiarato.
> Esiti qualificati in `MACRO_A_GRAPH_ROUTING_REPORT.md`.

Data: 17 novembre 2026.
Workspace verificato: `D:\PROJECTS\NOD3_GP22_WIN`.
Esito: **GO per il sottoinsieme General-IR implementato; NOD3 1.0 HOLD**.

## Implementazione sul codice reale

- `src/nod3_ir37_control_core.h`: portato il lowering di builtin al catalogo
  pubblico di **36 nomi** (precedentemente 12), mantenendo i primi ID
  storici. La verifica di arita' riusa la funzione `gp_check_builtin_arity`
  del General storico. I controlli statici respingono alcuni argomenti
  incompatibili, mentre i valori `any` rimangono controllati dal runtime.
  Sono stati inclusi I/O fallibile/atomico, parsing intero, lock del file,
  stringhe, insiemi, liste, mappe, matematica, ambiente e argomenti CLI.
- `src/nod3_ir37_control_core.h`: generalized postfix parser unico per
  `[]` e `.field` dopo **qualunque primary**: variabili, costruttori di
  record, funzioni, builtin e sottoespressioni parentesizzate.
  Nessun secondo parser creato. Aggiunte espressioni-istruzione (con
  `I38_DROP`), stampa con 0..24 argomenti, `else if`, `return;` per
  `nil/any`, ritorno implicito `nil` se non esiste ritorno esplicito.
- Il percorso tagged ora accetta **32 funzioni** e fino a **24 parametri**
  per funzione; `main` non deve essere necessariamente l'ultima
  dichiarazione. I limiti di 64 slot locali, 128 valori di stack e
  4096 operazioni/funzione persistono; General storico puo' ancora
  accettare programmi fuori da questi vincoli.
- `src/nod3_ir35_text_frontend.h` e `src/nod3_ir37_control_core.h`:
  massimo **128 literal di stringa** in `--general-ir` e `--ir36-ir`,
  ciascuno fino a 512 byte; il percorso PE64 preserva il limite di 16.
  La differenza e' selezionata esplicitamente nel driver.
- `src/nod3_ir37_general_emit.h`: emissione di chiamate ai builtin del
  runtime C11 General con fino a 24 argomenti in ordine corretto, su
  `N3GValue` e GC preesistente.
- `src/nod3_ir36_c11_emit.h`: controllo **fail closed** prima di toccare
  l'output, quando un programma supera la capacita' del target nativo:
  >16 funzioni, >4 parametri, main non ultimo, >16 literal, valori
  dinamici, record e operazioni tagged. L'export JSON di tali programmi
  riporta `supported_targets: [\"general-ir\"]` senza attribuire
  impropriamente l'abilitazione PE64.
- `src/nod3c_unified_entry.c`: help corretto con limiti distinti.

## Gate differenziale esteso, realmente eseguito

`tests/MACRO_A_FULL_BUILTIN_GATE.test.cjs`
`examples/general_ir/full_builtin_bridge.n3`
`build_general/unified/MACRO_A_FULL_BUILTIN_GATE.json`

**PASS**: MSVC ha ricompilato il compilatore e generato due eseguibili
C11: `--general-ir` (body IR comune) e `--general` (parser storico).
Output e side effect testati negli stessi file temporanei del gate:
**identici, normalizzate le sole terminazioni CRLF/LF**.
Input da stdin reale: `stdin-verified`.
Il corpus contiene **23 funzioni**, `main` in prima posizione, una
funzione utente a **6 parametri**, `list(...)` con **24 argomenti**,
`print()`, `print(a,b,c,d)`, `else if`, ritorno nil,
postfix diretti su risultato di funzione/builtin e istruzioni-espressione.
IR ottimizzato: **407 operazioni**.

Tutti i **36 builtin pubblici** sono invocati dalla fixture.
Alcuni (es. `read_stdin`) mantengono un opcode GP35 equivalente
anziche' essere convertiti in `I38_BUILTIN`; la copertura esecutiva
non implica che tutti condividano lo stesso opcode.
Cinque sorgenti invalidi rifiutati; native PE e bounded C11 rifiutano
il corpus senza alterare i file destinazione preesistenti.

**Probe puntuale di capacita':** sorgente solo scalare con 20 stringhe:
export IR ammesso per General-IR, indicazione corretta di target
disponibile, C11 General emesso; PE64 rifiutato senza sovrascrivere un
eseguibile preesistente. L'IR scala ancora correttamente per programmi
nativi preesistenti entro 16 stringhe.

## Verifiche di regressione finali

- `MACRO_A_RECORD_SCOPE_GATE.test.cjs`: **PASS**, 159 operazioni IR,
  record nominali, GC e accessi postfix su costruttori e risultati di
  funzione; 8 sorgenti errati respinti.
- `MACRO_A_DYNAMIC_IR_GATE.test.cjs`: **PASS**, 156 operazioni IR,
  7 input errati respinti.
- `MACRO_A_SCOPED_GENERAL_GATE.test.cjs`: **PASS**, 308 operazioni IR,
  stessa esecuzione su PE64 / bounded C11 / General storico C11 /
  General-IR tagged C11, inclusa prova GC e I/O.
- `MACRO_A_DUAL_BACKEND_GATE.test.cjs`: **PASS**, quattro eseguibili
  PE64 byte-identici agli originali GP36 su dati, stato, stdin e budget.
- Compiler GP36 e ZIP di release conservano SHA-256:
  compiler `edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`;
  ZIP `2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`.

## Cosa non e' stato fatto

Non e' stata completata la migrazione del parser `--general` storico
all'IR dei corpi; quest'ultimo continua a generare C11 direttamente.
La nuova IR copre piu' costrutti ma ancora non comprende i graph
o tutti i casi del linguaggio storico; la sua semantica numerica
continua a essere dichiarata distinta tra nativo e General.
Nessun `N3GValue`/record/GC nel PE64 diretto, nessun hardening
ASLR/unwind, nessun benchmark indipendente che dimostri superiorita'
in dimensioni o velocita' rispetto a C, nessuna qualifica ELF/Linux.
Non e' stata effettuata una prova GUI, non pertinente al compilatore.
La verifica positiva su un corpus non dimostra equivalenza universale.

## Prossima macrofase necessaria

**Migratore General→IR con gate differenziale sistematico**, per
sostituire il generatore C11 diretto senza perdere i costrutti residui
e con contratto di fallback esplicito; poi rappresentazione tagged e
GC nel PE64 con security hardening. Conservare la base GP36 quale
oracolo immutabile. Solo successivamente tentare NOD3 1.0.
