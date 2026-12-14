# Tesi NOD3 contro le famiglie di codice — prove locali

> **Stato corrente 2026-12-13 (i numeri sotto restano la misura del
> 2026-12-12, non sono stati rimisurati in questa sede):** head
> `e51ef03`, CI run #48 verde (matrice Linux GCC/Clang, Windows MSVC
> + parità PE64; macOS non bloccante) — supera il "nessun push/CI"
> qui sotto e la precedente errata CI #33/`d97985d`. Alcune sconfitte
> dichiarate qui sono state nel frattempo ridotte — mobile è
> partial (APK/AAB Android provati, run su device/emulatore non
> verificato, niente iOS, niente firma/store), esiste un REPL
> (`tools/nod3repl.py`), il web pack ha WebSocket RFC 6455, thread
> veri su entrambi i backend (PE64: prova emulatore, Windows vero
> non verificato). Spec corrente: `LLM_SPEC.md` 14.262 byte +
> `LLM_SPEC_CORE.md` 4.312 byte; builtin pubblici 99; casi parità
> 78. Numeri correnti riproducibili, con attribuzione/confine e
> avviso di carico macchina: `bench/numeri/README.md`
> (`python3 bench/numeri/run_numeri.py`). Stato corrente per zona:
> `COVERAGE.md`. **Audit fresco 2026-12-13 (audit2): sezione finale
> di questo documento** — prestazioni idiomatiche vs
> Python/Node/C/sqlite3 CLI, installazione autosufficiente,
> sicurezza/ergonomia errori, token a freddo; ogni numero con
> attribuzione e confine.

Data: 2026-12-12, Linux locale. Nessun push/CI. Metodo: per ogni famiglia,
punto di forza reale, tesi NOD3 a modo nostro, prova eseguita, verdetto
onesto. Prove riproducibili: `python3 bench/tesi/run_tesi.py`, risultati in
`bench/tesi/results.json`, programmi in `bench/tesi/*.n3`.

Ambiente misurato: presenti Python, Node, GCC/G++, SQLite CLI, Bash.
Assenti: Go, Rust, Java, .NET, Lua, PHP, Ruby, Swift, Kotlin. Per quelle
famiglie la prova locale è la misura NOD3 + il confine dichiarato; nessun
numero comparativo inventato per strumenti non installati.

Metodo loop: il bound N arriva da argv a runtime per tutti i linguaggi;
con bound letterale GCC piega il loop C a forma chiusa (~1 ms) e la misura
non è un loop. Correzione applicata dopo la prima stesura (che riportava
~80× contro C): il divario reale su questo micro-loop è ~13×.

Costo magrezza di questo batch: **spec principale 14.026 byte prima e dopo
(+0)**, circa 3.506 token stimati byte/4; nessun builtin nuovo; dettagli
solo in questo documento. Numeri sotto: mediane di processo completo
(avvio incluso), salvo diversa indicazione.

## Sintesi

| Famiglia | Forza reale | Tesi NOD3 | Prova locale | Verdetto |
|---|---|---|---|---|
| Python | ecosistema, REPL, data science, scripting | spec verificabile + permessi + exe singolo; non inseguire PyPI | loop 10M 0,082 s vs Python 0,996 s; hello 0,0010 vs 0,0278 s; data/schema/CSV 0,0015 vs 0,045 s | **Battiamo** su avvio/prestazioni/sicurezza; **perdiamo** ecosistema/REPL/ML maturo |
| JavaScript/Node | async, web full-stack, JSON, npm | task deterministici + schema/repairs + niente runtime da spedire | loop 0,082 vs Node 0,103 s; hello 0,0010 vs 0,0936 s; JSON+schema repairs=3 | **Battiamo** avvio/determinismo; **pari** loop; **perdiamo** browser/npm/HTTP2 (WS RFC 6455 aggiunto 2026-12-13, vedi errata) |
| Go | goroutine, binario singolo, stdlib rete, build rapida | task cooperativi deterministici + capability nel sorgente | 1000 task×10 yield 0,067 s, 11.000 step, tempo virtuale; exe hello 21.544 B | **Pari/battiamo** determinismo e sicurezza dichiarata; **perdiamo** maturità rete (thread veri aggiunti 2026-12-13, copy-semantics, vedi errata). Go assente: nessun tempo comparativo |
| Rust | sicurezza memoria senza GC, prestazioni, tipi | sicurezza diversa: permessi + errori-valore + tipi annotati, senza borrow checker nella spec | hostile rifiutato a compile-time `capability not declared: network`; traversal `capability_denied`; loop 0,082 s | **Battiamo** costo cognitivo/LLM e sandbox; **perdiamo** prestazioni, zero-cost, garanzie statiche. Rust assente |
| Java/C# | enterprise, JIT, IDE, librerie | un file sorgente, spec 3,5k token, exe senza VM/runtime installato | hello 0,0010 s, exe 21.544 B; check hello mediano ~0,0017 s | **Battiamo** distribuzione/avvio/contesto LLM; **perdiamo** tooling, librerie, JIT long-running. Java/.NET assenti |
| C/C++ | prestazioni massime, hardware, ubiquità | C11 generato + FFI tipizzata dichiarata: raggiungere C senza scrivere C | loop NOD3 0,082 s vs C 0,0066 s; exe loop 64.616 vs 15.968 B; `c_hypot(3,4)=5` | **Perdiamo** prestazioni grezze (~13× su questo loop); **battiamo** sicurezza d'uso e generazione LLM |
| Lua | piccolo, embeddabile, avvio istantaneo | piccolo ma autonomo: non ospite-embed, programma con permessi ed exe | hello 0,0010 s, exe 21.544 B, spec 14.026 B | **Pari** avvio/dimensione attesi; **battiamo** autonomia/sandbox; **perdiamo** embedding maturo. Lua assente |
| PHP/Ruby | web produttivo, convenzioni, metaprogrammazione | convenzione unica: schema-dati + repairs + web pack, niente magia runtime | data proof repairs=3 in 0,0015 s; web M14 ~1900–2900 req/s dichiarato in COVERAGE | **Battiamo** prevedibilità per LLM; **perdiamo** ecosistema web/CMS/gemme. PHP/Ruby assenti |
| Swift/Kotlin | mobile nativo, UI dichiarativa | UI come dati verificabile headless, stessa descrizione ovunque | `hit play`, UI+exact 0,0015 s; mobile partial in COVERAGE dal 2026-12-13 (errata) | **Battiamo** testabilità UI; **perdiamo** mobile/store/API native. Swift/Kotlin assenti |
| SQL | dati dichiarativi, query ottimizzate | query come dati vincolati: injection impossibile per costruzione nel db tabellare; SQLite pack quando serve SQL vero | injection_rows=1 count=2; sqlite3 bound 1/2 | **Pari** sicurezza se SQL parametrizzato; **battiamo** impossibilità strutturale nel nostro db; **perdiamo** ottimizzatore/joins/scala SQL |
| Shell/Bash | glue sistema, pipeline | glue tipizzata senza shell: argv come lista, timeout, permessi process | `glue 0 3` in 0,0033 s vs Bash pipeline 0,0045 s | **Pari/battiamo** sicurezza e portabilità; **perdiamo** brevità interattiva e ubiquità Unix |
| WASM | portabilità browser/sandbox | stesso sorgente: exe nativo, C11, WASI; permessi nel sorgente prima del sandbox ospite | evidenza esistente COVERAGE: WASI 60 PASS/0 FAIL/9 skip; hello exe 21.544 B | **Pari** portabilità calcolo; **perdiamo** browser/DOM e toolchain WASM non vendorizzata |
| Excel/low-code | non programmatori, tabella immediata | tabella come dati + schema/repairs: l'utente dichiara colonne/regole, il programma valida e spiega | CSV 2 righe + mediana 90 + repairs=3 in un exe da 172.528 B | **Battiamo** automazione verificabile; **perdiamo** immediatezza visuale per non programmatori |

## Python — ecosistema, REPL, data science, scripting

Forza reale: la più grande libreria pratica, REPL, notebook, numpy/pandas/
scikit-learn, scripting leggibile. Tesi nostra: non clonare l'ecosistema;
rendere il programma generato verificabile prima dell'esecuzione, limitato
dai permessi e distribuibile come exe. Prove: loop 10M 0,082 s contro
0,996 s Python; hello 0,0010 contro 0,0278 s; schema+CSV+statistiche
0,0015 contro 0,045 s per un sottoinsieme Python più piccolo (il nostro
programma fa anche validazione con 3 repairs). Data science: array densi
propri già misurati in M14, ma niente dataframe/autograd/GPU.
Verdetto: battiamo avvio, prestazioni pure, sicurezza e distribuzione;
perdiamo ecosistema, REPL/notebook e ML maturo. Confine: servirebbero anni
di librerie o pacchetti nativi curati, non più sintassi.

## JavaScript/Node — async, web, JSON, npm

Forza reale: un linguaggio browser+server, event loop, JSON nativo, npm.
Tesi: eventi/task deterministici con tempo virtuale e deadlock nominato,
JSON validato da schema-dati con repairs, nessun runtime da installare.
Prove: loop 0,082 s contro Node 0,103 s (pari, JIT Node è forte); hello
0,0010 contro 0,0936 s; `data.n3` produce repairs=3, cosa che
`JSON.parse` da solo non fornisce. Verdetto: battiamo avvio, determinismo
e sicurezza dichiarata; perdiamo DOM/browser, npm, WebSocket/HTTP2 maturi.

## Go — goroutine, binario singolo, stdlib rete

Forza reale: concorrenza parallela semplice, binario statico, rete stdlib,
build rapida. Tesi: concorrenza cooperativa deterministica quando il lavoro
è I/O/logica, non CPU parallela; permessi nel sorgente invece di fiducia
nel binario. Prova: 1000 task × 10 yield, 11.000 step in 0,067 s processo
completo; hello exe 21.544 byte. Go non è installato qui: nessun confronto
temporale dichiarato. Verdetto: pari su binario singolo, battiamo
determinismo testabile e sandbox dichiarata, perdiamo parallelismo
multicore e maturità della stdlib rete. Per battere Go sul suo terreno
servirebbe scheduler parallelo + GC thread-safe: costo natura alto,
da non pagare senza caso reale.

## Rust — sicurezza senza GC, prestazioni, tipi forti

Forza reale: ownership/borrow checker, zero-cost abstraction, prestazioni
vicine a C, tipi espressivi. Tesi: spostare la sicurezza dal possesso della
memoria all'autorità del programma: capability compile-time, result-map,
schema repairs, spec da 3,5k token invece di un sistema di tipi enorme da
far generare a un LLM. Prove: programma ostile con sola lettura file che
chiama TCP rifiutato in compilazione con `file:line:col`; traversal fuori
root restituisce `capability_denied`; loop 0,082 s. Rust assente: nessun
tempo comparativo. Verdetto: battiamo costo cognitivo e sandbox;
perdiamo prestazioni, garanzie statiche e controllo memoria. Non è un
pareggio tecnico: è una scelta di dove spendere complessità.

## Java/C# — enterprise, JIT, tooling

Forza reale: IDE, debugger, profiler, librerie enterprise, JIT eccellente
su processi lunghi, ecosistemi enormi. Tesi: contesto LLM piccolo, avvio
istantaneo, exe senza VM, errori riparabili. Prove: hello 0,0010 s,
21.544 byte; `--check` diretto su hello mediano circa 0,0017 s in misura
separata; check del programma data con 79 funzioni/9 moduli 0,092 s,
dichiarato: importare molta stdlib costa, non è sempre "millisecondi".
Java/.NET assenti. Verdetto: battiamo distribuzione e generazione;
perdiamo tooling, librerie e throughput long-running JIT.

## C/C++ — prestazioni, hardware, ubiquità

Forza reale: controllo totale, prestazioni massime, ogni piattaforma.
Tesi: generare C11 e agganciare C con dichiarazioni native tipizzate e
permesso esplicito, invece di far scrivere C a un LLM. Prove oneste:
loop 10M NOD3 0,082 s contro C -O2 0,0066 s, circa 13× più lento su
questo micro-loop; exe loop 64.616 contro 15.968 byte (il parsing degli
argomenti trascina runtime: l'hello resta 21.544 byte); FFI `c_hypot(3,4)=5`
con `capabilities native`. Verdetto: perdiamo prestazioni grezze e
hardware diretto; battiamo sicurezza d'uso, portabilità del sorgente e
probabilità che un LLM produca codice corretto. Chiudere il gap richiede
codegen nativo più aggressivo, non più superficie linguaggio.

## Lua — piccolo ed embeddabile

Forza reale: interprete minuscolo, embedding in applicazioni/giochi,
avvio istantaneo, semplicità. Tesi diversa, non copia: NOD3 non vuole
essere ospitato da un altro programma; vuole essere il programma, con
permessi dichiarati, tipi annotati ed exe autonomo. Prove: hello
0,0010 s, exe 21.544 byte, spec 14.026 byte. Lua assente: nessun numero
comparativo. Verdetto: pari attesi su avvio/dimensione, battiamo autonomia
e sandbox, perdiamo embedding maturo e librerie di host. Se l'obiettivo è
script dentro un motore esistente, Lua resta la scelta giusta.

## PHP/Ruby — web produttivo e metaprogrammazione

Forza reale: convenzioni web, framework produttivi, metaprogrammazione,
deploy diffuso. Tesi: produttività senza magia: schema-dati, template con
chiave mancante = errore definito, repairs per LLM, web pack con sessioni
firmate e statici anti-traversal già in COVERAGE (~1900–2900 req/s locali
M14 contro http.server Python, non contro PHP/Ruby). Prova locale nuova:
validazione schema con repairs=3 in 0,0015 s. PHP/Ruby assenti.
Verdetto: battiamo prevedibilità e verificabilità; perdiamo ecosistema,
CMS, gemme/pacchetti e velocità di sviluppo umano esperto.

## Swift/Kotlin — mobile e UI dichiarativa

Forza reale: UI nativa moderna, store, API piattaforma, tooling mobile.
Tesi: UI come dati puri, hit-test e rendering verificabili headless prima
di qualsiasi finestra; stessa descrizione per test, framebuffer e futuri
backend. Prova: `ui_exact.n3` stampa `hit play exact 0.3` in 0,0015 s.
Mobile era **not covered** a questa data: niente NDK/SDK, packaging, store, lifecycle. Superato 2026-12-13: partial, APK/AAB provati senza run device/store (errata in testa, `COVERAGE.md`).
Swift/Kotlin assenti. Verdetto: battiamo testabilità della descrizione UI;
perdiamo mobile vero, senza attenuanti.

## SQL — dati dichiarativi

Forza reale: query dichiarative, ottimizzatore, indici, join, transazioni
mature. Tesi: nel db tabellare NOD3 la query è una mappa di dati vincolati,
non una stringa da interpolare: la stringa ostile è solo un valore.
Prova: inserita `x'; DROP TABLE users; --`, select per quel valore =
1 riga, count totale = 2. SQLite CLI con valore correttamente quotato dà
anch'esso 1/2: SQL parametrizzato è sicuro, e lo dichiariamo. Verdetto:
pari contro SQL usato bene, battiamo impossibilità strutturale nel nostro
motore, perdiamo ottimizzatore, join, indici e scala. Quando serve SQL
vero, il pack SQLite usa la libreria di sistema.

## Shell/Bash — glue e pipeline

Forza reale: brevità, pipeline, ubiquità Unix, amministrazione interattiva.
Tesi: glue come programma tipizzato: argv lista senza shell, timeout
obbligatorio, stdout catturato con tetto, permesso `process` dichiarato.
Prova: `glue.n3` esegue `printf` senza shell e conta 3 parole in
0,0033 s; pipeline Bash equivalente 0,0045 s. Verdetto: pari prestazioni
su questo micro-caso, battiamo sicurezza/portabilità/verificabilità,
perdiamo brevità interattiva: per un comando usa-e-getta Bash vince.

## WASM — portabilità e sandbox browser

Forza reale: gira nel browser, sandbox ospite, portabilità binaria.
Tesi: stesso sorgente verso exe nativo, C11 e WASI, con permessi già nel
sorgente; il sandbox WASM è un secondo recinto, non l'unico. Prova:
evidenza esistente in COVERAGE, corpus WASI 60 PASS/0 FAIL/9 skip con
toolchain fuori repo; hello nativo 21.544 byte e 0,0010 s. Verdetto: pari
sul calcolo portabile, perdiamo DOM/browser e distribuzione web finché
toolchain e playground non sono prodotto curato.

## Excel/low-code — immediatezza tabellare

Forza reale: utenti non programmatori vedono e modificano dati subito,
formule e grafici senza deploy. Tesi: tabella + schema-regole + repairs:
l'utente dichiara colonne e vincoli, NOD3 valida, spiega cosa correggere e
automatizza in exe. Prova: CSV 2 righe, mediana 90, schema con 3 repairs,
processo 0,0015 s, exe data 172.528 byte. Verdetto: battiamo automazione
ripetibile e verificabile; perdiamo immediatezza visuale. Per vincere lì
serve un'interfaccia tabellare sopra UI-dati, non più linguaggio.

## Regola di magrezza risultante

Ogni tesi sopra riusa meccanismi esistenti: capability, result-map/repairs,
schema-dati, task deterministici, pacchetti, FFI tipizzata, UI-dati, db
vincolato, exact, exe singolo. Nessuna richiede builtin nuovi nel nucleo.
Le sconfitte dichiarate (ecosistemi, mobile, prestazioni C, tooling,
parallelismo) non si chiudono gonfiando la spec: si chiudono, se mai, con
pacchetti, codegen, toolchain e dimostrazioni. Spec: 14.026 → 14.026 byte.

## Direzione: programmi scritti da un modello, eseguiti senza supervisione

Domanda (il maintainer, 2026-12-12): cosa succede quando il programma non lo
scrive piu' un umano ma un modello, e deve girare senza supervisione?
Risposta implementata (docs/agent.md): `intent agent` dichiarato in
testa (budget tempo/ops/memoria/output, seed, host), default deny
(capabilities obbligatorie, native/graphics rifiutati, path/host
letterali verificati compile-time), budget duri runtime con errori
definiti e repair machine-readable, audit JSON degli effetti, replay
deterministico con seed (clock virtuale), riparazione meccanica degli
errori --check con repair:{...}. Nessun builtin nuovo; spec
14.026 -> 14.368 byte (+342, tre righe).

Prove misurate (bench/agent/run_bench.py, results.json):
- Dimostrazione seria examples/general/agent_report.n3 (CSV + HTTP
  locale + report atomico, permessi minimi): output identico alla
  versione Python (rows=3 total=30.00 best=apple converted=60.00); eseguibile
  0.0022 s mediano contro Python
  ~0.0432 s; exe 177672 byte;
  sorgente 3135 byte contro
  924 Python (piu' lungo: dichiara
  intento, permessi e gestisce ogni result-map; onesto).
- Audit: 9 eventi registrati; replay identical.
- Ostile: stesso intento, lettura secret.txt fuori radice rifiutata
  compile-time con repair; l'equivalente Python stampa TOPSECRET.
- Budget ops/output/time/memory: 4/4 exit 2 budget_exceeded:<nome>
  con repair, nessun hang.
- Riparazione: 4 errori intent iniettati, 4 giri
  meccanici, check verde, zero modifiche umane. In Python non esiste
  una dichiarazione contro cui verificare: il programma ostile e'
  codice valido e l'effetto avviene prima di qualsiasi traceback.

Confine onesto aggiornato (SUPERARE2 blocco 4): budget/audit/clock
virtuale girano su General e sul profilo nativo PE64 IR79, con
errori budget_exceeded byte-identici e audit sul registro del
supervisore che il programma non puo' nominare o disattivare;
gli altri profili unified rifiutano agent senza downgrade.
Prove emulatore Unicorn dirty-stack con confronto byte-identico
General (108 PASS); Windows vero non verificato, divergenze
residue dichiarate in TARGETS/docs/agent.md. Demo scritta in
sessione Muse da spec+mini-spec, dichiarata; benchmark LLM
indipendente ancora dovuto.

## Programma SUPERARE: verdetti fronti 1-10 (chiusura 2026-12-12)

Tabella completa con target/risultato/prossimo passo in
`bench/superare/REPORT.md`. Sintesi dei verdetti, aggiornamento
delle righe sopra dove il programma ha spostato l'evidenza:

1. **Prestazioni vs C — target raggiunto, C no.** Loop10M 14,4 ms
   (target <=20), fib25 1,86 ms, 2,1x da C int64. La riga C/C++
   sopra (13x sul vecchio loop) e' superata dall'evidenza nuova:
   codegen scalare, non superficie nuova.
2. **Generazione LLM vs Python — parziale.** Check primo colpo
   20/20 contro 19/20 e repairs meccaniche, ma token totali
   ~6.947 contro ~2.125: l'output NOD3 e' 2,48x Python e la spec
   non si ammortizza. Vantaggio reale: check ~14x piu' rapido e
   permessi/intento verificabili, non il costo token.
3. **Ecosistema — superato offline.** Pacchetto generato da
   schema, registro firmato con graph hash, install verificato,
   ostili rifiutati, 3,3 s/4 comandi. Non e' PyPI/npm e non lo
   insegue: e' la filiera minima verificabile. HMAC locale, non PKI.
4. **Sicurezza agente — superata con confini.** Default deny,
   budget/audit/replay, quote OS, fuzz 241 mutazioni zero effetti
   fuori recinto; PE64 IR79 applica budget/audit a runtime
   (emulatore byte-identico a General, Windows vero da verificare)
   e gli altri profili rifiutano agent invece di fingere.
5. **Web/async vs Node — HTTP vinto, WS a pari entro varianza.**
   SUPERARE2 blocco 3, stesso harness locale interleaved: HTTP
   status 8.127 vs Node 6.245 req/s (sopra in 3 run su 3),
   Python 489; WS batch50 59,9k vs 70,4k msg/s con segno
   variabile tra run (prima 1.180 per stallo Nagle), sequenziale
   24,6k vs 27,0k e 1KiB conc10 4,9k vs 5,2k leggermente sotto,
   conc10 16,1k vs 14,1k sopra nella run finale; handler CPU
   sopra Node. Leva principale: GC (soglia 512 KiB + mark hash),
   poi TCP_NODELAY, frame path WS senza copie, direct-emit.
   Dettagli e caveat (VM condivisa, WS Node scritto a mano nel
   bench) in `bench/superare/REPORT.md`. Go assente: nessun
   confronto inventato.
6. **Dati — superato colonnare, pari SQL.** Groupby/join/filter
   200k righe 0,79 ms contro pandas 16,4 ms; data_query/SQLite pari
   a Python sqlite3 (stesso motore, superficie spec-come-dati).
7. **GUI/giochi — superato vs Python equivalente.** Breakout
   completo 2532 fps headless contro 642, finestra X11, audio
   sintetizzato proprio. pygame assente e non installato.
   Desktop complesso come dati (`std/desktop.n3`,
   `docs/desktop.md`): menubar/toolbar/tree/table/split/dialog/
   statusbar/textarea/groupbox, temi light/dark/high_contrast,
   a11y tree/validate, scaling DPI geometrico, drag&drop e
   clipboard di stato-app; verifica indipendente blocco C
   `tests/desktop_scenarios.py` 87 PASS, indipendente dall'autore
   del modulo. Confine: widget pixel software, non controlli
   nativi; niente screen reader/clipboard/drag OS, IME o stampa;
   dialog non modale; ctrl/shift/wheel solo eventi scriptati
   finché le mappe evento della finestra nativa non portano
   modificatori/rotella.
8. **Mobile/embedded — parziale.** ARM64 statico eseguito sotto
   qemu con output identico, arena embedded con pause GC zero per
   costruzione; app mobile/store/touch **no**, confine dichiarato.
   La riga Swift/Kotlin sopra resta: testabilita' UI si, mobile no.
9. **Self-hosting — parziale vero.** Formatter/docgen riscritto in
   NOD3, parita' byte a byte col Python su 282 file, exe autonomo,
   startup 8-15x; throughput bulk ~5x sotto la regex C di CPython.
   Non e' il compilatore in NOD3 e non viene detto che lo sia.
10. **Tooling — minimo dichiarato funzionante.** Playground WASM
    locale con shim proprio (prova headless Node, output identico;
    ricompilazione in browser non inclusa), LSP con diagnostica
    `--check` e quickfix repair, debugger task passo-passo con
    replay deterministico. Le righe Java/C# e WASM sopra si
    aggiornano: tooling non piu' assente, resta minimo rispetto a
    IDE maturi; playground non piu' "non prodotto", resta locale.

Conteggio onesto: 6 superati (di cui 9/10 come minimi dichiarati),
3 parziali (2, 5, 8), 1 target raggiunto senza raggiungere il
riferimento (1). Spec finale 14.519 byte, builtin 92: le sconfitte
residue (token/ecosistema, JIT, mobile) non si chiudono gonfiando
il nucleo.

## SUPERARE2 blocco 1: prestazioni int64 (2026-12-12)

La riga 1 sopra si aggiorna: locali `int` ora int64 macchina con
range analysis, fallback double dichiarato sopra 2^53-1 (semantica
identica, differenziale 41/41 contro il compilatore precedente),
idiom-loop con guard provato, depth frame come parametro nativo.
Loop10M 14,4 -> **7,16 ms** (C 6,75, target <=8 raggiunto; loop
checked senza idiom 8,38 contro 25,1 di prima), fib25 1,86 ->
**1,77 ms** mediana con startup ~1,0 (C 1,43; target 1,2 non
raggiunto su VM condivisa, residuo = store trace/depth semantici),
LCG mul/mod 421,8 -> **52,1 ms** (C 50,4), array sum 71,4 ->
46,5, sort 14,0 -> 12,1. Python/Node sugli stessi programmi da
argv: loop 1044/110 ms, fib 40/93, LCG 2211/495. Spec invariata
14.519 byte, builtin 92: il guadagno e' rappresentazione e prove,
non superficie. Dettagli e gate in `bench/superare/REPORT.md`.

## SUPERARE2 blocco 2: token LLM (2026-12-12)

La riga 2 sopra si aggiorna: zucchero desugarato condiviso
(list/map literal, for-in, compound assign, import corto, script
mode), `std/idiom.n3` (schema/report/data/counting), spec a livelli
(core 4.965 B, full 14.519 -> 13.356 B, builtin 92 invariati).
Bench nuovo 20 task (non indipendente, dichiarato; byte/4):
primo colpo NOD3 20/20 contro Python 19/20 (+1 riparazione),
output **3.380 B contro 3.797 (0,89x**, era 2,48x), totale
contesto+prompt+output **3.034 tok stimati contro 2.040** (era
6.947 contro 2.125). Totale <= Python su 20 task **non raggiunto**:
causa aritmetica dichiarata — output gia' sotto di 20,9 B/task ma
spec core 4.965 B una volta, break-even non-cached 238 task;
Python paga 0 contesto perche' e' nei pesi. Leve: prompt-cache
spec, delta su programmi lunghi, mini-spec per dominio, cache
import nel check. Gate: regressione 90/90, parita' 69/69 native
SKIPPED, consistency PASS, fuzz 0 crash, nucleo loop/fib invariato
entro rumore VM. Dettagli `bench/superare/REPORT.md`.

## SUPERARE2 blocco 5: mobile/embedded (2026-12-12)

La riga Swift/Kotlin e il fronte 8 sopra si aggiornano: NDK r27c +
JDK + SDK scaricati fuori repo (niente installazioni sistema),
stesso programma NOD3 `examples/mobile/sensor_app.n3` su tre host:
x86 hosted, eseguibile Android ARM64 statico bionic (498.072 B
stripped, output byte-identico sotto qemu-aarch64) e APK
NativeActivity firmato debug (29.088 B, libmain.so 43.144 B,
apksigner v2/v3 PASS, niente dex/Java) la cui glue disegna le
barre UI-dati e mappa il touch sulla soglia input. **Non
verificato**: run su device/emulatore (VM senza /dev/kvm; sblocco
esatto `adb install` su device o emulatore KVM), iOS, store,
API piattaforma. Embedded: runtime freestanding vero
(`include/nod3_freestanding_runtime.h`, sottoinsieme dichiarato e
imposto dal checker inclusi import, niente header hosted/malloc/
GC, arena statica, hook di board, %.15g esatto byte-identico):
sensore deterministico 1M step, exe 25.888 B stripped contro
71.928 arena hosted, output deterministico identico tra profili,
gc 0, ARM64 qemu identico, oggetto aarch64-unknown-none con sole
4 hook undefined. Confini: niente port su MCU specifico
(startup/linker/UART/ISR), niente hard-realtime su OS hosted,
pow solo esponente intero. Spec invariata 13.356/4.965 B,
builtin 92. Dettagli `bench/superare/REPORT.md`, `docs/mobile.md`,
`docs/embedded.md`.

## SUPERARE2 blocco 6 + sintesi finale (2026-12-12)

Dati/GUI rifiniti: dizionario stringhe->codici densi in un
passaggio hash C (3,49 ms/200k contro 6,89 factorize pandas),
aggregati completi count/sum/avg/min/max nel kernel colonnare
(0,85 ms contro 29,91 pandas e 152,56 sqlite3 indicizzato,
200k righe/100 categorie, oracolo per gruppo), join sparse
con indice hash (2,94 contro 26,12 merge pandas e 125,77
SQLite), UI disabled/hover/wrap/Home-End, PCM
stats/gain/concat verificato da oracolo WAV, libasound
sondata via FFI tipizzata (1.2.11) ma playback non dichiarato
perche' l'API PCM e' a puntatori fuori dalle firme scalari:
confine misurato, non aggirato. Breakout 2.741 fps contro 611
Python equivalente; dashboard dati+UI+audio 54,7 ms, exe
192.320 B. Bug preesistente corretto: floor/ceil identita' su
coppia i64 senza prova exact perdeva il floor su operandi
boxed frazionari.

Sintesi SUPERARE2 (tabella completa in
`bench/superare/REPORT.md`): superati loop vs C (7,16 contro
6,75 ms), output token sotto Python (0,89x, primo colpo
20/20), HTTP sopra Node (8.127 contro 6.245 req/s), agente
PE64 in emulatore (108 PASS byte-identici), embedded
freestanding (25.888 B, gc 0), dati/GUI sopra pandas/sqlite/
Python. Non superati o non verificati, dichiarati: fib25
1,77 contro target 1,2 (residuo trace/depth semantici),
token totali 3.034 contro 2.040 su 20 task (break-even spec
238 task), WS pari Node con due bracci -6/-9%, Windows vero
mai eseguito, APK firmato 29.088 B mai eseguito su device,
playback audio nativo fuori FFI tipizzata. I divari chiusi
erano rappresentazione/kernel/superficie; quelli aperti sono
ambiente/verifica e due scelte di design esplicite.

## Cinque leve (2026-12-12)
Parallelismo deterministico bit-identico indipendente da core,
localita' memoria, rappresentazione canonica verificabile,
prova ricontrollabile da terzi, incertezza dichiarata con
replay: vantaggi misurati in bench/superare/REPORT.md, spec
invariata 13.356 B. Sono le risposte NOD3 a silicio, cache,
struttura, fiducia e probabilita' dei modelli.

## Audit2 fresco (2026-12-13): quattro fronti, numeri con confine

Sintesi documentale dei report di fronte, senza numeri nuovi:
installazione `bench/audit2_install/REPORT.md`, prestazioni
`bench/audit2_perf/REPORT.md`, sicurezza/ergonomia
`bench/audit2_sec/REPORT.md`, token `bench/audit2_token/README.md`.
Verifica numero-per-numero contro i report:
`bench/audit2_sintesi/README.md`. Nessun push, licenza/visibilità
non toccate da questa sintesi.

### Metodo e confini comuni (valgono per ogni numero sotto)

- **Load VM:** macchina virtuale condivisa con altri agenti in
  parallelo per tutta la misura. Fronte prestazioni: 4 core, load
  average (1 min) tra 0,8 e 4,9 tra le sessioni, ogni cifra dichiara
  la sua sessione; i tempi assoluti sono indicativi, le attribuzioni
  che contano sono (1) i rapporti interleaved dentro lo stesso
  workload e (2) l'A/B prima/dopo della stessa forma di binario in
  una sessione. Fronte installazione: tempi wall includono quel
  carico, i tempi user sono il riferimento più stabile.
- **Idiomatico, non stesso algoritmo:** i programmi di confronto
  sono scritti in modo idiomatico per ciascun linguaggio, con le
  asimmetrie dichiarate nei sorgenti — Python `sort_closure` usa una
  chiave tupla (nessuna chiamata comparator), Python sqlite usa
  `executemany`, Node fetch riusa le connessioni mentre
  urllib/std-http ne aprono una per richiesta, il CSV Node è
  split/join a mano (niente CSV in stdlib; input senza virgolette,
  mentre `parse_csv` NOD3 paga il sottoinsieme RFC completo), la
  sqlite3 CLI parsa uno script SQL generato (dimensione incorporata),
  C esiste solo dove la sua stdlib ha la forma (upper/sort/tree/
  hello; nessun numero C inventato per JSON/CSV/map). La costruzione
  dei dati di input dentro il programma è inclusa dove il sorgente
  lo dichiara; json_parse/csv leggono un file generato dal runner
  (lettura inclusa per tutti).
- **Startup incluso:** mediane wall di processo completo, avvio
  incluso, 7 ripetizioni interleaved round-robin con ordine
  rotante, dimensione da argv (niente constant folding), stdout
  byte-identico tra linguaggi verificato a ogni run; RSS di picco
  mediano via launcher C (`wait4`). Versioni: Python 3.12.3, Node
  v24.22.1, GCC 13.3.0, sqlite3 CLI 3.45.1; backend General,
  `tools/nod3.py build` con default (gcc -O2 sul C generato).
- **Assenti, nessuna cifra:** Go, Rust, Lua e Java non sono
  installati su questa VM: per quelle famiglie audit2 non produce
  **nessun numero comparativo**, per dichiarazione. Le righe
  Go/Rust/Lua/Java-C# sopra restano alla loro evidenza datata.
- **Token, metodo byte/4:** stime `ceil(byte/4)` più conteggio
  parole, nessun usage di provider. Ogni cifra token sotto è una
  stima con quel metodo, non una misura di fatturazione.

### Prestazioni fresche vs Python / Node / C / sqlite3 CLI

Baseline prima delle cure, sessione con load 1,94 → 0,76, mediane
ms con startup incluso (`results_before.json` nel fronte):

| workload | NOD3 | Python | Node | C / sqlite3 CLI |
|---|---:|---:|---:|---:|
| startup hello (31 reps) | 2,7 | 105,2 | 412,0 | 2,6 |
| upper 1,1 MB | 289,3 | 95,6 | 301,3 | 3,5 |
| words_count 1,2 MB log | 395,0 | 119,8 | 502,4 | — |
| map_mixed 100k inc + sweep | 306,3 | 298,0 | 492,1 | — |
| rows_filter_sort 30k | 189,0 | 197,9 | 373,7 | — |
| json_parse 20k rec / ~0,9 MB | 30,3 | 120,0 | 375,8 | — |
| json_write 20k rec | 580,9 | 212,6 | 385,3 | — |
| csv_roundtrip 30k rows | 496,9 | 200,9 | 588,7 | — |
| sort_closure 50k, cmp 2 chiavi | 893,2 | 265,2 | 273,5 | 22,7 |
| tree_closure depth 17 (262k nodi) | 670,2 | 1097,6 | 320,0 | 12,4 |
| sqlite_groupby 20k insert | 87,8 | 105,3 | 251,1 | 101,2 (CLI) |
| http_client 200 GET loopback | 208,8 | 516,4 | 696,7 | — |

RSS di picco, stessa sessione: startup NOD3 1,4 MiB, C 1,3, Python
10,0, Node 61,0; workload NOD3 3–48 MiB (tree 47,6, json_write
33,3), Python 12–40, Node 63–95, C 2,3–9,6. Dimensioni exe: hello
NOD3 26.184 B (C hello 15.960 B), hello con idiom+json+csv importati
ma non usati sempre 26.184 B (std morta eliminata; startup 3,6 ms),
rows_filter_sort (idiom) 128.776 B, http_client 161.296 B.

Forze oneste, in quella sessione: startup ≈ C e 39×/155× sotto
Python/Node; json_parse (parser nativo) 4×/12× sotto Python/Node;
sqlite e http_client i più veloci del gruppo; RSS e dimensione exe
nella lega di C, molto sotto Python/Node. Debolezze vere peggiori
(rapporto e causa radice nel report): sort_closure (3,3× Python/Node
totale, ~40× C), tree_closure (2,1× Node, 54× C), json_write (2,7×
Python), csv (2,5× Python), words_count (3,3× Python), upper (3×
Python totale, 83× C — gran parte dei 95,6 ms Python è il suo
startup, quindi il divario netto è peggiore).

Cure applicate in `std/` (semantica identica, test differenziale
`test_audit2.py` 47 righe PASS prima e dopo): `words()` con split in
C su input lunghi, niente `str(x)` ridondante in
count/group/index e get+set sul percorso caldo in
`inc_key`/`add_key`/`get_or`, `parse_csv` senza virgolette con split
righe/campi in C (fallback parser completo con virgolette/CR nudo),
`upper()` a chunk da 32 KiB, cache chiavi escapate per chiamata in
`to_json`. A/B stessa sessione, 9 reps interleaved, load ≈1,9,
output identico; i controlli intoccati si sono mossi −1…−2%, quindi
la banda di rumore è di qualche percento: words_count 148,6 → 54,8
ms (0,37×), json_write 189,5 → 120,1 (0,63×), csv_roundtrip 178,5 →
123,7 (0,69×), upper 79,1 → 66,5 (0,84×), map_mixed 82,7 → 76,8
(0,93×), rows_filter_sort 62,8 → 63,1 (1,00, nessuna rivendicazione).
Run completo dopo le cure (`results_after.json`, load 2,07 → 4,92,
tempi assoluti gonfiati, rapporti interleaved): words_count 0,92×
Python totale (era 3,3×), map_mixed 1,02×, rows 0,97×, upper ancora
2,8× Python totale, json_write 3,0×, csv 1,7×, sort_closure 4,3×,
tree 0,62× Python / 1,6× Node. Gate del fronte, in copia /tmp:
differenziale 47 righe PASS, regressione generale 100 check PASS,
parità General 74/74 PASS e native IR79 74 SKIPPED (Linux,
dichiarato — SKIPPED non è PASS), consistency PASS.

Debolezze residue ordinate per impatto **all'audit2, prima delle
leve 1–5** (stato attuale nella sezione leve in fondo):

1. **Costo chiamata closure** (sort, tree, ogni API a callback):
   visita tree con closure +336 ms sulla visita ricorsiva semplice
   per 262.143 chiamate ≈ **1,28 µs/chiamata**; sort con comparator
   costante già +230 ms sulla costruzione per ~780k confronti.
   Causa nel C generato: ogni chiamata a fn-value alloca una lista
   argomenti e `__fn_dispatch` fa enter + registrazione roots +
   check tipizzati + switch. Proposta: fn pointer+env nel valore,
   call site specializzati per arità, dispatch inline, niente
   enter/roots per closure foglia; specchio su PE64 IR79.
2. **Std interpretata dove i vicini hanno codice nativo:**
   `to_json` (+150 ms sulla costruzione per 20k record, validazione
   escape per byte), `upper` (26 passate C contro una passata
   nativa; totale C 2,6–3,5 ms), `parse_int_or` in un loop di somma
   CSV (+82 ms per 30k chiamate ≈ 2,7 µs ciascuna), `to_csv` (4
   scan `contains` per cella). Proposte in ordine: primitive interne
   `__json_write`, `__upper`, `__parse_int_or` (precedente:
   `__json_parse`, `__hash`); nessuna è solo-std.
3. **Tempo di compilazione = gcc che riottimizza l'header runtime:**
   sessione baseline, mediane di 3, `--no-cache`: hello NOD3 803 ms,
   hello_std 897 ms, rows (idiom) 3.411 ms; gcc -O2 hello.c 58 ms,
   py_compile 60 ms, node --check 90 ms (gli ultimi due non
   producono exe nativo: non-equivalenza dichiarata). Scomposizione
   (load ≈0,8–2,0): frontend nod3c 49 ms, gcc -O2 sugli 945 B di
   hello.c generato 882 ms perché include l'header runtime da
   193.826 B; il C generato di rows è 206.161 B (grafo idiom intero,
   niente tree-shaking dell'import). Proposta: runtime compilato una
   volta come oggetto/archivio (o PCH) e linkato, header di sole
   dichiarazioni per il codice generato; e/o default -O1 con -O2
   opt-in, validato prima su più workload.
4. **Allocazione nodi lista e RSS su forme tree:** costruzione sola
   ~312 ms e 47,6 MiB di picco per 262k liste da tre elementi (tree
   struct C: 12,4 ms totale, 9,6 MiB; liste Python 40,2 MiB).
5. **Accesso mappa a chiave letterale nei comparator caldi:**
   `p["grp"]` compila a `n3g_str("grp")` + hash find, ~4 lookup per
   confronto in un comparator a due chiavi; proposta inline cache
   per chiave letterale.

### Installazione autosufficiente (chiusa su Linux, confini dichiarati)

Prima: `cmake --install` installava solo `bin/nod3c`, che da solo
non risolveva `std/...` senza `NOD3_HOME` verso il checkout e il cui
C generato richiede `include/` con `-I`. Ora il layout installato
rispecchia la radice del checkout (relocabile, nessun path assoluto
incorporato, `DESTDIR` supportato): `bin/nod3c` + launcher `bin/nod3`,
`std/`, `include/`, `tools/`, `examples/general/`, `demo/logvault/`,
`docs/`, `grammar/`, README/INSTALL/BUILDING/spec. Stesso albero via
CMake e via Make (launcher identico byte a byte, verificato dal
test), `NOD3_INSTALL_EXTRAS=OFF` per il prefix minimale, `make
uninstall` che rifiuta PREFIX vuoto o `/`. Prova
`tests/install_layout.py` (ermetica, copia senza `build_general/`,
cwd diversa, ambiente ripulito senza `NOD3_HOME`): compila+esegue un
programma che importa `std/json` e `std/cli` con output esatto,
controllo negativo senza `-I` che fallisce come deve, rinomina del
prefix e ripetizione, `DESTDIR`, uninstall, albero Make == albero
CMake — tutti i controlli PASS il 2026-12-13, 114,1 s totali (due
compilazioni complete del compilatore incluse). Exe standalone:
`ldd` solo `libc` + `libm`.

Numeri 2026-12-13, questa macchina, VM sotto carico: prefix completo
174 file, **1,99 MB** di contenuto (`du` 2,4 MB, include
esempi/demo/docs); prefix minimale 95 file, 1,70 MB; `bin/nod3c`
385.400 byte (GCC 13.3 `-O2`/Release); cmake configure+build+install
1,5 + 25,1 wall (12,5 user) + 0,3 s; make build+install nel test
28,7 s wall; `nod3 run` probe freddo 10,7 s wall / 3,4 s user
(dominato da `cc -O2`), cache calda 0,49 s wall. Confronto onesto:
Python/Node/Go distribuiscono binari prebuilt e non richiedono un
compilatore C per programmi ordinari; NOD3 distribuisce sorgente,
richiede un C11 per costruire `nod3c` una volta e per compilare ogni
programma, più Python 3 per il runner `nod3` (non per `nod3c` né per
gli exe prodotti). In cambio: prefix da ~2 MB ed exe standalone
senza runtime da distribuire. Dimensioni locali dichiarate con il
loro confine: Python 3.12 distro qui binario 8,0 MB +
`/usr/lib/python3.12` 55 MB `du` (include la test suite; non è
l'installer python.org), Node v24 qui binario 126,9 MB (build distro,
stdlib incorporata), **Go non installato qui: nessun numero locale**,
confronto solo qualitativo in `INSTALL.md`. Residui: nessuna release
binaria, nessun package manager, nessuna licenza (invariati,
decisione dell'utente/coordinatore); `build.bat install` e layout
CMake su Windows/MSVC **non provati su Windows** in questo intervento
(parità dichiarata, prova dovuta); prefix read-only vero non provato
come root (percorso cache per-utente provato via `NOD3_CACHE_HOME`);
tool diversi da nod3.py/fmt/pkg/lint da verificare uno a uno in
modalità installata; CTest registra `install_layout` ma la CI
attuale non esegue ctest (collegamento CI a carico del coordinatore).

### Sicurezza ed ergonomia errori (audit ostile fresco)

Perimetro: cure solo in frontend/desugar condivisi, build/test in
copia /tmp, 27 probe ostili con atteso definito + 20 errori tipici
classificati, senza ripetere le 14 probe di `bench/migliora`. Bug
veri trovati e curati — il pass di closure-desugaring girava prima
dei limiti di nesting e ricorreva senza guardie copiando buffer di
token (~1 KB/token) a ogni livello: 800 parentesi annidate rifiutate
dopo ~4,7 s con peak ~775 MB (5000: timeout/OOM) → rifiuto definito
in 0,02 s; ~120 lambda annidate **segfault** (frame stack ~68 KB) →
rifiuto definito `lambda nesting limit` (limite 64); else-if ×2000,
call-chain ×2000, `not`/`-` ×2000 OOM (>512 MB) prima del rifiuto →
rifiuto definito ≤0,1 s; programma valido da 8000 statement 2,32 s /
peak ~353 MB → 0,31–0,38 s / **peak ~173 MB** (valore pre-Leva 4; vedi sezione leve in fondo). Il limite effettivo
parentesi era già ~39, invariato; i nuovi limiti (lambda >64,
call-chain >128) rifiutano solo casi patologici prima accettati,
stessa decisione su entrambi i backend; nessun cambio di semantica
sotto i limiti. Già solidi senza cure, tra gli altri: capability
dirette/via lambda/via f-string/via import, traversal e root
ostili, intent con clausole duplicate/ignote e host non dichiarati,
budget ops/output/memory/time con repair, import `../`/assoluti/
`pkg:../`/cicli, pkg manomesso (`package hash mismatch` a compile
time), native fn senza capability o con injection in lib/symbol,
codegen injection via stringhe/chiavi/nomi, overflow annotato e
div/mod zero definiti, ricorsione con limite 256 definito.

Ergonomica: **19/20** errori tipici fermati da `--check` con
`file:linea:colonna`, 11 anche con `repair:{...}` meccanico; 1
runtime definito (index OOB costante, con stack). Confronto misurato
su 4 casi equivalenti: Python `py_compile` ne ferma 0/4, Node
`--check` 0/4 e a runtime 3/4 sono silenziosi. Qualitativo
dichiarato: i traceback Python/Node danno più contesto di stack su
errori runtime; NOD3 sposta la diagnosi a compile time e aggiunge
repair applicabili da un agente. Messaggi peggiori curati: hint
`fn`/`type` per `def`/`class`/`function`, hint doppi apici, `for x
in <map|str|num>` letterale ora errore compile con hint, posizione
reale negli errori di import, BOM UTF-8 accettato. Gate in copia
/tmp: build GCC e Clang `-Wall -Wextra -Werror` OK, regressione 100
check PASS, parità General 74/74 PASS e native IR79 SKIPPED (serve
Windows+unified; SKIPPED non è PASS), consistency PASS, fuzz parser
600 casi 0 crash/timeout, agent 12/12, m14 packs 13/13, test fronte
30/30 su GCC e Clang, ASAN+UBSAN `--check` su tutti
`examples/general/*.n3` 0 report.

Residui dichiarati per severità **all'audit2, prima delle leve 1–5** (stato attuale in fondo): (1) **media — `native fn` è FFI
fidata**: con `capabilities native` si dichiara `system` da libc e
si esegue (per design, codice nativo arbitrario); una firma
dichiarata sbagliata (`strlen -> str`) **segfaulta** invece di un
errore definito; non correggibile nel frontend senza conoscere la
vera firma — il confine è dichiarato in `docs/native.md`. (2)
**media — peak memoria compilatore**: 8000 statement ~173 MB;
radice `GPToken` ~1 KB (`char s[1024]`) e ~3 copie vive per pass;
cure vere token più piccolo o internamento stringhe (tocca tutti i
backend). (3) bassa — symlink: root capability plain e import di
file seguono symlink fuori dall'albero (lexical only, già dichiarato
nel codice; root anchored e agent mode negano). (4) bassa —
ergonomica residua: `for x in m` con `m` variabile mappa e `s[0]` su
variabile str restano errori runtime definiti con messaggio
generico; typo in `import srot;` non suggerisce `sort`.

### Token a freddo e run fresco: core ridotto, 8/8 primo colpo

Metodo byte/4 dichiarato sopra. Core L0 `LLM_SPEC_CORE.md`:
**4.607 → 4.345 B** (−262, −5,7%), 424 → 396 parole, ~1.152 →
~1.087 tok stimati. Contesto dei 12 prompt llm_fresh rigenerati:
65.249 B / ~16.316 tok → 62.105 B / ~15.527 tok; prefisso comune
5.013 → 4.751 B; totale stimato 12 task ~18.191 tok con output
**riusato** dalle risposte fresh2 esistenti (10.654 B) — non è una
nuova misura di first-shot, e il prefisso-una-volta ~5.123 tok resta
1,41× i 3.636 Python dichiarati nel report. Tagli con rischio
dichiarato: nomi rimossi dal core restano in L2/L1, ma la foglia con
solo L0 non può usarli (se il task li richiede: fail o invenzione);
tenute tutte le trappole verificate e tutti i 56 nomi idiom (il gate
`bench/maturita/test_b4.py` li esige in core: è il pavimento ~700 B
che impedisce tagli più profondi senza rilassare quel gate —
decisione di misura non presa). Aggiunte le trappole mancanti
verificate sul compilatore (sintassi lambda, `args()` senza nome
programma, `read_stdin()` tutto stdin, riservati non ovvi, `%` solo
operandi int, glosse `chars/lines/words`, `print()` riga vuota).
Verifica: consistency PASS, `test_spec_levels.py` PASS, gate nomi
L1 nuovo PASS (ogni nome snake_case in L0/L1 è builtin reale, 92, o
fn std reale, 574 def), 3 programmi nuovi scritti solo dal core
ridotto eseguiti OK (autore non indipendente, dichiarato). L1
mini-spec: derive corrette, L2 13.218 → 13.375 B (solo nomi
aggiunti).

**Run fresco nuovo eseguito e scorato (2026-12-13, run1):**
8 task nuovi sigillati (g01–g08), una foglia a contesto fresco per
task per braccio, prompt solo L0+task (NOD3) / senza spec (Python).
Esito: **NOD3 8/8 primo colpo, Python 8/8 primo colpo**, zero repair.
Token stimati `ceil(byte/4)`, nessun usage provider: contesto+output
a freddo (spec pagata 8 volte) **12.233 vs 2.583 tok (4,7× Python)**;
prefisso comune pagato una volta **3.917 vs 2.107 (1,86×)**; solo
output 7.668 vs 4.923 B (1,56×). Grado onesto: **stessa famiglia
Muse Spark, operator-attested, non modello esterno**; restrizione
al solo prompt per istruzione, non meccanica. Dati:
`bench/audit2_token/fresh/answers/run1/results.json`. Lettura: la
spec snellita basta a scrivere programmi corretti al primo colpo su
questi 8 task; il costo token totale resta sopra Python in entrambe
le contabilità — il vantaggio LLM non è il totale a freddo.

### Verdetto audit2, per famiglia toccata

Python/Node: startup, json_parse, sqlite, http_client, RSS ed exe
nella lega di C restano il vantaggio misurato; words/map/rows sono
arrivati a ~pari totale dopo le cure std (rapporti interleaved,
startup incluso, idiomatico dichiarato); upper/json_write/csv/
sort_closure/tree restano sotto, con causa radice nominata e
ordinata all'audit2 (closure call 1,28 µs, std interpretata, compile time
header runtime; leve 1–3 applicate dopo, vedi fondo). C: resta il riferimento di prestazioni grezze e
dimensione; il divario sulle forme a closure/struttura è il residuo
vero, non il loop scalare. sqlite3 CLI: nel workload dichiarato
(20k insert + groupby, script generato per la CLI, `executemany` per
Python) NOD3 è il più veloce del gruppo in quella sessione.
Go/Rust/Lua/Java: **nessuna cifra audit2** (assenti dalla VM), nessun
verdetto aggiornato da questo audit. Installazione: chiusa su Linux
con prefix ~2 MB autosufficiente e relocabile, al prezzo dichiarato
di `cc` per ogni programma e Python per il runner, senza binari
prebuilt. Sicurezza: i bug ostili veri erano nel compilatore
(desugar senza guardie), curati con rifiuti definiti; il residuo
strutturale è la FFI fidata. Token: core più piccolo del 5,7% in
stima byte/4, pavimento dei 56 nomi idiom dichiarato, e il run fresco nuovo è 8/8 primo colpo come Python ma a 4,7× token a freddo / 1,86× prefisso-una-volta (stessa famiglia, operator-attested).

### Leve debolezze 1–5 (2026-12-13): risultati, attribuzione, confine

Fonte unica: `bench/debolezze/REPORT.md` (A/B stessa sessione,
interleaved, stdout byte-identico; numeri assoluti legati alla
sessione/load, non mescolare tra sessioni).

1. **Closure call**: dispatch per arità ≤8 senza lista argomenti
   allocata per chiamata (desugar condiviso General/PE64; >8 legacy).
   Sort 343,1→172,2 ms (0,502×), map 0,571×, filter 0,604×, tree
   0,641×, controllo senza closure 1,002×. Attribuzione tree−plain:
   overhead 0,60→0,18 µs/chiamata in quella sessione (il vecchio
   1,28 µs era sessione audit2 sotto carico maggiore, non attuale);
   la lista argomenti era ~70% dell'overhead. Confine: dispatch e
   lambda restano chiamate reali con enter/roots/check; inline del
   dispatch richiederebbe codegen per backend, non fatto.
2. **Primitive interne** `__json_write`/`__upper`/`__parse_int_or`
   dietro le wrapper std esistenti, zero nuovi builtin pubblici
   (superficie 92 invariata), specchio PE64 IR79. json_write audit2
   118,5→35,9 ms (0,303×; puro 0,127×), upper 61,3→5,6 (0,091×;
   puro 0,032×), csv_roundtrip 0,840× (resta `parse_csv`/`to_csv`
   interpretati), parse_int puro 0,471×. Confine: accounting
   memoria/ops e punti di crossing delle risorse si spostano
   (dichiarato in REPORT); helper std non documentati rimossi;
   quirk byte per backend replicati, non unificati.
3. **Compile time**: default resta `-O2` (`-O1` misurato e rifiutato
   come default: loop numerico ~2× più lento GCC, sort +29%; opt-in
   `--opt1`). PCH runtime in cache con chiave SHA-256 su header/
   pack/compilatore/flag, fallback plain su ogni errore,
   `NOD3_NO_PCH=1`. Runner A/B: hello GCC 756→525 ms, hello_std
   853→647, rows 3.294→2.936; sui TU più grandi risparmio 5–10%,
   entro rumore (gestionale GCC). Confine: niente PCH su
   Windows/MSVC, macOS non eseguito; compile dei programmi grandi
   dominato dall'ottimizzazione del codice generato, tree-shaking
   import resta la leva aperta.
4. **Peak memoria compilatore**: testo token internato, `GPToken`
   1.048→32 B; tabelle collect calloc/rilasciate. stmt8000
   173,3→9,4 MiB RSS (0,054×) e 252,7→35,4 ms; large801
   123,0→11,2 MiB; hello 13,3→3,3 MiB. Il vecchio ~173 MB non è più
   il valore attuale. Confine: stringhe distinte trattenute per
   tutta la compilazione; risparmio calloc misurato Linux/glibc;
   Windows/MSVC non eseguito; `GPParser` mantiene ~5,2 MB virtuali
   di tabelle a cap fisso (pagine toccate solo).
5. **FFI fidata ristretta**: tabella 302 prototipi libc/libm noti
   (solo lib `c`/`m`/`msvcrt`/`ucrtbase`): firma dichiarata errata
   = errore di compilazione con entrambe le firme (prima:
   `strlen->str` e `stdin()` segfault, `strcmp` negativo
   4294967295, `sinf` garbage); adattamento alla vera firma
   (sign-extend int32, float, handle opaco, range-check int).
   Overhead nullo misurato (44,1→44,1 ms, 900k chiamate).
   Confine strutturale residuo: librerie/simboli sconosciuti restano
   fidati come dichiarati (firma errata può ancora crashare, come
   in C); niente denylist (bypassabile, falsa sicurezza); `str`
   passa l'indirizzo dello storage NOD3. Windows/macOS non eseguiti
   per questa leva.

Residui veri dopo le leve: dispatch closure non inline (~0,18
µs/chiamata in sessione leva1), `parse_csv`/`to_csv` interpretati,
compile time dei grandi grafi std senza tree-shaking, FFI fidata
per simboli sconosciuti, symlink lexical-only, ergonomica runtime
generica (`for x in m`, `s[0]` variabili), nessun did-you-mean su
import. Prove native PE64 = emulatore Unicorn dove dichiarato,
mai Windows vero; native IR79 in parità su Linux = SKIPPED, non PASS.
