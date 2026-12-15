# NOD3 — N3TIR42: PE64 numerico IEEE-754 diretto
Data: 17 novembre 2026.
Workspace: `D:\PROJECTS\NOD3_GP22_WIN`.
**GO limitato: subset numerico nativo verificato. HOLD: PE64 tagged/GC,
General nativo completo, hardening e NOD3 1.0.**

## Risultato implementato sul PC

`src/nod3_ir42_native_num.h` e' un nuovo backend che emette istruzioni
**x86-64 SSE2 direttamente nell'immagine PE32+**, riusando il writer PE
esistente. L'utente non deve installare, invocare o collegare un compilatore
C/assembler/linker per generare l'eseguibile finale una volta disponibile
`build_general/unified/nod3c_unified.exe`.
Le sole importazioni OS del PE numerico sono quelle KERNEL32 usate dal
writer per console ed uscita. **MSVC e' stato impiegato per ricompilare
il compilatore NOD3 e produrre gli eseguibili C11 oracolo durante la
qualificazione, NON per creare i PE64 numerici.**

CLI:
```bat
build_general\unified\nod3c_unified.exe --ir42-native-num examples\general_ir\native_num_ieee754.n3 numeric_demo.exe
numeric_demo.exe
```
Script diretto equivalente, senza MSVC:
```bat
BUILD_NOD3_NUMERIC_PE_WINDOWS.bat
```
Accetta `source.n3` e `output.exe` opzionali; senza argomenti
genera `build_general\unified\nod3_numeric_demo.exe`.
**Lo script di build e' stato effettivamente eseguito in un gate e
ha generato un PE byte-identico al comando compiler diretto.**

## Caratteristiche implementate

- Tipo `num` come double IEEE-754 in slot/stack a 64 bit; `int` e
  `bool` sono rappresentati nel proprio subset numerico, non come
  oggetti General `N3GValue`.
- `+`, `-`, `*`, `/` SSE2 e confronti, negazione, `not`, `and/or`
  corto circuito, `if/else`, `while`, funzioni con fino a quattro
  argomenti e ricorsione, funzioni richiamate prima della dichiarazione.
- Modulo `%` con resto firmato come `fmod`, per operandi interi esatti.
- Verifica di non-finitudine, divisione/modulo per zero e verifica
  delle assegnazioni/ritorni `int`: devono essere esatti e rientrare
  in `+/-9007199254740991`. In caso di violazione uscita **2**.
- Stampa di `int` in decimale; stampa `num` deliberatamente limitata
  ai valori rappresentabili esattamente con **al massimo sei cifre
  dopo il punto decimale, |valore| <= 1e9**. La formattazione segue
  General sui casi qualificati, inclusa notazione scientifica per
  valori di modulo minore di `0.0001`, ad esempio `1e-06`.
  Un numero non rappresentabile nel contratto di output,
  come `1/3`, causa errore 2: **nessuna perdita silenziosa di cifre**.
- Input di linguaggio heap/string/record/list/map/graph/GC, opcode fuori
  subset, firma non supportata o ABI oltre quattro argomenti: rifiuto
  **prima di aprire o sovrascrivere il PE di destinazione**.
- `--ir36-ir`: il subset dinamico eleggibile dichiara
  `supported_targets: ["general-ir","pe64-numeric"]` e un profilo
  `runtime_profiles.pe64_numeric`. Un sorgente scalare N3TIR36
  mantiene l'array storico `supported_targets` e segnala la nuova
  opportunita' in `opt_in_targets`. GP36 resta un target separato.

## Evidenze realmente prodotte

1. `tests/MACRO_A_NATIVE_NUMERIC_GATE.test.cjs` — **PASS**.
   Fixture `examples/general_ir/native_num_ieee754.n3`.
   Un PE64 AMD64 autentico **8.192 byte** confrontato con
   l'eseguibile General C11 storico compilato da MSVC
   **203.264 byte**, con stesso stdout e uscita. La differenza
   di dimensione riguarda solo la fixture e non prova superiorita'
   generale rispetto a C. Verificati formato PE32+ AMD64,
   produzione via script .bat byte-identica, compatibilita' IEEE,
   **8 casi negativi** (3 fallimenti compile preservando output,
   5 fallimenti runtime con codice 2).
   Ricevuta: `build_general/unified/MACRO_A_NATIVE_NUMERIC_GATE.json`.

2. `tests/MACRO_A_NUMERIC_MATRIX_GATE.test.cjs` — **PASS**.
   **6 eseguibili PE64 diretti e 6 oracoli General C11** compilati ed
   eseguiti. Parita' di stdout e exit in tutti i casi. Copertura:
   chiamata forward, ricorsione fib, modulo firmato con valori
   negativi, `while`/rami, logica booleana e notazione scientifica
   al confine fra decimale fisso e scientifico.
   PE prodotti da 2.048 a 3.072 byte su casi brevi.
   Ricevuta: `build_general/unified/MACRO_A_NUMERIC_MATRIX_GATE.json`.

3. **Regressioni dopo la modifica** — PASS:
   `MACRO_A_DYNAMIC_IR_GATE` (156 IR, 7 invalidi),
   `MACRO_A_DUAL_BACKEND_GATE` (4 PE64 GP36 byte-identici),
   `MACRO_A_GENERAL_CORPUS_RUNTIME_GATE` (10/10 General,
   20 eseguibili C11, output/codici/file identici).

GP36 originale SHA-256:
`edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`.
ZIP GP36 originale SHA-256:
`2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`.

## Limiti strategici

N3TIR42 **NON** e' il runtime completo del General: niente
`N3GValue`, heap, radici/collector, stringhe, record, liste/mappe,
builtin I/O General, graph nativi o formattazione numerica arbitraria.
Il contratto decimale di sei cifre e' un limite reale; il PE64
puo' rifiutare programmi che il C11 General esegue.
Il writer continua senza rilocazioni/ASLR, metadati unwind o altre
qualifiche di produzione. L'esecuzione di 7 programmi numerici
in gate diversi non qualifica l'intero linguaggio ne' le prestazioni
su carichi di lavoro indipendenti. Linux/ELF non provato.

**Gate maggiore successivo:** non estendere all'infinito un backend
numeric-only; costruire l'ABI di valori tagged nativi, con memoria
gestita e radici esplicite, preservando GP36 come oracolo immutabile.
Solo dopo colmare builtins/graph, qualificare hardening e benchmark
di dimensione e velocita', e stabilire i criteri GO/NO-GO 1.0.
