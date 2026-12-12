# Blocco A (maturita3) — residui maturita2: JSON, token, loop nativo

Solo locale, nessun push. Perimetro: `include/nod3_general_runtime.h`
(+ freestanding per i nuovi simboli), `src/nod3_general_frontend.h`,
`std/json.n3`, gestionale (`bench/maturita/**`) per la conversione
idiomatica, `LLM_SPEC.md`/`LLM_SPEC_CORE.md`, `grammar/`,
`tools/nod3fmt.py`, `tools/nod3tools_common.py`, questo report +
`test_a.py`. Nessun nuovo builtin (92 invariati), nessuna semantica
nuova fuori da f-string e `?`, dichiarate in spec.

Metodo misura: stesso harness prima/dopo (albero `before` =
copia pre-blocco di src/include/std), run interlacciati ordine
alternato, mediana CPU processo figlio, GCC -O2. Macchina
condivisa con gli altri blocchi: valgono i rapporti interlacciati.

## 1. JSON ~48x Python → stringhe singleton + classificazione a range

### Trovato
parse_json 1.490.048 B: 463 ms contro Python 9,7 ms (~48x,
maturita2). Collo dichiarato: una slice 1-char allocata per byte
di input + GC ≈ metà del tempo, più `contains(tab, cur)` — una
`strstr` su tabella di 94 byte — per ogni byte dentro le stringhe.

### Cura
- Runtime: stringhe vuote e di 1 byte **internate** (257 singleton
  statici con header len/hash precalcolato). Risultati ≤1 byte di
  `slice`, letterali, `split`, `lower`, concat, `join`, `str`
  ritornano il singleton: zero allocazioni, zero addebito
  `memory_used()`/budget agent (dichiarato in spec), uguaglianza
  per puntatore con i letterali 1-char. Le stringhe sono
  immutabili e nessun percorso runtime scrive attraverso un valore
  stringa (`lower` copia prima; per len≤1 ora non copia affatto).
  Il GC semplicemente non trova i singleton nel suo indice: mai
  liberati, riusati dopo `n3g_cleanup`. Nessun builtin nuovo:
  la primitiva byte resta non necessaria a questo livello e
  avrebbe rotto la parità dei 92 nomi (PE64/grammar/consistency).
- `std/json.n3`: classificazione printable a confronti di range
  (`" " <= cur <= "~"`, esclusi `"` e `\`) invece di
  `contains(tab, cur)` in parse_string e json_escape; tabella
  rimossa. Semantica/error code identici (differenziale sotto).

### Misura (interlacciata, mediana CPU)
| programma | prima | dopo | delta |
|---|---|---|---|
| parse_json 1,49 MB | 472 ms/parse | 190 ms/parse | **−60%** |
| to_json stesso doc | 441 ms | 223 ms | −49% |
| slice 1-char ×2M + confronti | 154 ms, mem 96.350 | 98 ms, mem 494 | −37% |
| Python `json.loads` stesso file | 11,6 ms | — | residuo **~16x** |

### Residuo onesto
~16x Python (da ~48x). Resta un'iterazione interpretata per byte
di input: slice singleton, confronti, aritmetica pos controllata,
tick di statement boxed. Avvicinarsi ancora richiede o una
primitiva byte/span nativa (nuovo builtin: decisione di parità
PE64) o un parser JSON nativo nel runtime (semantica duplicata
std/runtime: sconsigliato). CSV beneficia dei singleton senza
modifiche (stesso scan a slice 1-char).

## 2. Token +8,5% → interpolazione f-string + operatore `?`

### Trovato
Gestionale 19.860 token contro Python 18.299 (+8,5%, regex
`misura.py`). Categorie residue (blocco C maturita2):
interpolazione assente (~250–350 token stimati), propagazione
errore T07 1,69x nonostante gli helper result.

### Cura
- **f-string** `f"totale {x} di {y}"`: il lexer la desugara in
  token core `("totale " + str(x) + " di " + str(y))`, quindi
  General e PE64 consumano token identici, nessun runtime nuovo.
  `{{`/`}}`/`\{`/`\}` letterali, espressioni annidate con stringhe
  e f-string interne, nessun format spec (`str()` semantics).
  Solo `f"` adiacente: una variabile `f` seguita da stringa era
  già errore di parse, programmi esistenti intatti. Plain string
  con `{...}` invariate.
- **Operatore `?`** di propagazione result, forme statement:
  `let x = e?;`, `var x: t = e?;`, `x = e?;`, `return e?;`,
  `e?;`. Desugar sugar condiviso: valuta una volta, se non è
  result map (`ok` bool) errore runtime definito
  `? requires result map`, se `ok` falso ritorna la mappa errore
  **inalterata** dalla funzione corrente (dentro una lambda:
  dalla lambda), altrimenti `value`. `?` in altre posizioni
  (argomento, operando binario, target index/field/compound) è
  errore di compilazione con hint: l'ordine di valutazione non
  sarebbe preservabile con un desugar a token. La funzione deve
  ritornare result/any: altrimenti il solito type mismatch.
- Tool allineati: grammar GBNF (fstring + `?` negli statement),
  `nod3fmt` (token f-string brace-aware), tokenizer condiviso
  lint/repl/dbg (f-string emessa come desugar: gli ident
  interpolati sono visibili, niente falsi UNU001).
- Gestionale convertito dove idiomatico: ~80 siti f-string in
  report/logica/modelli/util/io_dati, 8 siti `?` (import CSV/JSON,
  carica/salva stato, export, riga ordine).

### Misura
- Token gestionale (regex misura.py): **19.860 → 19.697**,
  +8,5% → **+7,6%** vs Python 18.299.
- Snippet propagazione: `let v = leggi(p)?;` 8 token contro
  25 della forma manuale let/if-return/unwrap.
- Onestà sulla metrica: la regex conta parole e punteggiatura
  *dentro* le stringhe, quindi una f-string a singola
  interpolazione costa quanto o più della concatenazione
  (`f"x {y}"` 6 token regex contro `"x " + y` 5): il guadagno
  misurato viene da `?`, rimozione di `str()` ridondanti e
  catene multi-interpolazione. In token BPE reali (LLM) la
  f-string è più corta della concatenazione; la regex non lo
  vede. Il residuo +7,6% resta quasi tutto strutturale
  (`;`, `{`, `let/var`, come da blocco C).

### Residuo
`?` non componibile in espressione (dichiarato, errore con hint);
niente format spec in f-string (usare std/format); comprehension
e lambda corta restano assenti (fuori da questo blocco).

## 3. Loop nativo +37% posizione errori → store solo dove serve

### Trovato
Loop nativo non-idioma 10M: +37,2% per due store di linea per
iterazione (maturita2 A). Gli store non erano eliminabili perché
il branch di bound-check chiama `n3g_error`, che legge la linea.

### Cura
- **Elisione provata**: `gp_statement` ritorna flag
  (NATIVE/LINE/KEEP). Uno statement nativo la cui espressione è
  solo load, letterali, confronti e bool (`gp_expr_noerror`: niente
  chiamate, indici, campi, aritmetica, stringhe) provabilmente
  non può dare errore: niente store di linea. Lo statement
  successivo che può errare scrive la propria linea prima di
  girare, quindi la posizione resta esatta (probe in test_a).
- **Stessa linea**: statement consecutivi sulla stessa riga
  riusano lo store già nel frame (KEEP traccia che lo statement
  precedente non ha toccato la linea del frame; un callee scrive
  solo il proprio frame). Vale anche per il tick GC/agent:
  `n3g_stmt_tick()`/`n3g_stmt_tick_depth()` senza store, ops
  budget e safepoint invariati.
- **Count-loop con fattore**: l'idioma guardato copre ora
  `acc+i+i`, `acc-i-i`, `acc+i*K`, `acc+K*i`, `acc-i*K`
  (K letterale 1..16) e le forme compound desugarate
  `acc=acc+(i)`, `acc=acc+(i+i)`, con guard
  `n3g_count_loop_ok_k` (room divisa per il fattore prima di
  ogni prodotto: niente overflow). Era esattamente la forma del
  bench +37%. Fallback checked identico, errore attribuito alla
  linea del `while` (approssimazione già dichiarata per
  l'idioma fattore-1).

### Misura (interlacciata, mediana CPU, 20M iterazioni)
| programma | prima | dopo | delta |
|---|---|---|---|
| loop nativo `totale+i+i` | 36,9 ms | 12,7 ms | **−66%** (idioma, niente store) |
| loop generale 2 accumulatori | 43,9 ms | 43,7 ms | −0,4% (store restano: possono errare) |
| fib28 | 3,19 ms | 2,98 ms | −7% |

### Residuo onesto
Un loop nativo generale i cui statement possono errare paga
ancora uno store per statement rischioso: è il prezzo della
linea esatta, ora pagato solo dove l'errore è possibile.
Eliderlo del tutto richiederebbe passare la linea come argomento
agli helper checked (refactor codegen ampio) o ricostruirla dal
return address: non fatto, dichiarato.

## Spec
`LLM_SPEC.md` 14.631 → 14.576 byte (−55), `LLM_SPEC_CORE.md`
5.076 → 5.151 (+75): f-string, `?`, singleton ≤1B in
memory_used; tagli compensativi altrove. Builtin invariati 92.

## Gate (eseguiti, GCC salvo dove detto)

- `bench/maturita3_a/test_a.py`: **323 checks PASS** — singleton
  (mem delta 0 su 200k slice, chiavi mappa, gc), JSON
  differenziale vs oracle Python (120 doc random + error code:
  EOF, trailing comma, numeri, escape, surrogati, depth, `1e999`),
  f-string (annidate, escape, errori definiti), `?` (forme,
  propagazione inalterata, non-result, posizioni vietate con
  hint), linea esatta dopo statement puro, count-loop
  fattore/compound/fallback, budget token gestionale.
- `tests/check_consistency.py`: PASS (2 WARN exempt preesistenti).
- `tests/general_regression.py`: PASS (90 checks GP01). Un primo
  run è caduto su `Permission denied` eseguendo `build_general/nod3c`
  mentre un altro blocco lo ricostruiva: rilanciato, PASS.
- `bench/maturita2/test_cross.py`: 708 casi differenziali PASS.
- `bench/maturita2/test_a.py`: PASS dopo un fix trovato da questo
  gate: l'elisione degli store puri aveva spostato la linea
  dell'errore *missing return* alla linea di ingresso funzione;
  ora l'epilogo scrive la linea dell'ultimo statement prima
  dell'errore (approssimazione: ultimo statement testuale, non
  ultimo eseguito, se i due differiscono).
- `tests/fuzz_parser.py` (600) e `tests/fuzz_extended.py`
  (3000+600+200): PASS, 0 crash/timeout.
- `bench/maturita/misura.py`: 40 scenari, 0 differenti, file
  identici vs gemello Python, token 19.697 vs 18.299.
- PE64 IR79: emit + emulatore Unicorn (helper di
  `bench/maturita2/test_b.py`) su programma con f-string, `?`,
  parse_json e count-loop fattore: output corretto, exit 0.
  Nota parità: `?` in una funzione con return tipizzato non-any
  è respinto dal frontend tipizzato PE64, come lo era la forma
  manuale `if (not r["ok"]) { return r; }`: nessuna regressione.
- Clang: build del compilatore + smoke programma con
  `-Wall -Wextra -Werror` OK; regressione completa sotto Clang
  non eseguita.
- Non verificato: esecuzione su Windows reale (solo emulatore),
  misura CSV separata (beneficio singleton dichiarato, non
  misurato), parità 69/69 (nessun runner individuato nel repo).
