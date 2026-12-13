# Tesi NOD3 contro le famiglie di codice — prove locali

> **Errata 2026-12-13 (i numeri sotto restano la misura del
> 2026-12-12, non sono stati rimisurati):** alcune sconfitte
> dichiarate qui sono state nel frattempo ridotte — mobile è
> partial (APK Android provato, run su device non verificato, niente
> iOS), esiste un REPL (`tools/nod3repl.py`), il web pack ha
> WebSocket RFC 6455, e la spec corrente è `LLM_SPEC.md` 13.218 byte
> + `LLM_SPEC_CORE.md` 4.607 byte (qui: 14.026). Stato corrente per
> zona: `COVERAGE.md`. CI run #33 verde a head `d97985d` supera il
> "nessun push/CI" qui sotto.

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
| JavaScript/Node | async, web full-stack, JSON, npm | task deterministici + schema/repairs + niente runtime da spedire | loop 0,082 vs Node 0,103 s; hello 0,0010 vs 0,0936 s; JSON+schema repairs=3 | **Battiamo** avvio/determinismo; **pari** loop; **perdiamo** browser/npm/HTTP2/WS |
| Go | goroutine, binario singolo, stdlib rete, build rapida | task cooperativi deterministici + capability nel sorgente | 1000 task×10 yield 0,067 s, 11.000 step, tempo virtuale; exe hello 21.544 B | **Pari/battiamo** determinismo e sicurezza dichiarata; **perdiamo** parallelismo vero e maturità rete. Go assente: nessun tempo comparativo |
| Rust | sicurezza memoria senza GC, prestazioni, tipi | sicurezza diversa: permessi + errori-valore + tipi annotati, senza borrow checker nella spec | hostile rifiutato a compile-time `capability not declared: network`; traversal `capability_denied`; loop 0,082 s | **Battiamo** costo cognitivo/LLM e sandbox; **perdiamo** prestazioni, zero-cost, garanzie statiche. Rust assente |
| Java/C# | enterprise, JIT, IDE, librerie | un file sorgente, spec 3,5k token, exe senza VM/runtime installato | hello 0,0010 s, exe 21.544 B; check hello mediano ~0,0017 s | **Battiamo** distribuzione/avvio/contesto LLM; **perdiamo** tooling, librerie, JIT long-running. Java/.NET assenti |
| C/C++ | prestazioni massime, hardware, ubiquità | C11 generato + FFI tipizzata dichiarata: raggiungere C senza scrivere C | loop NOD3 0,082 s vs C 0,0066 s; exe loop 64.616 vs 15.968 B; `c_hypot(3,4)=5` | **Perdiamo** prestazioni grezze (~13× su questo loop); **battiamo** sicurezza d'uso e generazione LLM |
| Lua | piccolo, embeddabile, avvio istantaneo | piccolo ma autonomo: non ospite-embed, programma con permessi ed exe | hello 0,0010 s, exe 21.544 B, spec 14.026 B | **Pari** avvio/dimensione attesi; **battiamo** autonomia/sandbox; **perdiamo** embedding maturo. Lua assente |
| PHP/Ruby | web produttivo, convenzioni, metaprogrammazione | convenzione unica: schema-dati + repairs + web pack, niente magia runtime | data proof repairs=3 in 0,0015 s; web M14 ~1900–2900 req/s dichiarato in COVERAGE | **Battiamo** prevedibilità per LLM; **perdiamo** ecosistema web/CMS/gemme. PHP/Ruby assenti |
| Swift/Kotlin | mobile nativo, UI dichiarativa | UI come dati verificabile headless, stessa descrizione ovunque | `hit play`, UI+exact 0,0015 s; mobile resta not covered in COVERAGE | **Battiamo** testabilità UI; **perdiamo** mobile/store/API native. Swift/Kotlin assenti |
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
Mobile resta **not covered**: niente NDK/SDK, packaging, store, lifecycle.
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

Domanda (Dario, 2026-12-12): cosa succede quando il programma non lo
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
