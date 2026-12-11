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

### M3 — Costo LLM misurato
Benchmark LLM veri: task fissi, modello con sola `LLM_SPEC.md`, misura di
token generati + giri di riparazione con `--check` fino a programma
corretto, confronto con Python. Poi: spec/GBNF/diagnostiche ottimizzate
sui fallimenti reali osservati. Target dichiarato dopo la prima misura.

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

### M5 — Efficacia: libreria e limiti
Libreria standard vera (testo, collezioni, file, tempo, processo),
limiti alzati dove non proteggono nulla (funzioni, ricorsione, file),
Unicode nei filename e nelle stringhe. Target: programmi reali non banali
scrivibili senza workaround.

### M6 — Gate 1.0
Contratto pubblico congelato, matrice completa verde, fuzz/property test
sul parser, documentazione unica coerente, decisione di release basata su
evidenze. Fino ad allora: preview, NO-GO dichiarato.

## Stato

- 2026-12-11: M0, M1 e M2 completate e su GitHub; CI 4/4 verde.
  M3 baseline 10/10; M4 passi 1-3 fatti, manca gate CI Windows.
