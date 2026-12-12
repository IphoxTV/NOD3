# Attriti B — errori e strumenti quotidiani (audit maturità NOD3)

Data: 2026-12-12. Repo locale `~/workspace/nod3/NOD3-main`, nessun push,
nessun file esistente modificato: probe in `/tmp/maturita-b/`
(`probe.py`, `cases/`, `packs/`, `tools/`, `results.json`), compilazioni
con `build_general/nod3c --general` verso scratch + `cc` verso scratch
(non `tools/nod3.py run/build`, che scriverebbe in `build_general/`).
Binari: `nod3c --version` = `NOD3 2.3.0-rc.7-dev`, Python 3.12.3,
cc Ubuntu 13.3.0. Confronto Python eseguito davvero sugli equivalenti
dei casi dove esiste un equivalente (33 casi).

## Verdetto in una riga

Il frontend è veloce e severo al punto giusto (check mediano 3 ms,
39/64 errori comuni fermati prima dell'esecuzione, zero crash/segfault
in 64 casi + 4 pack), ma **quando l'utente sbaglia davvero, il messaggio
spesso non dice dove né con quali valori**: gli errori runtime non hanno
mai file:linea (0/25), le posizioni compile-time puntano spesso al token
sbagliato, non c'è nessun "did you mean", e la repair meccanica copre
8/64 casi (6 utili). Strumenti: check/LSP/fmt esistono e sono rapidi;
lint, test runner, debugger generale, REPL e watch non esistono.

## Gravità

### P1 — da correggere prima di utenti veri

1. **Errori runtime senza posizione né valori.** Tutti i 22 errori
   runtime (exit 2) sono del tipo
   `[NOD3 runtime] division by zero ⏎   at main()` — nomi di funzione,
   mai `file:linea:col`, mai i valori coinvolti (indice 5 su lista di 2,
   chiave, campo record, path del file, argomento di sqrt). In un
   programma da 500 righe `at helper() / at main()` non localizza nulla.
   Python sullo stesso caso stampa file, linea, sorgente con caret e
   tipo/valore. È l'attrito quotidiano n.1, e colpisce anche gli errori
   dentro moduli importati (verificato: `at helper() / at main()`,
   nessun file). Lo stack annidato (caso 59) elenca le funzioni ma
   nessuna linea; la ricorsione infinita (52) stampa 12 frame `at f()`
   senza conteggio né ellissi; `main` che ritorna str (61) non stampa
   nemmeno lo stack.
2. **`nod3.py check a.n3 b.n3` ignora `b.n3` in silenzio** (rc 0 anche
   se `b.n3` è rotto; idem `nod3fmt.py a.n3 b.n3`). In CI è un falso
   verde: chi passa più file crede di averli controllati tutti.
   `nod3c --check` diretto invece rifiuta (rc 2 usage): il wrapper è
   più permissivo del compilatore, nel verso sbagliato.
3. **SQLite: parametro mancante = INSERT silenzioso di NULL.**
   `sqlite_exec(db,"INSERT INTO t(name) VALUES (?)",list())` ritorna
   `ok=true` e inserisce una riga con `name IS NULL` (verificato con
   query di conteggio). Asimmetria: la stessa cosa in `sqlite_query`
   dà correttamente `invalid_params`, e un parametro in più dà
   `invalid_params`. Corruzione dati silenziosa da un errore d'uso
   comunissimo (lista parametri disallineata).
4. **Posizioni compile-time spesso fuorvianti + nessun suggerimento.**
   Esempi esatti: variabile non definita `print(y);` →
   `1:1: unknown variable near ')'` (y è a 1:7, il nome non compare
   nel messaggio); typo `contatote` → `2:1 ... near ')'`, mentre
   Python dice `NameError: name 'contatote' is not defined. Did you
   mean: 'contatore'?`; rideclarazione → errore alla linea 3
   (`near 'print'`) invece della linea 2 duplicata; arity utente →
   `wrong function arity near ')'` senza nome funzione né
   attesi/ricevuti (l'arity builtin invece è esemplare: `len expects
   1..1 argument(s), received 2`); import std inesistente →
   `cannot import source: /tmp/.../cases/std/nosuchmod.n3 near ''`,
   cioè mostra solo il primo percorso provato (sotto la cartella del
   file) e suggerisce di creare `std/` nel progetto, senza elencare
   i percorsi cercati né suggerire `json` per `jsn`. Su 39 errori
   check: 10 finiscono `near ')'`, 5 `near ';'`, 4 `near ''`, 1
   `near '<eof>'`. Nessun messaggio contiene snippet sorgente o caret.
5. **Repair stretta e una volta dannosa.** `repair:{...}` presente in
   8/64 casi: alias noti (length/append/null), `;` mancante, let→var,
   capability, hint duplicato. I typo veri (`prnit`, `lenght`,
   `contatote`, `jsn`) non hanno repair né suggerimento: la lista è
   chiusa su alias previsti, non è edit-distance. Peggio: `a[0]=9;`
   (caso 41) produce `expected ';' repair:insert_before ";"`, e
   `nod3_agent.py repair` la applica davvero (`a[0];=9;`) restando
   poi bloccato — la quickfix LSP farebbe lo stesso. Inoltre la
   repair capability aggiunge `file_read "."` (root larga) senza
   chiedere, e gli errori del repair loop citano un percorso
   temporaneo (`/tmp/tmpXXX/prog.n3`) invece del file dell'utente;
   per gli hint l'output JSON cambia forma (`{"repair": {...}}`
   invece di `{"repair": "no_mechanical_repair", ...}`).

### P2 — attrito quotidiano serio

6. **Silenzio dove Python urla**: chiave mappa mancante → `nil` e il
   programma continua (28; documentato, ma un typo in chiave è
   invisibile); campo record typo → solo runtime `unknown record
   field` senza nome campo né lista campi, nonostante il tipo sia
   noto staticamente (30); `for c in "ab"` passa il check e muore a
   runtime con `indexing requires list or map` (42); chiamare un
   non-fn è runtime con frame interno `at __fn_dispatch()` (49);
   `"n="+n` muore con `expected a number` (63) mentre `1+"a"` è
   errore statico chiaro (10): asimmetria dipendente dall'inferenza.
7. **Un solo errore per volta.** File con 3 errori (58): riportato
   solo il primo. Con check a 3 ms il loop è sopportabile per un LLM,
   lento per un umano in editor (LSP: 1 diagnostica).
8. **Niente lint, niente warning.** Passano check puliti: variabile e
   funzione inutilizzate, codice irraggiungibile dopo `return`,
   shadowing, `if(true)`, import inutilizzato, chiave mappa typo.
   Nessun comando `lint` in `nod3.py` (sottocomandi: check/build/
   run/wasm/pkg; `lint/test/fmt/repl/--version` stampano l'help, rc 2).
9. **Test: solo libreria, nessun runner.** `std/test.n3` funziona
   (ok/FAIL, `got 4 want 5`, exit 1) ma: nessuna discovery/filtro/
   parallelo, un crash aborta l'intera suite (dichiarato nel file),
   `test_assert_eq` su liste/mappe uguali fallisce sempre (identità)
   e stampa `got <list:2> want <list:2>`, nessuna linea sorgente nei
   FAIL. Chi arriva da pytest/`go test` deve scriversi il main.
10. **Debug generale assente.** Solo `std/task_debug.n3` (step
    cooperativi task, non righe). Il C generato contiene `#line`
    (buono) ma `nod3.py build` compila `-O2` senza `-g` e senza modo
    di passare flag (niente CFLAGS, `CC` è solo il nome del
    compilatore): niente breakpoint/variabili dal percorso ufficiale,
    niente ASAN/coverage. gdb non è in questo ambiente (non è colpa
    del repo), ma il percorso documentato per usarlo non c'è.
11. **Iterazione run lenta per i pack.** `check` 2–3 ms, ma ogni
    `run` ricompila C con `-O2` senza cache: hello 0,41 s;
    programmi pack misurati (cc -O2 sul C generato): sqlite 2,09 s,
    gfx 2,25 s, https 3,46 s, ml 3,76 s. Python riesegue in ~30 ms.
    In più `nod3.py build/run` scrive sempre in
    `build_general/<stem>` (niente `-o`): due progetti con lo stesso
    stem si sovrascrivono, build parallele sullo stesso stem si
    pestano (da lettura di `tools/nod3.py`), e `build_general/` in
    questo repo ha già 380 file / 34 MB accumulati.
12. **LSP minimo ma onesto.** Funziona davvero: diagnostica in
    2–3 ms, documentSymbol, formatting, quickfix repair applicata.
    Mancano hover/completion/definition/rename/references/semantic
    tokens (risponde `-32601 method not found`), 1 sola diagnostica,
    eredita le posizioni fuorvianti del check, formatta anche codice
    rotto fondendo le righe (`let x = 1 print(x);`), scrive una copia
    temporanea accanto al file sorgente (cartella read-only =
    diagnostica degradata, da codice). Nessuna estensione editor né
    syntax highlighting nel repo (`grammar/` contiene GBNF per LLM).
    `nod3_lsp.py --help` non stampa nulla (aspetta stdin).

### P3 — rifinitura

13. **Formatter**: parità py/NOD3 verificata su campione e su
    `std/web.n3` (64 KB, 0,065 s py / 0,052 s n3), idempotente,
    stringhe/commenti preservati. Ma l'output canonico è brutto:
    `} type P {`, `} fn main() {`, `} return 0;` sulla stessa riga;
    righe vuote eliminate; niente `--check` per CI, niente stdin
    (`-` = file mancante), file extra ignorati, `nod3fmt.py` su
    input rotto/mancante/senza argomenti stampa traceback Python
    grezzi (la versione NOD3 esce rc 2 con messaggio, ma con offset
    byte, non linea:colonna); la versione NOD3 rifiuta path fuori
    cwd (`capability denied: path outside declared roots`).
14. **Doc**: `nod3fmt --docs` estrae solo `fn` con commento `#`
    precedente; tipi, native fn, modulo e parametri non documentati;
    firma grezza (`fn add(a,b)`). Nessun sito/API reference generato
    dagli std (25 KB di `std/README.md` a mano).
15. **Messaggi da migliorare a costo basso**: `unexpected character
    near ''` per `'hi'` (nessun hint sulle virgolette); `x++` →
    `expected expression near '+'` (nessun hint `x += 1`);
    `unsupported string escape` senza elenco escape validi;
    `unknown type near 'integer'` senza suggerire `int`;
    `range bounds error`/`slice bounds error` senza valori (Python:
    lista vuota / clamp — qui è scelta dichiarata, ma il messaggio
    non aiuta); JSON invalido → `invalid_json` senza posizione nel
    documento (Python: `line 1 column 2 (char 1)`).
16. **Check di una libreria**: `nod3c --check mylib.n3` (solo fn)
    fallisce `required: fn main() ... near '<eof>'`: chi scrive una
    libreria (o apre uno std in editor via LSP) vede un errore falso;
    il check passa solo dal programma che importa. Errori dentro la
    libreria importata invece riportano correttamente file e
    posizione del modulo (`mylib_bad.n3:1:25`).
17. **Tool secondari, `--help`**: `nod3pkg`, `nod3_serve`,
    `nod3proof`, `nod3_agent` hanno help argparse veri;
    `nod3canon --help` → `error: unknown command '--help'` rc 2;
    `nod3_embedded`/`nod3_mobile --help` stampano l'help ma rc 2;
    `wasm_target.py --help` e `nod3_lsp.py --help` silenziosi.
    `nod3.py --version` non esiste (help + rc 2) anche se
    `nod3c --version` sì.

## Cosa invece funziona bene (evidenza)

- **Severità statica**: arity builtin con numeri, tipi annotati,
  condizioni non-bool, assegnazione a let, rideclarazione, import
  mancante, break fuori loop, capability mancante: tutto fermato da
  `--check` in ~3 ms, prima di compilare C. Python molti di questi
  li scopre a runtime (o mai: `if 1:`, assegnazione a variabile
  nuova).
- **Errori come valori dove conta**: `try_read_text` →
  `false not_found`, `parse_json("{")` → `false invalid_json`,
  capability con repair azionabile. Exit code coerenti: check 1,
  runtime 2, uso 2, test fallito 1.
- **Nessun crash**: 64 casi + pack, zero segfault/hang; ricorsione
  infinita e overflow `pow` sono errori definiti.
- **LSP e repair esistono e girano** (non sono mock): quickfix
  applicata end-to-end, repair loop ripara alias/`;`/let/capability
  in 1 round ciascuno.

## Pack: casi limite e degradazione

Programmi sonda in `/tmp/maturita-b/packs/` (sqlite/https/ml/gfx,
~16 casi limite ciascuno), librerie assenti simulate con
`LD_LIBRARY_PATH` verso librerie finte in `/tmp/maturita-b/fakelib/`.

- **SQLite** (sistema 3.45.1): bene constraint (`sqlite_error:
  UNIQUE constraint failed: t.name`), SQL rotto con messaggio del
  motore, tabella mancante, multi-statement con parametri rifiutato,
  URI `file:` rifiutato `invalid_path`, handle forgiato/uso dopo
  close/doppia close = `invalid_handle`, parametro extra o di tipo
  sbagliato = `invalid_params`. Male: parametro mancante in exec =
  NULL silenzioso (P1.3); colonne duplicate sovrascrivono (dichiarato
  in docs); `open` in cartella inesistente =
  `sqlite_error: unable to open database file` (niente path).
  Degradazione: libsqlite3 illeggibile → `available=false`,
  `version=nil`, open → `sqlite_unavailable`, nessun crash (ma chi
  ignora `ok` e usa l'handle nil muore con `type mismatch: expected
  int at sqlite_exec()`).
- **HTTPS**: bene URL http/ftp/senza schema/vuoto = `invalid_url`,
  porta chiusa = `connect_failed`, CA inesistente = `tls_ca_invalid`,
  timeout 0/negativo = `invalid_timeout`. Dubbio: host
  `no-such-host-xyz.invalid` → `tls_handshake_failed` invece di
  `dns_failed` (in questo ambiente il resolver potrebbe rispondere
  comunque: non attribuibile con certezza al pack). Degradazione:
  libssl mascherata su tutti i nomi candidati → `https_unavailable`
  definito, nessun crash. Nota: l'ordine candidati Linux prova
  `libssl.so` prima di `libssl.so.3` (docs dicono `.so.3`): su una
  macchina dev si può caricare una copia diversa da quella dichiarata.
- **ML**: il pack più pulito. Mismatch matmul/add =
  `dimension_mismatch`, ragged = `invalid_shape`, non-numerico =
  `invalid_data`, vuoto/zero/negativo = `invalid_shape`, enorme
  (100000×100000) = `array_too_large` senza tentare l'allocazione,
  linreg degenere, kmeans k=0/k>n, overflow = `non_finite_result`,
  handle forgiato/chiuso = `invalid_handle`. Nessun appunto.
- **Graphics**: headless solido: size/mode invalidi definiti,
  batch con comando bogus rifiutato intero (hash frame invariato
  prima/dopo: atomicità verificata), colore 999 rifiutato, coordinate
  off-screen clippate, save gif = `invalid_format`, path cattivo =
  `open_failed`, PNG valido scritto (12.420 byte, 64×64),
  handle forgiato/doppia close = `invalid_handle`. Degradazione:
  senza DISPLAY `window` = `window_unavailable`, `auto` cade su
  headless; libX11 mascherata con DISPLAY impostato → stesso
  `window_unavailable`, nessun crash.

## Tabella completa dei 64 casi

Messaggio esatto (prefisso percorso accorciato, `repair:{…}` abbreviato;
testo integrale in `/tmp/maturita-b/results.json`). Valutazione =
azionabilità rispetto all'equivalente Python eseguito, o al
comportamento atteso da un utente Python/JS.

| Caso | Fase | Messaggio esatto | Repair | vs Python |
|---|---|---|---|---|
| 01 typo builtin prnit | check rc1 | `[NOD3 General] ERROR 01_typo_builtin.n3:1:1: undefined function near 'prnit'` | no | - niente did-you-mean |
| 02 typo lenght | check rc1 | `[NOD3 General] ERROR 02_typo_len.n3:1:7: undefined function near 'lenght'` | no | = posizione giusta, no suggerimento |
| 03 alias length (repair noto) | check rc1 | `[NOD3 General] ERROR 03_alias_length.n3:1:7: undefined function repair:{…} near 'length'` | sì | + repair |
| 04 alias append | check rc1 | `[NOD3 General] ERROR 04_alias_append.n3:2:1: undefined function repair:{…} near 'append'` | sì | + repair |
| 05 len 2 args | check rc1 | `[NOD3 General] ERROR 05_arity_builtin_many.n3:1:1: builtin arity: len expects 1..1 argument(s), received 2 near ')'` | no | = numeri chiari, pos. 1:1 |
| 06 len 0 args | check rc1 | `[NOD3 General] ERROR 06_arity_builtin_zero.n3:1:1: builtin arity: len expects 1..1 argument(s), received 0 near ')'` | no | = numeri chiari, pos. 1:1 |
| 07 fn utente pochi args | check rc1 | `[NOD3 General] ERROR 07_arity_user.n3:2:1: wrong function arity near ')'` | no | - no nome/attesi/ricevuti |
| 08 fn utente troppi args | check rc1 | `[NOD3 General] ERROR 08_arity_user_many.n3:2:1: wrong function arity near ')'` | no | - no nome/attesi/ricevuti |
| 09 annotazione int=str | check rc1 | `[NOD3 General] ERROR 09_type_annot.n3:1:1: static type mismatch: expected int, got str near ';'` | no | + statico, pos. vaga |
| 10 num+str | check rc1 | `[NOD3 General] ERROR 10_type_op.n3:1:1: static type mismatch: incompatible binary operands near ')'` | no | + statico, tipi non nominati |
| 11 if(1) | check rc1 | `[NOD3 General] ERROR 11_cond_nonbool.n3:1:1: static type mismatch: expected bool, got int near ')'` | no | + statico (Py accetta) |
| 12 import std inesistente | check rc1 | `[NOD3 General] ERROR 12_import_missing_std.n3:1:1: cannot import source: std/nosuchmod.n3 near ''` | no | - percorso fuorviante |
| 13 import file inesistente | check rc1 | `[NOD3 General] ERROR 13_import_missing_file.n3:1:1: cannot import source: nope.n3 near ''` | no | = |
| 14 import jsn (typo json) | check rc1 | `[NOD3 General] ERROR 14_import_typo_json.n3:1:1: cannot import source: std/jsn.n3 near ''` | no | - no suggerimento json |
| 15 parentesi mancante | check rc1 | `[NOD3 General] ERROR 15_paren_missing.n3:1:8: expected ')' near ';'` | no | = |
| 16 graffa mancante | check rc1 | `[NOD3 General] ERROR 16_brace_missing.n3:1:11: unterminated function body near '{'` | no | = |
| 17 punto e virgola mancante | check rc1 | `[NOD3 General] ERROR 17_semicolon.n3:2:1: expected ';' repair:{…} near 'print'` | sì | + repair |
| 18 variabile non definita | check rc1 | `[NOD3 General] ERROR 18_undef_var.n3:1:1: unknown variable near ')'` | no | -- nome assente, pos. 1:1 |
| 19 typo variabile (contatore->contatote) | check rc1 | `[NOD3 General] ERROR 19_undef_var_typo.n3:2:1: unknown variable near ')'` | no | -- Py suggerisce contatore |
| 20 funzione non definita | check rc1 | `[NOD3 General] ERROR 20_undef_fn.n3:1:1: undefined function near 'foo'` | no | = |
| 21 rideclarazione let | check rc1 | `[NOD3 General] ERROR 21_redeclare.n3:3:1: duplicate local variable repair:{…} near 'print'` | sì | - linea sbagliata (3 vs 2) |
| 22 assegna a let | check rc1 | `[NOD3 General] ERROR 22_assign_let.n3:2:3: assignment to immutable let repair:{…} near '2'` | sì | + repair |
| 23 assegna a non definita | check rc1 | `[NOD3 General] ERROR 23_assign_undef.n3:1:3: assignment to unknown variable near '2'` | no | + statico (Py crea var) |
| 24 divisione per zero | run rc2 | `[NOD3 runtime] division by zero ⏎   at main()` | no | - no linea |
| 25 modulo zero / non-int | run rc2 | `[NOD3 runtime] modulo by zero ⏎   at main()` | no | - no linea |
| 26 indice fuori range | run rc2 | `[NOD3 runtime] list index out of bounds ⏎   at main()` | no | - no linea/indice/len |
| 27 indice negativo | run rc2 | `[NOD3 runtime] invalid index ⏎   at main()` | no | - Py indicizza da fine |
| 28 chiave mappa mancante | run rc0 | `nil ⏎ dopo` | no | -- silenzioso nil (Py KeyError) |
| 29 chiave mappa num | run rc2 | `[NOD3 runtime] expected a string ⏎   at main()` | no | - no linea/tipo atteso chiaro |
| 30 campo record typo | run rc2 | `[NOD3 runtime] unknown record field ⏎   at main()` | no | -- runtime, no campo/suggerimento |
| 31 ctor record arity | check rc1 | `[NOD3 General] ERROR 31_record_ctor_arity.n3:2:1: wrong record constructor arity near ';'` | no | - no attesi/ricevuti |
| 32 campo record tipo errato | check rc1 | `[NOD3 General] ERROR 32_record_field_type.n3:2:1: static type mismatch: expected num, got str near ';'` | no | + statico |
| 33 read_text file mancante | run rc2 | `[NOD3 runtime] cannot open file for reading ⏎   at main()` | no | - no path/linea |
| 34 try_read_text file mancante | run rc0 | `false not_found` | no | + result map |
| 35 JSON invalido | run rc0 | `false invalid_json` | no | + result map, ma no pos. nel JSON |
| 36 JSON ok forma errata (accesso) | run rc2 | `[NOD3 runtime] expected a number ⏎   at main()` | no | - messaggio fuorviante |
| 37 sqrt(-1) | run rc2 | `[NOD3 runtime] sqrt negative ⏎   at main()` | no | - no linea/valore |
| 38 virgolette singole | check rc1 | `[NOD3 General] ERROR 38_single_quotes.n3:1:7: unexpected character near ''` | no | - near vuoto, no hint |
| 39 null invece di nil | check rc1 | `[NOD3 General] ERROR 39_null.n3:1:1: unknown variable repair:{…} near ')'` | sì | + repair |
| 40 operatore ++ | check rc1 | `[NOD3 General] ERROR 40_increment.n3:2:3: expected expression near '+'` | no | - no hint x+=1 |
| 41 a[i]=v | check rc1 | `[NOD3 General] ERROR 41_index_assign.n3:2:5: expected ';' repair:{…} near '='` | sì | -- repair dannosa |
| 42 for su stringa | run rc2 | `[NOD3 runtime] indexing requires list or map ⏎   at main()` | no | - runtime criptico |
| 43 break fuori loop | check rc1 | `[NOD3 General] ERROR 43_break_outside.n3:1:1: break outside loop near ';'` | no | + statico |
| 44 capability mancante read | check rc1 | `[NOD3 General] ERROR 44_capability_denied.n3:2:7: capability not declared: file_read required by try_read_text repair:{…} near 'try_read_text'` | sì | + repair, ma root "." larga |
| 45 let print=1 | check rc1 | `[NOD3 General] ERROR 45_reserved_name.n3:1:1: reserved identifier near 'print'` | no | = |
| 46 stringa non terminata | check rc1 | `[NOD3 General] ERROR 46_unterminated_string.n3:1:7: newline in string near '"abc);'` | no | = |
| 47 escape invalido | check rc1 | `[NOD3 General] ERROR 47_bad_escape.n3:1:7: unsupported string escape near '"a'` | no | = no escape validi elencati |
| 48 confronto num<str | check rc1 | `[NOD3 General] ERROR 48_compare_types.n3:1:1: static type mismatch: incompatible binary operands near ')'` | no | + statico, tipi non nominati |
| 49 chiamata non-funzione | run rc2 | `[NOD3 runtime] type mismatch: expected fn ⏎   at __fn_dispatch() ⏎   at main()` | no | - runtime, frame interno |
| 50 push su num | run rc2 | `[NOD3 runtime] push requires list ⏎   at main()` | no | - no linea/tipo ricevuto |
| 51 assert false con msg | run rc2 | `[NOD3 runtime] boom atteso ⏎   at main()` | no | = msg presente, no linea |
| 52 ricorsione infinita | run rc2 | `[NOD3 runtime] recursion depth exceeded ⏎   at f() ⏎   at f() ⏎   at f() ⏎   at f() ⏎   at f() ⏎   at f() ⏎   at f() ⏎   at f() ⏎   at f() ⏎   at f() ⏎   at f() ⏎   at f()` | no | - 12 frame, no conteggio/linea |
| 53 range invertito | run rc2 | `[NOD3 runtime] range bounds error ⏎   at main()` | no | - Py lista vuota |
| 54 slice oltre fine | run rc2 | `[NOD3 runtime] slice bounds error ⏎   at main()` | no | - Py clampa |
| 55 join elementi num | run rc2 | `[NOD3 runtime] join requires a list of strings ⏎   at main()` | no | - no indice/tipo elemento |
| 56 funzione duplicata | check rc1 | `[NOD3 General] ERROR 56_dup_fn.n3:2:1: duplicate function, graph or record type near '('` | no | - near ( |
| 57 main con parametri | check rc1 | `[NOD3 General] ERROR 57_main_params.n3:1:1: required: fn main() with zero parameters near '<eof>'` | no | - near eof |
| 58 3 errori nello stesso file | check rc1 | `[NOD3 General] ERROR 58_multi_error.n3:1:1: undefined function near 'prnit'` | no | - solo 1° errore |
| 59 errore runtime in fn annidata | run rc2 | `[NOD3 runtime] division by zero ⏎   at inner() ⏎   at middle() ⏎   at outer() ⏎   at main()` | no | - fn sì, linee no |
| 60 pow overflow non-finito | run rc2 | `[NOD3 runtime] pow overflow ⏎   at main()` | no | - no linea/valori |
| 61 main ritorna str | run rc2 | `[NOD3 runtime] main must return number or nil` | no | - no stack |
| 62 tipo sconosciuto annotazione | check rc1 | `[NOD3 General] ERROR 62_unknown_type.n3:1:1: unknown type near 'integer'` | no | - no suggerimento int |
| 63 str+num (f-string habit) | run rc2 | `[NOD3 runtime] expected a number ⏎   at main()` | no | -- "expected a number" fuorviante |
| 64 len(num) | run rc2 | `[NOD3 runtime] len requires str/list/map ⏎   at main()` | no | - statico mancato, no linea |

## Raccomandazioni in ordine di rapporto valore/costo

1. Runtime: aggiungere `file:linea` a ogni frame dello stack (il C
   generato ha già `#line`; serve propagare la posizione nel runtime)
   e i valori chiave nei messaggi (indice/len, chiave, campo, path).
2. `nod3.py check/fmt`: rifiutare argomenti extra (o controllare
   tutti i file) — una riga, chiude un falso verde CI.
3. SQLite exec/query: `invalid_params` se `len(params)` != numero di
   placeholder, in entrambe le direzioni.
4. Did-you-mean con edit-distance su funzioni/variabili/tipi/import
   std, e nomi attesi/ricevuti nell'arity utente e ctor record;
   correggere le posizioni `near ')'`/`near ''` e la linea della
   rideclarazione. Questo trasforma anche la repair da lista chiusa
   a meccanismo generale — ma mai applicare `insert ";"` quando il
   token è `=` (caso 41).
5. Warning (non errori) in `--check`: inutilizzate, irraggiungibile,
   import inutilizzato; `--check` accettare file-libreria con un
   flag o riconoscere l'assenza di main come libreria.
6. Strumenti quotidiani minimi: `nod3.py fmt/test` come sottocomandi,
   test runner con discovery, build con `-o` e cache del C compilato,
   flag `--debug` (`-g -O0`) documentato per gdb.
