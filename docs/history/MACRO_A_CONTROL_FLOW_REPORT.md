# NOD3 — Macro A, typed control-flow unificato (17 novembre 2026)

> Rapporto storico della fase a 300 IR op. **Stato successivo:** pipeline unica
> verso quattro esecuzioni, backend General-IR tagged, 308 IR op nel gate
> aggiornato e regressione GP36 PASS. Leggere `MACRO_A_TAGGED_RUNTIME_REPORT.md`
> per lo stato corrente.
**Stato verificato:** GO per il sottoinsieme tipizzato; HOLD per l'unificazione completa di NOD3 General e per la release 1.0.
Workspace Windows: `D:\PROJECTS\NOD3_GP22_WIN`.

## Intervento sostanziale
Nuovo file `src/nod3_ir37_control_core.h`, collegato **soltanto** al compilatore
`src/nod3c_unified_entry.c`. Il nuovo lowering sfrutta il tokenizer, l'import
resolver, la tabella di precedenza e le firme del frontend General preesistente.
Gli emettitori PE64 diretto e C11 condividono il medesimo flusso IR.
Lo storico GP36 (`src/nod3c_gp36_entry.c`, `src/nod3_ir31_core.h`,
`src/nod3_ir36_heap.h`, compiler e ZIP) rimane intatto.

### Funzionalita' implementate
- Scope lessicali e blocchi annidati, shadowing controllato, errore per dichiarazione
  duplicata nello stesso scope e per riferimenti fuori scope.
- `while` annidati e `break`/`continue` con label del loop corretto.
- `and`, `or`, `&&`, `||`, `not`: precedenza presa da `gp_prec`
  del General, semantica di short circuit con CFG e storage booleano interno.
- Inferenza dei tipi locali per inizializzazioni note `int`, `bool`, `str`.
- Ritorno `bool` dalle funzioni, stampa `true`/`false` tramite
  literal text, chiamate a funzione usate come statement con risultati scartati.
- Funzioni importate attraverso i moduli `.n3` con alias e namespace, e
  compatibilita' delle stringhe immutabili/I-O aggiunte precedentemente.
- `--help` e `--version` del solo compiler di sviluppo descrivono
  prodotto e limiti effettivi; nessuna falsa descrizione come compiler GP34.
- `--ir36-ir` esporta schema `N3TIR36-v1` con campo semantica
  `typed-control-v1` (non `GP36-typed-subset` dopo l'estensione).

### Programma riproducibile
- `examples/typed_control/control.n3`
- `examples/typed_control/helpers.n3`
- `examples/typed_control/RUN_NATIVE_WINDOWS.bat`

L'esempio e' la **stessa sorgente** compilata dal gate integrato.
Lo script compila direttamente PE64 (il compiler deve essere gia' costruito
con `BUILD_NOD3_UNIFIED_WINDOWS.bat`). Il suo target opera in
`build_general\unified\typed_control_demo`, non nei sorgenti.

## Accettazione eseguita realmente
`tests/MACRO_A_SCOPED_GENERAL_GATE.test.cjs`: 1 suite PASS, 0 FAIL.
Programma da due sorgenti, 300 istruzioni IR ottimizzate. Le tre esecuzioni
PE64 diretto, IR->C11 + MSVC e General->C11 + MSVC hanno emesso
lo stesso stdout letterale e lasciato il file `shared.txt` con contenuto
`second`. Le chiamate `effect()` non eseguite a causa del cortocircuito
non hanno prodotto output spurio; la chiamata statement esplicita ha
prodotto esattamente `999`.
Verificati import con alias, nesting dei cicli, shadowing, stampa booleana,
stringhe stabili, confronto, controllo di flusso e inferenza dei tipi.

Cinque input negativi respinti senza scrivere eseguibili:
1. variabile fuori dallo scope;
2. duplicazione nello stesso scope;
3. `break` fuori dal loop;
4. `continue` fuori dal loop;
5. `and` con tipo non booleano.

CLI help/version controllati. Compiler GP36 e ZIP ufficiale
SHA-256 invariati.

`tests/MACRO_A_DUAL_BACKEND_GATE.test.cjs`: 1 suite PASS, 0 FAIL,
**eseguita dopo il nuovo intervento**. Quattro programmi GP36 storici
continuano a generare EXE PE64 byte-identici con compilatore vecchio e
nuovo. Sono verificati file, stdin, ricorsione e chiusura controllata
con exit 2 per esaurimento dei 64 MiB.

Ricevute:
- `build_general/unified/MACRO_A_SCOPED_GENERAL_GATE.json`
- `build_general/unified/MACRO_A_DUAL_BACKEND_GATE.json`
Compiler di sviluppo: `build_general/unified/nod3c_unified.exe`.
La directory della build contiene soltanto i due report e il compiler.

## Confine di validita' e debito da risolvere
Il nuovo `nod3_ir37_control_core.h` e' deliberatamente una **copia isolata**
del core GP31 con modifiche sostanziali, per non mutare i sorgenti
storici GP36. Questo protegge la baseline ma lascia un debito tecnico:
**General usa ancora un parser/emettitore dei corpi differente**.
Il lavoro non equivale a un parser unico General completo.

Non supportati nativamente: `num` con risultati frazionari, `nil`,
`any`, `list`, `map`, `record`, GC in-process, percorsi I/O
General arbitrari, ASLR/unwind PE64 di produzione e output ELF Linux.
I 32767 byte di lunghezza testo, le 16 funzioni, 4 parametri, 64
locali/funzione e 32 KiB code buffer PE rimangono limiti concreti.

Semantica di `/`: per ora soltanto divisione esatta fra interi;
un risultato non integrale e' ancora errore, a differenza di General.
Non e' stato eseguito un benchmark contro C indipendente, dunque
nessuna pretesa di superiorita' prestazionale.

## Prossima macro-implementazione
**Non estendere ancora il fork con singole istruzioni.**
Il successivo intervento deve convertire il lowering di General
da emissione C diretta a IR di corpi davvero comune e rappresentazione
dei valori tagged, quindi sostituire i parser ridondanti. Solo dopo
introdurre GC nativo, collection types e backend PE64 completo.
L'architettura della prossima fase deve conservare la baseline GP36
come oracle e rifiutare le feature non implementate.
