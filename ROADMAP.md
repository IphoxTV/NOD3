# NOD3 — roadmap verso l'obiettivo

Obiettivo (il maintainer, 2026-12-11): linguaggio **universale** per tutti i sistemi
operativi, **più veloce ed efficace**, **meno dispendioso per gli LLM** da
generare e compilare.

## Come si lavora

- Sviluppo in autonomia nella copia locale; il maintainer non scarica niente.
- GitHub (`IphoxTV/NOD3`, privato, già esistente) è l'unico canale di
  consegna: si carica **solo a milestone verificate** (regressione verde,
  benchmark registrati, report della milestone), mai lavoro a metà.
- Ogni sprint: un obiettivo misurabile, test prima/dopo, niente cambi di
  semantica non dichiarati. Un gate FAIL è lavoro interno da rifare.
- Niente attività programmata: si procede in sessione, ora (il maintainer 2026-12-11).
- Al maintainer arrivano solo: milestone caricata su GitHub, blocco reale che
  richiede una sua decisione, o cambio di direzione proposto.
- **Politica CI (il maintainer, 2026-12-11):** test GitHub solo dopo modifiche
  grandi, a milestone, in modo intelligente: lavoro batchato in locale
  con regressione, parità locale e diagnostica completa (stderr, exit
  code, caso minimo isolato) prima del push, così ogni run produce
  errori definiti e localizzati. Push solo documentali non attivano la
  CI (`paths-ignore: **.md`); run superate cancellate (concurrency).
  Quota repo privato Free ~2.000 min Linux-eq/mese, macOS ~10x.
  macOS non bloccante (decisione del maintainer 2026-12-11): continue-on-error,
  la coda runner non deve far fallire la run; Linux/Windows bloccanti.

## Milestone

### M0 — Fondazione (fatto in locale, 2026-12-11, da caricare)
Codegen numerico unboxed (loop 10M 3,1→0,74 s), `nod3c --check` ~3 ms,
`LLM_SPEC.md` ~2.400 token, GBNF General, runner universale, CMake/Makefile/
build.bat, CI Linux GCC+Clang / macOS / Windows MSVC, regressione 49/49.
Dettagli: `docs/history/UNIVERSAL_SPRINT_2026-12-11.md`.
Caricata insieme a M1 il 2026-12-11 per attivare la CI.

### M1 — Velocità: locali native (fatto in locale, 2026-12-11)
Variabili e parametri `int`/`num`/`bool` come locali C native (`double`/`int`),
boxing solo ai confini generici. Loop 10M: 0,74 → **0,076 s** (totale da M0:
3,1 → 0,076 s, ~40x; Node stesso ambiente 0,224 s); fib(25) **0,011 s**;
regressione 49/49. Resta da fare in seguito: firme native per funzioni
interamente tipizzate.

### M2 — Universalità provata (fatto, 2026-12-11)
CI run #1 verde 4/4: Linux GCC, Linux Clang, macOS Clang (arm64),
Windows MSVC — stessa revisione, stessi 49 check di regressione.
Commit: M0+M1 `cdc8be1`, workflow CI `7763f5a` (creato via browser:
l'integrazione di automazione non ha il permesso workflows).

### M3 — Costo LLM misurato (baseline fatta, 2026-12-11)
Harness `bench/llm/`: 10 task fissi, baseline con sola `LLM_SPEC.md`
10/10 PASS, 10/10 `--check` al primo colpo, ~981 token di sorgenti.
Caveat: baseline non indipendente; protocollo contesto fresco e
confronto Python in `bench/llm/README.md`.

### M4 — Un linguaggio solo (fatto, 2026-12-11)
Semantica unica: General come linguaggio; backend PE64 come target dello
stesso sottoinsieme dichiarato, con test di parità General↔nativo.
Limiti allineati o dichiarati per target, niente divergenze silenziose.
Fatto: `TARGETS.md` dichiara General = riferimento, PE64 ufficiale =
IR79, IR80 sperimentale, legacy congelati; corpus `tests/parity/`
24 casi, harness differenziale in CI Windows. CI run #8 verde 4/4:
General 24/24, nativo IR79 22 PASS + 2 divergenze dichiarate
(print singolo, filename Unicode), 0 FAIL. Il gate ha trovato e fatto
correggere un crash del compilatore su `env()` (stack buffer overrun
in n68_emit_env, commit 9edb8c5) e la divergenza filename Unicode
anche lato General su Windows.

### M5 — Efficacia: libreria e limiti (libreria fatta, 2026-12-11)
Stdlib in NOD3 stesso: `std/sort.n3`, `std/text.n3`, `std/list.n3`,
`std/math.n3` (24 funzioni tipizzate, sottoinsieme IR79), demo
`std_demo.n3`, caso di parità `std_sort`, sezione in LLM_SPEC.
Import `std/...` con fallback `$NOD3_HOME` e `std/`..`../../../std/`
dal cwd (resolver condiviso General/nativo).
Resta: limiti alzati dove non proteggono, Unicode filename (IR80),
tempo/processo.

### M6 — Gate qualità / 1.0 (batch locale pronto, 2026-12-11)
Fatto in locale, in attesa di una sola run CI a milestone (politica CI):
- fix ordinamento stringhe nativo + caso parità `string_order` (26 casi);
- anti-deriva `tests/check_consistency.py`: liste builtin General/IR37/
  LLM_SPEC identiche (**36** nomi, ricontati: il "37" in TARGETS era
  sbagliato, corretto), limiti TARGETS coerenti coi `#define`, 96
  citazioni sorgente verificate esistenti, 23 citazioni generate come
  warning definiti;
- fuzz parser `tests/fuzz_parser.py`: 600 mutazioni deterministiche
  (seed 20261211, 107 programmi seme), 49 ancora validi, 551 errori
  puliti exit 1, **0 crash/timeout**, ~6 s locali;
- diagnostica `--check` verificata su 5 programmi rotti (sintassi, tipo,
  let immutabile, funzione ignota, arità builtin): tutti
  `file:riga:colonna` + exit 1;
- gate locali: regressione 49/49, parità General 26/26, consistency
  verde, fuzz senza crash.
Resta per la 1.0, decisioni del maintainer (non prese in autonomia): promozione
IR80 (filename Unicode), licenza, contratto pubblico congelato,
accettazione su Windows pulito. Fino ad allora: preview, NO-GO.

## Stato

- 2026-12-11: M0-M5 completate e su GitHub (CI run #8 verde 4/4,
  parità 22 PASS + 2 divergenze dichiarate; poi stdlib M5).
  Batch M6 + fix string_order pronti in locale, non caricati:
  prossima è una sola run CI a milestone completa.

## Direzione copertura (il maintainer, 2026-12-11 sera)

Obiettivo: coprire le zone utili di Python senza imitarlo, più
prestazioni, eseguibile autonomo e sandbox a capacità. Linguaggio
piccolo e congelato, copertura nei moduli, mini-spec per modulo,
ogni modulo entra solo con parità General/PE64 verificata.

- **M7 Fondamenta scala**: limiti dinamici (funzioni, moduli, token,
  sorgente), riferimenti a funzione/chiusure limitate tipizzate,
  firme native per funzioni interamente tipizzate.
  Test: regressione, parità, fuzz, benchmark invariati o migliori,
  programma grande sintetico oltre i vecchi limiti.
- **M8 Dati**: JSON, CSV completo, date/ora, regex, hash/encoding
  (base64, hex, SHA-256), numeri formattati.
  Test: corpus parità per modulo, round-trip, casi limite dichiarati.
- **M9 Sistema**: filesystem completo (cartelle, glob), processo e
  ambiente, tempo/sleep, argomenti CLI strutturati, permessi a
  capacità (file/rete/ambiente dichiarati e fatti rispettare).
  Test: parità, programmi senza permesso rifiutati a compile time.
- **M10 Rete e database**: HTTP client, socket TCP, SQLite.
  Test: parità con server locale di prova, errori try_* dichiarati.
- **M11 Pacchetti e target**: formato pacchetto con versioni e hash,
  target WebAssembly dal backend C11, promozione IR80 se decisa.
  Test: installazione pacchetto di prova, parità WASM su corpus.
- **M12 Copertura dichiarata**: matrice zone Python coperte/non
  coperte in TARGETS, benchmark LLM indipendente a contesto fresco
  con confronto Python, gate 1.0 con decisioni del maintainer.

Stato M7 (2026-12-11 sera, locale, non caricato): limiti General
alzati con array token dinamici (funzioni 128->1024, token
16000->262144, moduli 32->256, tipi 32->256, sorgente 512KiB->8MiB,
import totali 2->32MiB, C generato 2->32MiB); firme native per
funzioni interamente int/num/bool (n3g_nfn_*, wrapper boxed per
compatibilità); test tests/large_program.py 801 funzioni PASS.
Chiusure complete (opzione B, il maintainer "fai tutto non tralasciare
niente"): lambda con cattura let per valore e var/parametri per
riferimento (celle condivise, cella fresca per iterazione quando la
variabile e dichiarata nel corpo del loop), lambda annidate,
riferimenti a funzioni top-level come valori fn (identita tra
riferimenti allo stesso nome), lambda auto-ricorsiva tramite il
proprio binding let/var, type/print/str
"<fn>", uguaglianza per identita, errori runtime exit 2 per
arita sbagliata e chiamata non-funzione su entrambi i backend,
std/list.n3 map_list/filter_list. Implementazione: desugaring
condiviso a token (src/nod3_closure_desugar.h) prima dei due
backend, primitive interne __fn_new/__fn_id/__fn_env/__check (i
builtin pubblici restano 36), tag NaN-boxing IR79 7fff + bit header
58, GC che scansiona env. Gate locali: build -Wall -Wextra -Werror
pulita, regressione 57 check, parita General 32/32 (6 casi nuovi),
consistency PASS, fuzz zero crash, large_program PASS, benchmark
fib 0,012s / loop 0,081s, compilazione nativa IR79 sotto ASan di
tutti i 32 casi parita OK. Limiti dichiarati in TARGETS.md: lambda
IR79 arita <=3 (env+params<=4), lambda/riferimenti+dispatch contano
nel tetto 32 funzioni. Resta solo carico milestone + una CI
(parita nativa runtime da verificare su Windows).
M7 caricata commit fa68ad0 (33 file), CI run #17 Success 4/4:
Linux GCC/Clang, macOS partito davvero e passato, Windows MSVC;
parità General 32/32, IR79 31 PASS + 1 divergenza dichiarata
(unicode_filename), 0 FAIL. M7 chiusa.
Stato M8 (2026-12-11 sera, locale, non caricata): stdlib dati in NOD3
stesso, nessuna builtin nuova (restano 36). Fondazione std/bytes.n3
(byte_value/byte_char per byte UTF-8 validi + tab/LF/CR + ASCII
stampabile; byte non rappresentabili = errore dichiarato
"unsupported_byte") e moduli json/csv/datetime/regex/encoding/hash/
format, tutti con result map {"ok","value","error"} come i try_*,
mini-spec in std/README.md e LLM_SPEC.md. JSON stretto con \uXXXX e
surrogati, profondita' max 64; CSV RFC4180 subset; datetime puro su
epoch (niente clock fino a M9); regex backtracking con sottoinsieme
dichiarato, budget 100000 passi/depth 180 ("regex_limit", mai hang);
base64/hex strict; SHA-256 puro verificato su vettori noti
(~0,14 s/KiB General, limite dichiarato) + FNV-1a; format/parse numeri.
Tetti IR79 trovati e dichiarati in TARGETS.md: 22 literal utente
(10 slot privati), vars/frame <=24, parametri immutabili sul nativo
(divergenza dichiarata, workaround shadow var in std). Limiti nativi
alzati dove non proteggevano (solo profilo tagged, GP36 intatto):
code buffer 128KiB->1MiB, relocazioni/check 4096->32768, perche'
programmi scala-stdlib li superavano. Gate locali: build GCC
-Wall -Wextra -Werror pulita, regressione 57/57, parita' General
40/40 (8 casi nuovi, uno per modulo), consistency PASS, fuzz 600
zero crash (121 programmi seme), large_program PASS, compilazione
nativa IR79 sotto ASan/UBSan di tutti i 40 casi parita' OK (runtime
nativo da verificare su Windows in CI), std_demo deterministico,
benchmark fib 0,014-0,016s / loop 10M 0,22-0,28s sotto carico macchina
condivisa (Node 0,99s stessa sessione; nessun cambio codegen General).
Resta solo carico milestone + una CI.
Stato M9 (2026-12-11 notte, locale, non caricata): sistema e
sicurezza. 14 builtin nuovi su entrambi i backend (36->50):
try_list_dir/try_mkdir/try_remove_dir/try_remove_file/try_rename/
try_stat (filesystem, result map try_*), try_set_env/try_cwd,
now_epoch/monotonic/sleep_ms, getpid, try_run (argv senza shell,
timeout obbligatorio, stdout catturato max 32 KiB, stdin nullo) ed
exit. Emit nativo IR79 in src/nod3_ir82_system.h (WinAPI-A, import
opt-in per builtin); IR80 sperimentale rifiuta i builtin sistema con
errore definito. Capacita' dichiarate nel file radice
(`capabilities file_read "data", file_write "out", env, process,
stdin;` network riservata per M10): enforcement compile-time nel
frontend condiviso (src/nod3_capabilities.h), anche per usi dentro
moduli importati; radici file relative con check runtime lessicale
(traversal/assoluti fuori radice = capability_denied; symlink non
risolti, dichiarato). Nessuna dichiarazione = legacy full access
dichiarato in TARGETS.md (corpus/esempi esistenti intatti). Moduli
std nuovi: path.n3 (join/dirname/basename/ext/stem + glob_match
* ? [classi]), fs.n3 (fs_glob ordinato sopra try_list_dir), cli.n3
(cli_parse spec-driven --nome valore/--nome=valore/--flag/-- +
cli_help). Limiti dichiarati: literal utente nativi 13 con tabella
sistema (64-10-41, meno radici), path sistema nativi <=259 byte
ASCII, cwd <=1023, set_env <=259, list_dir <=10000 nomi ordine OS,
try_run argv <=64 senza '"' e stdout <=32 KiB. Gate locali: build
GCC -Wall -Wextra -Werror pulita, regressione 73/73 (16 casi nuovi:
sistema + ostili sandbox), parita' General 47/47 (7 casi nuovi:
system_fs/env_time/run/exit + std_path/fs_glob/cli), consistency
PASS (50 builtin in General/IR37/LLM_SPEC/arity), fuzz 600 zero
crash (128 programmi seme), large_program PASS (801 funzioni),
compilazione nativa IR79 sotto ASan/UBSan di tutti i 47 casi parita'
OK (runtime nativo da verificare su Windows in CI), programmi ostili
senza capacita' rifiutati da entrambi i frontend (read/write/env/
process/stdin/network-only), try_run timeout/output_too_large/exit
verificati su General, std_demo deterministico (2 run identiche,
cleanup verificato), benchmark fib(25) 0,012s / loop 10M 0,224s.
Resta solo carico milestone + una CI.
Stato M10 (2026-12-11 notte, locale, non caricata): rete e database.
4 builtin TCP nuovi su entrambi i backend (50->54):
try_tcp_connect/try_tcp_send/try_tcp_recv/try_tcp_close, result map
try_* con handle intero opaco generation-tagged (tabella runtime 16
slot, uso dopo close/doppio close = invalid_handle, 17a connessione =
too_many_connections, leak a exit chiuso da OS dichiarato), timeout
obbligatori 1..600000 ms, payload send/recv <=32768 byte, validazione
host identica (niente literal IPv6), errori definiti
invalid_host/invalid_port/dns_failed/connect_failed/timeout/closed/
send_failed/recv_failed/binary_unsupported/invalid_size/too_large.
Capacita' network reale: con dichiarazioni presenti i try_tcp_*
richiedono network (rifiuto compile-time in entrambi i frontend).
Emit nativo IR79 in src/nod3_ir83_network.h (Winsock, import
WS2_32.dll opt-in solo se usato, 13 funzioni); General POSIX+Winsock.
IR80 rifiuta i builtin rete come quelli sistema. Moduli std nuovi:
http.n3 (client HTTP/1.1 puro: GET/POST, redirect <=5, chunked,
Content-Length, body <=262144, https = https_unsupported dichiarato,
niente TLS casalingo), db.n3 (motore tabellare embedded reale, NON
SQLite ne' formato compatibile: tabelle, insert/select con
where/order/limit/offset a parametri legati - injection impossibile
per costruzione, update/delete, transazione con rollback, salvataggio
atomico), sqlite.n3 (interfaccia dichiarata bloccata:
sqlite_available()=false, ogni chiamata sqlite_unavailable; evidenza:
niente amalgamation/header nel repo, niente /usr/include/sqlite3.h
nell'ambiente Linux, nessuna superficie import SQLite per PE64).
Tetto literal nativo alzato 64->512 slot (sistema 461 occorrenze
utente, rete 450) e slot nascosti IR riusati per tipo, cosi' i moduli
std stanno nei frame IR79. Harness parita' esteso con fixture server
locale (tests/parity/fixture_server.py, porta effimera via env) per
casi rete/HTTP deterministici; tests/network_integration.py copre
risposte ostili (malformata/enorme/lenta/troncata/binaria/loop
redirect), DB corrotto/injection/escaping ed evidenza SQLite.
Gate locali: build GCC -Wall -Wextra -Werror pulita, regressione
76/76 (3 casi nuovi rete/capacita'), parita' General 52/52 (5 casi
nuovi: network_errors/network_tcp/std_http/std_db/std_sqlite_stub),
consistency PASS (54 builtin), fuzz 600 zero crash (133 programmi
seme), large_program PASS (801 funzioni), compilazione nativa IR79
sotto ASan/UBSan di tutti i 52 casi parita' OK + struttura PE
verificata (2 descriptor, WS2_32 13 import, IAT contigua; runtime
nativo da verificare su Windows in CI, SKIPPED non e' PASS),
integrazione rete/DB PASS, std_demo deterministico (2 run
identiche, cleanup verificato), benchmark fib(25) 0,011s / loop 10M
0,081s (backup pre-M10 stessa macchina 0,012s / 0,081s: nessuna
regressione). Residui dichiarati: HTTPS/TLS assente, SQLite bloccato,
niente socket server, DNS bounded dal resolver OS. Resta solo carico
milestone + una CI.
Stato M11 (2026-12-11 notte, locale, non caricata): pacchetti e
target. Pacchetti offline completi (PACKAGES.md): manifest
nod3-package.json (nome, semver stretto MAJOR.MINOR.PATCH, entry,
dipendenze con vincoli =,>=,<=,>,<,^,~ e AND a virgola, hash SHA-256
per file nel manifest impacchettato), formato .nod3pkg (zip,
pack deterministico byte-identico), tool tools/nod3pkg.py
pack/verify/install/list (anche tools/nod3.py pkg), installazione
in .nod3/packages/ o vendor/ con verifica hash prima di accettare,
staging nella destinazione (un pacchetto rifiutato non installa
niente e non scrive fuori), lockfile nod3.lock.json, risoluzione
transitiva offline da sorgenti locali + --from (niente registry di
rete, dichiarato), conflitti/cicli/dipendenze mancanti = errori
definiti con vincoli e richiedenti. Import pkg: nel frontend
condiviso (import "pkg:nome"; entry da manifest, import
"pkg:nome/modulo.n3";, anche qualified; lookup antenati
.nod3/packages poi vendor, cwd, $NOD3_PACKAGES; identita' lessicale
normalizzata per dedupe), quindi parita' General/IR79 per
costruzione: caso corpus package_import con fixture in
tests/parity/vendor/ (dipendenza transitiva pkg: dentro il
pacchetto). Ostili rifiutati e testati: hash alterato, ../ in
archivio e in import, file extra non listato, file mancante,
manifest malformato, versione/nome invalidi, archivio senza hash,
entry symlink, ciclo, conflitto versioni, dipendenza mancante,
tamper post-install rilevato da verify --project
(tests/package_integration.py 34/34, incluso programma che importa
pacchetto installato compilato ed eseguito anche sotto ASan/UBSan).
WebAssembly: runtime con guardie __wasi__ (core+stdlib dati+file
sotto preopen+env/clock/sleep via wasi-libc; try_tcp_* =
network_unsupported, try_run = process_unsupported,
try_claim_file_lock = lock_unsupported, getpid()=1, dichiarati in
TARGETS), tools/wasm_target.py (detect emcc/clang+sysroot e
runtime wasmtime/wasmer/Node, probe con evidenza),
tools/nod3.py wasm, harness tests/wasm_parity.py (corpus meno 5
esclusioni dichiarate). In questo ambiente WASM e' SKIPPED con
evidenza, NON PASS: clang 23.1.8 con target wasm32/wasm64 +
wasm-ld + Node 24 WASI presenti, ma emcc assente e nessun sysroot
wasi-libc (link probe: cannot open crt1.o, unable to find -lc,
libclang_rt.builtins.a mancante); nessun download effettuato.
Branch __wasi__ verificati sintatticamente su host (gcc -D__wasi__
-fsyntax-only), che non sostituisce wasi-libc. IR80 NON promossa:
decisione del maintainer non presa, residuo dichiarato in TARGETS
(filename Unicode nativo resta divergenza dichiarata 1). Gate
locali: build GCC -Wall -Wextra -Werror pulita, regressione 76/76,
parita' General 53/53 (1 caso nuovo package_import; nativo SKIPPED
fuori Windows), consistency PASS (54 builtin), fuzz 600 zero crash
(134 programmi seme), large_program PASS (801 funzioni),
compilazione nativa IR79 sotto ASan/UBSan di tutti i 53 casi
parita' OK incluso package_import (runtime nativo da verificare su
Windows in CI), pacchetti 34/34, WASM SKIP con evidenza,
std_demo deterministico (2 run identiche), benchmark fib(25)
0,012s / loop 10M 0,083s (M10: 0,011/0,081, macchina sotto carico:
nessuna regressione codegen). Resta solo carico milestone + una CI;
per chiudere WASM serve installare wasi-sdk o Emscripten e far
girare tests/wasm_parity.py.
Stato M12 (2026-12-11 notte, locale, non caricata): copertura
dichiarata. COVERAGE.md: matrice 31 zone Python con stato
coperto/parziale/non coperto/bloccato, superficie NOD3, evidenza
test e limiti; non coperti dichiarati TLS/HTTPS, concorrenza/async,
GUI, web backend, ML/data science, mobile, embedded/realtime;
bloccati con evidenza SQLite e esecuzione WASM (SKIP, non PASS).
Benchmark LLM esteso bench/llm/tasks_m12.json (15 task: 10 M3 + JSON,
regex, capacita', errori HTTP, import pacchetto) con braccio Python
(--lang python, py_compile come check) e risultati JSON: misura NON
indipendente dichiarata (autore con contesto progetto, task disegnati
nella stessa sessione; protocollo contesto fresco esterno ancora
dovuto). Numeri reali: NOD3 primo colpo 13/15 pass (check 14/15 come
eseguito, 15/15 codice candidato: env task mancante nell'harness,
corretto), 15/15 dopo 1 riparazione candidato (ordine argomenti
regex pattern-first non dichiarato in LLM_SPEC: corretto in spec e
std/README); Python primo colpo 14/15, 15/15 dopo 1 riparazione;
sorgenti NOD3 5487 byte vs Python 2910 (1,89x) piu' spec 23270 byte
per contesto fresco; --check mediano 3,1 ms vs py_compile 50,4 ms.
Fuzz allargato tests/fuzz_extended.py: parser 3000 mutazioni seed
20261212 su 149 programmi seme (164 ancora validi, 2836 errori puliti,
0 crash/timeout; token capacita'/pkg:/rete aggiunti a fuzz_parser),
input runtime 600 casi deterministici su parse_json/parse_csv/regex/
base64/hex/parse_num/parse_iso (solo errori definiti, 0 crash/hang),
risposte HTTP casuali 200 da fixture locale (197 errori definiti,
3 ok, 0 hang). RELEASE_GATE.md: checklist evidenze 1.0 (17 voci,
con owed dichiarati: parita' runtime nativa M8-M12 su Windows, una
CI milestone, accettazione Windows pulito, WASM SKIP, benchmark
indipendente), elenco completo limiti/divergenze residue, opzioni
per il maintainer senza decisioni prese (promozione IR80 si'/no con
conseguenze, licenza MIT/Apache/proprietaria/nessuna, contratto
pubblico congelato, procedura Windows pulito, residui
HTTPS/SQLite/WASM, visibilita' repo; nessuna licenza aggiunta, repo
resta privato, IR80 non promossa). Coerenza docs: TARGETS collega
COVERAGE/RELEASE_GATE, BUILDING conteggi aggiornati (76 check,
parita' 53), consistency estesa (citazioni relative al doc, ancore
onesta' matrice, 15 task bench) e verde. Gate locali finali: build
GCC -Wall -Wextra -Werror pulita, regressione 76/76, parita' General
53/53 (nativo SKIPPED fuori Windows, non PASS), consistency PASS,
fuzz base 600 + allargato sopra, large_program PASS (801 funzioni),
compilazione nativa IR79 sotto ASan/UBSan di tutti i 53 casi parita'
OK, network_integration PASS (8 check, evidenza SQLite ricontrollata),
package_integration 34/34, wasm_parity SKIP con evidenza (emcc
assente, nessun sysroot wasi-libc), std_demo deterministico (2 run
identiche), benchmark fib(25) 0,013s / loop 10M 0,128s sotto carico
macchina condivisa (Node loop 0,253s stessa sessione; nessun cambio
codegen in M12). Resta solo carico milestone cumulativo M8-M12 + una
CI; decisioni 1.0 riservate al maintainer in RELEASE_GATE.md.
M8-M12 caricate commit 812762b; CI #18 rossa (macOS flock, 7 crash
nativi sistema/rete, connect timeout), fix baae369; CI #19 macOS
verde, resta system_run AV (byte alti garbage slot stack); fix
dd2d579; CI #20 Success 4/4, macOS partito e passato, parita'
General 53/53 IR79 52 PASS + 1 divergenza dichiarata, 0 FAIL.
Scaletta M7-M12 chiusa e verificata. Restano decisioni del maintainer 1.0
in RELEASE_GATE.md.
Stato M13 blocco 1 (2026-12-12, locale, non caricata): tetti nativi
IR79/IR80 alzati oltre i minimi richiesti. Funzioni unwind 32 -> 256,
parametri 4 -> 24 (parita' General; lambda arity <=23, env+params
<=24; resta il bound unwind vars/funzione <=24 e frame <=240 byte),
literal 32/48/512 slot per tier -> 2048 slot totali e <=1023 byte
ciascuno (occorrenze utente 2038 senza try, 1997 tabella system M9,
1986 network M10, meno record/graph/capability; .data 64 KiB -> 1 MiB
come bound reale), file/text tagged 32 KiB -> 4 MiB (parita' General;
restano dichiarati su entrambi i backend stdout try_run 32 KiB,
payload TCP 32 KiB, args 32 KiB, stdin 1 MiB), moduli graph 4 -> 12
(nodi 16 e input/seek axes 4 invariati). Patch table
call/branch/GC/formatter/graph 4096 -> 32768 su heap, allineate alle
relocazioni; tracking frame unwind 96 -> 320. Audit encoding: unico
imm8 variabile pericoloso era add rsp dopo call/graph, ora imm32 per
16..24 parametri; base relocazione literal spostata 240 -> 4096 per
non aliasare ID import/scratch/buffer, con static assert di
disgiunzione; buffer .data spostato da stack a Compiler su heap;
init nil qword di tutti gli slot var sotto auto-GC invariata e
verificata in disassembly. Corretto anche il confine concat: JA
invece di JAE, cosi' esattamente 4 MiB e' ammesso come in
read/lower/slice/join/str. Profili legacy tagged/num/GP36 mantengono
i tetti storici (16 funzioni, 4 parametri, tier literal, 32 KiB).
Parita': 6 casi nuovi identical (manifest 53 -> 59):
native_many_functions (201 funzioni), native_many_params (24 e 8
parametri, lambda arity 8), native_many_literals (300 occorrenze +
literal 700 byte), native_big_file (file 262144 byte, concat 524288),
native_closure_dispatch (64 lambda + dispatch), native_many_graphs
(12 moduli + seek, fixture m13_graphs/g01..g12). Sonde confine locali:
256 funzioni compila ed esegue in emulatore, 257 rifiutata; 2000
literal utente compila ed esegue; file esattamente 4194304 byte
write/read OK, +1 byte try_read false too_large identico General e
nativo emulato. Gate locali: build General GCC -Wall -Wextra -Werror
pulita; unified con stub windows.h compila con i 7 warning
preesistenti, nessuno nuovo; regressione 76/76; parita' General
59/59 (nativo SKIPPED fuori Windows, non PASS); consistency PASS;
fuzz parser 600 + extended 3000/600/200 zero crash; large_program
PASS (801 funzioni); compilazione nativa IR79 ASan/UBSan di tutti i
59 casi OK; emulatore PE Unicorn con stack sporco 0xAA: 6 casi nuovi
output identico a General ExitProcess 0, piu' rappresentativi vecchi
closure_counter_var/collections_record/example_graph_bridge/std_sort;
objdump dei PE nuovi: zero opcode (bad), add rsp,0xc0 imm32 per 24
parametri, .pdata 221 entry per 201 funzioni e 34 per 12 graph;
benchmark fib(25) 0,012s / loop 10M 0,078s, nessuna regressione
codegen General. Residui dichiarati: runtime nativo M13 non provato
su Windows vero (solo emulatore), build MSVC unified non provata in
locale, dispatch chiusure boundata dal cap IR 4096 ops/funzione
prima del tetto 256 funzioni, code buffer 1 MiB, relocazioni/patch
32768, unwind vars <=24 (24 parametri senza locali), wrap DWORD
GetFileSize oltre 4 GiB preesistente non toccato, entry standalone
GP36 gia' non compilabile prima di M13 (stessi 14 errori con i file
originali). Nessun push, nessuna CI in questo blocco.
Stato M13 blocco 2 (2026-12-12, locale, non caricata): I/O binario +
socket server, entrambi i backend, builtin 54 -> 58.
Binario: try_read_bytes/try_write_bytes, lista di num 0..255 (unica
rappresentazione byte-exact: str non puo' contenere NUL), cap
1.000.000 byte identico General/IR79 = cap elementi lista (4 MiB
sarebbe irraggiungibile: in General 4M elementi x 16 byte = intero
budget heap 64 MiB; i read testuali restano 4 MiB), oltre = too_large.
Validazione completa prima di aprire il file: invalid_byte (non-num,
frazionario, fuori 0..255) non tronca mai un file esistente; tipi
argomento sbagliati = errore runtime come gli altri try_*; path vuoto
invalid_path; capacita' file_read/file_write compile-time e root-check
runtime (capability_denied). IR80 accetta i byte builtin con path
Unicode come try_read_text. std/bytes.n3: is_byte_list,
read_bytes_file, write_bytes_file.
Server: try_tcp_listen(host, port 0..65535, 0=effimera) -> value
{handle, port} con porta bound sempre nota; try_tcp_accept(handle,
timeout_ms 1..600000) -> handle client per send/recv/close esistenti.
Handle generation-tagged e kind-tagged (client/listener) nella stessa
tabella 16 slot: uso dopo close, forgiato o kind sbagliato (send/recv
su listener, accept su client) = invalid_handle; accept controlla lo
slot libero prima dell'attesa (too_many_connections non blocca mai);
backlog 16, niente SO_REUSEADDR: secondo bind di porta viva =
address_in_use su ogni piattaforma (bind_failed/listen_failed/
accept_failed distinti); capacita' network compile-time; WASI
network_unsupported dopo validazione; IR80 rifiuta listen/accept come
gli altri network. std/http.n3: http_serve_once(listener, handler,
timeout_ms), una richiesta, handler fn(map{method,path,headers,body})
-> str (200) o map{status,body}, head <=32768, body <=262144, niente
chunked request, connessione sempre chiusa, value {method,path,status}.
Harness parita': fixture_client (il programma scrive la porta effimera
in un port file, il client Python dell'harness si connette, invia e
confronta expected_client_received; deterministico, nessuna porta
fissa, niente thread nel programma). Parita': 4 casi nuovi identical
(manifest 59 -> 63): binary_bytes (round-trip 0..255, invalidi,
file intatto, capability), network_server (bind occupata, timeout
accept, kind sbagliato, echo con fixture_client), network_server_errors,
std_http_server (GET /hello 200 via fixture_client).
Emit nativo nuovo auditato (lezioni CI18/CI19): import Winsock
bind/listen/accept/getsockname, entry tabella TCP 24 -> 32 byte con
kind (scratch: tabella [0..511], flag WSAStartup 512, WSADATA
[520..927]), nuovo src/nod3_ir84_bytes.h; 4 bug encoding trovati via
emulatore/objdump e corretti (SIB mov [rdx+r13],al, cmp/add/mov con
REX.R mancante su r13/r10). Gate locali: build General GCC
-Wall -Wextra -Werror pulita; unified con stub windows.h 6 warning
preesistenti, nessuno nei file emit nuovi/modificati; regressione
82/82 (6 check nuovi); parita' General 63/63 (nativo SKIPPED fuori
Windows, non PASS); consistency PASS (58 builtin); fuzz parser base
600 + extended 3000/600/200 zero crash; large_program PASS (801
funzioni); network_integration 16 check (server+http server+bytes con
client Python reale); package 34/34; compilazione nativa IR79
ASan/UBSan di tutti i 63 casi OK; emulatore PE Unicorn stack sporco
0xAA: 4 casi nuovi + 5 rappresentativi vecchi (network_tcp,
network_errors, std_http, file_roundtrip, std_bytes) output identico,
client fixture riceve pong/risposta HTTP; objdump PE nuovi zero opcode
(bad); benchmark fib(25) 0,011s / loop 10M 0,080s invariati.
Residui dichiarati: runtime nativo server/bytes non provato su
Windows vero (solo emulatore, connect emulato semplificato bloccante);
build MSVC unified non provata in locale; bind su host non-localhost
e IPv6 via getaddrinfo non esercitati; cap byte 1M dichiarato (non
4 MiB) per rappresentazione lista. Nessun push, nessuna CI in questo
blocco.
Stato M13 blocco 3 (2026-12-12, locale, non caricata): numerici +
sort O(n log n) + test framework + residui dichiarati, builtin
58 -> 72, parita' 63 -> 68 casi, regressione 82 -> 90.
Numerici: sin/cos/tan/asin/acos/atan/atan2/sinh/cosh/tanh/log/
log10/exp/pow entrambi i backend. General libm; nativo x87
(fsin/fcos/fptan/fpatan/fyl2x/f2xm1/fscale, serie sinh |x|<=0.5,
pow squaring intero |y|<=4096 + magnitudine exp2 con segno),
stesso pattern sqrt/floor, nessun import msvcrt/ucrt aggiunto.
Dominio identico: errori runtime exit 2, mai inf/nan silenziosi
(trig |x|<=1e7 dichiarato, asin/acos |x|<=1, log x>0, overflow
exp/sinh/cosh/pow errore, underflow 0, tanh satura, pow 0^0=1,
0^negativo e base negativa esponente non intero errori);
divergenza dichiarata 8: ultimo ulp libm vs x87, caso parita'
arrotonda a 12 cifre. Emit nativo imposta CW x87 esplicita
(PC=64/RC=nearest/maschere) e la ripristina: default host diverso
(Windows 0x027F, emulatore 0x0000 PC=24-bit degradava exp/asin/
sinh a ~1e-8, trovato in emulatore). Sort: merge bottom-up
stabile, copia, input mai mutato, desc = reverse esatto come
prima, validazione tipi con 2+ elementi (singleton non validato,
come insertion sort), is_sorted_str aggiunto; confronto vs
vecchio sort 300 trial random 0 mismatch, checksum 5000 elementi
identico a Python (281616686), 100.000 elementi 0,36 s General
(vecchio >20 s timeout). Test framework std/test.n3: suite map
senza globali, assert con nome/eq/near, conteggi, riepilogo,
test_exit exit 0/1; caso parita' con fallimento deliberato exit 1.
Residui con tentativo serio: SQLite amalgamation ufficiale
3.55.0 ottenuta e verificata fuori repo (SHA3 combacia, build
standalone OK ~38 s/1,2 MB) ma NON integrata: vendoring +10,5 MB
e superficie PE64 assente (winsqlite3.dll non provata/undocumented)
= decisione del maintainer in RELEASE_GATE E con comandi esatti. WASM:
wasi-sdk 25.0 scaricato fuori repo (114 MB, SHA-256 registrato),
corpus eseguito davvero: 60 PASS / 0 FAIL / 8 SKIPPED dichiarati
(Node WASI); trovati e corretti 2 bug latenti (runtime escludeva
__wasi__ da _POSIX_C_SOURCE -> setenv nascosta, ogni caso non
compilava; stack wasi 64 KiB -> trap ricorsione, ora 8 MiB in
tools/wasm_target.py). HTTPS: nessuna crittografia casalinga,
piano preciso OpenSSL General / Schannel-o-WinHTTP nativo in
RELEASE_GATE E + prova fattibilita' OpenSSL 3.0.13 fuori dal
linguaggio (handshake TLS1.3 locale con verifica CA/hostname OK).
Gate locali: build General GCC -Wall -Wextra -Werror pulita;
unified stub windows.h 6 warning preesistenti, nessuno in
nod3_ir60; regressione 90/90; parita' General 68/68 (nativo
SKIPPED fuori Windows, non PASS); consistency PASS (72 builtin
General/IR37/LLM_SPEC/arity/grammatica); fuzz parser 600 +
extended 3000/600/200 zero crash; large_program PASS (801
funzioni); network_integration 16 check; package 34/34;
compilazione nativa IR79 ASan/UBSan tutti i 68 casi OK;
emulatore PE Unicorn stack sporco 0xAA: 5 casi nuovi +
rappresentativi vecchi output identico a General, objdump PE
nuovi zero opcode (bad); benchmark fib(25) 0,012 s / loop 10M
0,082 s invariati. Residui dichiarati: runtime nativo M13 non
provato su Windows vero (solo emulatore, CW reale Windows
0x027F non esercitata: emit la imposta comunque); build MSVC
unified non provata in locale; WASM non in CI e toolchain non
vendorizzata; SQLite/TLS decisioni del maintainer. Nessun push, nessuna
CI in questo blocco.
M13 caricata 1f3627c; CI21 sort timeout (compilazione MSVC C generato),
fix 57b8351; CI22 cannot import std/sort.n3 Windows, fix 9903f39;
CI23 Success 4/4 macOS vero, regressione Windows 90/90, parita'
General 68/68 IR79 67 PASS + 1 divergenza dichiarata. Residui e
tetti chiusi; restano decisioni del maintainer (SQLite/TLS/WASM scope/IR80/
licenza/contratto/clean-Windows/visibilita') per discussione seria.

## M14 Blocco A — pacchetti di capacita' (2026-12-12, locale Linux)

Ordine del maintainer: chiudere i NON senza modificare la natura (nucleo
piccolo, tipi dichiarati, permessi, spec compatta) e senza
dipendenze tristi. Architettura: pacchetti di capacita' isolati
(`include/nod3_pack_*.h` inclusi solo se usati, mini-spec in
`docs/`, nucleo LLM_SPEC non gonfiato), librerie di sistema caricate
a runtime per nome base dichiarato, niente vendoring, niente link a
build time, errori definiti se la libreria manca.

1. Interfaccia nativa tipizzata: `capabilities native;` +
   `native fn nome(x: num) -> num from "m" symbol "hypot";`
   (root file, tipi obbligatori num/int/bool/str + nil, max 8
   parametri/64 dichiarazioni, libreria solo nome base, niente
   dlopen libero: legacy full access NON copre native). Firme
   verificate compile-time (arity/tipi noti), valori ricontrollati
   al confine, ritorni validati, `native_library_unavailable` /
   `native_symbol_unavailable` definiti. Ciclo eventi unico
   `std/event.n3` (timer + readiness TCP `try_poll` + callback fn).
2. HTTPS/TLS: `std/https.n3` su OpenSSL di sistema caricato a
   runtime, verifica certificati+hostname sempre attiva, CA
   dichiarata opzionale, downgrade https->http rifiutato, assenza
   libssl = `https_unavailable`. Niente critto casalinga.
3. SQLite: `std/sqlite.n3` reale su libsqlite3 di sistema a runtime;
   amalgamation NON vendorizzata (10,5 MB + 38 s: dipendenza triste
   evitata, decisione in `docs/sqlite.md`). Parametri sempre bound,
   transazioni, statement cache per handle+SQL.
Builtin 72 -> 79 (7 pack, General only; PE64 li rifiuta per nome a
compile time, divergenza dichiarata 9 in TARGETS; parita' sqlite
`std_sqlite_pack` declared_divergence). Evidenza locale:
`tests/m14_packs_integration.py`, esempio
`examples/general/native_packs.n3`, benchmark
`bench/m14_packs_bench.py` vs Python (numeri in docs/https.md e
docs/sqlite.md). Residui dichiarati: evidenza Windows/macOS dei pack
assente (codice portabile scritto, non provato li'), winsqlite3.dll
non documentata, OpenSSL su Windows richiede installazione utente.
Nessun push, nessuna CI in questo blocco.

## M14 Blocco B — GUI/giochi, concorrenza, web backend (2026-12-12, locale Linux)

Stesso ordine e stesse regole del Blocco A: chiudere i NON senza
modificare la natura (nucleo piccolo, tipi, permessi, spec compatta)
e senza dipendenze tristi (niente installazioni, niente SDL/Flask/
pygame; proprio C11 portabile o sistema universale isolato con
fallback dichiarato).

1. GUI/giochi: pack `include/nod3_pack_graphics.h` incluso solo se
   usato, rendering software proprio (framebuffer RGB, comandi batch
   validati in blocco, font 3x5 proprio, hash frame FNV-1a-64,
   PNG/PPM propri), capability `graphics` obbligatoria (legacy non
   la copre, come `native`), salvataggio con `file_write` e radici.
   Finestra reale X11 caricata a runtime su POSIX (verificata sotto
   Xvfb), fallback headless dichiarato in `backend`, Windows/macOS
   headless finche' non esiste backend nativo. Input eventi da
   `gfx_present` o ciclo eventi A (`std/graphics_event.n3`).
   Esempio `examples/general/snake.n3` deterministico headless.
   Misura: 373 fps scena 640x480 vs 22 fps Python framebuffer puro
   (pygame assente, dichiarato), exe 98 KB.
2. Concorrenza/async: `std/task.n3` puro NOD3, task cooperativi a
   step fn sopra il modello a eventi (canali code, sleep virtuale o
   realtime, timeout, cancellazione deadline/richiesta con hook,
   deadlock definito con nomi, budget step/tempo watchdog). Niente
   thread: il GC non e' thread-safe e non si finge. Misura: 1000
   task x 10 yield 58 ms in-process vs asyncio 0,12 s processo;
   1000 timer virtuali <=500 ms in 32 ms wall, ordine deterministico.
3. Web backend: `std/web.n3` puro NOD3 sopra socket M13: routing
   `:param`, metodi/405, query/form/JSON con limiti, sessioni cookie
   firmate SHA-256 proprio, template con escaping, statici text con
   radici capability e anti-traversal, server cooperativo
   multi-client (14) con task background B2. Esempio
   `examples/general/web_app.n3` testato con richieste reali.
   Misura: ~1900-2900 req/s vs Python http.server ~1600-1700,
   avvio ~4 ms, exe 384 KB; costo dichiarato ~10 s compile C per la
   catena di import. Niente TLS server: pack HTTPS A e' client-only,
   dichiarato (reverse proxy davanti).
Builtin 79 -> 84 (5 graphics, General only; PE64 li rifiuta per nome,
divergenza dichiarata 9 aggiornata). Evidenza locale:
`tests/m14_blocco_b_integration.py` 35/35, `bench/m14_blocco_b_bench.py`.
Residui dichiarati: evidenza Windows/macOS assente, niente widget/
GPU/audio, niente preemption nei task, niente keep-alive/chunked/
WebSocket/multipart/TLS server nel web. Nessun push, nessuna CI.

## M14 Blocco C — ML, mobile, embedded; chiusura M14 (2026-12-12, locale Linux)

Stesso ordine: chiudere i NON senza modificare la natura e senza
dipendenze tristi, vantaggio misurato o confine onesto.

1. ML/data science: pack array densi proprio
   (`include/nod3_pack_array.h`, incluso solo se usato, C11 puro,
   niente BLAS/numpy/dlopen), 6 builtin `try_arr_*` (84 -> 90,
   General only, PE64 li rifiuta per nome — provato localmente con
   unified+stub windows.h, 6 warning preesistenti), **nessuna
   capability** (calcolo puro), handle immutabili
   generation-tagged, errori definiti (dimension_mismatch,
   invalid_handle/shape/data/op, non_finite_result, budget:
   64 array vivi, 4M elementi/array, 8M totali). `std/ml.n3`:
   add/sub/mul/matmul/dot/transpose/scale/shift/relu/sigmoid/
   tanh/softmax/zscore/normalize/colsum/rowsum, stats
   mean/std/min/max/norm, regressione lineare OLS, k-means
   (distanze via matmul), MLP 2 strati training+inference.
   Esempio `examples/general/ml_demo.n3` deterministico: XOR
   240 punti loss 0,256 -> 0,045, accuracy 233/240, linreg
   slope 2,495 (vero 2,5), k-means 3 blob. Misure
   (`bench/m14_blocco_c_bench.py`, numpy 1.26.4 presente e
   confrontato, non installato): matmul 256 ~10-12 ms vs Python
   puro ~810 ms (~70x) e numpy ~13 ms; matmul 512 ~78-93 vs
   numpy ~89-92; dot 1M ~1,1 ms vs Python ~60 (~54x) e numpy
   ~1,1; training MLP 240 punti ~318 ms vs Python ~1062 (3,3x);
   training XOR minuscolo 176-199 ms vs Python ~51 (3,5x piu'
   lento: overhead per-op dichiarato). Checksum matmul identici
   a numpy. Parita' `std_ml_pack` declared_divergence (69 casi).
2. Mobile: **non coperto, confine misurato** (`docs/mobile.md`).
   clang 23.1.8 con backend AArch64 presente: snippet
   freestanding -> ELF relocatable ARM aarch64 (e_machine 183).
   Assenti cross-gcc, NDK Android, SDK iOS, qemu, zig: niente
   installato. Il C generato NOD3 e' hosted C11 e senza sysroot
   target non cross-compila (header stdio / glibc target
   assenti, errore esatto registrato): manca il sysroot, non
   codice NOD3. Niente packaging apk/ipa, GUI nativa, touch,
   lifecycle, API piattaforma. Ponte WASM riprovato col wasi-sdk
   M13 fuori repo: corpus 60 PASS / 0 FAIL / 9 SKIPPED su 69
   (nuovo skip sqlite: niente dlopen in WASI, esclusione
   dichiarata corretta in `tests/wasm_parity.py`; caso ML PASS),
   ml_demo output identico nativo/WASM (525.626 byte wasm).
3. Embedded/realtime: **non coperto, confine misurato**
   (`docs/embedded.md`). Hello 21.544 byte, avvio ~1 ms, gira
   con budget heap 16 KiB (anche 1 KiB); ma runtime hosted
   (stdio/socket/dirent), 20.000 liste piccole = memory_used
   ~6,9 MB, pausa GC ~13 ms e ~36 ms dopo churn 200k. Nessun
   profilo freestanding finto: sblocco = subset dichiarato +
   runtime arena senza GC + evidenza bare-metal.

Gate finali M14 (locale Linux, nessun push/CI): build GCC
-Wall -Wextra -Werror pulita; regressione 90/90; parita' General
69/69 (nativo SKIPPED fuori Windows, non PASS; reject PE64 dei
pack provato con unified stub); consistency PASS (90 builtin
General/IR37/LLM_SPEC/arity/grammatica); fuzz parser 600 +
extended 3000/600/200 zero crash; large 801 funzioni; network
16 check; package 34/34; integrazioni A 13/13, B 35/35, C 31/31;
ASan/UBSan compilatore+ml_demo puliti; WASM 60/0/9; benchmark
nucleo fib(25) 0,013 s, loop 10M 0,082 s, --check 0,002 s
(invariati). COVERAGE/TARGETS/LLM_SPEC/RELEASE_GATE aggiornati,
mini-spec `docs/ml.md`, `docs/mobile.md`, `docs/embedded.md`.
Residui dichiarati: evidenza Windows/macOS di tutti i pack M14
assente (codice portabile, non provato li'), mobile/embedded
fuori scope con decisioni del maintainer in RELEASE_GATE E, WASM non in
CI. M14 completa in locale; upload/CI decisione del maintainer.

## Dieta spec (2026-12-12, ordine del maintainer, solo locale)
LLM_SPEC.md 33.681 -> 13.862 byte (-59%; token stimati byte/4:
~8.420 -> ~3.466). Tagliati prosa/esempi ridondanti/dettagli pacchetti
(restan docs/*.md 42.761 byte, caricati solo se serve il pacchetto);
mantenute trappole verificate e firme 90 builtin raggruppate.
Audit builtin: 90 tutti usati nel corpus repo, nessuna rimozione
sicura senza rompere compatibilita' (decisione del maintainer se deprecare:
candidati fatal read/write/append vs try_*, gc/memory_used).
Codice: nessun dead code da -Wunused-function; src 22.333 righe,
include 4.798, std 7.168 invariati (dieta = superficie LLM, non
riscrittura). Prova: bench LLM 10/10 check primo colpo; 5 programmi
nuovi da sola spec dimagrita 5/5 check+run; esempio spec eseguito.
Gate: regressione 90/90, parita' General 69/69, consistency PASS
90 builtin, fuzz 0 crash, large PASS, integrazioni M14/network/
package PASS, benchmark fib 0.012 loop 0.082 check 0.002 invariati.

Idee batch (il maintainer: non copiare Lua, modi propri): 6 prototipi testati, spec +2 righe, nucleo invariato. Vedi docs/DESIGN_QUESTIONS.md.

## Tesi comparative (2026-12-12, locale)

Completate in `docs/TESI.md` con prove riproducibili `bench/tesi/`; spec 14.026 byte prima/dopo, nessun push/CI. Prossime decisioni del maintainer: dimostrazione seria, carico batch, eventuali pacchetti/toolchain per le sconfitte dichiarate.

## Direzione agente senza supervisione (2026-12-12, locale)
intent agent + default deny + budget duri + audit/replay + repair
meccanica; demo agent_report vs Python misurata in bench/agent/;
spec 14.026 -> 14.368 byte, nessun builtin nuovo. Dettagli
docs/agent.md e docs/TESI.md. Carico GitHub batch accumulato
(M14+dieta+idee+tesi+agente) decisione del maintainer.

## Programma SUPERARE chiuso (2026-12-12, locale, no push)

10 fronti contro le famiglie esistenti, verdetti misurati in
`bench/superare/REPORT.md` (tabella finale) e `docs/TESI.md`:
superati prestazioni-target (loop10M 14,4 ms), ecosistema offline
firmato, sicurezza agente (fuzz 241, zero fuori recinto), dati
colonnare (0,79 ms vs pandas 16,4), GUI/giochi vs Python (2532 vs
642 fps), self-hosting parziale (formatter NOD3, parita' 282 file)
e tooling minimo (playground WASM locale, LSP repair quickfix,
debugger task replay); parziali generazione LLM (primo colpo si,
token no), web vs Node (HTTP pari, CPU/WS no), mobile/embedded
(ARM64 qemu + arena si, app mobile no). Gate finali: regressione
90/90, parita' General 69/69 (native SKIPPED, serve Windows),
consistency PASS, fuzz 0 crash, large/agent/package/web/idee/
blocco68/tooling PASS, nucleo `src/`+`include/` invariato nel
blocco 9-10, spec 14.519 byte, builtin 92. Prossimi passi per
fronte nella tabella finale; carico GitHub resta decisione del maintainer.

## SUPERARE2 blocco 1 prestazioni (2026-12-12, locale, no push)

Int64 locali provati + range analysis + idiom-loop con guard +
depth parametro nativo, semantica invariata (differenziale confini
41/41), spec 14.519 byte e builtin 92 invariati. Loop10M 7,16 ms
(target <=8 raggiunto, C 6,75), fib25 1,77 ms mediana con startup
~1,0 (target 1,2 non raggiunto su VM condivisa; residuo trace/
depth semantico), LCG 52,1 ms (C 50,4), array 46,5, sort 12,1.
Gate: regressione 90/90, parita' 69/69 native SKIPPED, consistency
PASS, fuzz 0 crash, large/agent PASS. Prossimo: decisione su costo
trace/depth per chiamata nativa o PGO ricorsive; riverifica MSVC/
PE64 su Windows. Dettagli `bench/superare/REPORT.md`.

## SUPERARE2 blocco 2 token LLM (2026-12-12, locale, no push)

Zucchero token-level condiviso General/PE64 (list/map literal,
for-in, compound assign, import corto, script mode), std/idiom.n3,
spec core 4.965 B / full 13.356 B, builtin 92. Bench llm2 20 task:
primo colpo 20/20 vs 19/20, output 0,89x Python, totale token
ancora sopra su 20 task (break-even spec 238 task non-cached;
scarto e leve dichiarati in REPORT). Prossimo: prompt-cache/mini-
spec per dominio, delta output su programmi lunghi, cache import
nel --check; riverifica zucchero su PE64 Windows.

## SUPERARE2 blocco 3 WEB/WS (2026-12-12, locale, no push)

HTTP >= Node raggiunto nello stesso harness interleaved
(8.127 vs 6.245 req/s run finale, sopra 3 run su 3; prima
3.854); WS da 1.180 batch50/293 1KiB a 59,9k/4,9k, a pari con
Node entro la varianza VM, sequenziale e 1KiB ~6-9% sotto nella
run finale: non dichiarato vinto su tutti i bracci. Leve: GC
soglia 512 KiB + mark hash O(n), TCP_NODELAY, poll POSIX, frame
WS a offset con unmask fuso e invii coalescati, direct-emit
builtin puri/operatori stringa, allocazioni singole/presized,
route precompilate, deadline assolute anti slow-loris,
validazione WS stretta con close definiti 1002/1003/1009.
Gate: web integration nuova 47/47, regressione 90/90, parita'
69/69 (IR79 SKIPPED), consistency PASS builtin 92, fuzz 0
crash, m14 web 35/35, network 16/16, agent 12/12, loop10M
7,08 ms, spec 13.356/4.965 B invariate. Prossimo: riverifica su
macchina quieta con client non-Python; WS 1KiB per-byte;
PE64/Windows. Dettagli in `bench/superare/REPORT.md`.

## SUPERARE2 blocco 4 PE64 AGENTE (2026-12-12, locale, no push)

IR79 applica a runtime budget ops/time/memory/output, audit JSON
effetti su NOD3_AUDIT_FILE del supervisore (handle mai esposto),
seed clock, allowlist host dinamica, errori budget_exceeded
byte-identici a General con trace; altri profili unified rifiutano
agent senza downgrade. Prove: emulatore Unicorn dirty-stack
0xAA, confronto byte-identico General 108 PASS
(tests/superare2_pe64_agent_integration.py); emit ASan/UBSan
parita' 67+2 rifiuti definiti, 0 sanitizer. Gate: regressione
90/90, parita' General 69/69 (IR79 SKIPPED), consistency PASS
builtin 92, fuzz 0 crash, agent 12/12, loop10M 7,62 ms mediana
VM rumorosa, spec 13.356/4.965 B invariate. Windows vero non
verificato: prossimo passo run reale degli stessi casi.
Dettagli in bench/superare/REPORT.md, docs/agent.md, TARGETS.md.

## SUPERARE2 blocco 5 MOBILE/EMBEDDED (2026-12-12, locale, no push)

NDK r27c + JDK 17 + SDK build-tools/platform scaricati fuori repo
in ~/.local/share/nod3/toolchain/ (sdkmanager non attraversa il proxy
autenticato VM: zip SDK diretti da dl.google.com, layout standard).
Programma reale examples/mobile/sensor_app.n3: eseguibile Android
ARM64 statico bionic API30 498.072 B stripped, output byte-identico
x86 sotto qemu-aarch64 (API<=26 statico abortisce per TLS
sottoallineato, misurato con hello control); APK NativeActivity
firmato debug 29.088 B (libmain.so 43.144 B, apksigner v2/v3 PASS,
niente dex), glue che disegna barre UI-dati e mappa touch->soglia
re-eseguendo il programma (parse/draw testati host, main ripetuto
deterministico). Run device/emulatore NON verificato: niente
/dev/kvm, sblocco adb install su device/emulatore KVM. Embedded:
runtime freestanding include/nod3_freestanding_runtime.h
(sottoinsieme dichiarato imposto da tools/nod3_embedded.py
build-freestanding inclusi import e scan simboli generati, niente
header hosted/malloc/GC, arena statica, hook board, %.15g esatto,
trigonometria rifiutata per nome, pow solo intero): sensore 1M
step exe 25.888 B stripped vs 71.928 arena hosted, output
deterministico identico tra profili, gc 0, ARM64 qemu identico,
oggetto aarch64-unknown-none con sole 4 hook undefined. Confini:
iOS/store/API piattaforma no; port MCU specifico/ISR/hard-realtime
no. Gate e numeri in bench/superare/REPORT.md.

## SUPERARE2 blocco 6 DATI/GUI + SINTESI FINALE (2026-12-12, locale, no push)

Dizionario stringhe->codici densi (hash C), groupby_agg
count/sum/avg/min/max, join_lookup hash sparse in
std/data.n3 + pack array (nessun builtin nuovo, spec
13.356/4.965 B, builtin 92): agg 0,85 ms vs pandas 29,91 /
sqlite3 152,56 su 200k righe 100 categorie stringa, encode
3,49 vs 6,89, join 2,94 vs 26,12/125,77. UI
disabled/hover/wrap/Home-End, audio PCM stats/gain/concat
verificato, ALSA sondata via FFI tipizzata (playback fuori
firme scalari: prossimo passo handle-opaco+bytes o pack
audio). Breakout 2.741 vs 611 fps Python, dashboard
54,7 ms/192.320 B. Fix bug preesistente floor/ceil identita'
senza prova exact. Gate regressione 90/90, parita' 69/69
native SKIPPED, consistency PASS, fuzz 0 crash, integration
blocco6 43/43. Sintesi finale SUPERARE2 (tabella 6 blocchi
target/risultato/superato/prossimo passo + decisioni residue
carico GitHub, Windows vero, device Android) in
bench/superare/REPORT.md. SUPERARE2 chiuso in locale: i
prossimi passi sono decisioni del maintainer, non codice pendente.

## Cinque leve (2026-12-12, locale, no push)
Parallelismo deterministico, localita' memoria, canonica N3C1,
prova verificabile sottoinsieme, incertezza come dato: tutte
TENERE con guadagno misurato, spec 13.356 B invariata, builtin
92. Numeri in bench/superare/REPORT.md e docs/leve-*.md.
Prossimi: matmul microkernel/decisione FMA, builtin canon
nativo, FFI audio handle, carico GitHub decisione del maintainer.

## Maturita + maturita2 (2026-12-12, locale, no push)
Audit da utente esterno (gestionale vero multi-modulo) e cure
alla radice in 5 blocchi + integrazione cross-blocco: trace
errori file:linea (freestanding incluso; PE64 nomi-only,
dichiarato), stringhe con lunghezza + mappe hash, parse_json/
parse_csv de-chunk (1,49 MB: 653->463 ms CPU/parse, Python
9,7 ms: residuo ~48x dichiarato, causa slice-per-byte+GC),
tetto PE64 256->1024 con tree-shaking (gestionale IR79 371 fn),
idiom/result 39->52 fn (gestionale 19.860 token vs Python
18.299, +8,5%, 40/40 scenari identici), capability per
raggiungibilita' + root ancorata ./data (PE64 fail-closed),
typo chiave near-miss a compile-time, lint/REPL/debugger
(std lint 153->28 finding, residui bounded/accettati motivati).
Spec LLM_SPEC 14.662->14.631 B, CORE 5.076 invariata, builtin
invariati. Gate: build GCC+Clang -Werror, regressione 90/90
entrambi, parita' General 69/69 (native SKIPPED Linux),
consistency PASS, fuzz 600+extended 0 crash, test_a-e+cross
708 differenziali, integrazioni agent/package/web/idee/leve/
maturita b1-b4 verdi (web 46/47 sotto carico, rerun 47/47).
Dettaglio attrito->cura->misura->residuo in
bench/maturita2/REPORT.md. Residui dichiarati: JSON ~48x
Python (serve primitiva byte/slice-singleton runtime), PE64
evidenza emulatore non Windows vero, trace PE64 senza
file:linea, REPL ~1,5 s/eval, debugger overhead ~9-10x.

## Maturita3 blocco C (2026-12-12, locale, no push)
Audit fresco strumenti/prestazioni/sicurezza/PE64, dettaglio
trovato->cura->misura->residuo in bench/maturita3_c/C.md,
gate bench/maturita3_c/test_c.py 18/18. Strumenti: fast path
clang -O0+PCH per REPL/debugger (5 chunk 6,85->~1,0 s),
debugger break-only, lint/test --jobs output identico, fmt
multi-file e lineare su statement lunghi; cache build con
tutti gli header. Sicurezza ostile chiusa: SQLite
ATTACH/VACUUM INTO/load_extension negati da authorizer,
ca_file HTTPS sotto file_read root, root ancorate
symlink-risolte sempre (POSIX), loader Windows solo
System32+app-dir, pkg cap entry/archivio + nomi riservati +
collisioni case. PE64 agent: trace file:line byte-identica a
General in emulatore (108 PASS), root ancorata rifiuto
compile-time definito. Residui: JSON ~10x Python, REPL
compilazione per chunk, plain root lexical fuori agent,
Windows vero non verificato.

## Audit2 (2026-12-13, locale, no push): install chiuso, residui ordinati

Quattro fronti freschi + sintesi documentale (`docs/TESI.md` sezione
finale, `bench/audit2_sintesi/README.md`); licenza/visibilità non
toccate, decisioni 1.0 invariate.

- **Installazione autosufficiente chiusa su Linux**
  (`bench/audit2_install/REPORT.md`): prefix relocabile che
  rispecchia la radice del checkout (`bin/nod3c` + launcher
  `bin/nod3`, `std/`, `include/`, `tools/`, esempi/demo/docs),
  stesso albero CMake/Make, `DESTDIR`, extras OFF per il minimale.
  Prova `tests/install_layout.py` PASS (ambiente ripulito, niente
  `NOD3_HOME`, cwd diversa, rinomina prefix; 114,1 s con due build
  complete del compilatore). Misure 2026-12-13, VM condivisa sotto
  carico: prefix completo 174 file / 1,99 MB contenuto (`du` 2,4 MB),
  minimale 95 file / 1,70 MB, `bin/nod3c` 385.400 byte. Confine vs
  binari prebuilt (Python/Node/Go): nessuna release binaria né
  package manager; serve `cc` per costruire `nod3c` una volta e per
  ogni programma, più Python 3 per il runner `nod3` (non per `nod3c`
  né per gli exe). Dovuti: prova Windows (`build.bat install`/MSVC
  non eseguiti su Windows), prefix read-only vero da utente non
  privilegiato, verifica singola dei tool oltre nod3.py/fmt/pkg/lint
  in modalità installata, collegamento `install_layout` alla CI
  (CTest lo registra, la CI attuale non esegue ctest).
- **Prestazioni fresche** (`bench/audit2_perf/REPORT.md`): 11
  workload nuovi idiomatici (non stesso algoritmo, asimmetrie
  dichiarate), mediane wall startup incluso, 7 reps interleaved,
  VM condivisa load 0,8–4,9 tra sessioni; Go/Rust/Lua/Java assenti,
  nessuna cifra. Cure std applicate (words/csv split in C, niente
  `str(x)` ridondante, upper a chunk, cache chiavi `to_json`):
  A/B stessa sessione words 0,37×, json_write 0,63×, csv 0,69×,
  upper 0,84×, map 0,93×; run dopo: words/map/rows ~pari Python
  totale, upper/json_write/csv/sort/tree residui dichiarati. Gate:
  differenziale 47 righe, regressione 100, parità General 74/74,
  IR79 SKIPPED (non PASS), consistency PASS.
- **Sicurezza/ergonomia** (`bench/audit2_sec/REPORT.md`): bug veri
  nel desugar senza guardie curati (segfault ~120 lambda annidate,
  OOM/timeout su nesting ostile, peak programma valido 8000
  statement ~353 → ~173 MB pre-Leva 4, 2,32 → 0,31–0,38 s); rifiuti definiti
  ≤0,1 s; 19/20 errori tipici fermati da `--check`, 11 con repair
  meccanico; gate GCC+Clang, fuzz 600 0 crash, ASAN+UBSAN puliti.
- **Token** (`bench/audit2_token/README.md`, metodo `ceil(byte/4)`,
  nessun usage provider): core 4.607 → 4.345 B (−5,7%, ~1.152 →
  ~1.087 tok stimati), full 13.218 → 13.375 B; pavimento ~700 B dei
  56 nomi idiom obbligatori in core (gate test_b4) dichiarato.
  **Run fresco nuovo eseguito (run1, 2026-12-13): NOD3 8/8 primo
  colpo, Python 8/8**, zero repair; token stimati byte/4 a freddo
  12.233 vs 2.583 (4,7×), prefisso-una-volta 3.917 vs 2.107
  (1,86×), output 7.668 vs 4.923 B. Stessa famiglia Muse Spark,
  operator-attested, non modello esterno.

Debolezze residue ordinate per impatto **come diagnosticate
all'audit2, prima delle leve 1–5** (stato attuale nella sezione
leve in fondo; 1,28 µs e ~173 MB sono storici, non attuali):

1. **Closure call ~1,28 µs/chiamata** (+336 ms / 262.143 chiamate
   tree; sort comparator costante +230 ms / ~780k confronti):
   fn pointer+env nel valore, call site per arità senza lista
   argomenti, dispatch inline, niente enter/roots per foglie;
   specchio PE64 IR79. Leva più grande: tassa sort_with,
   map/filter_list, group_by, tree, task/event.
2. **Std interpretata vs nativo vicino**: primitive interne
   `__json_write` (+150 ms/20k record), `__upper` (26 passate vs 1;
   C totale 2,6–3,5 ms), `__parse_int_or` (+82 ms/30k ≈ 2,7 µs),
   `to_csv` scan per cella; trattamento quattro superfici, non
   solo-std.
3. **Compile time header runtime**: hello 803 ms di cui gcc -O2
   882 ms sugli 945 B generati che includono l'header da 193.826 B
   (frontend 49 ms; rows idiom 3.411 ms, C generato 206.161 B senza
   tree-shaking import). Runtime oggetto/archivio o PCH linkato +
   header sole dichiarazioni; e/o -O1 default validato.
4. **Peak compilatore ~173 MB / token ~1 KB**: `GPToken`
   `char s[1024]`, ~3 copie vive per pass; token più piccolo o
   internamento stringhe (tutti i backend).
5. **FFI nativa fidata, firma sbagliata = segfault**: `strlen -> str`
   dichiarato crasha invece di errore definito; non correggibile
   nel frontend senza la vera firma; confine esplicito in
   `docs/native.md`. Residui minori: symlink lexical-only su root
   plain/import, ergonomica runtime generica su `for x in m`/`s[0]`
   variabili, niente did-you-mean su import.

Prossimo passo di misura LLM: stesso protocollo con modello di
altra famiglia / utente vero; il run stessa-famiglia è chiuso.

## Leve debolezze 1–5 applicate (2026-12-13)

Fonte: `bench/debolezze/REPORT.md` (A/B stessa sessione interleaved,
stdout byte-identico; assoluti legati a sessione/load).

1. **Closure call**: dispatch per arità ≤8 senza lista argomenti
   (desugar condiviso General/PE64, >8 legacy). Sort 0,502×, map
   0,571×, filter 0,604×, tree 0,641×, controllo 1,002×;
   attribuzione tree−plain 0,60→0,18 µs/chiamata in sessione (il
   1,28 µs audit2 era carico maggiore, non attuale). Confine:
   dispatch/lambda restano chiamate reali; inline per backend non fatto.
2. **Primitive interne** `__json_write`/`__upper`/`__parse_int_or`,
   zero nuovi builtin pubblici (92 invariati), specchio PE64:
   json_write 0,303× (puro 0,127×), upper 0,091× (puro 0,032×),
   csv 0,840× (`parse_csv`/`to_csv` ancora interpretati),
   parse_int puro 0,471×. Confine: accounting/crossing risorse
   spostati e dichiarati; helper std non documentati rimossi.
3. **Compile time**: default `-O2` (`-O1` rifiutato come default,
   loop ~2× lento GCC; opt-in `--opt1`); PCH runtime in cache
   chiave SHA-256, fallback plain, `NOD3_NO_PCH=1`. Hello GCC
   756→525 ms, rows 3.294→2.936; TU grandi 5–10% entro rumore.
   Confine: niente PCH Windows/MSVC, macOS non eseguito;
   tree-shaking import resta aperto.
4. **Peak compilatore**: token internati, `GPToken` 1.048→32 B:
   stmt8000 173,3→9,4 MiB (0,054×), large801 123,0→11,2 MiB,
   hello 13,3→3,3 MiB. ~173 MB non è più attuale. Confine:
   stringhe distinte trattenute; calloc misurato Linux/glibc;
   Windows/MSVC non eseguito.
5. **FFI fidata ristretta**: 302 prototipi libc/libm noti
   (`c`/`m`/`msvcrt`/`ucrtbase`): firma errata = errore compile
   (prima segfault/garbage, `strcmp` negativo 4294967295);
   adattamento vera firma; overhead nullo (44,1→44,1 ms/900k).
   Confine: simboli/librerie sconosciuti restano fidati (crash
   possibile come in C); niente denylist; Windows/macOS non eseguiti.

Residui: dispatch non inline, `parse_csv`/`to_csv` interpretati,
compile grandi grafi std, FFI sconosciuta fidata, symlink
lexical-only, ergonomica runtime generica, niente did-you-mean.
PE64 = emulatore Unicorn dove dichiarato, non Windows vero;
parità native IR79 su Linux SKIPPED, non PASS.

## Sistema tutto (2026-12-13)
Chiusi/migliorati GUI widget+Win32, 3D software, audio playback
ALSA via FFI handle/bytes/out, firme custom verificate da header,
thread veri copy-semantics, registro offline firmato, install
Windows/bundle prebuilt preparato, matmul FMA packed, closure 2.11x.
Mobile store escluso. CI sul nuovo head dal parent dopo il carico.
Dettagli `bench/sistema/REPORT.md`.

## Blocco A GUI/3D/audio (2026-12-13, locale, no push)
Finestra Cocoa vera nel pack (AppKit/CoreGraphics/libobjc via
dlopen, objc_msgSend tipizzato, CGImage su layer, eventi polled,
sessione senza GUI = window_unavailable dichiarato prima di
toccare NSApplication); native_handle/native_aux esposti per
interop FFI. 3D: clipping omogeneo 6 piani (near-plane taglia,
non scarta; hash flat invariati, ancore nel test) + texture
(nearest/bilinear, repeat/clamp, uv prospetticamente corretti,
seam duplicata lathe/tube, cube_textured). OpenGL via FFI
handle/bytes: GLX provato locale Xvfb/Mesa llvmpipe con pixel
esatti memcmp, WGL e NSOpenGL come esempi CI; shader char**
irraggiungibile dichiarato. Audio sistema: ALSA/WinMM/NSSound
dichiarati, esiti definiti senza device. Loader native: nomi
framework Apple risolti. Gate locale tests/blocco_a_integration.py
27 check; CI collegata su Linux/macOS/Windows (mac non
bloccante). Dettagli bench/blocco_a/REPORT.md, docs/graphics.md.

## Blocco D Android (2026-12-13, locale, no push)
App completa `examples/mobile/sensor_app.n3` v1.1.0: packaging
`tools/nod3_mobile.py build-all` debug APK 352.885 B + AAB
349.124 B (debug-signed, debuggable) e release unsigned APK
147.726 B + AAB 147.701 B (non debuggable, apksigner rifiuta
l'APK, bundletool validate PASS entrambi gli AAB), ABI
arm64-v8a/armeabi-v7a/x86_64, risorse icona/stringhe, segmenti
ELF 16 KB. API native base nella glue: input touch/tasti,
lifecycle completo + save-instance-state, storage sandbox
interno (contatore run NOD3 + contatori glue), probe rete
TCP/HTTP solo su gesto esplicito, etichette testo. Toolchain
fuori repo (NDK/SDK/JDK esistenti + bundletool 1.17.2 jar
32,5 MB dichiarato). Gate `tests/android_blocco_d_integration.py`
30 PASS 0 SKIP con toolchain dichiarata (hosted+qemu storage/
rete loopback identici). Confini: niente run device/emulatore
(no /dev/kvm ne' immagine emulatore), niente iOS, release
unsigned per disegno, niente store/firma pubblicazione.
Dettagli `docs/mobile.md` Blocco D.

## Blocco E Android (2026-12-13, locale, no push)
App `examples/mobile/sensor_app.n3` v1.2.0 (versionCode 3,
minSdk 24/targetSdk 35, compileSdk 34): packaging invariato
debug APK 398.008 B + AAB 392.260 B (debug-signed) e release
unsigned APK 162.085 B + AAB 162.232 B, 3 ABI, asset bundled.
API native complete preparabili senza device: audio OpenSL ES
(tono sintetizzato 440-880 Hz su long-press/tasto A, AAudio
solo probe dlopen mai linkato), accelerometro ASensorManager,
AConfiguration/AAssetManager, export storage esterno app-
specifico, input long-press/DPAD/keys, stato glue v2 retro-
compatibile. Store preparabile senza pubblicazione/firma
il maintainer: `tools/nod3_mobile.py store-check` (14 PASS) +
`screenshot` 1080x1920 render dichiarato, bozze listing IT/EN
nei limiti Play, privacy draft non hostata, checklist owner
in `docs/android-store.md`. Gate
`tests/android_blocco_e_integration.py` 25 PASS 0 SKIP +
Blocco D 30 PASS 0 SKIP con toolchain dichiarata (qemu exe
identico). Confini: niente run device/emulatore (no /dev/kvm
ne' immagine emulatore, non scaricata), niente iOS, release
unsigned per disegno, niente store/firma pubblicazione.
Dettagli `docs/mobile.md` Blocco E.

## Blocco C thread PE64 + FFI senza header (2026-12-13, locale, no push)
Thread pack nativo su PE64 IR79: blob freestanding
`src/nod3_ir90_thread_blob.c` (CreateThread/SRW/condvar/TLS solo
se usato), copy semantics/canali/cancel come General; divergenza
parity `thread_pack` chiusa, manifest 78 casi tutti `identical`
(+`thread_channel`, `thread_copy_cancel`, `thread_worker_error`).
Emulatore Unicorn esteso con scheduler cooperativo guest-thread
(contesti registro, SRW/condvar/TLS/timeout virtuali; prova logica
blob e superficie WinAPI, non parallelismo vero/preemption):
`tests/parity/pe64_emu_parity.py` 10/10. Bug trovati dall'emulatore e corretti:
validator builtin thread, tree-shake che eliminava
`__fn_dispatch1`, store callback disp8 oltre 127, cmp RIP-relativo
con imm8 trailing off-by-one, push fn/arg invertiti nel worker.
Differenze PE64 dichiarate: messaggio `worker_error` generico,
cancel a entry/label. Windows vero non verificato.
FFI senza header: guard runtime sulle dichiarazioni non verificate
(`native_call_fault` exit 2, `NOD3_NATIVE_NO_GUARD=1` per core
dump), `nod3ffi.py --audit [--strict]` con classificazione
verified-known/unverified, probe simbolo e metadata ELF `.dynsym`
senza caricare la libreria (OBJECT/TLS come fn = strict fail;
PE/Mach-O not-probed dichiarato). Gate: sistema_ffi 32/32,
sistema_thread 14/14, check_consistency PASS. Dettagli
`docs/thread.md`, `docs/native.md`, TARGETS divergenza 9.

## Blocco B 3D hardening + stub dichiarati (2026-12-13)
Hardening del rasterizer `std/gfx3d.n3` sopra le superfici del
Blocco A: area di cull sull'intero poligono clippato (vertici
duplicati su spigolo del frustum non scartano piu' facce
visibili), niente epsilon assoluto su w (solo `cw <= 0`
degenere, near=1e-8 rende), validazione shape texture O(1) al
render (`invalid_texture` per campi forgiati, pixel clampati),
copia di facce/pixel validati alla costruzione. Prova stub:
gli esempi WinMM/NSSound/WGL/NSOpenGL eseguiti su Linux contro
librerie stub registranti (`tests/blocco_b_stub_integration.py`
13 check, CI Unix+Windows): prova marshaling/sequenza/failure
definiti del lato NOD3, non il runtime OS (resta il Blocco A
sulle CI Windows/macOS, mac non bloccante). Dettagli
`bench/blocco_b/REPORT.md`, `docs/graphics.md`.

## Blocco D ecosistema registro + prestazioni (2026-12-13)
Registro self-hosted: install selettivo (indice firmato
verificato, risoluzione su metadata, download/verifica della
sola closure scelta; `registry verify` resta l'audit completo),
search/list/info dall'indice verificato, config client
`registry use` (credenziale mai salvata, retarget silenzioso
rifiutato), fingerprint chiave. Gate: registry_http 42/42,
package 84/84. Prestazioni: enter+roots fusi, check_*
specializzati, get/set con indice intero provato, fix PCH;
numeri e confini in `bench/blocco_d_eco_perf/REPORT.md` (fib
~1 ns/call sopra C, closure boxed dichiarata). Confini
invariati: niente registro pubblico/account, publish locale,
HTTP solo LAN fidata.

## Integrazione blocchi A-E (2026-12-13)
Gate completi locali prima del carico: regressione 100/100
GCC e Clang, parity General 78/78 (native SKIPPED locale,
emulatore PE64 10/10), consistency PASS, fuzz parser +
extended PASS (3000/600/200, 0 failure), package 84/84,
registry_http 42/42, agent 12/12, proof 62 PASS, tooling
35/35, install_layout 0 failure, Blocco A 27 + B 13 (GCC e
Clang), sistema_thread 14/14, sistema_ffi 32/32,
sistema_gui 18, Android E 25 PASS 0 SKIP + D 30 PASS 0 SKIP
con toolchain dichiarata. Due correzioni di integrazione:
(1) regressione Blocco D sul profilo freestanding
(`n3g_enter_roots_at`/`n3g_check_*`/`n3g_get_i`/`n3g_b_set_i`
emessi dal frontend senza controparte in
`include/nod3_freestanding_runtime.h`): implementate con stessa
semantica/errori, `superare2_mobile_embedded` torna verde;
(2) segfault parser preesistente esposto dai nuovi seed fuzz
(token EOF `s==NULL` confrontato diretto in escape-scan):
guard `gp_d_is`, caso 924 ora errore definito. Screenshot
store PNG: render deterministico rigenerabile, test e
store-check lo rigenerano se assente (clone fresco senza
binario). Carico GitHub in batch sequenziali sopra `8d9d23e`;
head risultante `e51ef03`, **CI run #48 verde** (Linux GCC/Clang,
Windows MSVC + parita' PE64 78 casi; macOS non bloccante).
Niente licenza/visibilita', niente firma/pubblicazione store.

## Documentazione verita'/numeri + workflow esteso locale (2026-12-13)
Allineati `docs/TESI.md`, `COVERAGE.md`, `TARGETS.md`,
`RELEASE_GATE.md` e questa roadmap allo stato `e51ef03`/CI #48:
rimossi i claim correnti stale (CI #33/`d97985d`, spec
13.375+4.345, parita' 74, SQLite/Unicode General-only, niente
thread/widget/REPL, pacchetti solo offline, tetto 256 funzioni);
la storia datata resta con la sua data. Numeri correnti
riproducibili in `bench/numeri/` (`bench/numeri/run_numeri.py` + `bench/numeri/results.json`
+ README con attribuzione/confine; run 2026-12-13 con loadavg
sopra le CPU, warning dichiarato: valori assoluti non
confrontabili con le misure scariche storiche). Spec corrente
14.262+4.312 byte, builtin 99, parita' 80 casi (integrazione pacchetto pubblico/residui, CI parent dovuta).
`.github/workflows/ci.yml` locale esteso con job
`linux-extended` (pacchetti/registro/agent/tooling/install,
pack M14, web/network, sistema thread/FFI/GUI/ML, fuzz extended,
large, idee, proof, path SKIP dichiarati WASM/Android): **non
caricato** -- l'integrazione GitHub non ha il permesso
`workflows`, serve il maintainer via browser; CI #48 non e' evidenza per
quel job, le suite estese restano a evidenza locale Linux finche'
il file non sale e una run non lo esegue verde. Residui noti
fuori ownership di questo batch: README cita ancora CI #33 e le
vecchie dimensioni spec (segnalato in TARGETS doc debt).
