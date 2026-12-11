# NOD3 — R2: matrice preliminare General C11 / PE64 native

**Data:** 19 novembre 2026. **Fonte codice letta:** `src/nod3_ir37_control_core.h` (enumerazione builtin), `src/nod3_ir43_tagged_emit.h` (whitelist/emitter), `src/nod3_ir73_native_graph.h` (graph nativo). La matrice combina copertura statica, gate runtime e limiti dichiarati: **non** e' una certificazione di ogni input General.

## R2.D: 10/10 applicazioni General storiche in PE64 — 19 novembre 2026

Tutti i **10/10** programmi originali compilano in PE64 nativo e tutti i **10/10** risultano equivalenti alla precedente ricevuta dual-C11 su exit, stdout SHA e file effects (`MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE`). I tre programmi prima esclusi (`graph_bridge`, `graph_gc_bridge`, `hybrid_program`) sono ora compilati ed eseguiti con un emitter nativo generalizzabile per i grafi numerici: nodi `in!`/`v!`, operazioni `+,-,*,/,/?,?:`, vincoli `prove`, campionamento `seek` 5×101 e mappa General per i risultati. Due nuovi grafi indipendenti, i cinque casi di divisione protetta, i non-finiti e le mappe attraverso 88.000 allocazioni sono stati verificati con gate aggiuntivi, inclusi due C11 ricompilati per i nuovi fixture.

Il profilo grafi e' limitato a **4 moduli, 16 nodi/modulo, 4 input, 4 assi seek e 64 literal**. Graph fuori profilo: rifiuto fail-closed. **La parita' del corpus non prova ottimalita' di `seek`**: un test a due variabili con vincoli accoppiati rivela un candidato ammissibile subottimale nello stesso modo in PE64 e C11. Full General non e' certificato; auto-GC rimane opt-in, PE64 ASLR/unwind/root maps incompleti.

Rapporto `MACRO_A_N3TIR73_R2D_NATIVE_GRAPH_REPORT.md`. Il successivo paragrafo R2.C descrive **lo stato storico precedente**, non la situazione corrente.

---

## R2.C runtime: 7/10 applicazioni General originali — 19 novembre 2026

**36/36 builtin nominali non significa 10/10 programmi funzionanti.** Sul corpus storico `examples/general` inizialmente solo 1/10 compilava in PE64; con N3TIR72 `print` multi-argomento e `assert` con messaggio, ora **7/10 compilano** e tutte **7/7 sono state realmente eseguite** con exit/stdout/side-effect identici alla precedente ricevuta dual C11. Tre programmi restano fuori: `graph_bridge`, `graph_gc_bridge`, `hybrid_program`, perché richiedono lowering graph native. Tutti e tre vengono rifiutati con errore specifico senza toccare l'EXE preesistente.

`print(x)` usa il formatter storico limitato; `print(a,b,...)` usa conversione numerica esatta 15 cifre, cardinalita' per liste/mappe e un'unica newline, con temporanei managed. `assert(false,message)` emette la prima riga di stderr compatibile C11, **non** il callstack completo. Rapporto `MACRO_A_N3TIR72_R2C_GENERAL_CORPUS_REPORT.md`.

---

## Copertura nominale: 36 su 36 builtin General — R2.B4 19 novembre 2026

Ventidue builtin sono stati aggiunti e verificati su PE64 nel programma R2:
`sqrt`, `abs`, `floor`, `ceil`, `str`, `lower`, `contains`, `slice`, `split`, `join`, `read_text`, `write_text`, `append_text`, `file_exists`, `try_read_text`, `try_write_text`, `try_parse_int`, `read_stdin`, `env`, `args`, `try_write_text_atomic`, `try_claim_file_lock`.
Sono disponibili regressioni con doppio oracolo General C11, controlli di memoria e compatibilita' GP36. Dettagli in `MACRO_A_N3TIR61_R2A_MATH_STRINGS_REPORT.md`, `MACRO_A_N3TIR62_R2A2_SPLIT_JOIN_REPORT.md`, `MACRO_A_N3TIR63_R2A3_EXACT_STR_REPORT.md` e `MACRO_A_N3TIR64_R2B1_NATIVE_FILE_IO_REPORT.md`, `MACRO_A_N3TIR65_R2B2_TRY_FILE_IO_REPORT.md`, `MACRO_A_N3TIR69_R2B3_INPUT_ENV_REPORT.md`, `MACRO_A_N3TIR71_R2B4_ATOMIC_LOCK_REPORT.md`.

| Gruppo | Builtin | Stato Native tagged PE64 |
|---|---|---|
| Collezioni | `list`, `map`, `push`, `get`, `set`, `has`, `keys`, `range` | Implementati con vincoli di arita'/risorse |
| Ispezione e controllo | `type`, `assert`, `len`, `print` | Implementati con arita' limitate |
| Memoria | `gc`, `memory_used` | Implementati; GC esplicito nel default |
| Stringhe General | `lower`, `contains`, `slice` | Implementati in native con limite 32 KiB e semantica a byte, verificati in R2.A |
| Stringhe General | `split`, `join` | PE64 native R2.A2: liste segmentate, delimitatori byte-exact, limite risultato 32 KiB; PASS Windows |
| Stringhe General | `str` | Implementato R2.A3: formatter IEEE-754 a 15 cifre significative con aritmetica intera esatta; test PE64 e blob indipendente |
| Numerici | `sqrt`, `abs`, `floor`, `ceil` | Implementati e verificati nel PE64 R2.A, con limiti del formatter storico |
| File nativi WinAPI | `read_text`, `write_text`, `append_text`, `file_exists` | **PASS R2.B1**, max 32 KiB di lettura, path ANSI NUL-free <=259 byte, scritture non atomiche; test file reali, errori, due General C11 |
| File fallibili WinAPI | `try_read_text`, `try_write_text` | **PASS R2.B2**: mappe ok/value/error, not_found/open_failed/binary_unsupported/too_large/memory_budget, dual C11 sui casi comuni; path NUL-safe e GetLastError import condizionale |
| Parsing, stdin, processo | `try_parse_int`, `read_stdin`, `args`, `env` | **PASS R2.B3**: parse fino a ±2^53−1, stdin 1 MiB, args quote/backslash MSVC e lista segmentata (301 elementi), env presente/assente/vuota; 2 C11 e GC opt-in verificati |
| Persistenza atomica / lock | `try_write_text_atomic`, `try_claim_file_lock` | **PASS limitato R2.B4**: 8 processi scrittori, 64 collisioni `CREATE_NEW`, destinazione bloccata invariata, cleanup dei temporanei; lock testato con 3 processi concorrenti, attesa reale 50 ms e rilascio; dual General C11 sui casi comuni, GC 88000 allocazioni |

Nota: stringhe di base, concatenazione, confronto ed accesso collezioni sono implementati anche come opcode IR, non necessariamente come builtin General. Non confondere questi con `str()`, `split()`, ecc. Il validatore nativo rifiuta esplicitamente i builtin non supportati, invece di generare un PE parzialmente funzionante.

## Limiti di prodotto ancora vincolanti

- No graph nativo in questo target.
- Tetti: 16 funzioni, 4 parametri/funzione, 32 slot stringa/etichette di default, **48 con try_* non-B4** (12 slot privati), **64 con atomic/lock** (19 slot privati), 64 locali, 64 KiB code emitter, heap managed 64 MiB.
- Mappa nativa indicizzata su 256 bucket con collision checking; non certificata contro input avversari.
- Manca hardening PE64 production-grade: relocazioni/ASLR, x64 unwind completo, fuzzing.
- General C11 storico 10/10 non significa corpus General PE64 nativo 10/10.

## R2 — macro-implementazione scelta

1. **R2.A3 — GO limitato, blocco stringhe chiuso**: implementati e verificati 4 matematici e 6 stringhe (`str`, `lower`, `contains`, `slice`, `split`, `join`). `str(num)` usa codice x64 di formatter razionale esatto, confrontato con `%.15g` su 100.000 valori; `print(num)` conserva limiti separati. Il corpus nativo 10/10 di General resta NO-GO.
2. **R2.B4 — GO limitato persistenza atomica e locking**: implementati e verificati `try_write_text_atomic` e `try_claim_file_lock`, 8 writer simultanei, 64 collisioni, contesa reale, rollback dei tentativi pre-commit e doppio C11. Rimangono rischi power-loss e file temporanei orfani dopo crash; non e' una transazione multi-processo senza lock.
3. **R2.C graph**: non inglobare implicitamente; decidere graph nativo o edizione separata Core con documentazione esplicita.
4. **R2.D corpus**: inventario dei dieci programmi storici, tracciamento risultato atteso/output/exit/side effect, esecuzione PE64 per ciascuno oppure limitazione Core giustificata.

**Criteri di GO R2:** parita' semantica con entrambi gli oracoli dove applicabile, compilation failure atomic, regressioni negative, no GP36 changes e no regressioni `--ir43-native-tagged`; nessun GO globale basato solo su compilazione C.

**Stato:** R2.B4 **36/36 builtin General nominalmente implementati nel PE64** con test Windows limitati; graph, `print(num)` completo, file grandi/Unicode, corpus 10/10, ASLR/unwind e radici GC di produzione restano aperti. **NOD3 1.0 NO-GO.**
