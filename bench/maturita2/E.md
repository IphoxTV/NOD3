# Blocco E — strumenti (lint / REPL / debugger) — 2026-12-12

Perimetro rispettato: nuovi `tools/nod3lint.py`, `tools/nod3repl.py`,
`tools/nod3dbg.py`, `tools/nod3tools_common.py` (tokenizer +
formatter valori condivisi), `bench/maturita2/test_e.py`, questo
report, `docs/tools-maturita.md`. Nessun tocco a src/include/std/
spec/esempi, nessun push. Dettagli d'uso e confini:
`docs/tools-maturita.md`.

## Cosa c'era / cosa mancava

Audit `bench/maturita/REPORT.md` punto 8: "niente lint/REPL/
debugger generale". Esistenti: `tools/nod3.py` (check/build/run/
test/fmt/wasm/pkg), `nod3fmt` (+ self-hosted), LSP minimo
(diagnostica da `--check`), debugger task deterministico
`std/task_debug.n3` (step cooperativi + replay, non righe
sorgente). Nessun tick/audit di linea è esposto ai tools: il
debugger generale è quindi record/replay con strumentazione
sorgente, non breakpoint live su tick.

## Consegnato

1. **Lint** (`nod3lint.py`): riusa `nod3c --check` (moduli
   libreria via root sintetico temporaneo nella stessa cartella,
   tutte le capability concesse: validazione vera, import
   relativi ok) + analisi statica Python conservativa:
   `UNU001/002` unused var/import (import solo su root: in
   libreria può essere ri-esportato), `KEY001` typo chiave mappa
   near-miss di chiave definita nello stesso file, `CAP001/002`
   capability mancanti (solo root; `CAP003` strict opt-in per il
   legacy), `QUA001-004` pattern quadratici noti (len(str) in
   loop sulla stessa stringa, slice-coda/re-slice in loop,
   accumulo stringa per-carattere, keys(m) ricostruito).
   Messaggi `file:linea:col` + `repair:`, `--json`, exit
   0/1/2 definiti.
2. **REPL** (`nod3repl.py`): compilazione incrementale, stato
   persistente (import/capability/fn/type/statement), espressioni
   mostrate con formatter valori, multi-linea, meta
   `:help/:vars/:show/:reset/:quit`, rollback di chunk con
   errore compile/runtime (stato intatto, verificato), diff del
   prefisso stdout per non ripetere gli effetti della storia,
   errori definiti con linea rimappata `<repl>:N`, `--strict`.
3. **Debugger** (`nod3dbg.py`): generalizza il replay task a
   qualsiasi programma root: strumentazione inline a inizio
   statement (linee originali preservate), `--break LINE`
   `--watch EXPR` `--hit N` `--steps K` (stepping sulla
   registrazione), `--trace`, `--replay` con verifica
   stdout/stderr/trace/exit identici, `--json`, exit
   0/programma/2/3-divergenza/4-breakpoint mai colpito o linea
   non strumentabile. `task_debug_replay` esistente verificato
   in composizione (identico, t=100 virtuale).

## Misure (gate `test_e.py`, macchina condivisa con gli altri blocchi)

- **Falsi positivi corpus pulito: 0.** Gestionale maturità
  (7 file, 2.163 righe): 0 finding con `--check` e senza.
  Tre FP reali trovati e corretti durante la taratura, ognuno
  diventato regola/test: letture mappa dopo `:` scambiate per
  annotazioni di tipo; nome funzione scambiato per statement
  script (import ri-esportato segnalato); `KEY001` su chiave
  legittima `["errors"]` accanto a `["error"]` in
  `examples/general/web_app.n3` (schema result-map rimosso dai
  candidati, plurale escluso). Su `examples/general` (27 file,
  `--no-check`): 3 finding, tutti `UNU001` veri.
- **Tempo lint corpus gestionale:** 10-25 s con `--check`
  secondo contesa (dominato da `nod3c --check` sul grafo
  transitivo; il root da solo è 356 funzioni/19 moduli),
  0,6-1,6 s `--no-check`. Censimento std (39 file non-parity,
  `--no-check`): 1,5-3,5 s, 153 finding (`QUA001` 62, `QUA002` 7, `QUA003` 80,
  `UNU001` 4): pattern quadratici veri ancora in std (es.
  `bytes_of` con `while i < len(s)`), non falsi positivi —
  debito censito, fuori perimetro correggerlo qui.
- **REPL:** ~1,5 s/eval a macchina scarica (12 chunk in ~18 s;
  il solo `cc -O0` sul runtime header è ~1,0 s, PCH provata e
  scartata: il codegen domina). Sotto contesa con gli altri
  blocchi il gate ha misurato 2,9-4,1 s/eval: è il prezzo
  dichiarato di non duplicare la semantica in un interprete.
- **Debugger overhead:** loop 50.000 iterazioni, run pulito
  0,3-0,5 s contro 2,9-5,1 s strumentato con trace completo
  (build in cache in entrambi; ~9-10x, dominato da una `print`
  per statement e dal parsing del flusso marker).

## Gate

`python3 bench/maturita2/test_e.py`: **32/32 PASS** (due run
complete; misure sopra in intervallo tra le due). Lint (sintetici per ogni
regola + corpus + json + exit code), REPL scriptato (stato,
rollback compile/runtime, reset, strict), debugger
(break/watch/hit/steps/trace/replay, divergenza `getpid` rc3,
mai colpito rc4, watch fuori scope rc2, args/exit propagati,
task replay), strumenti esistenti (`nod3.py --help/check/fmt`,
`py_compile` di tutti i `tools/*.py`). Regressione non toccata:
nessun file esistente modificato, solo aggiunte.

Nota di coordinamento: durante il blocco, un blocco parallelo ha
aggiunto al compilatore un controllo typo chiave mappa
(`unknown map key ... did you mean` da `--check`): `KEY001` ora
si sovrappone su mappe a forma nota e resta utile dove il
compilatore non conosce la forma; il test accetta entrambi i
finding. Se il controllo compilatore coprirà tutto, `KEY001`
si può ritirare senza cambiare interfaccia.

## Confini dichiarati (non curati)

- Lint file-locale; tipi dinamici non indovinati; `pkg:` non
  giudicato; parametri inutilizzati non segnalati.
- REPL: effetti esterni di chunk rollbackati non annullabili;
  storia non deterministica segnalata, non nascosta; latenza
  da compilazione C a ogni eval.
- Debugger batch non interattivo (niente canale stdin vivo nel
  linguaggio); solo file root strumentato; watch in scope o
  errore compilatore; marker `@@NOD3DBG@@` stampato dal
  programma confonderebbe il flusso. Debug interattivo: resta
  `nod3.py build --debug` + gdb/lldb sul C generato.
