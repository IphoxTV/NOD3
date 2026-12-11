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
