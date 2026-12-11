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
