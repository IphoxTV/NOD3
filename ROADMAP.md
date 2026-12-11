# NOD3 — roadmap verso l'obiettivo

Obiettivo (Dario, 2026-12-11): linguaggio **universale** per tutti i sistemi
operativi, **più veloce ed efficace**, **meno dispendioso per gli LLM** da
generare e compilare.

## Come si lavora

- Muse sviluppa in autonomia nella copia locale; Dario non scarica niente.
- GitHub (`IphoxTV/NOD3`, privato, già esistente) è l'unico canale di
  consegna: si carica **solo a milestone verificate** (regressione verde,
  benchmark registrati, report della milestone), mai lavoro a metà.
- Ogni sprint: un obiettivo misurabile, test prima/dopo, niente cambi di
  semantica non dichiarati. Un gate FAIL è lavoro interno da rifare.
- Niente attività programmata: si procede in sessione, ora (Dario 2026-12-11).
- A Dario arrivano solo: milestone caricata su GitHub, blocco reale che
  richiede una sua decisione, o cambio di direzione proposto.
- **Politica CI (Dario, 2026-12-11):** test GitHub solo dopo modifiche
  grandi, a milestone, in modo intelligente: lavoro batchato in locale
  con regressione, parità locale e diagnostica completa (stderr, exit
  code, caso minimo isolato) prima del push, così ogni run produce
  errori definiti e localizzati. Push solo documentali non attivano la
  CI (`paths-ignore: **.md`); run superate cancellate (concurrency).
  Quota repo privato Free ~2.000 min Linux-eq/mese, macOS ~10x.
  macOS non bloccante (decisione Dario 2026-12-11): continue-on-error,
  la coda runner non deve far fallire la run; Linux/Windows bloccanti.

## Milestone

### M0 — Fondazione (fatto in locale, 2026-12-11, da caricare)
Codegen numerico unboxed (loop 10M 3,1→0,74 s), `nod3c --check` ~3 ms,
`LLM_SPEC.md` ~2.400 token, GBNF General, runner universale, CMake/Makefile/
build.bat, CI Linux GCC+Clang / macOS / Windows MSVC, regressione 49/49.
Dettagli: `UNIVERSAL_SPRINT_2026-12-11.md`.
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
l'integrazione Muse non ha il permesso workflows).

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
Resta per la 1.0, decisioni di Dario (non prese da Muse): promozione
IR80 (filename Unicode), licenza, contratto pubblico congelato,
accettazione su Windows pulito. Fino ad allora: preview, NO-GO.

## Stato

- 2026-12-11: M0-M5 completate e su GitHub (CI run #8 verde 4/4,
  parità 22 PASS + 2 divergenze dichiarate; poi stdlib M5).
  Batch M6 + fix string_order pronti in locale, non caricati:
  prossima è una sola run CI a milestone completa.

## Direzione copertura (Dario, 2026-12-11 sera)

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
  con confronto Python, gate 1.0 con decisioni di Dario.

Stato M7 (2026-12-11 sera, locale, non caricato): limiti General
alzati con array token dinamici (funzioni 128->1024, token
16000->262144, moduli 32->256, tipi 32->256, sorgente 512KiB->8MiB,
import totali 2->32MiB, C generato 2->32MiB); firme native per
funzioni interamente int/num/bool (n3g_nfn_*, wrapper boxed per
compatibilità); test tests/large_program.py 801 funzioni PASS.
Chiusure complete (opzione B, Dario "fai tutto non tralasciare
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
decisione di Dario non presa, residuo dichiarato in TARGETS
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
per Dario senza decisioni prese (promozione IR80 si'/no con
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
CI; decisioni 1.0 riservate a Dario in RELEASE_GATE.md.
