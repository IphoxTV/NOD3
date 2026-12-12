# Strumenti maturità 2 (blocco E, locale Linux 2026-12-12)

Tre strumenti nuovi in `tools/`, zero dipendenze, nessun cambio a
linguaggio/runtime/std. Misure e gate: `bench/maturita2/E.md`,
`bench/maturita2/test_e.py`. Il compilatore resta l'autorità:
`nod3c --check` valida, questi strumenti aggiungono ciò che il
compilatore non fa (lint, REPL, debugger di linea).

## Lint: `tools/nod3lint.py`

```sh
python3 tools/nod3lint.py [--json] [--no-check] [--jobs N] \
    [--strict-capabilities] <file-o-dir> [...]
```

Riusa `nod3c --check` (per i moduli libreria senza `main`, tramite
un root sintetico temporaneo nella stessa cartella che importa il
modulo con tutte le capability: la validazione è quella vera, gli
import relativi risolvono). Sopra, regole statiche conservative —
precisione sopra recall, nel dubbio silenzio:

| Codice | Sev. | Regola |
|---|---|---|
| `CHECK` | error | `--check` fallito (messaggio del compilatore) |
| `CAP001` | error | capability dichiarate ma categoria usata mancante |
| `CAP002` | error | `native`/`graphics` senza dichiarazione (il legacy non li copre mai) |
| `CAP003` | warning | solo `--strict-capabilities`: effetti senza dichiarazione, con la dichiarazione minima suggerita |
| `UNU001` | warning | `let`/`var`/variabile di `for` mai letta nella sua funzione |
| `UNU002` | warning | import mai usato — solo programmi root: in una libreria un import può essere ri-esportato a valle |
| `KEY001` | warning | chiave mappa letta che è un near-miss (1 edit/trasposizione) di una chiave definita nello stesso file; le chiavi mancanti leggono `nil` in silenzio |
| `QUA001` | ritirata | `len(str)` è O(1) su entrambi i target da maturità2 (lunghezza memorizzata General e PE64): la premessa quadratica non vale più |
| `QUA002` | warning | `slice(s, i, len(s))` copia-coda o `s = slice(s, ...)` in loop |
| `QUA003` | warning | accumulo stringa `s = s + ...`/`s += ...` in loop per-carattere |
| `QUA004` | warning | `keys(m)` ricostruito in loop che non muta `m` |

Ogni finding: `file:linea:col: CODICE severità: messaggio` più
`repair: ...`. Exit: 0 pulito, 1 finding, 2 uso/input illeggibile.

Scelte misurate, non gusti:

- `KEY001` usa solo chiavi definite nello stesso file. Aggiungere
  lo schema result-map (`ok`/`value`/`error`) produceva un falso
  positivo reale: `examples/general/web_app.n3` legge `["errors"]`
  accanto a `["error"]`. Anche la differenza di solo plurale è
  legittima e non segnalata.
- `QUA002` richiede che il loop iteri sulla stessa stringa:
  `len(arg)` dentro un loop su `argv` è limitato e resta in
  silenzio. Il tracking "known-str" è per scope (annotazione,
  letterale, chiamata che ritorna str), mai per nome globale.
- Le regole `CAP*` valgono solo per i programmi root: le
  capability le dichiara il root e coprono gli import; giudicare
  un modulo libreria da solo sarebbe un falso positivo strutturale
  (misurato su `std/graphics.n3`). L'uso transitivo lo impone
  `--check` sul root.
- Parametri mai usati non segnalati (firme/callback), shadowing
  con lo stesso nome segnalato solo se mai letto in quello scope,
  nomi `_`-prefissati esenti.

Confini dichiarati: analisi file-locale; `pkg:` e import non
risolvibili non giudicati; tipi dinamici non indovinati (le regole
QUA perdono le stringhe senza evidenza sintattica).

Blocco C: `--jobs N` (opt-in, default 1) lintta i file in
concorrenza — il `--check` per file domina — con finding in
ordine file, output byte-identico al sequenziale (`std/`:
5,68 s → 2,83 s con `--jobs 4` su questa VM).

## REPL: `tools/nod3repl.py`

```sh
python3 tools/nod3repl.py [--timeout SEC] [--strict]
```

Nessun interprete duplicato: compilazione incrementale. La
sessione (import + capability + `fn`/`type` + statement) viene
riassemblata, compilata con la toolchain vera (build veloce
blocco C: clang `-O0` + PCH del runtime quando disponibile,
fallback automatico) ed eseguita a ogni chunk; si mostra solo lo stdout
nuovo (il prefisso della storia rigiocata è diffato via, quindi
un `print` in storia non si ripete). Un chunk che non compila o
esce non-zero è **rollback**: non entra in sessione e lo stato
resta quello prima. Espressioni mostrate con formatter valori
(stringhe quotate, liste/mappe ricorsive con tetto profondità/
elementi); `let`/`var` e assegnazione a nome semplice mostrano il
valore; chunk multi-linea fino a parentesi bilanciate; meta
`:help :vars :show :reset :quit`. Prompt solo su tty: stdin
pipe è una sessione scriptata. `return`/`break`/`continue`/
`intent`/`fn main` sono errori definiti. Exit: 0 pulito, 1 se
`--strict` e qualche chunk è andato in errore, 2 uso.

Confini dichiarati: gli effetti esterni di un chunk rollbackato
(file scritti prima dell'errore) non si annullano; una storia che
stampa in modo non deterministico (ora, pid, file) rompe il diff
del prefisso e viene segnalata mostrando tutto l'output; ogni
eval costa una compilazione C della sessione (blocco C: 5 chunk
6,85 s → ~1,0-1,4 s a PCH calda su questa VM; resta il prezzo di
non duplicare la semantica in un interprete Python che
divergerebbe dal linguaggio vero).

## Debugger record/replay: `tools/nod3dbg.py`

```sh
python3 tools/nod3dbg.py prog.n3 [--break LINE] [--hit N] \
    [--watch EXPR ...] [--steps K] [--trace] [--replay] \
    [--timeout SEC] [--json] [-- args...]
```

`std/task_debug.n3` fa step su task cooperativi; questo
generalizza il replay a qualsiasi programma. Il sorgente root è
strumentato in una copia temporanea nella stessa cartella
(import relativi ok): una chiamata marker è inserita inline a
ogni inizio statement, preservando i numeri di linea originali
(gli errori del compilatore puntano alla linea vera). Dal flusso
marker il driver ricostruisce: stdout pulito del programma,
trace degli statement, stop ai breakpoint con valori watch
valutati alla linea del breakpoint, e i K step successivi a un
hit scelto (`--hit N --steps K` = stepping sulla registrazione).
`--replay` esegue due volte e verifica stdout/stderr/trace/exit
identici (determinismo, come `task_debug_replay` ma per
programmi interi); la divergenza è un risultato definito.

Exit: 0 pulito (replay identico, breakpoint colpito), exit del
programma propagato se non-zero, 2 uso/compilazione, 3 divergenza
replay, 4 linea non strumentabile o breakpoint mai colpito.

Confini dichiarati: batch, non interattivo — breakpoint e watch
si scelgono prima del run, perché il linguaggio non ha un canale
stdin vivo su cui fermarsi (`read_stdin` legge tutto); solo il
file root è strumentato, i moduli importati girano senza marker;
le watch devono essere in scope alla linea o la compilazione
fallisce con l'errore del compilatore; overhead = una `print`
per statement eseguito in `--trace`/`--steps`/`--replay`, ma
con `--break` da solo (blocco C) è strumentata solo la linea
del breakpoint (`statements_executed: null` in JSON): loop da
200k iterazioni 0,38-0,40 s totale contro 0,90-1,19 s in
`--trace`; un programma che
stampa da sé il prefisso marker `@@NOD3DBG@@` confonderebbe il
flusso. Per il debug interattivo resta `nod3.py build --debug`
con gdb/lldb sul C generato.
