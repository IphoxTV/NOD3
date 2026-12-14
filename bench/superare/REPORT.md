# SUPERARE NOD3 — Blocco 1-2 report (2026-12-12, locale Linux, no push)

Backup pre-blocco: `<local-workdir>/backup-superare/blocco1/`.
Macchina: AMD EPYC 9D25 (VM condivisa, 4 vCPU), GCC 13.3 `-O2`, Python 3.12.
Misure: mediana wall time incluso startup processo, N da argv per tutti
(niente constant folding), 15 run (9 per array/sort nel confronto old/new).

## 1. Prestazioni vs C — target loop10M <= 0.020s: RAGGIUNTO

| Programma | Prima | Dopo | C (int64) | Speedup |
|---|---|---|---|---|
| loop 10M (`loop_argv 10000000`) | 82.5 ms | **14.4 ms** | 6.8 ms | 5.7x, 2.1x da C |
| fib(25) (`fib_argv 25`) | 11.8 ms | **1.6–2.4 ms** (mediane run ripetute) | 1.0–1.3 ms | ~6x |
| array sum 100k x100 rep | 201 ms | 71.7 ms | — | 2.8x |
| sort_num 20k | 19.0 ms | 14.2 ms | — | 1.3x |

Prima = compilatore dal backup, stesso sorgente/argv. Riproduci:
`python bench/superare/perf_bench.py`.

Gap residuo loop vs C, profilato sul disassembly: il loop generato è
`addsd + bound-check (cmp intero su bit IEEE) + branch` x2 + confronto;
il pavimento è la catena di latenza addsd (double, semantica int =
double sicuro) e i due bound check obbligati (totale e contatore:
l'overflow oltre 2^53-1 deve essere errore all'assegnazione). C usa
int64 srotolato x2 senza check. Prossimo passo concreto se si vuole
chiudere: rappresentazione int64 dei locali int con check immediato
solo dove il contesto è provato int (richiede analisi di contesto
nell'emitter; divergenza semantica da evitare nella regione >2^53),
oppure idiom-loop con deferral del bound check provato monotono e
senza side effect nel body. Fib: residuo = enter/leave (depth,
callstack, frame counts) + bound check su argomenti/ritorno.

### Cosa è cambiato (codegen)

- Emitter espressioni tipato (`GPExpr`: boxed / double scalare / bool
  scalare + prova int bounded/integer-valued): operandi scalari
  sequenziati in temp `n3g_dt/n3g_bt` (indirizzo mai preso, GCC li
  scalarizza in registri) invece di struct N3GValue 16B in array
  GC-rooted. Ordine di valutazione left-to-right preservato.
- Eliminazione boxing residuo: aritmetica/confronti/logica scalari,
  chiamate native scalari, builtin math/len/has/contains scalari con
  stessi errori di dominio, `get`/index lista con indice int provato,
  operando `any` estratto con check runtime (messaggi identici;
  `any+any` resta boxed: può essere concat stringhe).
- Check elisi provati: finite-check morto tra int bounded; bound
  check int = 1 compare unsigned sui bit IEEE (misurato 1.6x vs
  fabs+comisd nel loop); `check_int` via trunc; bounds check lista
  eliso nel pattern provato `while (i < len(a))` (i nonneg provato,
  body senza alias/shrink/closure/loop annidati, lettura prima
  dell'incremento) — attivo in `array_argv`.
- Frame esatti: body emesso in buffer, header dichiara solo temp/slot
  usati, zeroing solo storage boxed; funzioni native-only senza
  roots GC, `n3g_enter_native`/`leave_fast`, `static inline` per le
  funzioni a firma nativa (inlining GCC).
- Tick di statement: 1 load+branch (`n3g_tick_slow`), eliso per
  statement nativi fuori da agent mode (in agent mode conteggio ops
  identico a prima); GC trigger invariato agli statement boxed.

## 2. Generazione LLM vs Python — primo colpo SI, token totali NO

20 task nuovi mai in repo (`bench/superare/llm/tasks.json`, difficoltà
1–3, inclusi capabilities/agent-budget), contesto NOD3 = sola
`LLM_SPEC.md` (14.368 B al momento del bench, nessuna mini-spec),
Python senza spec. **Non indipendente**: stessa sessione/modello ha
scritto task e entrambe le braccia (come M12, dichiarato). Token =
stima bytes/4 dichiarata.

| Metrica | NOD3 | Python |
|---|---|---|
| `--check`/`py_compile` primo colpo | **20/20** | 19/20 |
| Pass primo colpo | 18/20 | **19/20** |
| Giri riparazione (error fed back) | 2 | 1 |
| Pass dopo riparazione | 20/20 | 20/20 |
| Byte sorgente primo colpo | 7.816 | 3.152 |
| Byte prompt | 4.949 | 4.869 |
| Check mediano | 3.8 ms | 52.0 ms |

Errori NOD3 primo colpo: `sha256` ritorna result map (spec ambigua,
corretta: +31 B) e `mid=(lo+hi)/2` float assegnato a int. Errore
Python: parentesi non chiusa. Output riparazione (programma intero
rinviato): NOD3 127+416 B + errori 44+68 B; Python 240 B + errore 238 B.

Token totali stimati (spec+prompt+output+riparazioni):
- spec ammortizzata una volta su 20 task: NOD3 (14.368+4.949+7.816+543+112)/4
  ≈ **6.947 tok** vs Python (4.869+3.152+240+238)/4 ≈ **2.125 tok**.
- spec fresca per task: NOD3 ≈ 74.000 tok. Solo output: NOD3 1.954 vs
  Python 788 tok (2.48x).

Obiettivo token totali inferiori: **non raggiunto** e non raggiungibile
a questi rapporti: l'output NOD3 è 2.48x Python prima ancora della
spec, quindi la spec non si ammortizza mai (break-even inesistente).
Prossimo passo concreto: ridurre byte/output per task (idiomi std più
corti, es. pop di lista — s05 parens 912 B contro 299 Python per
mancanza di pop; slice per carattere) e/o dieta spec ulteriore;
il vantaggio misurato oggi è check 14x più rapido e primo-colpo
check 20/20, non il costo token.

### Repairs estese

Errori comuni LLM ora portano `repair:{...}` meccanico, applicato da
`tools/nod3_agent.py repair` (edit line-scoped da line:col):
`sort(`→`sort_num(`+import, `append/push_back`→`push`,
`length/size`→`len`, `println`→`print`, `null/None/undefined`→`nil`,
`;` mancante (insert_before), assegnazione a let (make_mutable);
hint riportati non indovinati: list literal, `for`, duplicate local.
Misura `bench/superare/repair_cases.py`: **6/8 riparati meccanicamente
in 1 giro**, 2 hint riportati. Helper condiviso frontend/desugar
(chi valida per primo emette la repair).

## Gate

- Build GCC `-Wall -Wextra -Werror`: OK (compilatore e C generato).
- Regressione General: **90/90**. Parità General: **69/69**
  (native IR79 SKIPPED, non PASS: serve Windows).
- Consistency: PASS (builtin 90). Fuzz parser 600 + extended
  3000/600/200: 0 crash. Agent integration 12/12.
- Spec: 14.368 → 14.446 B (+78: chiarimenti result-map hash/encoding
  e riga repair), resta ~14 KB. Builtin core invariati: 90.

# SUPERARE NOD3 — Blocco 3-5 report (2026-12-12, locale Linux, no push)

Backup pre-blocco: `<local-workdir>/backup-superare/blocco2/`
(702 file, spec 14.446 B). Macchina: VM condivisa 1,5 vCPU
(cell_shared_cpus) — i confronti multicore sono limitati dalla
quota, dichiarato dove conta. Spec dopo: 14.445 B. Builtin
90 -> 92 (TCP binario, sotto).

## 3. Ecosistema senza decenni — SUPERATO (offline, una sessione)

Target: pacchetto nuovo end-to-end in una sessione misurato
(tempo/comandi/token), ostili hash alterato rifiutati.

- `nod3pkg gen schema.json --out DIR [--registry DIR --key FILE]
  [--project DIR]`: da schema/intento (funzioni tipizzate con
  expr/body, test esempio) genera modulo + mini-spec `SPEC.md` +
  `test.n3`, verifica con compilatore vero e running dei test;
  un pacchetto generato che fallisce non viene pubblicato.
  Body con import/capabilities/native rifiutati (puro per
  costruzione, dipendenze dichiarate).
- Registro offline firmato: `registry-keygen/publish/
  registry-verify`, `install --registry --key`. Indice HMAC-SHA256,
  per entry: hash archivio, hash per-file, dipendenze risolte
  esatte, **graph hash** su (nome, versione, file, graph hash
  delle dipendenze). Verifica completa prima di installare;
  lockfile registra il graph hash.
- Import verifica hash compile-time: il frontend condiviso
  ricalcola SHA-256 del modulo importato contro manifest packed
  e, per tree vendor/.nod3, contro `nod3.lock.json` (ancora fuori
  dal pacchetto: ri-hashare un manifest manomesso non basta).
- Misura (`bench/superare/ecosystem_bench.py`, 8/8 PASS): 2
  pacchetti generati (uno con dipendenza) + install in consumer +
  consumer che importa ed esegue = **3,3 s warm, 4 comandi**,
  schema 1.193 B (~298 token stimati), mini-spec 964 B totali.
  Ostili rifiutati: modulo installato manomesso (compile-time),
  modulo+manifest ri-hashato (lockfile), indice registro
  manomesso (firma), archivio manomesso, chiave sbagliata,
  test generati falliti (mai pubblicato).
- Limite dichiarato: HMAC con chiave locale, non PKI pubblica,
  niente revoca. Prossimo passo: firma asimmetrica quando esiste
  una storia di distribuzione pubblica; il grafo hash è già la
  struttura giusta.

## 4. Sicurezza agente completa — SUPERATO (con confini dichiarati)

Target: budget/audit/intent anche PE64 dove fattibile, quote
CPU/memoria, default deny totale, fuzz >=200 mutazioni, zero
effetti fuori recinto.

- Buchi chiusi: `process` rifiutato in agent (try_run era fuga
  totale), file rootless rifiutato, network senza host rifiutato,
  host dinamici verificati runtime (tcp/https), symlink escape
  negato (risoluzione POSIX nel cap check agent), nessun effetto
  dopo deadline, audit esteso (poll/gfx/tcp_bytes).
- Quote OS nel runner: build separato senza quote, run con
  rlimit CPU/AS/file/nofile/core derivati dall'intent, env
  scrubbed (solo audit + `--env` espliciti), timeout wall.
  Prova: env host non trapela, scrittura 4 MiB fermata a
  1.048.576 B con `--file-mb 1`.
- PE64: l'emitter unified **rifiuta** programmi agent (niente
  downgrade silenzioso di budget/audit). Compilato su Linux con
  stub `bench/superare/pe64_stub/`: benigno emette PE MZ
  14.848 B, agent rifiutati 40/40 senza exe. Eseguire un PE
  richiede ancora Windows (dichiarato).
- Fuzz (`bench/superare/agent_fuzz.py`): **241 mutazioni**
  intent/capability, 168 rifiutate compile-time, 73 eseguite in
  sandbox (49 negate/budget, 24 dentro recinto), **0 effetti
  fuori recinto** (segreto mai letto/modificato, nessun file
  fuori), compilatore ASan/UBSan su tutte, runtime ASan subset,
  0 crash. Integration agent 12/12.
- Confini: symlink check Windows solo lessicale; budget PE64 non
  implementati (rifiuto invece di finzione). Prossimo passo:
  budget/audit nel runtime PE64 o job object Windows nel runner.

## 5. Web/async vs Node/Go — PARZIALE: HTTP pari, CPU/WS Node avanti

Go non presente sulla macchina (dichiarato, nessun confronto).
Node v24 e Python http.server presenti. Stesso carico/metodo:
keep-alive, concorrenza fissa, percentili client
(`bench/superare/web_bench.py`, risultati in
`web_bench_results.json`).

- Nuovo: keep-alive HTTP/1.1 + pipelining, streaming chunked
  (`web_stream`), WebSocket RFC6455 (`web_ws_route`, frame
  mascherati imposti, frammentazione, ping/pong/close, cap
  262144; SHA-1 in `std/hash.n3`), builtin TCP binari
  `try_tcp_send_bytes/recv_bytes` (92 builtin totali, General-only,
  PE64 rifiuta per nome), client 14 -> 60 / slot TCP 16 -> 64,
  worker isolati `tools/nod3_serve.py` (SO_REUSEPORT, canale
  dichiarato env worker id).
- Status JSON, 2000 req, conc 20: NOD3 **5.216 req/s** p50
  2,63 ms; Node 5.750 p50 2,14; Python 489 p50 41 (Nagle).
  Streaming chunked corretto su tutti e tre.
- WebSocket echo: sequenziale NOD3 4.333 msg/s p50 0,047 ms vs
  Node (server WS scritto a mano nel bench, nessun modulo ws)
  19.544 p50 0,028; conc 10: NOD3 11.405 vs Node 17.464.
  Python: nessuno arm WS (niente server WS stdlib, dichiarato).
- Handler CPU (loop modulo 1M), conc 8, 200 req: NOD3 1 worker
  68 req/s, 4 worker 78; Node 337, cluster x4 408. Il loop
  isolato 10M: NOD3 164 ms vs Node 125 con startup; a caldo il
  JIT vince sul modulo double. Scaling worker limitato dalla
  quota VM 1,5 vCPU (anche Node cluster guadagna poco).
- Build app web NOD3 ~10-17 s (catena import std/web, dichiarata
  da prima), startup ~ms.
- Verdetto: **superato Python http.server nettamente, pari Node
  su HTTP keep-alive, non superato Node su CPU/WS**. Prossimo
  passo concreto: profilo loop poll/frame WS (allocazioni liste
  per frame) e codegen modulo int; poi ri-misurare su macchina
  con più core veri.

## Gate blocco 3-5

- Regressione General 90/90. Parità General 69/69 (native IR79
  SKIPPED, non PASS: serve Windows per eseguire).
- Consistency PASS (builtin 92 identici General/IR37/spec/
  arity/grammar). Fuzz parser 600 + extended 3000/600/200: 0 crash.
- Package 34/34, agent 12/12, web M14-B 35/35, network 16/16.
- Nucleo invariato: loop10M 14,1 ms, fib25 1,97 ms (mediane 15).
- Spec 14.446 -> 14.445 B.

# SUPERARE NOD3 — Blocco 6-8 report (2026-12-12, locale Linux, no push)

Backup pre-blocco: `<local-workdir>/backup-superare/blocco3/`.
Bench: `bench/superare/blocco68_bench.py` (+ `blocco68_results.json`),
integration: `tests/superare_blocco68_integration.py` 21/21.
Builtin invariati 92, spec 14.445 -> 14.406 B.

## 6. Dati vs SQL/pandas — SUPERATO (colonnare), pari (SQL)

Target: query analitica groupby/join/filter >=100k righe vs
Python sqlite3 e pandas, stesso dataset/metodo, oracolo.
Nuovo `std/data.n3` + docs/data.md: `data_query` dichiarativo
(spec-mappa -> SQL parametrizzato, identificatori validati,
valori sempre bound, join/where/group_by/agg/order/limit) sopra
SQLite; dataframe colonnare sopra array densi (`seq:` create,
`hstack`, kernel C `join_groupby` filter+join+groupby in un
passaggio, nessun builtin nuovo).
Misura 200k righe, mediana 15 query in-process, oracolo Python
gruppo per gruppo: colonnare NOD3 **0,79 ms**, pandas 2.1.4
16,4 ms (~21x), NOD3 data_query/SQLite 106 ms, Python sqlite3
stesso SQL 108 ms (pari: stesso motore; il guadagno e' la
superficie spec-come-dati). Cold wall: colonnare 0,022 s,
pandas 1,24 s, sqlite ~1,8-2,0 s (setup CTE ricorsiva domina).
Limiti dichiarati: chiavi colonnari intere dense 0..G-1, una
dimensione di join, agg count/sum. Prossimo passo: dizionario
stringhe->chiavi dense e agg avg/min/max nel kernel.

## 7. GUI/giochi — SUPERATO vs Python equivalente

Target: UI-dati completa input/layout/audio, gioco serio
giocabile headless verificabile + finestra X11, fps/dimensione
vs Python. Fatto: `std/ui.n3` layout row/col/grid, render con
focus ring, input state machine (focus/pressed/clicked/closed da
eventi key/mouse/close, niente import che trascini capability
file); `std/audio.n3` sintesi propria PCM16/WAV (sine/square/
triangle/noise con envelope, mix, deterministica; playback host
= confine dichiarato); `examples/general/breakout.n3` gioco
completo (paddle/ball/40 brick/vite/livelli/score, HUD UI-data,
beep sintetizzati, PNG+WAV), headless deterministico autopilot,
window X11 tastiera/mouse. Pack: rect/clear memcpy pattern
doubling, hash frame word-wise FNV (valori hash cambiati,
dichiarato in docs/graphics.md; nessun golden promesso).
Misura 3600 frame 640x480 headless mediana 3: NOD3 **2532 fps**
exe 174 KB, Python equivalente stessa fisica/autopilot
(bytearray slice-fill, niente glifi testo, hash solo finale:
entrambi favoriscono Python) 642 fps; stesso score 650/lives 3/
bricks 12/beeps 61. X11 sotto Xvfb: backend x11, 120 frame a
60 fps. pygame assente e non installato (dipendenza rifiutata).
Prossimo passo: backend finestra Win/macOS, playback audio
nativo tipizzato.

## 8. Mobile/embedded — ARM64 SUPERATO (qemu), arena SUPERATA, app mobile NO

Target: toolchain fuori repo, cross-compile ARM64 eseguito via
qemu; embedded arena senza GC sottoinsieme dichiarato.
Toolchain scaricata fuori repo (`~/.local/share/nod3/toolchain/`
~290 MB, nessun install di sistema): gcc-aarch64-linux-gnu 13.3
Ubuntu estratto da .deb + qemu-user-static 8.2.2. musl.cc provato
prima: `Bad system call` sotto seccomp VM (registrato).
ARM64 statico sotto qemu-aarch64: embedded_control 100k step
output identico x86 (exe 1.081.352 B, wall qemu 0,24 s),
ml_demo centroidi identici (1.082.856 B, 1,50 s emulazione).
Embedded: profilo arena (`-DN3G_EMBEDDED_ARENA_BYTES=N`,
default build invariata) bump allocator statico, niente
collector => pause GC zero per costruzione, gc() no-op definito;
sottoinsieme dichiarato e imposto da `tools/nod3_embedded.py`
(core+print/time, rifiuta file/env/process/network/native/
graphics/sqlite/pack per nome anche negli import, richiede
`capabilities;`). Misura: arena 64 KiB exe 73.184 B, PID 1M step
0,24 s, RSS ~11,5 MiB (glibc), memory_used 687, gc 0, worst
iter campionato 0,31 ms (rumore scheduling VM); churn 200k liste:
arena exit 2 errore definito, build GC completa 0,15 s (tradeoff
misurato). Arena ARM64 static stripped 925.752 B, gc 0.
Non superato/dichiarato: packaging apk/ipa, NDK/iOS SDK (sblocco:
installare NDK, nod3c --general + clang
--target=aarch64-linux-android21 col suo sysroot; non eseguito),
backend GUI mobile/touch/lifecycle, bare-metal/ISR/MMIO.
Prossimo passo: header runtime freestanding stesso sottoinsieme,
o NDK+emulatore per evidenza Android reale.

## Gate blocco 6-8

- Regressione General 90/90. Parita' General 69/69 (native IR79
  SKIPPED, non PASS). Consistency PASS (builtin 92).
- Fuzz parser + extended: 0 crash. Integration blocco68 21/21,
  M14-B 35/35, idee 15/15, packs 13/13.
- Nucleo invariato: loop10M 13,98 ms, fib25 1,86 ms (mediane 15).
- Spec 14.406 B.

# SUPERARE NOD3 — Blocco 9-10 report + chiusura (2026-12-12, locale Linux, no push)

Backup pre-blocco: `<local-workdir>/backup-superare/blocco4/`
(720 file, spec 14.406 B). Nucleo invariato: `src/` e `include/`
identici al backup (diff vuoto), builtin 92, spec 14.406 -> 14.519 B
(+113: riga `task_debug` in LLM_SPEC). Loop10M 14,7 ms, fib25
2,1 ms (mediane 15, VM condivisa; blocco 6-8: 13,98/1,86).

## 9. Self-hosting parziale — SUPERATO (componente vero, non il compilatore)

Target: componente toolchain scritto in NOD3, parita' output col
Python su corpus repo, tempo/dimensione, eseguibile autonomo.

- `tools/nod3fmt.n3` (13.220 B, 382 righe, zero import std,
  capability dichiarate `file_read "."`/`file_write "."`): formatter
  canonico + docgen, riscrittura completa di `tools/nod3fmt.py`
  (2.968 B). Scanner a lista di byte (`try_read_bytes`,
  classificazione intera) con fallback stringa oltre 1 MB.
  Exe autonomo 123.936 B, nessuna dipendenza.
- Parita' (`bench/superare/selfhost_bench.py`,
  `selfhost_results.json`): corpus 282 file .n3 — format 278
  identici byte a byte + 4 entrambi rifiutati (2 graph DSL,
  `std/core_math.n3`, `std/physics_kinematics.n3`: byte fuori dal
  tokenizer in entrambe), 0 differ; `--docs` 282/282; edge case
  sintetici 22/22 (`.5e3`, `1.`, escape, CRLF, non formattabile,
  stringa non terminata...); `--write` e idempotenza verificati,
  incluso formattare il proprio sorgente.
- Tempo: invocazione per-file su tutto il corpus 0,94 s contro
  14,3 s Python in questa run (run precedente 1,26 vs 10,3: lo
  startup vince, 8-15x). Throughput su file unico concatenato
  ~490 KB: NOD3 1,54 s (run precedente 1,01) contro Python 0,30 s:
  **la regex C di CPython vince ~5x sul bulk**, dichiarato. La
  prima versione scanner-stringa faceva 8,9 s: il collo era
  `slice` per byte, non la formattazione.
- Delta dichiarati: path relativi sotto cwd (capability; Python
  accetta anche assoluti), byte non formattabile = exit 2 con
  messaggio su stderr (Python traceback exit 1), whitespace =
  spazio/tab/LF/CR (Python anche form feed/vertical tab/unicode).
- Prossimo passo: generatore pacchetti o frontend `--check` in
  NOD3; scanner pack/arr-backed se serve il throughput bulk.

## 10. Tooling — SUPERATO minimo dichiarato

Target: playground WASM locale funzionante con prova headless,
LSP minimo/diagnostica JSON con repairs, debugger task replay.

- Playground `tools/playground/`: pagina statica (anche `file://`,
  wasm base64 in `demos.js`) che esegue demo NOD3 precompilati
  WASM/WASI (fib 94.197 B, loop 93.901 B, wordcount 113.401 B,
  wasi-sdk fuori repo, `-Os`+strip) con shim WASI scritto nel repo
  (`playground.js`, argv/stdin/stdout/clock/exit/sleep con tetto,
  niente filesystem: confine WASI dichiarato), argv editabile,
  sorgente mostrata. Prova headless senza browser: stesso shim
  sotto Node, output identico al nativo (fib25=75025, loop10M=
  50000005000000, wordcount `red 3 distinct 3 value 50`), base64
  == file .wasm. **Non incluso**: ricompilare sorgente editato nel
  browser (serve nod3c + C->wasm nella pagina).
- LSP `tools/nod3_lsp.py`: JSON-RPC stdio Content-Length, zero
  dipendenze. initialize/didOpen/didChange (sync pieno)/didClose,
  publishDiagnostics dal vero `nod3c --check` con `repair:{...}`
  in `diagnostic.data`, codeAction quickfix che applica la repair
  (testo corretto poi passa `--check`), formatting canonico,
  documentSymbol. Limiti: niente hover/completion/rename;
  diagnostica su copia temp accanto al file, primo errore.
- Debugger task `std/task_debug.n3`: step = slice budget 1 con
  trace `{slice, steps, now_ms, completed, cancelled, done,
  last_completed}`, breakpoint `task_debug_run_until` al
  completamento, replay deterministico da factory di spec fresche
  con confronto trace (tempo virtuale). Prova: breakpoint step 4
  t=0, salto virtuale t=100, replay identical, `debug_finished`
  dopo done. Limiti: step cooperativi non righe, niente ispezione
  variabili oltre ctx/state.
- Integration: `tests/superare_tooling_integration.py` **35/35**.
  Doc: `docs/tooling.md`, `docs/task.md`, `tools/playground/README.md`.

## Tabella finale programma SUPERARE (fronti 1-10)

| # | Fronte -> target | Risultato misurato | Superato | Prossimo passo |
|---|---|---|---|---|
| 1 | Prestazioni vs C: loop10M <= 20 ms | 14,4 ms (13,98 blocco 6-8), fib25 1,86 ms, 2,1x da C | **SI** target; C non raggiunto | int64 locali / idiom-loop con deferral provato |
| 2 | Generazione LLM vs Python: primo colpo + token totali inferiori | check 20/20 vs 19/20, pass 18/20 vs 19/20, token ~6.947 vs ~2.125 (output 2,48x) | **PARZIALE**: primo colpo si, token no | idiomi std corti (pop/slice), dieta spec; bench indipendente |
| 3 | Ecosistema senza decenni: pacchetto end-to-end in una sessione, ostili rifiutati | gen+registro firmato+install+consumer 3,3 s/4 comandi, 6 classi ostili rifiutate | **SI** offline | firma asimmetrica/PKI quando distribuzione pubblica |
| 4 | Sicurezza agente completa: budget/audit/quote, default deny, fuzz, zero fuori recinto | fuzz 241 mutazioni 0 effetti fuori, quote OS, PE64 rifiuta agent invece di fingere | **SI** con confini | budget/audit runtime PE64 o job object Windows |
| 5 | Web/async vs Node/Go | HTTP keep-alive 5.216 vs Node 5.750 req/s (pari), WS/CPU Node avanti, Go assente | **PARZIALE** | profilo frame WS, codegen modulo int, macchina multicore |
| 6 | Dati vs SQL/pandas >=100k righe | colonnare 0,79 ms vs pandas 16,4 (~21x), SQL pari (stesso motore) | **SI** colonnare, pari SQL | dizionario stringhe->chiavi dense, agg avg/min/max |
| 7 | GUI/giochi: gioco serio headless+X11 vs Python | breakout 2532 vs 642 fps, stesso score, X11 Xvfb 60 fps | **SI** vs Python equivalente | backend finestra Win/macOS, playback audio nativo |
| 8 | Mobile/embedded: ARM64 eseguito, arena senza GC | ARM64 statico sotto qemu output identico, arena pause GC zero per costruzione, app mobile no | **PARZIALE** | NDK+emulatore Android, o runtime freestanding bare-metal |
| 9 | Self-hosting parziale: componente toolchain in NOD3, parita' corpus | formatter/docgen parita' 282 file 0 differ, startup 8-15x, bulk ~5x piu' lento di CPython regex | **SI** parziale dichiarato | generatore pacchetti o frontend in NOD3 |
| 10 | Tooling: playground WASM, LSP con repairs, debugger replay | playground shim proprio headless verificato, LSP diagnostics+quickfix, debugger task replay identico | **SI** minimo dichiarato | ricompilazione in browser, hover/completion LSP |

Lettura onesta: 6 fronti superati (1,3,4,6,7 + 9/10 come minimi
dichiarati), 3 parziali (2 token, 5 Node CPU/WS, 8 mobile), nessun
fronte finto. Le sconfitte residue sono ecosistema/token, JIT
long-running, mobile/store: non si chiudono gonfiando la spec
(14.519 B, builtin 92).

## Gate finali chiusura (locale Linux, nessun push/CI)

- Regressione General **90/90**. Parita' General **69/69** (native
  IR79 SKIPPED 69, non PASS: serve Windows).
- Consistency PASS (builtin 92 identici General/IR37/spec/arity/
  grammar). Fuzz parser 600 + extended 3000/600/200: 0 crash.
- Large 801 funzioni PASS. Agent 12/12. Package 34/34.
- Web M14-B 35/35. Idee 15/15. Blocco68 21/21. Tooling 35/35.
- Self-host bench PASS (parita' sopra). Nucleo invariato:
  `src/`+`include/` diff vuoto vs backup blocco4, loop10M
  14,7 ms / fib25 2,1 ms mediane 15 (rumore VM condivisa).
- Spec 14.519 B (+113 riga task_debug), builtin 92 invariati.

# SUPERARE2 NOD3 — Blocco 1 prestazioni (2026-12-12, locale Linux, no push)

Backup pre-blocco: `<local-workdir>/backup-superare2/blocco1/`.
Macchina: VM condivisa (load 3-6 durante le misure, dichiarato),
GCC 13.3 `-O2`, Python 3.12, Node v24. Misure: mediana wall time
incluso startup processo (~1,0 ms), N da argv per tutti (niente
constant folding), bracci round-robin, 15 run (Python 5, Node 9).
Riproduci: `python3 bench/superare/perf_bench.py --runs 15
--old-compiler DIR` (DIR con `nod3c`+`include/` del backup).

## Design: int64 locali provati, semantica invariata

Nessuna superficie nuova: spec invariata 14.519 byte, builtin 92.
`int` resta l'intero esatto +/-(2^53-1); cambia la rappresentazione
General, che ora coincide con quella PE64 (int64 macchina con bound
check). Locali/parametri/ritorni `int` sono `long long`. Le
espressioni intere portano `N3GI64 {i, d, exact}`: `exact=1` prova
`|i|<=2^53-1`; se un intermedio attraversa il bound, `d` contiene
esattamente il valore IEEE-double che produceva il vecchio codegen
(cancellazione `(b+2)-2 = b-2`, confronti e stampa sopra il bound
identici bit a bit). Attraversare non e' mai errore ne' UB: `+,-` di
operandi exact stanno in int64, `*` e' range-checkato prima
(widening `__int128` dove disponibile, pre-check con divisione
altrimenti, es. MSVC). Solo assegnazione/parametro/ritorno `int`
bound-checka, con lo stesso errore di prima. Range analysis
lo/hi + bound: operazioni provate dentro il bound senza check,
check fused a un solo lato quando l'altro e' provato (es. `n-1`),
check fused op+bound in contesto int (niente coppia), operando
boxed (`totale + a[i]`) estratto con gli stessi errori
(`expected a number` / `type mismatch: expected int`).
Idiom-loop: `while(i<=n){acc=acc+i;i=i+step;}` (varianti `<`, `>=`,
`>`, `acc-i`, step letterale positivo) con guard runtime che prova
una volta che nessun intermedio lascia il bound; allora for-loop
int64 nudo (GCC lo srotola/vettorizza come il C), altrimenti loop
checked che riproduce l'errore esatto alla stessa assegnazione.
Disattivato in agent mode (i tick contano il budget ops).
Funzioni native: depth frame come parametro nascosto (check
ricorsione e leave senza load del contatore globale; globale
comunque aggiornato per GC/trace/callee boxed), enter native solo
nome frame, temp scalari dichiarati esatti per kind, operandi
semplici senza sequencing inutile, slow path fuori linea (corpo
caldo piccolo: GCC torna a inlinare parzialmente la ricorsione;
`always_inline` su ricorsiva e' errore GCC, scartato con prova).

## Numeri (mediane, stesso harness, prima = backup)

| Programma | Prima | Dopo | C | Python | Node |
|---|---|---|---|---|---|
| loop 10M (idiom) | 14,37 ms | **7,16 ms** | 6,75 ms | 1044 ms | 110 ms |
| loop 10M checked (idiom sconfitto) | 25,13 ms | **8,38 ms** | — | — | — |
| fib(25) | 2,14 ms | **1,77 ms** | 1,43 ms | 40,2 ms | 93,4 ms |
| LCG mul/mod 10M | 421,8 ms | **52,1 ms** | 50,4 ms | 2211 ms | 495 ms |
| array sum 100k x100 | 71,4 ms | **46,5 ms** | — | — | — |
| sort_num 20k | 14,0 ms | **12,1 ms** | — | — | — |

Obiettivi: loop10M <=8 ms **raggiunto** (7,16, a 1,06x da C; il
loop checked senza idiom fa 8,38, 3,0x meglio di prima). fib25
<=1,2 ms **non raggiunto** in mediana su questa VM: 1,77 ms con
startup ~1,0 ms (fib(1) mediana 1,08), compute ~0,7 ms, min 1,55;
C 1,43 (compute ~0,4). Residuo fib profilato: store nome frame +
store depth globale a ogni enter/leave (semantica trace/GC/
ricorsione, non rimovibili senza cambiarla: esperimento a mano
senza store = 1,3 ms su fib32 ma trace/depth falsi, rifiutato),
bound check argomenti/somma (semantica int). LCG a 1,03x da C e
8,1x meglio di prima: range analysis prova prodotto dentro il
bound, niente fmod. Nota LCG: moltiplicatore 1664525 scelto perche'
il prodotto resta sotto 2^53 e gli output coincidono in tutti i
linguaggi; col vecchio 1103515245 NOD3/Node arrotondano in double
sopra il bound (semantica dichiarata) e C int64 diverge.

## Gate

- Build GCC `-Wall -Wextra -Werror`: OK (compilatore e C generato).
- Regressione General **90/90**. Parita' General **69/69** (native
  IR79 SKIPPED, non PASS: serve Windows).
- Consistency PASS (builtin 92). Fuzz parser 600 + extended
  3000/600/200: 0 crash. Large 801 funzioni PASS. Agent 12/12.
- Confini int64: `tests/superare2_int64_integration.py` **41/41**,
  attese catturate dal compilatore pre-blocco (differenziale
  identico: bound 2^53, negativi, cancellazione, div/mod segni ed
  errori, idiom overflow/guard-reject, depth, trace, closure).
- Spec 14.519 -> 14.519 byte. Builtin 92 invariati.
- Osservato preesistente, preservato: `5 != "a"` vale `false`
  (uguaglianza cross-kind), identico prima/dopo.

Rischi parita' PE64: backend PE64 non toccato (gia' int64 con
bound check N_SAFE); la rappresentazione General ora coincide,
quindi la divergenza potenziale si riduce. Da riverificare su
Windows: build MSVC del C generato (path senza `__int128`:
pre-check divisione, non eseguito qui), parita' native IR79.
Prossimo passo prestazioni: decidere se trace/depth per chiamata
nativa valgono il residuo fib (~0,3 ms su fib25), oppure PGO/
clone per funzioni native ricorsive; poi ri-misurare su macchina
scarica per il target fib 1,2 ms.

# SUPERARE2 NOD3 — Blocco 2 token LLM (2026-12-12, locale Linux, no push)

Backup pre-blocco: `<local-workdir>/backup-superare2/blocco2/`
(spec 14.519 B). Obiettivo: token contesto+output <= Python su
benchmark, primo colpo 20/20 su task nuovi, oppure scarto residuo
dichiarato con causa e prossimo passo. **Esito: output sotto Python,
totale con spec ancora sopra su 20 task — scarto dichiarato sotto.**

## Cosa e' cambiato

Zucchero token-level nel desugaring condiviso
(`gp_rewrite_namespaces`, stesso punto delle closure: General C11 e
PE64 IR79 consumano token core identici, nessun builtin nuovo,
builtin 92 invariati, costo spec ripagato misurato sotto):

- `[1,2]` list literal, `{"k":v}` map literal (chiavi stringa,
  valori valutati al call site via fn sintetica `__maplit_N`),
  `for x in xs {}` (incremento prima del body: continue avanza,
  break/return invariati, len riletta), `x+=e;` `-= *= /= %=` anche
  `r.f+=e;` `a[k]+=e;`, `import idiom;` = `import "std/idiom.n3";`
  (short sempre std), script mode: statement top-level nel file
  radice avvolti in main sintetico (var script = locali di main, le
  fn non le catturano; non con fn main, non negli import).
- `std/idiom.n3` (nuovo, importa solo text+list): chars/lines/words/
  ints_in/parse_int_or/join_str, last/pop_list/take/drop/index_of/
  unique/zip_lists/enumerate_list/sort_by, map_of/get_or/inc_key/
  count_by/ok_or, col/sum_by/group_sum/group_count/rows_to_maps,
  schema_of/schema_check (lite; repairs/JSON in std/schema.n3),
  report_kv/report_rows/report_table/stats_line.
- Spec a livelli: `LLM_SPEC_CORE.md` **4.965 B** (contesto per task
  core: trappole, zucchero, idiom, sandbox/intent, indice std;
  pack solo nominati) e `LLM_SPEC.md` full 14.519 -> **13.356 B**
  (commenti pack compressi, annotate-all rimosso: annotazioni solo
  record/int hot/native). Grammatica GBNF aggiornata.

## Benchmark (20 task nuovi, non usati per design helper)

`bench/superare/llm2/tasks.json`, harness
`bench/superare/token_bench.py --write`, risultati `results.json`.
Mix dichiarato: 14 schema/report/data/agent/file + 6 classici.
Contesto NOD3 = sola LLM_SPEC_CORE.md, Python nessuna spec, prompt
identici salvo nome linguaggio, stdlib entrambi, stile compatto
leggibile entrambi. Token = stima **byte/4 dichiarata** (nessun
tokenizer disponibile offline). **Non indipendente**: stessa
sessione/modello ha scritto task e entrambe le braccia (come prima,
dichiarato); helper generici, nessun helper su misura dei task.

| Task | NOD3 B | Python B |
|---|---|---|
| t01_wordfreq | 87 | 128 |
| t02_csv_group | 226 | 216 |
| t03_json_schema | 209 | 448 |
| t04_schema_report | 190 | 240 |
| t05_stats | 57 | 121 |
| t06_table | 95 | 244 |
| t07_log_ints | 91 | 108 |
| t08_top_items | 163 | 154 |
| t09_dedup | 62 | 54 |
| t10_parens | 384 | 291 |
| t11_collatz | 179 | 136 |
| t12_roman | 249 | 200 |
| t13_file_report | 202 | 244 |
| t14_args | 148 | 121 |
| t15_sandbox | 207 | 378 |
| t16_agent_budget | 97 | 107 |
| t17_ini | 172 | 204 |
| t18_hash_report | 189 | 137 |
| t19_group_sorted | 182 | 163 |
| t20_matrix | 191 | 103 |
| **Output totale** | **3.380** | **3.797** |

- Primo colpo: NOD3 **20/20** check+pass (prima run 19/20 per un
  bug zucchero vero trovato dal bench: `[` dopo `return` scambiato
  per indice; fix nel desugar, candidato invariato poi 20/20, zero
  byte di riparazione). Python check 20/20, pass **19/20**, 1 giro
  riparazione meccanico conteggiato (654 B: programma rinviato +
  errore), poi 20/20.
- Output: NOD3 845 tok stimati vs Python 949 (**0,89x**; prima
  1.954 vs 788, 2,48x su task diversi).
- Totale contesto+prompt+output+riparazioni su 20 task:
  NOD3 (4.965+3.791+3.380)/4 = **3.034 tok** vs Python
  (3.711+3.797+654)/4 = **2.040 tok**. Prima: 6.947 vs 2.125.
- Check: mediana harness inquinata da load VM (196 vs 293 ms);
  misura diretta separata sotto load: nod3c --check plain 3,5 ms,
  con import idiom 113 ms (parsa std ogni volta), py_compile
  175 ms (normale ~52). Rapporto, non assoluti.

## Scarto residuo: causa precisa e prossimo passo

Obiettivo totale <= Python su 20 task **non raggiunto**: mancano
~994 tok. Causa aritmetica, non output: l'output NOD3 e' gia' sotto
Python di 417 B/20 task (20,9 B/task), ma la spec core costa
4.965 B una volta: break-even non-cached = **238 task** allo stesso
delta. Python paga 0 contesto perche' e' nei pesi del modello.
Leve misurate, in ordine: (1) prompt-cache della spec (a -90%
equivale ~497 B, totale ~pari a Python; a -95% sotto: scenario
dichiarato, non misurato qui); (2) delta output/task piu' grande su
programmi reali piu' lunghi (helper report/schema/data scalano,
il wrapper no: da verificare su task grandi, non gonfiando questo
bench); (3) spec core ancora piu' corta o mini-spec per dominio
(schema/report/data) caricata solo quando serve; (4) check con
cache degli import std parsati (113 ms sotto load con idiom).
Non dichiarato vinto cio' che non lo e': su sessioni brevi
non-cached Python resta piu' economico in token totali.

## Gate

- Regressione General **90/90** (un caso missing_brace ha imposto:
  decl malformata lascia lo stream intatto, diagnostica originale).
- Parita' General **69/69** (native IR79 SKIPPED, serve Windows;
  zucchero e' desugaring condiviso, esecuzione PE64 non verificata).
- Consistency PASS (builtin 92). Fuzz parser 600 + extended
  3000/600/200: 0 crash; fuzz zucchero token-soup 600: 0 crash.
- Integration zucchero/idiom/script `tests/superare2_token_integration.py`
  **19/19**. Agent 12/12.
- Nucleo invariato (mediane 15, load VM): loop10M 7,36 ms
  (blocco1 7,16, C 6,90), fib25 1,98 (1,77, C 1,50), LCG 54,3.
- Spec full 14.519 -> 13.356 B, core nuova 4.965 B, builtin 92.

## SUPERARE2 blocco 3 WEB/WS vs Node (2026-12-12, locale Linux)

Backup pre-blocco: `<local-workdir>/backup-superare2/blocco3/`
(1.111 file, diff vuoto). Nessun push/CI/GitHub/browser. VM
condivisa 1,5 vCPU, loadavg ~1,2-1,6 durante le misure: varianza
alta, soprattutto p99; i confronti sono mediane di 3 ripetizioni
interleaved round-robin nello stesso harness
(`bench/superare/web_bench.py`), warmup uguale per server.
Dichiarato: il server WS Node e' RFC6455 scritto a mano nel bench
(Node non ha WS server builtin, nessun modulo `ws` installato);
Python non ha braccio WS (nessun WS server stdlib); client HTTP
`http.client` e client WS Python a thread: a concorrenza 10 il
client stesso e' parte del collo. Go assente, nessun confronto.

### Prima/dopo (mediane, stesso harness finale)

Prima = codice pre-blocco rieseguito con l'harness finale.
Dopo = run finale del blocco; tra parentesi il range delle
ultime 3 run complete quando il segno vs Node cambia.

| Braccio | NOD3 prima | NOD3 dopo | Node | Python |
|---|---:|---:|---:|---:|
| HTTP status req/s (6000, conc 20) | 3.854 | **8.127** | 6.245 | 489 |
| HTTP p50/p99 ms | 2,87 / 86,64 | **1,44 / 22,31** | 1,82 / 24,15 | 41,01 / 42,31 |
| WS sequenziale msg/s | 10.429 | 24.580 | 27.042 | — |
| WS seq p50/p99 ms | 0,046 / 0,139 | 0,030 / 0,105 | 0,025 / 0,105 | — |
| WS conc10 msg/s | 12.272 | **16.080** | 14.061 | — |
| WS conc10 p50/p99 ms | 0,477 / 2,318 | 0,313 / 3,893 | 0,392 / 1,838 | — |
| WS batch50 msg/s | 1.180 | 59.873 (50,6k-82,4k) | 70.407 (43,7k-70,4k) | — |
| WS batch50 p50/p99 ms | 40,743 / 42,432 | 0,206 / 19,716 | 0,250 / 2,735 | — |
| WS 1KiB conc10 msg/s | 293 | 4.903 | 5.220 | — |
| WS 1KiB p50/p99 ms | 17,569 / 71,269 | 1,147 / 15,334 | 1,013 / 7,513 | — |
| Handler CPU 1 worker req/s | 486 | 395 (216-534) | 347 | — |
| Handler CPU 4 worker req/s | 485 | **650** | 423 (cluster) | — |
| HTTP status 4 worker req/s | 3.525 | 7.139 | — | — |

Esito onesto: **HTTP >= Node raggiunto** in tutte le ultime 3 run
complete (6.617-8.127 vs 6.086-6.478, +9/+30%); WS batch50 da
1.180 (stallo Nagle 40 ms) a 50-82k, segno vs Node variabile
tra run; WS sequenziale e 1KiB conc10 restano ~6-9% sotto Node
nella run finale (sequenziale era sopra in una run precedente:
run sovrapposte); conc10 sopra nella run finale, sotto nelle
precedenti. Obiettivo "WS >= Node" quindi **non dichiarato
vinto su tutti i bracci**: vinto HTTP, WS a pari entro la
varianza della VM con due bracci leggermente sotto. Python HTTP
~489 req/s (Nagle-bound) resta 13-17x sotto.

### Cosa ha mosso i numeri (misurato)

1. **GC**: soglia auto-GC 32 MiB -> 512 KiB (gap adattivo
   live/4) e mark con hash O(n) invece di qsort+binary search.
   A 32 MiB malloc estendeva l'arena invece di riusare blocchi
   caldi e la pausa scansionava centinaia di migliaia di
   allocazioni: micro parse+dispatch 107 -> 25 (4 MiB) -> ~14
   us/op (512 KiB). E' stata la leva HTTP piu' grande.
2. **TCP_NODELAY** su accept/connect (come Node): batch50 WS
   p50 40,7 -> 0,21 ms. Timeout socket cachati per slot,
   `poll()` POSIX invece di `select()`.
3. **WS frame path**: buffer a offset (niente copie per frame),
   unmask fuso nibble-table -> testo con join (~82 ns/B vs
   ~1.060 del vecchio string_of_bytes), reply senza bytes_of,
   coalescenza invii >=16 KiB o fine progress.
4. **Direct-emit** builtin puri caldi (split/join/lower/slice/
   keys/range/str/type/monotonic/now_epoch) e operatori stringa
   provati (concat/compare/equal): niente dispatch varargs
   strcmp per chiamata. Semantica/errori identici, un'unica
   implementazione chiamata anche dal dispatch.
5. **Allocazioni**: header+body in una malloc, collezioni
   presized, chiavi map senza copia (stringhe immutabili, GC
   marca le chiavi), stato client/route in liste (map = scan
   lineare), route precompilate, parse header a bounds,
   `http_find` via strstr, json_escape a scan+split/join
   (57 -> ~16 us), fast path trim/replace/url-decode/template/
   normalize.
6. **Event loop**: liste handle/client ricostruite solo se
   qualcuno muore, accept burst <=16, timeout poll = deadline
   piu' vicina (niente tick 1 ms a vuoto), un monotonic per
   iterazione.

### Correttezza protocollo

Nuovo `tests/superare2_web_integration.py`: **47/47 PASS**.
Keep-alive, pipelining ordinato, HEAD, streaming chunked,
400/413 definiti, chunked request 400; WS echo piccolo/1K/100K,
frammentazione con ping interlacciato (pong prima), batch 50
ordinato, close con eco codice+reason, route param, handler
false -> 1000, 10 client concorrenti. Ostili, mai hang: RSV,
unmasked, lunghezze non minimali 126/127, continuation senza
start, ping frammentato/oversize, opcode ignoto, close len 1 e
codici 999/1006 -> 1002; byte non rappresentabile -> 1003;
oltre cap 262.144 (anche da solo header e lunghezza 2^64-1) e
frammentato oltre cap -> 1009, cap esatto accettato; versione
WS errata e frame pipelined nell'handshake -> HTTP 400.
Deadline assolute: richiesta/frame parziale che gocciola scade
a `timeout_ms` dal primo byte; idle keep-alive chiuso; client
lento non blocca gli altri. `max_requests` finito conta HTTP +
upgrade WS ed esce 0.

Deviazioni dichiarate: UTF-8 invalido nei text frame non
validato con 1007 (byte rappresentabili consegnati, altri
1003); niente permessage-deflate; niente TLS server; niente
chunked request/multipart. Cambi di comportamento: TCP_NODELAY,
deadline assolute (upload lenti oltre timeout_ms chiusi),
validazione WS piu' stretta (client non conformi prima
accettati ora chiusi 1002), `memory_used()` cala prima (GC piu'
frequente, chiavi map non copiate), EINTR in poll = ready vuota,
streaming in un invio coalescato (byte identici).

### Gate

- `tests/superare2_web_integration.py` **47/47 PASS**.
- Regressione General **90/90**; parita' General **69/69**
  (native IR79 69 SKIPPED, serve Windows: SKIPPED non e' PASS).
- Consistency PASS (builtin **92**); fuzz parser 600 +
  extended 3000/600/200: 0 crash/hang.
- Web esistente m14 blocco B **35/35**, network **16/16**,
  agent **12/12**.
- Nucleo (mediane 15): loop10M **7,08 ms** (C 6,70, Node
  107,77, Python 1.026,69), fib25 1,71 (C 1,34), LCG 51,47.
  Nessuna regressione dal cambio allocatore/GC.
- Spec invariata: full **13.356 B**, core **4.965 B**; nessun
  builtin nuovo, nessuna superficie nuova.

### Rischi / prossimo passo

VM rumorosa: riverificare su macchina multicore quieta prima di
dichiarare WS vinto/perso; client Python conc10 puo' essere il
collo (servirebbe client C/Go). Residui misurati: WS 1KiB paga
il loop per-byte NOD3 (serve primitiva runtime o codegen, con
costo spec/parita' PE64 da valutare, non fatto qui); sequenziale
e' RTT/syscall-bound (poll+recv+send per messaggio). Server
cooperativo single-process: handler lento blocca tutti, reader
lento puo' bloccare la send fino a timeout; multicore solo via
worker isolati SO_REUSEPORT. PE64/Windows/macOS/Clang/MSVC non
verificati in questo blocco Linux. Build web app ~13 s sotto
load.

## SUPERARE2 blocco 4 PE64 AGENTE (2026-12-12, locale Linux)

Prima: PE64 applicava intent/capability compile-time e rifiutava i
programmi agent (budget/audit runtime solo General). Ora il profilo
nativo IR79 (`--ir79-native-auto-gc-aslr-unwind`) applica anche a
runtime: budget ops (tick agli stessi confini di statement di
General, nuovo opcode IR `agent-tick`), tempo (deadline QPC,
controllo ogni 1024 ops, prima di ogni effetto e in `sleep_ms`),
memoria (byte managed addebitati nell'allocatore, prima del cap
64 MiB), output (addebito `len(str(arg))` dell'intera print prima
di scrivere), audit JSON degli effetti builtin sul file dichiarato
dal supervisore via `NOD3_AUDIT_FILE` (aperto una volta in append
all'init; il programma non riceve l'handle e non puo' nominarlo o
disattivarlo, nemmeno riscrivendo la variabile nel proprio
environment), seed clock virtuale (`now_epoch`/`monotonic`
identici), allowlist host dinamica in connect/listen, errori
`budget_exceeded:<nome>` byte-identici a General (messaggio, repair,
trace innermost-first max 12 frame, exit 2) e cap ricorsione 256 in
agent mode. Stato in un blocco .data da 28.672 B solo per programmi
agent; thunk tick/deadline/init/audit con prologo Win64 canonico e
record unwind; programmi non-agent invariati. Gli altri profili
unified (IR43/59/74/75/76/80, IR36 native/C11) continuano a
rifiutare agent con errore definito (niente downgrade silenzioso);
`--general-auto` ricade su General che applica tutto.

### Prove (emulatore, non Windows)

Nuovo `tests/superare2_pe64_agent_integration.py`: **108 PASS**.
Unified stub compilato su Linux, exe IR79 eseguiti sotto Unicorn
con stack sporco 0xAA, heap sporco, filesystem/env/clock virtuali e
stub WinAPI/Winsock; confronto byte-identico contro General
(stdout, stderr, exit, audit JSON, file finali) per: seed clock,
budget ops/output/memory/time, forme di addebito output
(list/map/bool/nil), sleep oltre deadline, audit file ops con
escape JSON, effetti fs (mkdir/list/stat/rename/lock/atomic/bytes/
remove), stdin/cwd, path dinamico negato (target "" in audit,
segreto intatto), host dinamico negato connect+listen, TCP echo
consentito (fixture reale General, PONG canned emulatore), effetto
ed exit dopo deadline (budget, nessun file/record), ricorsione
(trace identica), manomissione `NOD3_AUDIT_FILE` inefficace, nessun
audit senza env, letterali ostili rifiutati compile-time su entrambi,
rifiuto agent sugli altri profili senza exe, benigno non-agent.
Unica eccezione dichiarata nel confronto: errore runtime non-budget
(read_text mancante) resta exit 2 silenzioso su PE contro
messaggio+trace General (divergenza preesistente).

Emit ASan/UBSan unified stub: casi parita' 67 emessi, 2 rifiuti
definiti (pack General-only sqlite/ml), 0 sanitizer; casi agent
emessi puliti. `examples/general/agent_report.n3` resta rifiutato
IR79 per frame funzione >240 B (import csv), non per agent.

### Gate

- Emulatore agent PE64 **108 PASS** (nuovo test sopra).
- Regressione General **90/90**; parita' General **69/69**
  (native IR79 69 SKIPPED su Linux: SKIPPED non e' PASS).
- Consistency PASS (builtin **92**); fuzz parser 600 + extended
  3000/600/200: 0 crash/hang; agent integration **12/12**.
- Nucleo (mediane 15, stessa sessione): loop10M **7,62 ms**
  (min 7,12; C 7,39/6,78), fib25 1,98 (C 1,64), LCG 53,82.
  VM rumorosa; percorso non-agent invariato nel codegen.
- Spec: full **13.356 B**, core **4.965 B** (edit byte-neutro
  "PE64 emit refused" -> "IR79 enforces too"); nessun builtin nuovo.

### Divergenze residue / rischi Windows vero

Esecuzione Windows reale **non verificata**: emulatore Unicorn con
stub WinAPI scritti a mano. Rischi: semantica reale
CreateFileA/append/share, allineamento stack alle call (gestito con
pad per argc dispari), unwind dei thunk sotto eccezione reale,
QPC/QPF reali, encoding ANSI path/env (classe esistente), cap-check
lessicale senza risoluzione symlink su PE/Windows, accounting
memoria addebitata diverso da General al punto esatto di
attraversamento (come `memory_used()`), `args()` addebitato prima
dell'init su General e lazy su PE, path audit >4095 byte = nessun
audit su PE, QPC fallita = nessun budget tempo, pack General-only
(https/poll/gfx/sqlite/tcp_bytes) rifiutati per nome anche in agent,
errori runtime non-budget silenziosi exit 2 su PE. Dettagli in
`docs/agent.md` e `TARGETS.md`. Prossimo passo obbligato: run su
Windows vero (CI o macchina the maintainer) degli stessi casi agent.

## SUPERARE2 blocco 5 MOBILE/EMBEDDED (2026-12-12, locale Linux)

Backup pre-blocco: `<local-workdir>/backup-superare2/blocco5/`
(851 file, diff vuoto). Nessun push/CI/GitHub/browser. df prima:
136 GB liberi; rete ok. Toolchain scaricata **fuori repo** in
`~/.local/share/nod3/toolchain/`, niente installazioni sistema: NDK
r27c (zip 634 MB, 2,0 GB estratto), Temurin JDK 17 (319 MB), SDK
build-tools 34.0.0 + platform android-34 (424 MB). sdkmanager non
attraversa il proxy autenticato della VM (Java
NoSuchElementException nel tunneling): zip SDK diretti da
dl.google.com, layout standard dichiarato. Spec invariata full
13.356 B, core 4.965 B, builtin 92.

### Mobile: exe Android ARM64 + APK firmato, run device NO

Programma reale `examples/mobile/sensor_app.n3` (sensore simulato
deterministico, input soglia/step da argv, output UI-dati mean/
peak/alarms/8 barre bucket/checksum), tool `tools/nod3_mobile.py`:

- Exe Android ARM64 statico bionic API30: **498.072 B** stripped,
  sotto qemu-aarch64 output **byte-identico** a x86 hosted (mean
  53.7215049500005, alarms 31964, checksum 1672473056), wall qemu
  mediana 665 ms/200k step, startup qemu mediana 33 ms (emulazione,
  non device). API30 obbligata per lo statico: API<=26 il crt NDK
  lascia TLS allineato 8 e bionic abortisce ("executable's TLS
  segment is underaligned", misurato anche con hello control;
  API30/34 allineano 64). Hosted x86: exe 71.928 B stripped, 200k
  step mediana 18,3 ms, startup mediana 1,7 ms.
- APK debug firmato `build_general/nod3sensor-debug.apk`:
  **29.088 B**, NativeActivity hasCode=false niente dex/Java,
  lib/arm64-v8a/libmain.so 43.144 B stripped (C generato
  -Dmain=nod3_app_main + `examples/mobile/native_glue.c`),
  apksigner verify v2+v3 true 1 signer, aapt2 badging package
  tv.iphox.nod3sensor minSdk24 target34 native-code arm64-v8a.
  Glue: a creazione finestra e a ogni touch riesegue il programma
  NOD3 (touch x -> soglia 50..99), cattura output via pipe, parsa
  UI-dati, disegna 8 barre + linea soglia + quota allarmi nel
  buffer ANativeWindow, log su logcat. Parse/draw puri testati
  host x86 (pixel check PASS), main ripetuto con soglie diverse
  deterministico (integration). Codice lifecycle/input Android
  compile-checked contro NDK e impacchettato, **mai eseguito su
  device/emulatore**: VM senza /dev/kvm. Sblocco esatto:
  `adb install build_general/nod3sensor-debug.apk` su device reale
  o emulatore con KVM, avviare "NOD3 Sensor", touch per soglia.
  iOS/store/API piattaforma/testo in glue: no, dichiarati.

### Embedded: runtime freestanding senza GC/hosted

Nuovo `include/nod3_freestanding_runtime.h`: drop-in del runtime
hosted per sottoinsieme dichiarato, stesso frontend/C generato
(tool scambia la riga include e scansiona i simboli n3g_ generati:
fuori profilo = errore build che nomina il simbolo). Sottoinsieme:
core (int/num/bool/str/list/map/record/closure, semantica int
identica inclusi intermedi oltre bound come double IEEE) +
print/str/type/assert, builtin puri list/map/stringa,
sqrt/abs/floor/ceil, pow solo esponente intero (errore definito
altrimenti), args/try_parse_int, monotonic/now_epoch/sleep_ms via
hook board, gc() no-op 0, memory_used = byte arena (accounting
diverso da hosted, dichiarato). Rifiutati per nome prima del
build, programma + import transitivi (`tools/nod3_embedded.py
check --freestanding`/`build-freestanding`): set blocco8 +
trigonometria/exp/log (niente libm); profilo arena hosted li
permette ancora. Solo header freestanding C11
(stddef/stdint/stdarg), memcpy/memset/floor/ceil/fmod propri,
%.15g esatto via bignum (round-half-even 15 cifre) byte-identico
a printf su corpus 501 righe double generati + programmi
parita'/sensore. Arena statica bump, niente collector: **pause GC
zero per costruzione**, esaurimento = "memory budget exceeded"
exit 2. Hook board: n3f_write/n3f_exit/n3f_now_ns/n3f_sleep_ms;
default syscall Linux x86_64/aarch64 + _start da stack (board di
test dichiarata), N3F_CUSTOM_BOARD per board vera.

Misure (`bench/superare/blocco5_bench.py --write`,
`blocco5_results.json`; sensore deterministico
`examples/general/embedded_sensor.n3` 1M step arena 16 KiB):
freestanding exe **25.888 B stripped** vs arena hosted 71.928
(2,8x), startup mediana 0,70 ms, RSS Linux ~11,5 MiB (kernel, non
arena: memory_used 608/16 KiB), campi deterministici
mean 53.7424117310001/ring_mean 61.696875/alarms 159886/checksum
770274396 identici freestanding/arena/GC hosted, gc 0/0/448.
ARM64 freestanding statico 68.728 B sotto qemu output
deterministico identico gc 0. Oggetto bare-metal clang
--target=aarch64-unknown-none -ffreestanding: 35.056 B, undefined
solo le 4 hook board. Istogramma latenza in-programma: ~1.285/1M
iter >10us, ~75 >100us, ~21 >1ms, worst ~60 ms su VM condivisa
load 2-5: coda = scheduling in tutti i profili, contributo
collector esattamente zero, nessuna claim hard-realtime su OS
hosted. Churn 200k liste: arena exit 2 errore definito.
Confini: niente port MCU specifico (startup/linker/UART/ISR/
MMIO), f64 only, niente fixed-point/no-FPU.

### Gate

- Integration nuova `tests/superare2_mobile_embedded_integration.py`
  **24 PASS, 0 SKIP** con toolchain dichiarata (sensore/parita'/
  dtoa/rifiuti/esaurimento/trace/pow/bare-metal/glue/main ripetuto/
  exe Android qemu/APK firmato); senza toolchain SKIP con sblocco.
- Regressione General **90/90**; parita' General **69/69** (native
  IR79 69 SKIPPED, serve Windows: SKIPPED non e' PASS).
- Consistency PASS (builtin **92**; anchor COVERAGE mobile
  aggiornato da not covered a partial con commento, come GUI).
- Fuzz parser 600 + extended 3000/600/200: 0 crash/hang.
- Nucleo (mediane 15, load VM 5,6: tutti i bracci gonfiati, C
  incluso): loop10M 8,10 ms (min 7,17; C mediana 8,63 min 6,62),
  fib25 2,29 (min 1,54), LCG 111,4 (min 51,7): nessuna regressione
  attribuibile (src/ compilatore non toccato in questo blocco).
- Spec full **13.356 B**, core **4.965 B** invariate, builtin 92.

### Rischi / prossimo passo

APK mai eseguito su Android vero: rischi lifecycle NativeActivity
(window/queue race alla distruzione, dup2 stdout concorrente,
formato buffer non RGBA_8888 su qualche device) restano aperti
finche' non gira su device/emulatore KVM — quello e' il prossimo
passo obbligato mobile. Freestanding: semantica coperta dal
sottoinsieme dichiarato e dai test di parita', ma programmi fuori
sottoinsieme vengono rifiutati, non eseguiti; un port MCU vero
richiede startup/linker/hook UART e prova su qemu-system o
hardware. Toolchain fuori repo ~2,7 GB: riproducibilita' dipende
dai download dichiarati in docs/mobile.md.

## SUPERARE2 blocco 6 DATI/GUI rifiniture (2026-12-12, locale Linux)

Backup pre-blocco: `<local-workdir>/backup-superare2/blocco6/`
(799 file). Nessun push/CI/GitHub/browser. Spec invariata full
13.356 B, core 4.965 B, builtin 92 invariati: tutto il lavoro e'
kernel pack esistente + std, nessuna superficie core nuova.

### Dati: dizionario stringhe, agg completi, join hash

- Dizionario stringhe->chiavi dense: `data_dict_encode(labels)`
  in `std/data.n3`, un passaggio hash C nel pack array
  (`try_arr_create` con lista di stringhe -> `{codes: handle
  Nx1, dict: lista}`, codici 0..G-1 in ordine di prima
  apparizione, semantica pandas `factorize(sort=False)`);
  `data_dict_decode`/`data_dict_codes_list` per il ritorno.
  Prima versione in NOD3 puro misurata 104 ms su 200k label:
  spostata nel kernel, 3,5 ms (sotto).
- Aggregati completi: nuovo op kernel `groupby_agg`, stesso
  filter+join di `join_groupby`, output Gx6
  `[key,count,sum,avg,min,max]` sul valore joined
  `value*dim[key]` in un passaggio; gruppo vuoto tutto-zero
  dichiarato (pandas da' NaN). `data_agg_rows` etichetta le
  righe col dizionario.
- Join/indici: nuovo op kernel `join_lookup`: chiavi intere
  sparse (segno/magnitudine liberi <=2^53) contro dimensione
  Mx2 `[key,value]` non ordinata, indice hash open-addressing
  in C, ordine chiavi preservato; chiave duplicata o mancante
  = `invalid_data` (inner join totale dichiarato, niente
  riempimento silenzioso). L'arm SQL aveva gia' join+indici
  DDL; ora anche il colonnare ha il suo indice.
- Misura (`bench/superare/blocco6_bench.py`, 200.000 righe, 100
  categorie stringa, filter>=500 + join rate + groupby
  count/sum/avg/min/max, oracolo Python gruppo per gruppo,
  mediana 15 query in-process; run finale a load basso, run
  precedenti sotto load VM 5-13 gonfiavano tutti i bracci):

| Braccio | NOD3 | pandas 2.1.4 | Python sqlite3 |
|---|---|---|---|
| encode stringhe->codici | **3,49 ms** | 6,89 (factorize) | — |
| agg groupby completo | **0,85 ms** | 29,91 | 152,56 |
| join sparse 200k x dim 100k | **2,94 ms** | 26,12 (merge) | 125,77 (join indicizzato) |
| cold wall programma | **0,20 s** | 1,55 s | 5,08 s |

  Aggregato ~35x pandas, ~180x SQLite; encode ~2x factorize;
  join hash ~9x merge pandas, ~43x SQLite. Fine-a-fine
  stringhe->aggregati NOD3 resta sotto pandas anche sommando
  encode+agg (4,3 contro 36,8 ms). Limiti dichiarati: una
  dimensione di join nel kernel denso, valori f64, 64 array
  vivi; query piu' ricche nell'arm SQL dichiarativo.

### GUI/input/layout + audio

- `std/ui.n3`: nodi `disabled` (render dimmed, esclusi da
  focus e hit-test: click/hover ci passano sopra), stato
  input con `hover` aggiornato a ogni evento mouse (move e
  down), Home/End primo/ultimo focusabile, `ui_layout_wrap`
  (flusso con a-capo, extent `{w,h,lines}`),
  `ui_render_state` (disabled/hover/focus in un passaggio).
- `std/audio.n3`: `audio_stats` (frames/peak/RMS),
  `audio_gain` (clamp), `audio_concat`: sintesi PCM
  verificabile senza device. Audio nativo: libasound e'
  presente (header + .so) e sondabile via FFI tipizzata
  (`snd_asoundlib_version` -> "1.2.11", provato), ma l'API
  PCM ALSA e' a puntatori (`snd_pcm_open(&handle,...)`,
  `snd_pcm_writei(handle,buf,frames)`) e le dichiarazioni
  native coprono solo firme scalari/str: dichiararla sarebbe
  una firma falsa, vietata dal contratto native. Playback
  nativo quindi **non fatto, confine misurato**: prossimo
  passo = tipo handle-opaco + bytes nelle dichiarazioni
  tipizzate (spec+frontend+superficie rifiuto PE64) oppure
  pack audio come SQLite. Sintesi+WAV restano la via portabile,
  verificata da oracolo Python `wave` (peak, zero-crossing
  440 Hz, RMS).
- Esempio serio aggiornato: `examples/general/dashboard.n3`
  (200k righe etichettate -> encode+agg -> barre UI-dati wrap
  con input Tab/hover/click scriptato -> frame headless hash
  -> tono sintetizzato misurato+WAV), deterministico:
  wall mediana **54,7 ms**, exe **192.320 B**. Breakout
  ri-misurato stesso harness di blocco 7: **2.741 fps**
  (3600 frame 640x480 headless, mediana 3) exe 187.272 B,
  Python equivalente **611 fps**, stesso score/lives/bricks/
  beeps (650/3/12/61).

### Bug preesistente trovato e corretto

`floor(any * 1000000)` non applicava il floor: l'elisione
identita' floor/ceil su espressione kind-3 (coppia i64) non
richiedeva la prova `exact`, ma una coppia da operando boxed
puo' portare un double frazionario. Presente identico nel
backup pre-blocco (differenziale verificato), scoperto dal
FAIL di `tests/m14_blocco_c_integration.py` (3 check). Fix:
identita' solo con `exact` provato; `abs` era gia' sicuro
(`n3g_iabs` gestisce entrambi). Regressione aggiunta in
`tests/superare2_blocco6_integration.py`.

### Gate blocco 6

- Integration nuova `tests/superare2_blocco6_integration.py`
  **43 PASS, 0 SKIP** (dict/agg/join ostili, UI
  disabled/hover/wrap/Home/End, audio stats/gain/concat+WAV
  oracolo, probe ALSA FFI, floor boxed, dashboard
  deterministico).
- Regressione General **90/90**; parita' General **69/69**
  (native IR79 69 SKIPPED, serve Windows: SKIPPED non e' PASS).
- Consistency PASS (builtin **92**); fuzz parser 600 +
  extended 3000/600/200: 0 crash/hang.
- Integrazioni rilevanti: blocco68 **21/21**, m14 packs
  **13/13**, m14 blocco C **31/31** (dopo il fix floor).
- Nucleo (mediane 15, `perf_bench.py`): loop10M **7,35 ms**
  (C 7,02, min 7,01/6,70), loop checked 8,47, fib25 1,89
  (C 1,47), LCG 84,8 mediana sotto rumore (min 51,1; C 52,2),
  array 51,7, sort 13,5. Nessuna regressione attribuibile.
- Spec full **13.356 B**, core **4.965 B** invariate,
  builtin 92.

# SINTESI FINALE SUPERARE2 (2026-12-12, locale Linux, no push)

Sei blocchi, stesso metodo: target dichiarato prima, misura
contro il riferimento vero sullo stesso harness, scarto
dichiarato quando il target non e' raggiunto. Backup per
blocco in `<local-workdir>/backup-superare2/blocco1..6/`.
Stato finale: regressione 90/90, parita' General 69/69
(native IR79 SKIPPED su Linux), consistency PASS builtin 92,
spec full 13.356 B / core 4.965 B, fuzz 0 crash.

| # | Blocco / target | Risultato misurato | Superato? | Prossimo passo |
|---|---|---|---|---|
| 1 | Prestazioni: loop10M <=8 ms, fib25 <=1,2 ms vs C | loop **7,16 ms** (C 6,75; checked 8,38), fib **1,77** (C 1,43, startup ~1,0 incluso), LCG 52,1 (C 50,4) | **Loop si', fib no** | Decidere se trace/depth per chiamata nativa valgono il residuo fib (~0,3 ms); ri-misurare su macchina scarica |
| 2 | Token LLM: totale contesto+output <= Python, primo colpo 20/20 | primo colpo **20/20** vs 19/20, output **3.380 vs 3.797 B (0,89x)**, totale **3.034 vs 2.040 tok** stimati, break-even spec 238 task | **Output si', totale no** su 20 task | Prompt-cache spec, delta output su programmi lunghi, mini-spec per dominio |
| 3 | Web/WS >= Node (HTTP+WS) | HTTP **8.127 vs 6.245 req/s**, WS batch/conc10 a pari entro varianza, seq e 1KiB **-6/-9%** sotto Node | **HTTP si', WS pari** (non vinto su tutti i bracci) | Ri-misurare multicore quieto con client C/Go; primitiva frame 1KiB |
| 4 | Agente PE64: budget/audit/intent anche nativo | IR79 applica tutto a runtime, **108 PASS** emulatore Unicorn byte-identico vs General | **Si' in emulatore; Windows vero non verificato** | Run su Windows vero (CI o macchina the maintainer) degli stessi casi |
| 5 | Mobile/embedded: app Android + freestanding | APK debug firmato **29.088 B** (apksigner v2+v3 PASS), exe Android ARM64 qemu byte-identico, freestanding 25.888 B gc 0 | **Embedded si'; APK mai eseguito su device** | `adb install` su device/emulatore KVM; port MCU specifico |
| 6 | Dati/GUI: dict stringhe, agg completi, join/indici vs pandas/sqlite; UI/audio rifiniti | agg **0,85 ms** vs pandas 29,91 / sqlite 152,56; encode 3,49 vs 6,89; join hash 2,94 vs 26,12/125,77; breakout **2.741 vs 611 fps**; dashboard 54,7 ms/192 KB; PCM verificato, ALSA sondato 1.2.11 | **Dati/GUI si' vs Python; playback audio nativo no** (API a puntatori fuori FFI tipizzata) | Handle-opaco+bytes in FFI tipizzata o pack audio; seconda dimensione join densa |

Lettura onesta complessiva: SUPERARE2 ha chiuso i divari che
erano di rappresentazione e kernel (int64, GC/TCP_NODELAY,
colonnare) e quelli di superficie (zucchero+idiom, spec a
livelli, UI-dati); restano aperti i divari che sono di
ambiente e verifica (Windows vero, device Android vero,
macchina quieta multicore, cache dei prompt) e due scelte
di design dichiarate (trace/depth semantici nel residuo fib,
FFI solo scalare nel playback audio). Nessun numero sopra
viene da un confronto con un riferimento indebolito: C,
Node, pandas, sqlite3 e Python equivalenti sono gli originali,
sullo stesso dataset/harness, con oracoli dove serviva.

Decisioni residue per the maintainer: (1) carico su GitHub di tutto
SUPERARE2 (mai pushato: locale soltanto, backup per blocco);
(2) verifica Windows vera (parita' IR79 + casi agente blocco
4 + build MSVC del C generato); (3) run APK su device o
emulatore KVM; (4) le due scelte di design sopra (residuo
fib, FFI audio) e la leva token (prompt-cache/mini-spec).

## Cinque leve (2026-12-12, locale Linux, no push)
Spec invariata 13.356 B, builtin 92. Dettagli docs/leve-*.md.
1 Parallelismo deterministico SIMD+thread pack array: matmul256 11,96->3,87ms (3,1x), add2M 2,5x, sigmoid 2,8x, transpose 3,4x, sum/std 4,9/4,7x; hash identici 15 config thread/SIMD, ASan/TSan puliti. Riduzioni ordine fisso dichiarato (ulp vs naive). Matmul lontano BLAS. TENERE.
2 Localita' memoria layout fusi/header16/registro array: churn 0,50-0,61x tempo, live -35/-52% memoria; pausa GC rimisurata con protocollo riproducibile (bench/leve/gc_pause_bench.py, 2 sessioni x15 run A/B, dati grezzi archiviati): pausa mediana 9,8-11,0->3,0-3,2ms e somma pause ratio 0,27-0,30, wall ratio 0,35-0,36; il vecchio 'max 28->3ms, totale 976->297' era non archiviato e sbagliato nel max (3ms e' la mediana corrente; picchi 40-65ms restano in entrambe le varianti, frequenza ridotta, max pooled sessione scarica 71->65ms). Prezzo collezioni vuote +83% mem. TENERE. Dettagli docs/leve-locality.md.
3 Rappresentazione canonica N3C1 std/canon+tool: -24/-46% vs JSON su record/int, decode NOD3 10-35x parse_json, fuzz 30k punto-fisso 0 crash. TENERE; firme JSON esistenti non sostituite senza decisione.
4 Verifica prova sottoinsieme tools/nod3proof emettitore/verificatore indipendenti: corpus agent 3/3, ostili 6/6 rifiutati, prove false rifiutate, emit/verify ~0,65/0,49ms mediani. Parita' gate non completata in quella leva (timeout VM), altre leve 69/69. TENERE tool esterno.
5 Incertezza std/uncertain: guasti iniettati successo 10/10 vs plain 4/10, pari fallback a mano con audit/replay/repairs; replay byte-identico, distribuzione chi2 0,982. Costo +119 token vs mano. TENERE.
Gate leve: regressione 90/90, parita' General 69/69 native SKIPPED, consistency PASS, fuzz 0 crash (dettagli report leve).
