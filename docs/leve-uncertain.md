# Leva 5 — Incertezza come dato (`std/uncertain.n3`)

Un agente LLM dichiara **confidenza, alternative e ripiego** come dati
ispezionabili invece di seppellirli in `if` annidati: la scelta è
deterministica a parità di seed, il budget è dichiarato, ogni
decisione lascia un record di audit e ogni errore porta `repairs`
machine-readable. Nessuna modifica al nucleo, nessun nuovo builtin,
nessuna capability: è un modulo std puro, quindi budget/audit/seed di
`intent agent` si applicano agli *attempt* esattamente come prima.

```nod3
import uncertain;
intent agent, time_ms 5000, ops 2000000, memory_kb 16384,
       output_bytes 4096, seed 42;
capabilities file_read "data", file_write "out";

let c = unc_choice("rate_source", list(
    unc_alt_cost("primary", "data/primary.txt", 0.9, 1),
    unc_alt_cost("mirror",  "data/mirror.txt",  0.6, 1),
    unc_alt_cost("archive", "data/archive.txt", 0.3, 1)),
    "100");                       # fallback: valore degradato, dichiarato
unc_tune(c, 0.2, 3, 42);          # min_confidence, budget, seed
let d = unc_try(c, attempt);      # attempt(name, value) -> result map
# d = {ok, value, error, chosen, confidence, cost, source, label,
#      seed, draw, eligible, attempts, repairs}
```

Esempio completo: `bench/leve/uncertain_agent.n3`.

## Modello dei dati

- **Alternativa**: `{name, value, confidence, cost}` via
  `unc_alt(name, value, confidence)` (cost 1) o
  `unc_alt_cost(..., cost)`. `confidence` in `[0,1]` è una *credenza
  dichiarata*, non una probabilità calibrata; i pesi non devono
  sommare a 1 (`unc_weights` normalizza e li espone come dati).
- **Scelta**: `{kind:"uncertain", label, alternatives, fallback,
  has_fallback, min_confidence, budget, seed}` via `unc_choice` /
  `unc_choice_no_fallback`, policy con `unc_tune(c, min, budget,
  seed)` (muta e ritorna `c`). `budget -1` = illimitato; unità del
  chiamante; con cost di default 1, `budget N` = al massimo N tentativi.
- **Decisione**: stessa forma dei result map `try_*` (`ok/value/error`)
  più `chosen` (nome o `nil` sul fallback), `confidence`, `cost`
  speso, `source` (`"alternative"|"fallback"|"none"`), `seed`,
  `draw`, `eligible`, `attempts`, `repairs`. `unc_audit_line(d)`
  la rende una riga stabile da scrivere sotto `file_write`.

## Tre modi di decidere

| Funzione | Semantica |
|---|---|
| `unc_try(c, attempt)` | **Esegue** le alternative eleggibili in ordine di confidenza (pareggi: ordine di dichiarazione) finché un attempt ritorna `ok`; addebita il cost cumulativamente contro il budget (skip registrati come `budget_skipped`, non tentati); poi fallback, altrimenti `all_alternatives_failed` con errori di ogni attempt in `attempts`. `value` = valore ritornato dall'attempt vincente. |
| `unc_pick(c)` / `unc_pick_rng(c, rng)` | Campiona tra le eleggibili pesando per confidenza (uniforme se tutte 0), RNG Park-Miller deterministico. Stesso seed ⇒ stessa scelta e stessa decisione; `decision.seed` (stato prima del draw; per `unc_pick` è il seed dichiarato) rigioca la scelta via `unc_rng(seed)`. Il draw è consumato solo se esiste almeno un'eleggibile. |
| `unc_best(c)` | Argmax confidenza tra le eleggibili, nessun draw. |

Eleggibile = `confidence >= min_confidence` e cost entro il budget.
Nessuna eleggibile ⇒ fallback se dichiarato, altrimenti errore
`no_eligible_alternative` con repair ("lower min_confidence, raise
budget, or declare a fallback"). Un attempt che ritorna un valore
malformato è un attempt fallito (`attempt_bad_result`), non un crash;
un attempt che *crasha* aborta il programma (exit 2): il linguaggio
non ha eccezioni, quindi gli attempt devono ritornare result map
come ogni builtin fallibile — limite dichiarato.

## Errori e repairs machine-readable

`unc_validate(c)` → `{ok, value, error, repairs}` con la stessa forma
di `std/schema.n3`: `repairs` è una lista di `{field, problem,
repair}` (es. `alternatives[0].confidence / range / "declare
confidence in [0,1]: belief, not percent"`). Controlla label,
alternative non vuote, nomi non vuoti e unici, `value` presente
(`nil` ammesso, assente no), confidenza in `[0,1]`, cost `>= 0`,
policy in range. Campi extra sconosciuti ignorati (compatibilità in
avanti, differenza dichiarata da `schema_validate`). Una scelta
invalida passata a pick/best/try ritorna una decisione `ok:false,
error:"uncertain_invalid"` con gli stessi repairs: mai un crash,
mai una scelta silenziosa.

Coerenza con schema: `unc_alt_schema()` ritorna lo schema (forma
`std/schema.n3`) dei metadati di un'alternativa, così
`schema_validate(unc_alt_schema(), alt)` valida la stessa
dichiarazione; `value` è `"any"` perché il tipo del payload è il
contratto del chiamante.

Algebra della confidenza: `unc_and` (prodotto), `unc_or`,
`unc_not`, `unc_decay(conf, age, half_life)` per credenze stantie.

## Integrazione intent / budget / audit

- Il modulo non fa effetti e non richiede capability: un agente con
  `capabilities;` può decidere; gli attempt restano soggetti a
  default-deny, root e allowlist esistenti.
- Accoppia i seed: `intent agent, ..., seed 42;` fissa l'orologio
  virtuale, `unc_tune(c, ..., 42)` fissa la scelta. Replay = stessi
  input + stesso seed ⇒ stdout, report e riga di decisione
  byte-identici (misurato sotto).
- Budget intent invariati e duri: con `ops 10` un programma che
  importa `uncertain` muore `budget_exceeded:ops` exit 2
  (`tests/leve_uncertain_integration.py`).
- Audit: ogni effetto degli attempt finisce nel log `NOD3_AUDIT_FILE`
  del supervisore come sempre; `unc_audit_line(d)` aggiunge il
  *perché* (label, source, chosen, confidence, cost, seed, attempts),
  che l'audit degli effetti da solo non registra.

## Misure (guadagno o scarto)

`bench/leve/uncertain_bench.py`, risultati in
`bench/leve/uncertain_results.json`. Stesso compito e stesso intent
per tutti: leggere un rate, scrivere un report. Guasti iniettati:
10 scenari (primary/mirror/archive presenti/mancanti in tutte le
combinazioni, più primary corrotto e tutti corrotti).

| Versione | Successo | Da fonte reale | Degradato (fallback) | Righe | Token~ |
|---|---|---|---|---|---|
| `plain_agent.n3` (una fonte, nessun ripiego) | 4/10 | 4 | 0 | 19 | 262 |
| `handrolled_agent.n3` (fallback a mano) | 10/10 | 8 | 2 | 44 | 476 |
| `uncertain_agent.n3` (questo modulo) | 10/10 | 8 | 2 | 52 | 595 |

- **Contro la versione senza incertezza**: successo 4/10 → 10/10
  (+4 da fonte reale, +2 degradati ma dichiarati come tali in
  `source=fallback`, mai spacciati per reali).
- **Contro il fallback scritto a mano**: successo pari. Il modulo
  **non** vince in brevità (+8 righe, +119 token~ nell'agente; il
  modulo è 535 righe ma si importa in una riga e non entra nel
  contesto dell'LLM). Vince in ciò che la versione a mano non ha:
  confidenza/budget/seed dichiarati e validati, ordine dei tentativi
  derivato dai dati (riordinare = cambiare un numero, non riscrivere
  `if` annidati), record di decisione/audit, repairs, pick/best/
  weights riusabili. Se serve solo un ripiego fisso scritto una
  volta, la versione a mano è più corta: scarto onesto.
- **Determinismo replay**: 5 run con primary mancante ⇒ stdout,
  report e `decision.txt` byte-identici;
  `uncertain label=rate_source source=alternative chosen=mirror
  confidence=0.6 cost=2 seed=42 draw=-1 eligible=3 attempts=2`.
- **Distribuzione scelte**: 20.000 pick seed 12345, pesi
  0.7/0.2/0.1 ⇒ conteggi 14030/4012/1958, osservati
  0.7015/0.2006/0.0979, z = 0.46/0.21/-0.99, chi²(df2) = 0.982:
  sanity PASS (`bench/leve/uncertain_distribution.n3`).
- **Tempo**: mediana run processo ~5–6 ms per tutte e tre le
  versioni, differenze dentro il rumore di misura su questa VM
  (dettagli e build_ms in `uncertain_results.json`; i tempi di
  build includono gcc sul C generato e variano col carico).

## Limiti dichiarati

- La confidenza è dichiarata, non calibrata: il modulo la rende
  esplicita e coerente, non vera. Chi la dichiara resta responsabile.
- `unc_pick` campiona: adatto a esplorazione/bilanciamento
  riproducibile, non a "scegli il migliore" (quello è `unc_best`) né
  a eseguire ripieghi (quello è `unc_try`).
- Nessuna persistenza dello stato RNG tra processi oltre
  `decision.seed`; nessuna sincronizzazione tra agenti.
- Parità IR79: il modulo sta nel sottoinsieme dichiarato (≤4
  parametri, aritmetica intera < 2^53, nessun effetto);
  `std/parity_uncertain_case.n3` passa sul General, lato nativo
  SKIPPED su Linux (serve Windows + compiler unificato) — SKIPPED
  non è PASS.

## File

- `std/uncertain.n3` — modulo (nessun import, nessuna capability).
- `bench/leve/uncertain_agent.n3` — esempio agente alternative/fallback;
  `plain_agent.n3` e `handrolled_agent.n3` — controlli;
  `uncertain_bench.py` + `uncertain_results.json` — misure;
  `uncertain_distribution.n3` — sanity distribuzione;
  `uncertain_parity_manifest.json` — manifest parità dedicato
  (manifest condiviso intatto).
- `std/parity_uncertain_case.n3` — caso di parità deterministico.
- `tests/leve_uncertain_integration.py` — semantica, schema, intent.
