# Fronte C — sicurezza + ergonomica errori (audit2_sec)

Audit ostile fresco su head 986e985 (CI36). Perimetro: cure solo in
`src/nod3_general_frontend.h` + `src/nod3_closure_desugar.h`, nuovi
`tests/audit2_sec/`, `bench/audit2_sec/`. Build/test in copia /tmp.
Strumento: `probes.py` (27 probe ostili con atteso definito + 20
errori tipici classificati). Non ripetute le 14 probe di
`bench/migliora` (pkg/std/tools).

## Bug veri trovati e curati

Il pass di closure-desugaring gira **prima** dei limiti di nesting
del frontend e ricorreva senza guardie, copiando buffer di token
(~1 KB/token) a ogni livello:

| input ostile | prima | dopo |
|---|---|---|
| 800 parentesi annidate | rifiuto dopo ~4,7 s, peak ~775 MB (5000: timeout/OOM) | rifiuto definito 0,02 s |
| ~120 lambda annidate | **segfault** (frame stack ~68 KB: array `caps[256]`) | rifiuto definito `lambda nesting limit` (limite 64) |
| else-if ×2000, call-chain `f()()…` ×2000, `not`/`-` ×2000 | OOM (>512 MB) prima del rifiuto | rifiuto definito ≤0,1 s |
| programma valido, 8000 statement | 2,32 s, peak ~353 MB | 0,31–0,38 s, peak ~173 MB |

Cause e cure (token stream condiviso, parità PE64 per costruzione):
guardie di profondità espressione/statement in analyze+transform
del desugar (allineate a `GP_MAXDEPTH`; reset ai confini lambda,
limite lambda 64, limite call-chain 128); `caps` su heap; buffer
temporanei con capacità iniziale 16 token invece di 1024 (~1 MB
ciascuno, ritenuti fino a fine compilazione); liberazione degli
array token superati a ogni pass; script-wrap a due passate con una
sola allocazione; preallocazione esatta + shrink degli array token;
arena per statement top-level nel codegen (le stringhe codice sono
consumate dentro lo statement; prima ritenute tutte: memoria
quadratica nella dimensione del programma).

Nota onesta: il limite effettivo parentesi era già ~39 (il livello
frontend sale di 2 per parentesi), invariato. I nuovi limiti
(lambda >64, call-chain >128) rifiutano programmi prima accettati
solo in casi patologici; stessa decisione su entrambi i backend
perché il desugaring è condiviso. Nessun cambio di semantica per
programmi sotto i limiti; nessun cambio General-only.

## Probe ostili: già solidi (nessuna cura)

Capability: diretto, via lambda, via f-string, via import, via `?`,
shadow di builtin con param (definito), secondo `capabilities`,
root traversal/prefix/backslash/`./`/`//`/assoluto/concat runtime,
rename fuori root, sqlite fuori root: tutti rifiutati o
`capability_denied`. Intent: clausole duplicate/ignote, ops
enormi/negativi, host letterale non dichiarato (compile) e host via
variabile (runtime `capability_denied`), native sotto intent
rifiutato. Budget ops/output/memory/time: `budget_exceeded:*` con
repair. Import: `../`, assoluto, `pkg:../`, backslash, drive, UNC,
profondità, ciclo/self: rifiutati; pkg installato manomesso:
`package hash mismatch` a compile time. Native fn: senza
capability, in modulo importato, injection in lib/symbol, arity:
rifiutati. Codegen injection via stringhe/f-string/chiavi mappa/
nomi: nessun effetto. Overflow int annotato: errore definito;
div/mod zero: errore runtime con stack; ricorsione: limite 256
definito. Parser: NUL, ident/stringa/numero enormi, unicode in
stringa ok, byte non-UTF8 in stringa passano (str = byte, da spec).

## Ergonomica errori (20 casi, `probes.py --ergo-only`)

**19/20 fermati da `--check`** con `file:linea:colonna`, 11 anche
con `repair:{...}` meccanico; 1 runtime definito (index OOB
costante, con stack). Confronto misurato su 4 casi equivalenti:
Python `py_compile` ne ferma 0/4 (typo/tipi/arity/chiave sono
runtime; NameError ha did-you-mean), Node `--check` 0/4 e a runtime
3/4 sono silenziosi (`1+"a"` stampa `1a`, arity mancante → NaN,
chiave assente → undefined). Qualitativo dichiarato: i traceback
Python/Node danno più contesto di stack su errori runtime; NOD3
sposta la diagnosi a compile time e aggiunge repair applicabili
da un agente, che nessuno dei due offre.

Messaggi peggiori curati: `def`/`class`/`function` Python/JS-ismi
(prima: `expected ';'` fuorviante; ora hint `fn`/`type`, le parole
restano nomi di variabile validi), apici singoli (hint doppi apici),
`for x in <map|str|num>` letterale (prima runtime criptico
`expected a string`; ora compile error con hint `for k, v in m` /
`chars(s)` / `range`), errori import senza posizione (`1:1 near ''`
→ posizione dell'import nel file importatore, anche profondità e
path unsafe), BOM UTF-8 accettato (prima `unexpected character`
1:1), identificatore non-ASCII e numero non finito con token e
spiegazione nel messaggio.

## Gate (copia /tmp)

- Build GCC e Clang `-Wall -Wextra -Werror`: OK
- `tests/general_regression.py`: 100 checks PASS
- `tests/parity/run_parity.py`: General 74/74 PASS; native IR79
  SKIPPED (serve Windows+unified; SKIPPED non è PASS)
- `tests/check_consistency.py`: PASS
- `tests/fuzz_parser.py` 600 casi: 0 crash/timeout
- `tests/agent_integration.py` 12/12, `tests/m14_packs_integration.py` 13/13
- `tests/audit2_sec/test_audit2_sec.py`: 30/30 (GCC e Clang)
- ASAN+UBSAN `--check` su tutti `examples/general/*.n3`: 0 report
  (ha anche beccato e fatto correggere un UAF introdotto dalla
  prima versione della cura import-position)

## Residui dichiarati (severità)

1. **Media — native fn è FFI fidata**: con `capabilities native`
   si dichiara `system` da libc e si esegue (per design: è codice
   nativo arbitrario); una firma dichiarata sbagliata
   (`strlen -> str`) segfaulta invece di un errore definito.
   Non correggibile nel frontend senza conoscere la vera firma:
   il confine va dichiarato dove si documenta `native`.
2. **Media — peak memoria compilatore**: 8000 statement ~173 MB.
   Radice: `GPToken` ~1 KB (`char s[1024]`) e ~3 copie vive per
   pass. Cure vere: token più piccolo o internamento stringhe
   (tocca tutti i backend, fuori perimetro).
3. **Bassa — symlink**: root capability plain (cwd) e import di
   file seguono symlink fuori dall'albero (lexical only, già
   dichiarato nel codice; root anchored e agent mode negano).
   Il codice importato resta capability-checked.
4. **Bassa — ergonomica residua**: `for x in m` con `m` variabile
   mappa e `s[0]` su variabile str restano errori runtime
   (definiti, con stack, ma messaggio generico); typo in
   `import srot;` non suggerisce `sort`.
