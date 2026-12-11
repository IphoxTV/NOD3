# NOD3 — N3TIR39-v1: record nominali e radici GC lessicali

> **Checkpoint della fase precedente.** La fixture record e' stata
> successivamente ampliata per accesso diretto a campo su
> `Person(...)` e `celebrate(Person(...))`. Il relativo gate finale
> e' **PASS con 159 operazioni IR** (non piu' 146); il nuovo risultato
> si trova nel report `MACRO_A_FULL_BUILTIN_REPORT.md`.

Data: 17 novembre 2026.
Workspace operativo: `D:\PROJECTS\NOD3_GP22_WIN`.

## Stato e confini
**GO per sottoinsieme General tipizzato con record su C11 tagged.**
**HOLD per General completo, record/GC PE64 nativi, sicurezza PE produzione
e release NOD3 1.0.** GP36/ZIP storici intatti.

## Implementazione
1. `src/nod3_ir37_control_core.h`: usa il catalogo `GPType` gia'
   prodotto dal parser di firme General e lo incorpora nel modulo IR.
   Tipi nominali distinti da `int/bool/str/num/nil/any/list/map`.
   Constructor `Record(args...)`, accesso `p.field`, concatenazione
   di accessi `book.owner.age`, mutazione `p.field = expr`,
   controlli statici di arita', campi e tipo nominale.
   Opcode `record-new`, `record-get`, `record-set` con catalogo
   interni dei nomi campo.
2. Lo stesso lowering ora emette `root-clear` allo scadere degli scope
   annidati, sui percorsi `break` e `continue`, coprendo anche
   gli slot temporanei creati nel blocco. Nell'emettitore tagged
   `root-clear` azzera la radice `N3GValue` (diventa `nil`).
   Il collector rimane **quello del runtime General C11 esistente**.
3. `src/nod3_ir36_c11_emit.h`: nuove descrizioni IR
   `N3TIR39-v1` con `record_types` e informazioni sui singoli
   opcode. Le operazioni dinamiche rimangono ammesse soltanto da
   `--general-ir`, non da `--ir36-native` / `--ir36-c11`.
   **I `root-clear` interni dei programmi scalari vengono rimossi
   prima dell'ottimizzazione**: il percorso storico mantiene lo stesso
   stream, il suo JSON N3TIR36-v1 e i byte del PE GP36.
4. `src/nod3_ir37_general_emit.h`: tabelle nominali di campi/tipi
   generate in C11; riusa `n3g_record_create`,
   `n3g_record_get`, `n3g_record_set` e l'allocatore GC,
   senza reimplementare una seconda struttura record.
5. Nuova fixture `examples/general_ir/records_and_gc.n3`,
   gate `tests/MACRO_A_RECORD_SCOPE_GATE.test.cjs`.

## Accettazione realmente eseguita
**`MACRO_A_RECORD_SCOPE_GATE.test.cjs` PASS**: rebuild Windows x64
compiler, export `N3TIR39-v1`, compilazione MSVC del nuovo backend
General-IR e del General storico. **146 istruzioni IR ottimizzate,
13 opcode `root-clear`**, due record nominali (`Person`, `Bundle`),
costruzione di record annidati e accesso/mutazione ai campi.
Le due esecuzioni producono identico stdout normalizzato CRLF/LF:
```
Ada
29
30
Ada
30
two
nil
Person
Bundle
30
3
5
```
La riga `30` prima del `3` è il conteggio di 30 raccolte positive
dopo la fine dello scope che contiene `Person("transient",i,false)`:
indizio diretto di rilascio delle radici e recupero degli oggetti GC.
Le righe `3` e `5` provano il controllo di flusso con
`continue` e `break` dentro blocchi con record temporanei.
Senza tracciare individualmente gli oggetti non è una prova esaustiva
di assenza di perdite o di correttezza del collector su ogni grafo.

**8 casi non validi** rifiutati senza artefatti: campo inesistente,
costruttore con arità errata, campo costruttore del tipo sbagliato,
mutazione campo invalida, scambio di due tipi nominali distinti,
accesso/mutazione su scalare e variabile fuori scope.
**3 modalità non adatte** rifiutate: PE64, C11 bounded, JSON storico.
Le prime due non sovrascrivono file destinazione già presenti.
SHA-256 compiler GP36 e ZIP di release storici invariati.
Ricevuta: `build_general/unified/MACRO_A_RECORD_SCOPE_GATE.json`.

### Regressioni finali
- **`MACRO_A_SCOPED_GENERAL_GATE.test.cjs` PASS**:
  308 IR ops, quattro percorsi concordi, GP36 invariato.
- **`MACRO_A_DUAL_BACKEND_GATE.test.cjs` PASS**:
  4 PE64 byte-identici al compilatore GP36 congelato, test I/O,
  ricorsione e memoria.
- **`MACRO_A_DYNAMIC_IR_GATE.test.cjs` PASS**:
  ora 156 IR ops con `root-clear` per i programmi dinamici;
  7 input errati respinti, output identico a General storico.

Durante la regressione iniziale è stato individuato e corretto
un errore di classificazione: un opcode `root-clear` veniva
interpretato come una funzione dinamica su programmi scalari.
Il filtro ora esclude l'opcode da `has_dynamic` prima di effettuare
lo strip. Tutte le suite sopra sono state ripetute **dopo la correzione**.

## Limitazioni residue
L'implementazione non unifica il body parser del General storico
`--general`, che genera C11 direttamente e copre altri tipi di
istruzioni/builtin, graph ed import ricchi. Non supporta ancora
array/map indexed assignment nel nuovo IR, dichiarazioni di campi su
espressioni generiche, e tutti i costrutti del General completo.
**Gli opcode record sono per il backend tagged C11 soltanto.**
PE64 continua senza `N3GValue`, GC o record.
I limiti typed IR persistono: 16 funzioni, 4 parametri, 64 slot
locali, 128 stack slot, 4096 operazioni/funzione, ecc.
Il collector C11 usa il budget 64 MiB nominali del runtime General;
non c'è qualifica di RSS, throughput, sicurezza PE64 o Linux.
La pulizia della radice dopo uno scope non implica deallocazione
immediata: l'oggetto viene liberato solo alla successiva raccolta
se non è raggiungibile da altre radici.

## Prossima macrofase
Completare convergenza del General storico sul body IR, integrando
operazioni e costrutti mancanti con test di differenza semantica.
Poi introdurre `N3GValue` tagged e GC nel runtime PE64, senza
intaccare GP36. Infine hardening PE, benchmark contro C indipendente
e gate 1.0. **Non dichiarare NOD3 1.0 prima di questi risultati.**
