# NOD3 — Macro A N3TIR41: graph nativi al General C11, root GC e routing verso IR
Data: 17 novembre 2026.
Workspace: `D:\PROJECTS\NOD3_GP22_WIN`.
Esito: **GO sul sottoinsieme General C11 verificato; HOLD per PE64 tagged, General completo e NOD3 1.0**.

## Implementazioni effettive

### 1. Graph nel body IR condiviso
`src/nod3_ir37_control_core.h` riconosce ora `graph "...n3" as alias;`,
le chiamate `alias(...)` e `alias_seek(...)`, le tipizza come map,
controlla il numero di input, i tipi numerici e il supporto a seek,
ed emette l'opcode `I41_GRAPH` (`graph-call` in JSON).
Lo schema `N3TIR41-v1` dichiara alias, arita', disponibilita' seek,
operazioni e `supported_targets: ["general-ir"]`.
Non viene inventata una seconda semantica dei graph.

`src/nod3_ir41_graph_emit.h` e' **un nuovo emettitore**, non un nuovo parser:
riutilizza `emit_c11_app_stream()`, il generatore di graph numerici del
progetto esistente. Converte poi i suoi output nello stesso map `N3GValue`
usato da `--general` storico, inclusi `proofs_ok` e `seek_found`.
`src/nod3_ir37_general_emit.h` integra i fragment graph C11 e l'opcode
nei corpi generati. Un `N3IR31Module` conserva un puntatore temporaneo
al `GPParser`, valido **solo durante la compilazione sincrona**.

### 2. Durata corretta delle radici GC tra chiamate
Prima, il C11 tagged estraeva gli argomenti dalla pila GC-rooted
**prima di chiamare** una funzione utente o builtin. Se la funzione
chiamata eseguiva `gc()`, valori creati dal chiamante potevano essere
raccolti mentre erano ancora necessari. Il nuovo lowering tiene gli
argomenti nella pila registrata `s[]` fino al ritorno della chiamata,
poi li rimuove e inserisce il risultato. Applicato a `I31_CALL`,
`I38_BUILTIN`, `I39_RECORD_NEW`; il graph bridge segue lo stesso contratto.
Non sono state modificate le regole del collector storico.
La fixture specifica richiama `gc()` **dentro** funzioni che ricevono
stringhe, liste e record appena allocati, combinando anche 48 iterazioni
con costruzione di record e chiamata a graph.

### 3. Instradamento esplicito del General
`src/nod3_ir36_c11_emit.h`, `src/nod3c_unified_entry.c`:
- `--general-ir`: percorso IR rigoroso, fallisce se il body non e' supportato;
- `--general-auto`: preferisce l'IR; se il lowering non riesce,
  ritenta con il General C11 storico, **annunciando sempre il backend**;
- `--general-legacy`: invoca esplicitamente il General C11 storico;
- `--general`: resta storico e **non viene cambiato silenziosamente**.

Il fallback auto e' consentito solo se il percorso IR non e' arrivato
all'emettitore; un errore di emissione IR non viene nascosto da un fallback.
Le destinazioni esistenti sono protette anche dal controllo di identita'
fisica `gp_same_existing_file`. Un errore dei due frontend non
sovrascrive l'output preesistente.

**Limite importante:** `--general-auto` non costituisce ancora una
prova di equivalenza universale e il General storico conserva limiti piu'
ampi (es. oltre 32 funzioni). Non e' stato sostituito il body parser
storico e non e' stato implementato PE64 tagged.

## Gate realmente eseguiti sul Windows del progetto

### N3TIR41 graph/GC
`tests/MACRO_A_GRAPH_GC_GATE.test.cjs` **PASS**.
Due backend reali (`--general-ir` e `--general`) per ciascuno:
- `examples/general/graph_gc_bridge.n3`: **203** IR op;
  graph, seek, record, root GC con chiamate annidate, 48 iterazioni;
- `examples/general/graph_bridge.n3`: **33** IR op;
  regressione bridge graph preesistente;
- `examples/general/hybrid_program.n3`: **137** IR op;
  bridge misto graph + record + GC preesistente.

**6 C11 compilati e 6 eseguiti**, output identico nei tre confronti.
Tre sorgenti graph invalidi rifiutati; i backend PE64/bounded C11/vecchio
JSON rifiutano i graph mantenendo i file destinazione preesistenti.
Ricevuta: `build_general/unified/MACRO_A_GRAPH_GC_GATE.json`.

### Routing
`tests/MACRO_A_AUTO_ROUTING_GATE.test.cjs` **PASS**.
Il router ha selezionato `backend=shared-ir` per il graph e generato
lo **stesso C11 byte-per-byte** di `--general-ir`. Per un programma con
34 funzioni ha selezionato esplicitamente `backend=legacy-general`,
generando lo **stesso C11 byte-per-byte** di `--general-legacy`.
Un sorgente con return di tipo invalido e' stato respinto da entrambi
senza alterare il file destinazione. **Due eseguibili compilati/eseguiti**.
Ricevuta: `build_general/unified/MACRO_A_AUTO_ROUTING_GATE.json`.

### Regressioni qualificate dopo i cambiamenti
- `MACRO_A_FULL_BUILTIN_GATE.test.cjs`: PASS; **36 builtin**, 23 funzioni,
  407 IR op, C11 tagged vs General storico;
- `MACRO_A_RECORD_SCOPE_GATE.test.cjs`: PASS; 159 IR op e 8 invalidi;
- `MACRO_A_DYNAMIC_IR_GATE.test.cjs`: PASS; 156 IR op e 7 invalidi;
- `MACRO_A_SCOPED_GENERAL_GATE.test.cjs`: PASS; 308 IR op, quattro target;
- `MACRO_A_DUAL_BACKEND_GATE.test.cjs`: PASS; quattro PE64 GP36
  **byte-identici** a quelli emessi dal compilatore congelato.

Compilatore GP36 storico SHA-256:
`edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`
ZIP GP36 storico SHA-256:
`2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`

Nessuna prova grafica o benchmark prestazionale condotti in questa fase;
non sarebbero prove della correttezza del backend.

## Corpus General storico: copertura completa degli esempi e differenziale runtime

In aggiunta ai sette gate sopra, sono state eseguite due verifiche
di convergenza sull'intero corpus di esempi General del repository,
**senza alterare i sorgenti originali**:

- `tests/MACRO_A_GENERAL_CORPUS_COVERAGE.test.cjs`: **PASS**.
  Tutti i **10 esempi su 10** (compresi moduli importati, graph,
  record, ricorsione, CLI e I/O) vengono compilati tramite
  `--general-auto` con **backend=shared-ir**, zero fallback.
  I dieci programmi compilano anche su `--general-legacy`.
  Ricevuta: `build_general/unified/MACRO_A_GENERAL_CORPUS_COVERAGE.json`.
- `tests/MACRO_A_GENERAL_CORPUS_RUNTIME_GATE.test.cjs`: **PASS**.
  **20 eseguibili C11 compilati e 20 eseguiti**, 10 con nuovo IR e
  10 con General storico. Confrontati codice di uscita, stdout
  (normalizzando soltanto CRLF/LF) e **hash SHA-256 dei file prodotti**
  in directory temporanee separate per ciascun backend.
  **10/10 equivalenze osservate.** Ricevuta:
  `build_general/unified/MACRO_A_GENERAL_CORPUS_RUNTIME_GATE.json`.

L'ultimo risultato non dimostra equivalenza universale per programmi
non presenti nel corpus, limite importante prima di un eventuale
cambio del backend General predefinito. Si raggiungono **nove gate
integrati PASS** in questa fase, non una certificazione di NOD3 1.0.

## Limiti / prossime decisioni
**Prossima macrofase:** completare le restanti differenze semantiche tra
`--general` storico e il body IR comune (grammatica, numerica, firme,
import e limiti), con corpus differenziale piu' ampio e fallback
misurabile. Solo dopo, valutare promozione controllata del router alla
modalita' predefinita. In parallelo alla convergenza, resta da progettare
un runtime PE64 che gestisca `N3GValue`, GC e graph, senza riscrivere la
release GP36; hardening PE, benchmark indipendenti e gate NOD3 1.0 sono
ancora mancanti. **NOD3 1.0: HOLD.**
