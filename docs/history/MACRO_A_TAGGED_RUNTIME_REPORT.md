# NOD3 — Macro A: pipeline tipizzata unica + ponte runtime General

> **Rapporto della fase precedente.** Successivamente implementato
> `N3TIR38-v1` con `num/nil/any/list/map`, collezioni dinamiche verso
> `--general-ir`, gate da 146 op IR e 7 invalidi PASS. Stato corrente
> in `MACRO_A_DYNAMIC_IR_REPORT.md`. PE64 resta privo di valori tagged e GC.
Data: 17 novembre 2026. Operato su Windows, `D:\PROJECTS\NOD3_GP22_WIN`.
Esito: **GO** per il bridge tipizzato C11 tagged e per la pipeline condivisa.
**HOLD** per General completo, native tagged/GC, PE64 hardening e NOD3 1.0.

## Implementazione effettivamente consegnata
- `src/nod3_ir37_general_emit.h`: nuovo backend **C11 per il runtime
  General preesistente** (`include/nod3_general_runtime.h`). Traduce l'IR
  N3TIR tipizzato in N3GValue con type check, funzioni, locals e stack
  registrati quali radici GC, istruzioni aritmetiche, stringhe, I/O e CFG.
  Intermediazione IR, non un parser separato.
- `src/nod3_ir36_c11_emit.h`: `n3ir37_unified_cli` gestisce ora
  `--ir36-native`, `--ir36-c11`, `--general-ir`, `--ir36-ir` e
  `--ir36-json` attraverso **un caricamento, un parser dei corpi GP37,
  un passaggio di ottimizzazione GP32** e dispatch finale verso l'emettitore.
- `src/nod3c_unified_entry.c`: usa l'unico driver, mantenendo i comandi
  storici; `--help` descrive i due profili di runtime.
- `--ir36-ir`: schema N3TIR36-v1 conserva le annotazioni native e aggiunge
  `runtime_profiles`: PE64/C11 limitato = divisione intera esatta/heap
  monotono; General-IR = operazioni numeriche General IEEE-754,
  stringhe NUL-terminated e GC tracing.
- `tests/MACRO_A_SCOPED_GENERAL_GATE.test.cjs`: acceptance per **quattro**
  esecutori e due esperimenti differenziali di runtime, oltre ai casi
  negativi e alla conservazione della baseline.
- `examples/general_ir/`: sorgenti `fractional_division.n3`,
  `gc_cycle.n3`, script Windows e README.
- `examples/typed_control/control.n3`: ora include assegnazione di
  `let ready:bool=true` per qualificare SETCONST ottimizzato.
- Nessuna modifica al GP36 originale o al suo ZIP.

## Comandi
Da `D:\PROJECTS\NOD3_GP22_WIN` in prompt x64 VS:

```bat
BUILD_NOD3_UNIFIED_WINDOWS.bat
build_general\unified\nod3c_unified.exe --ir36-native examples\typed_control\control.n3 app.exe
build_general\unified\nod3c_unified.exe --ir36-c11 examples\typed_control\control.n3 bounded.c
build_general\unified\nod3c_unified.exe --general-ir examples\general_ir\gc_cycle.n3 tagged.c
cl /nologo /O2 /std:c11 /Iinclude /Fe:tagged.exe tagged.c
build_general\unified\nod3c_unified.exe --ir36-ir examples\typed_control\control.n3
```

Il PE64 viene generato direttamente senza toolchain esterno per il programma.
Il C11 richiede MSVC o un compilatore C11. `--general-ir` usa
`include/nod3_general_runtime.h` ed esegue allocazione/raccolta del General
esistente. Lo script `examples/general_ir/RUN_TAGGED_WINDOWS.bat`
riproduce la compilazione e l'esecuzione, ma il gate ha verificato
**i sorgenti** e gli eseguibili; lo script non e' stato provato separatamente.

## Gate effettivamente eseguito
`MACRO_A_SCOPED_GENERAL_GATE.test.cjs`: **1 suite PASS, 0 FAIL**, circa 19 s.

1. `examples/typed_control/control.n3` + `helpers.n3`: **308 istruzioni
   IR**, output letterale e contenuto `shared.txt` identici in PE64 diretto,
   C11 GP36 bounded, General storico C11 e nuovo General-IR tagged C11.
2. I/O testuale, shadowing, booleano costante/ottimizzato, funzioni con bool,
   `&&`/`||` short circuit e import con alias inclusi.
3. Test differenziale su `fractional_division.n3`: General-IR e General storico
   stampano `3.5`, PE64 termina con codice **2**. E' una differenza prevista:
   l'IR e' condiviso, i **profili numerici no**.
4. Test `gc_cycle.n3`: **17.000 concatenazioni**; General-IR e General
   storico completano con lunghezza `17001`. Il PE64 diretto termina
   con codice **2** esaurendo l'heap monotono (64 MiB nominali).
   Questa e' evidenza di recupero memoria in-process del **runtime General
   C11**, non di GC PE64.
5. Cinque programmi invalidi rifiutati, nessun PE parziale, versione/help
   verificati, compilatore GP36 e ZIP originali invariati.

`MACRO_A_DUAL_BACKEND_GATE.test.cjs`: **1 suite PASS, 0 FAIL**, oltre
4 fixture native con PE64 nuovi **byte-identici** a GP36. File, stdin,
ricorsione, esaurimento memoria e output C11 verificati dopo il refactor
dell'unico driver.

Ricevute verificabili:
- `build_general/unified/MACRO_A_SCOPED_GENERAL_GATE.json`
- `build_general/unified/MACRO_A_DUAL_BACKEND_GATE.json`
Binario sviluppato:
- `build_general/unified/nod3c_unified.exe`

## Confini e decisioni
**Macrofase A completa HOLD.** L'originale `--general` continua ad
avere proprio frontend dei corpi e genera C11 direttamente per il linguaggio
ricco. Soltanto il **sottoinsieme tipizzato** usa oggi un frontend comune.
Il ponte General-IR non rende il PE64 equivalente a General e non implementa
in nativo `num` frazionario, `nil`, `any`, `list`, `map`, `record`,
garbage collection, file system General, ASLR o unwind Win64.

Le annotazioni integer di N3TIR36-v1 non sono da sole una garanzia di
risultati integrali quando si emette General-IR: l'operazione `/` puo'
diventare `double`. I metadati `runtime_profiles` documentano questa
differenza. Il bridge non e' un interprete o ABI indipendente.

Non sono stati verificati Linux, benchmark contro C indipendente, stress
prolungati o script di dimostrazione fuori dal gate. Non dichiarare le
dimensioni binarie come prova di superiorita' prestazionale.

## Prossima macro-implementazione
Convergere il **frontend General completo** su un body IR semanticamente
versionato, con distinzione a livello IR fra `int` e `num`, tipo dinamico
`N3GValue`, root tracking dei lifetimes e controllo degli errori.
A quel punto implementare un runtime nativo tagged con mark/sweep e
list/map/record senza aggiungere un terzo parser. Solo dopo hardening
di PE64 (ASLR/reloc/unwind) e benchmark seri. Congelare GP36 come oracle.
