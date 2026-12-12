# Tooling (SUPERARE blocchi 9-10, locale Linux 2026-12-12)

## Formatter self-hosted: `tools/nod3fmt.n3`

Il formatter/docgen è riscritto in NOD3 (zero import std, capability
dichiarate `file_read "."`, `file_write "."`), eseguibile autonomo:

```sh
python3 tools/nod3.py build tools/nod3fmt.n3
./build_general/nod3fmt file.n3 [--write]   # o --docs file.n3
```

Parità byte a byte con `tools/nod3fmt.py` su tutto il corpus repo
(280 file .n3: format 276 identici + 4 entrambi rifiutati, docs
280/280; edge case sintetici 22/22; `--write` e idempotenza
verificati). Misure in `bench/superare/selfhost_bench.py` /
`selfhost_results.json`: invocazione per-file su tutto il corpus
~1,3 s contro ~10,3 s Python (startup), ma throughput su file unico
da ~480 KB ~1,0 s contro ~0,21 s (la regex C di CPython vince sul
bulk; lo scanner NOD3 è a lista di byte con classificazione intera).
Sorgente 13.220 B contro 2.968 B Python; exe ~124 KB, nessuna
dipendenza. Delta dichiarati: path relativi sotto cwd (capability),
errore su byte non formattabile = exit 2 con messaggio (Python:
traceback exit 1), whitespace = spazio/tab/LF/CR (Python anche
form feed/vertical tab/spazi unicode).

È self-hosting **parziale**: un componente vero della toolchain in
NOD3, non il compilatore. Prossimo passo: generatore pacchetti o
`--check` frontend in NOD3, oppure scanner pack per il throughput.

## Playground WASM locale: `tools/playground/`

`index.html` (anche da `file://`) esegue programmi NOD3 precompilati
in WebAssembly/WASI nel browser con lo shim `playground.js` scritto
in questo repo (argv, stdin, stdout/stderr, clock, exit, sleep con
tetto; niente filesystem/socket: confine WASI dichiarato). Demo
fib/loop/wordcount con argv editabile e sorgente mostrata; prova
headless sotto Node con lo stesso shim in
`tests/superare_tooling_integration.py` (output identico al nativo).
Non incluso, dichiarato: ricompilazione del sorgente nel browser
(serve nod3c + C&rarr;wasm nella pagina). Rigenerazione demo:
`WASI_SDK_PATH=<sdk> python3 tools/playground/build_playground.py`.

## LSP minimo: `tools/nod3_lsp.py`

JSON-RPC su stdio (Content-Length), zero dipendenze:
`initialize`, `didOpen/didChange` (sync pieno)/`didClose`,
`publishDiagnostics` dal vero `nod3c --check` con `repair:{...}` in
`diagnostic.data`, `codeAction` quickfix che applica la repair
(`tools/nod3_agent.py`), `formatting` canonico, `documentSymbol`.
Limiti dichiarati: niente hover/completion/rename/references;
diagnostica su copia temporanea accanto al file (import relativi
risolti), primo errore del compilatore (è ciò che `--check` emette).
Configurazione editor generica: comando `python3 tools/nod3_lsp.py`,
linguaggio `nod3`, estensione `.n3`.

## Debugger task deterministico: `std/task_debug.n3`

Sopra lo scheduler incrementale: `task_debug_new/step` (uno step =
una slice di budget 1, entry `{slice, steps, now_ms, completed,
cancelled, done, last_completed}`), `task_debug_run_until(dbg, name)`
breakpoint al completamento, `task_debug_trace/serialize`,
`task_debug_replay(factory, options)` che riesegue da spec fresche
due volte e confronta le trace (tempo virtuale = determinismo).
Limiti: step cooperativi, non righe sorgente; niente ispezione
variabili oltre `ctx/state`; realtime non deterministico per
definizione. Dettagli in `docs/task.md`.
