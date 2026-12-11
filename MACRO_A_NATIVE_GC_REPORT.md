# NOD3 — N3TIR43/44: tagged PE64 nativo, heap gestito e GC esplicito
Data: 17 novembre 2026.
Workspace: `D:\PROJECTS\NOD3_GP22_WIN`.
**GO limitato per scalari e stringhe nel PE64 diretto, incluso GC esplicito.
HOLD per collezioni native, General completo, hardening e NOD3 1.0.**

## Codice effettivamente implementato

### ABI tagged nativo N3TIR43
`src/nod3_ir43_tagged_core.h`: rappresentazione NaN-boxing in **64 bit**:
- numeri: double IEEE-754 finiti;
- booleani: tag `0x7ff9` con payload 0/1;
- `nil`: tag `0x7ffa`;
- stringhe: tag `0x7ffb` con puntatore nei 48 bit inferiori.

`src/nod3_ir43_tagged_emit.h`: nuovo emettitore PE32+ AMD64
che usa la **stessa IR tipizzata condivisa**, senza convertire il
programma in C e senza assemblatore/linker esterni. Supporta
`int/bool/num/nil/str/any`, funzioni e chiamate annidate, variabili,
operatori numerici SSE2, confronto/scelta/cicli, stringhe letterali e
concatenazione dinamica, confronto fra stringhe, `len(str)`,
`type(value)`, `assert(bool)`, `gc()`, `memory_used()` e
stampa per i casi tipizzati qualificati. I controlli di tipo a runtime
sono espliciti; gli opcode non supportati sono respinti prima di
toccare il file di output.

### Heap e garbage collector N3TIR44
`src/nod3_ir44_gc.h` produce codice macchina AMD64 per una memoria
**gestita** tramite le importazioni Windows `GetProcessHeap`,
`HeapAlloc` e `HeapFree`. Le allocazioni stringa hanno layout
`[next:8][charged_size:8][length:8][payload]`; un elenco
di allocazioni e il budget corrente sono mantenuti nella sezione
`.data` del PE. Limite contabilizzato: **64 MiB**.

`gc()` esegue la scansione conservativa dell'area attiva dello stack
Windows, dalla propria frame fino alla frame di `main`. Riconosce
valori stringa con il tag esatto e ne trattiene gli oggetti; scollega
e libera con `HeapFree` le altre allocazioni, aggiornando
`memory_used()`. I riferimenti negli argomenti, nelle variabili
e nello stack di espressione continuano ad essere raggiungibili
attraverso funzioni annidate, come verificato nei test.
Le stringhe letterali sono nella sezione dati statica e non vengono
erroneamente liberate dal collector.

**Precisazione fondamentale:** il collector e' conservativo; parole
obsolete dello stack possono sembrare riferimenti validi e impedire
temporaneamente la raccolta di qualche stringa. Non sono ancora
presenti collection automatica o tracing di oggetti ricorsivi.
Il GC si attiva **solo** chiamando `gc()` esplicitamente; senza
safepoint la memoria non viene recuperata prima dell'uscita.

### Compatibilita' con GP36
Le modifiche al writer PE in `src/nod3_native_pe64_gp29.c`
sono compilate solo nel target N3TIR44 (macro N3IR43_FEATURE,
flag `n3ir43_active`) e aggiungono `HeapFree` soltanto in questo
target. Nessuna modifica all'eseguibile o allo ZIP GP36 congelati.
La regressione del percorso tradizionale confronta quattro PE64
**byte-identici** con la baseline precedente.

## Come usare il backend sul PC

Da `D:\PROJECTS\NOD3_GP22_WIN`, con il compilatore di sviluppo
gia' costruito:

```bat
BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_gc_demo.exe
```

Oppure, per un proprio sorgente:
```bat
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_tagged_gc.n3 my_tagged.exe
my_tagged.exe
```

Lo script batch opzionalmente accetta `source.n3` e `output.exe`.
**Non invoca MSVC, C, assembler o linker**, usando direttamente
`nod3c_unified.exe`. Nel gate ha prodotto lo stesso PE64
**byte-per-byte** della CLI.

## Evidenze reali qualificate

**Gate tagged:** `tests/MACRO_A_NATIVE_TAGGED_GATE.test.cjs`
PASS: programma N3TIR43 con funzioni, concatenazioni heap, confronti,
`any/nil/bool/num/str`, 6 casi negativi. Esito identico a
General C11 storico. Il suo PE64 diretto e' **16.384 byte**.
Ricevuta `build_general/unified/MACRO_A_NATIVE_TAGGED_GATE.json`.

**Gate GC:** `tests/MACRO_A_NATIVE_GC_GATE.test.cjs`
PASS: fixture `examples/general_ir/native_tagged_gc.n3`
con 180 allocazioni transitorie, `gc()` dentro funzioni con
stringhe vive, verifiche `gc() > 0`, decremento `memory_used()`,
stringhe ancora valide dopo la raccolta, `gc()` su heap vuoto.
Output osservabile identico a General-IR C11 e General storico.
Verificate import `HeapFree`, struttura PE32+ AMD64, byte-identita'
del batch/CLI. Il PE64 GC per questa fixture e' **9.216 byte**.
Ricevuta `build_general/unified/MACRO_A_NATIVE_GC_GATE.json`.

**Regressioni qualificanti PASS dopo N3TIR44:**
- `MACRO_A_NATIVE_TAGGED_GATE`: ABI e stringhe;
- `MACRO_A_NATIVE_NUMERIC_GATE`: N3TIR42 numerico, 8 negativi;
- `MACRO_A_DUAL_BACKEND_GATE`: 4 PE64 GP36 byte-identici,
  output/parita' C11 confermati;
- `MACRO_A_GENERAL_CORPUS_RUNTIME_GATE`: 10/10 esempi General,
  20 C11 eseguiti con output/exit/file concordi.

GP36 compiler SHA256:
`edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`.
GP36 ZIP SHA256:
`2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`.

## Limiti dichiarati e prossima macrofase

Non ci sono ancora liste/mappe/record nel PE64 tagged; per
supportarli servono rappresentazioni heap, scansione transitive
dei loro campi, gestione degli alias, crescita della memoria e
verifiche GC su grafi ciclici. Non e' sufficiente riutilizzare
il collector string-only: farlo rischierebbe liberazioni premature
di stringhe raggiungibili soltanto da contenitori.

Limiti espliciti di N3TIR44: massimo 16 funzioni, 4 argomenti per
funzione, 10 letterali sorgente (6 slot di metadata riservati),
32 KiB buffer codice PE, massimo 64 MiB heap contabilizzato,
stampante numerica del PE limitata a <=6 decimali esatti
entro +/-1e9, non equivalenza per ogni builtin General.
Il PE writer non dispone ancora di ASLR/relocazioni e unwind metadata.
Nessun benchmark prestazionale indipendente eseguito.

**Prossimo gate maggiore:** oggetti heap native per
liste/mappe/record con traversal del GC e root semantics verificabili
in funzione/ricorsione/alias. Successivamente colmare builtin I/O,
graph nativi, hardening e benchmark prima di considerare NOD3 1.0.
