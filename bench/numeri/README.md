# Numeri correnti — riproducibili, con attribuzione e confine

Unico punto di raccolta dei numeri "correnti" citati dai documenti
(`docs/TESI.md`, `COVERAGE.md`, `TARGETS.md`, `RELEASE_GATE.md`,
`ROADMAP.md`). I numeri storici restano nei documenti con la loro data;
qui vive la misura rifacibile.

## Come riprodurre

```sh
python3 bench/numeri/run_numeri.py            # scrive results.json qui
python3 bench/numeri/run_numeri.py --reps 9   # piu' ripetizioni
```

Nessuna rete, nessun download. Da clone pulito lo script compila
`src/nod3c.c` da solo se `build_general/nod3c` non esiste; i sorgenti di
confronto (NOD3/Python/Node/C) sono generati in una directory temporanea.
Strumento assente sulla macchina = campo `null`/assente con motivo, mai
un numero inventato o copiato da un'altra macchina.

## Metodo e confini (valgono per ogni numero)

- **Tempi**: processo completo, avvio incluso, mediana di 5 round
  *interleaved* (ogni round esegue tutti i linguaggi, così una variazione
  di carico colpisce tutti). Bound del loop 10M da argv a runtime per
  ogni linguaggio: con bound letterale GCC piega il loop C a forma chiusa
  e la misura non è un loop. Stdout verificato identico tra linguaggi.
- **Carico macchina**: `results.json` registra loadavg a inizio/fine e
  un `load_warning` quando il load supera le CPU. Con warning attivo i
  tempi assoluti sono gonfiati: citare solo con il caveat, o rimisurare
  a macchina scarica. La run del 2026-12-13 in `results.json` ha il
  warning attivo (worker paralleli sulla stessa VM): i valori assoluti
  sotto **non** sono confrontabili con le misure storiche scariche di
  `docs/TESI.md` (2026-12-12).
- **Token**: stima `ceil(byte/4)`, non una misura di fatturazione né il
  conteggio di un tokenizer specifico.
- **Builtin**: conteggio dall'array `gp_builtins[]` in
  `src/nod3_general_frontend.h`, stessa fonte di
  `tests/check_consistency.py` (che verifica anche IR37/spec/grammar).
- **Parità**: conteggio dei casi in `tests/parity/manifest.json`, non
  esecuzione. L'esecuzione PE64 avviene sulla CI Windows
  (`tests/parity/run_parity.py`); in locale Linux il braccio nativo è
  SKIPPED, non PASS.
- **Exe**: dimensione dell'exe General C11 su questa piattaforma
  (Linux x86_64, `-O2`). Dimensione PE64/altri OS non misurata qui.
- **Ambiente**: piattaforma, versioni Python/Node/cc e CPU sono in
  `results.json`; un numero senza il suo ambiente non va citato.

## Numeri statici (2026-12-13, da `results.json`)

| Numero | Valore | Attribuzione |
|---|---|---|
| `LLM_SPEC.md` | 14.262 byte, ~3.566 token stimati | byte reali del file; token byte/4 |
| `LLM_SPEC_CORE.md` | 4.462 byte, ~1.116 token stimati | byte reali del file; token byte/4 |
| Builtin pubblici | 99 | `gp_builtins[]`, verificato da `check_consistency.py` |
| Casi parità nel manifest | 78 | conteggio `tests/parity/manifest.json` |
| Exe hello (General, Linux) | 26.168 byte | compilato da questo script, `-O2` |
| Exe loop 10M (General, Linux) | 95.144 byte | compilato da questo script, `-O2` |

I tempi della run 2026-12-13 sono in `results.json` con il loro
`load_warning`; non sono riprodotti in tabella proprio perché la
macchina era carica. Rimisurare a macchina scarica e aggiornare questa
tabella insieme a `results.json` (stessa run, mai a memoria).
