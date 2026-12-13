# Audit2 — sintesi documentale (2026-12-13)

Sintesi dei quattro fronti audit2 nei documenti di proprietà
esclusiva di questo intervento. Nessun push, licenza/visibilità non
toccate, codice/spec/std/install non toccati.

## Fonti (report di fronte, unica origine dei numeri)

- Installazione: `bench/audit2_install/REPORT.md`
- Prestazioni: `bench/audit2_perf/REPORT.md`
- Sicurezza/ergonomia: `bench/audit2_sec/REPORT.md`
- Token/run fresco: `bench/audit2_token/README.md`

## File aggiornati

- `docs/TESI.md` — errata aggiornata (spec corrente 13.375 B full /
  4.345 B core) + sezione finale "Audit2 fresco (2026-12-13)":
  metodo e confini comuni, tabella baseline prestazioni completa,
  cure std e A/B, debolezze residue ordinate, installazione chiusa,
  sicurezza/ergonomia, token e run fresco pendente, verdetto per
  famiglia toccata.
- `README.md` — core 4,607 → 4,345 bytes (e full 13,218 → 13,375,
  dal report token: solo nomi aggiunti); nuova sottosezione
  "Or install a self-contained prefix" (prefix ~2 MB relocabile,
  richiede `cc` per `nod3c` e per ogni programma + Python 3 per il
  runner, niente release binaria/package manager, confine vs
  binari prebuilt Python/Node/Go, `build.bat install` non eseguito
  su Windows); riga `INSTALL.md` nella mappa documenti aggiornata.
- `COVERAGE.md` — sezione finale audit2: install chiuso su Linux
  con prove e dovuti, debolezze residue ordinate per impatto,
  token/run fresco pendente.
- `ROADMAP.md` — sezione finale audit2: quattro fronti, install
  chiuso, debolezze residue ordinate come prossimi passi tecnici,
  run fresco da lanciare/scorare prima di nuove rivendicazioni LLM.
- `docs/native.md` — confine FFI esplicito: `native fn` è FFI
  fidata, non sandbox; con `capabilities native` si dichiara ed
  esegue codice nativo arbitrario (es. `system` da libc); firma
  dichiarata sbagliata (`strlen -> str`, residuo media severità del
  fronte sicurezza) segfaulta invece di errore definito; non
  correggibile nel frontend senza la vera firma.
- `bench/audit2_sintesi/README.md` — questo file.

## Confini dichiarati in ogni documento aggiornato

- **Load VM:** VM condivisa con altri agenti in parallelo; fronte
  prestazioni load average (1 min) 0,8–4,9 tra sessioni, ogni cifra
  con la sua sessione (baseline 1,94 → 0,76; A/B ≈1,9; run dopo
  2,07 → 4,92); tempi assoluti indicativi, attribuzioni = rapporti
  interleaved e A/B stessa sessione. Installazione: wall include il
  carico, user è il riferimento stabile.
- **Idiomatico vs stesso algoritmo:** programmi idiomatici per
  linguaggio, asimmetrie dichiarate (Python sort a chiave tupla
  senza comparator, `executemany` sqlite, Node fetch con pooling vs
  una connessione per richiesta, CSV Node split/join su input senza
  virgolette vs parser RFC NOD3, sqlite3 CLI su script generato, C
  solo dove la stdlib ha la forma). Nessun confronto è presentato
  come stesso algoritmo.
- **Startup incluso:** mediane wall di processo completo, 7 reps
  interleaved round-robin, dimensione da argv, stdout byte-identico
  verificato; versioni Python 3.12.3, Node v24.22.1, GCC 13.3.0,
  sqlite3 CLI 3.45.1.
- **Assenti, nessuna cifra:** Go, Rust, Lua, Java non installati
  sulla VM — audit2 non produce nessun numero comparativo per loro
  (Go anche nel confronto installazione: solo qualitativo).
- **Token metodo byte/4:** stime `ceil(byte/4)` + conteggio parole,
  nessun usage provider; core 4.607 → 4.345 B (−262, −5,7%),
  ~1.152 → ~1.087 tok stimati.
- **Fresh run nuovo pendente, non ancora scorato:** 8 task sigillati
  preparati dal fronte token, run con foglie fresche in corso / da
  lanciare dal coordinatore, nessun esito inventato o citato; le
  sole risposte scorate sono il dry-run reference dell'autore
  (8/8+8/8, contesto 41.264 B vs 5.408 B), dichiarato non
  indipendente.

## Debolezze residue ordinate (COVERAGE/ROADMAP/TESI, stesso ordine)

1. Closure call ~1,28 µs/chiamata (+336 ms / 262.143 chiamate tree;
   sort comparator costante +230 ms / ~780k confronti) — fronte
   prestazioni, residuo 1.
2. Std interpretata dove i vicini hanno nativo (`to_json` +150 ms/
   20k record, `upper` 26 passate vs 1 con C totale 2,6–3,5 ms,
   `parse_int_or` +82 ms/30k ≈ 2,7 µs, `to_csv` scan per cella);
   proposte `__json_write` / `__upper` / `__parse_int_or` — fronte
   prestazioni, residuo 2.
3. Compile time = gcc che riottimizza l'header runtime (hello
   803 ms, gcc -O2 882 ms su 945 B generati con header 193.826 B,
   frontend 49 ms, rows 3.411 ms / C generato 206.161 B) — fronte
   prestazioni, residuo 3.
4. Compiler peak ~173 MB su 8000 statement, token ~1 KB
   (`GPToken char s[1024]`, ~3 copie vive per pass) — fronte
   sicurezza, residuo media.
5. Native FFI fidata: firma sbagliata (`strlen -> str`) segfaulta;
   confine esplicito in `docs/native.md` — fronte sicurezza,
   residuo media. (In TESI/COVERAGE seguono anche i residui minori
   dei fronti: allocazione liste/RSS tree, chiave letterale mappa,
   symlink lexical-only, ergonomica runtime generica.)

## Verifica numeri contro i report

Metodo: estrazione/grep dei token numerici citati nei documenti
aggiornati contro il testo dei quattro report di fronte (forma dei
report: decimali inglesi nel fronte prestazioni, italiani negli
altri; nei documenti italiani la virgola decimale e il punto delle
migliaia sono la stessa cifra). Controllati in blocco, tra gli
altri: tabella baseline completa (12 workload × NOD3/Python/Node/
C-CLI), RSS ed exe, rapporti forze/debolezze, A/B cure std, rapporti
run-dopo, residui prestazioni 1–5, misure installazione (prefix,
file, `nod3c`, tempi build/run, dimensioni Python/Node locali con
confine distro), bug e gate sicurezza (peak, tempi, 19/20, 30/30,
600 fuzz), token (core/full, contesto, prefisso, pavimento 56 nomi
~700 B, dry-run). Esito: ogni token cercato è presente nel report
di fronte corrispondente; nessun numero nuovo introdotto dalla
sintesi. Le uniche cifre non da report sono i conteggi di questa
verifica stessa e i riferimenti strutturali (date, nomi file,
versioni già nei report).

Controlli aggiuntivi eseguiti dalla sintesi:

- `grep` core: README cita 4,345 (nessun 4,607 residuo in README);
  4.607 resta solo come valore "prima" nelle frasi 4.607 → 4.345.
- `python3 tests/check_consistency.py` rieseguito dopo la creazione
  di questo file (prima segnalava solo la citazione a questo README
  non ancora esistente).
- `wc -c LLM_SPEC_CORE.md LLM_SPEC.md` = 4345 / 13375, coerente con
  il report token (sola lettura, spec non toccata).

## Cosa questa sintesi non dichiara

- Nessun esito del run fresco nuovo (pendente, non scorato).
- Nessuna cifra per Go/Rust/Lua/Java.
- Nessuna prova Windows per installazione/parità native (SKIPPED
  non è PASS, dove dichiarato nei fronti).
- Nessuna decisione su licenza, visibilità, push o rilassamento del
  gate test_b4 (56 nomi idiom in core): restano del
  coordinatore/utente.
