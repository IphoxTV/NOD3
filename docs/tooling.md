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

## Runner quotidiano: `tools/nod3.py` (maturità blocco 2, 2026-12-12)

```sh
python3 tools/nod3.py --version | --help [comando]
python3 tools/nod3.py check [--no-cache] prog.n3  # un solo file
python3 tools/nod3.py build prog.n3 [-o out] [--debug] [--no-cache]
python3 tools/nod3.py run [--debug] prog.n3 [--] [args...]
python3 tools/nod3.py test [file-o-dir ...] [-k substr] [--timeout sec] [-v]
python3 tools/nod3.py fmt prog.n3 [--check|--diff|--write|--docs]   # '-' = stdin
python3 tools/nod3.py wasm prog.n3 [-o out.wasm]
```

Regole: argomenti extra e flag sconosciuti sono errori d'uso (rc 2),
mai ignorati in silenzio — `check a.n3 b.n3` prima usciva rc 0 senza
controllare `b.n3` (falso verde in CI). `--help`/`-h`/`help [comando]`
e `<comando> --help` stampano su stdout con rc 0; comando sconosciuto
suggerisce il più vicino (`chek` → `check`). Errori del wrapper: una
riga su stderr, niente traceback Python.

**Cache build/run/test**: il C generato (che include sorgente e
import) + header runtime + compilatore C + flag danno la chiave in
`build_general/.cache/<stem>-<hash>`; programma invariato = niente
ricompilazione C (misurato: `run` hello 0,79 s → 0,08 s; in
`test_b2.py` cached 0,10 s vs fresh 0,71 s). Per build/run/test
`nod3c` rigira sempre ed è ciò che rende la chiave affidabile:
modificare sorgente o un import cambia il C generato e la chiave.
**Cache check**: solo i successi, chiave = binario compilatore +
sorgente + import transitivi risolti (path+byte) in
`build_general/.cache/check-<hash>.ok`; gli errori non sono mai
cachati (loop di repair sempre fresco) e programmi con
capabilities/intent/native/graph/pkg: bypassano (stato esterno).
`check --no-cache` forza. Gate: `bench/llm_fresh/test_spec_levels.py`.
`--no-cache` forza, `--debug` compila `-g -O0` (MSVC `/Od /Zi`) per
gdb/lldb. Senza `-o`, output e C generato restano in
`build_general/<stem>[.exe]`/`<stem>.c` come prima (compatibilità
con `nod3_agent.py`); due stem uguali con contenuto diverso non si
pestano più in cache, ma il default senza `-o` resta condiviso.
Lo stdout di `run` è solo quello del programma: il chatter del
compilatore è catturato e riemerge su stderr solo in caso di errore.

**Test runner**: ogni file gira in un processo separato — crash
(exit ≥2), FAIL (exit 1, convenzione `std/test.n3`), timeout
(default 60 s, ucciso) e BUILD-FAIL sono riportati per file e non
abortano gli altri; riepilogo finale con conteggi, rc 0/1/2 =
tutti passati / qualche fallimento / uso o nessun test. Le directory
sono scandite ricorsivamente per `*_test.n3`, `test_*.n3`,
`*_tests.n3`; senza argomenti si scandisce `./tests` se esiste.
L'output dei file falliti è mostrato indentato (tutti con `-v`).
Isolamento = processo, non filesystem: cwd e file scritti dai test
restano quelli dell'invocazione. `--jobs N` (blocco C, opt-in):
build/run concorrenti, risultati in ordine file, conteggi ed
exit invariati; solo per suite che non condividono file in cwd.

**Formatter** (`tools/nod3fmt.py`, anche `nod3.py fmt`): `--check`
rc 1 se il file non è canonico (gate CI), `--diff` aggiunge il diff
unificato, `-` legge stdin (anche con `--check`/`--docs`), modi
mutuamente esclusivi, errori puliti con `linea:colonna`
per caratteri non formattabili. Blocco C: più file con un modo
esplicito (`--check/--diff/--write/--docs`, tutti processati, rc
aggregato; stampa su stdout resta un file solo) e formattazione
lineare su statement lunghissimi (lista da 50k elementi su una
riga: 1,57 s → 0,14 s). Algoritmo invariato: output byte a byte
identico su corpus di 344 file `.n3` (e quindi col self-hosted
`nod3fmt.n3`, che però non ha ancora `--check`/stdin/multi-file:
delta dichiarato). Verifica: `bench/maturita/test_b2.py` (60 casi),
`bench/maturita3_c/test_c.py`.
