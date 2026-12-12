# Blocco cinque-b — parsing JSON nativo (2026-12-12, locale, nessun push)

## Decisione di superficie: zero

Nessun builtin pubblico nuovo (conteggio resta 92). `parse_json`
in `std/json.n3` chiama la primitiva interna `__json_parse(s)`
(stesso pattern di `__check`/`__cap_check`), implementata in:

- General: runtime C `n3g_json_parse`
  (`include/nod3_general_runtime.h`), più variante freestanding
  (`include/nod3_freestanding_runtime.h`, arena, niente
  singleton/internamento);
- PE64 IR79: emitter asm iterativo inline
  (`src/nod3_ir86_native_json.h`), state machine con stack
  container proprio, nessuna subroutine ricorsiva.

`to_json` resta interpretato. Spec: `LLM_SPEC.md`
13.157 → 13.191 byte (+34), `LLM_SPEC_CORE.md` 5.471 → 5.479 (+8);
consistency PASS.

## Semantica preservata (verificata, non dichiarata)

Grammatica stretta, errori `invalid_json` / `too_deep` /
`unsupported_byte`, duplicati last-wins con posizione di prima
inserzione, `\uXXXX` + surrogate pair → UTF-8, lone surrogate
invalido, `\b`/`\f` e controlli `\u` non rappresentabili →
`unsupported_byte`, byte raw accettati solo ASCII stampabile o
128..191/194..244 senza validazione sequenza UTF-8, profondità
>64 → `too_deep`, numeri con max 19 cifre significative, scaling
ripetuto ×10/÷10 identico al vecchio parser (bit-identical,
incluso max-double 1 ulp sotto Python e `-0` → `+0`), overflow →
`invalid_json`, underflow → 0.

Differenze dichiarate vs Python: `\b`/`\f`, `\u0000` e controlli,
lone surrogate, `NaN`/`Infinity`, `1e999`, profondità >64,
arrotondamento max-double, `-0`.

## Misure (stesso file, 1.490.048 byte, 8.676 righe)

`bench/cinque_b/bench_json.py`, round interlacciati, mediana
ms/parse, VM carica per blocchi paralleli (assoluti rumorosi,
rapporti intra-run validi):

| parser | ms/parse | note |
|---|---|---|
| std interpretato (backup, `--old`, reps 5 × round 5) | 278,61 | round 278,6 280,1 226,7 196,7 286,9 |
| nativo cinque-b (reps 30 × round 7) | 11,91 | round 14,8 11,9 11,6 11,8 12,2 15,1 11,4 |
| Python `json.loads` (stessa run del nativo) | 10,74 | round 12,0 10,7 10,1 12,5 10,3 10,4 14,1 |

Rapporto residuo NOD3/Python **1,11×**; speedup vs std
interpretato **~23×**. Memoria viva riportata dal bench:
~15,38 MB (vecchio) → ~6,49 MB (nativo, chiavi internate per
parse su General). Non è una vittoria su Python: resta ~11%
sopra, dichiarato.

## Prove (`bench/cinque_b/test_cinque_b.py`)

- Differenziale esatto vs parser std precedente (backup
  rinominato): corpus + 400 mutazioni seedate, output canonico
  byte-identico.
- Differenziale vs Python sul sottoinsieme allineato;
  divergenze dichiarate asserite.
- PE64 IR79 in emulatore Unicorn dirty-stack vs General:
  stdout/exit byte-identici su corpus, mutazioni, documento
  300 righe da file (parse + `to_json` + re-parse), profondità
  100, 500 chiavi duplicate.
- Limiti: cap lista 1.000.001 elementi → errore definito
  entrambi backend; mappa 1M entry General → limite definito (budget memoria 64MB scatta prima del cap entry); budget memoria agent
  stretto → `budget_exceeded` entrambi backend.
- Fuzz ostile: mutazioni seedate via NOD3; fuzz byte grezzi
  (NUL/controlli/byte non supportati) via harness C su runtime
  General con ASan/UBSan; nesting profondo, esponenti enormi.
  Mai crash/hang: lavoro lineare, profondità cappata, cap
  esistenti.

Gate di regressione (2026-12-12, tutti eseguiti):
- build compilatore GCC e Clang `-Wall -Wextra -Werror`: OK;
  build unified PE64 GCC/Clang: OK (warning `-Werror` preesistenti
  in file non toccati: gp29/ir82/ir43_core/ir44/typed_ir; zero
  warning da `nod3_ir86_native_json.h`);
- `tests/general_regression.py`: PASS 90 check con GCC e Clang;
- `tests/parity/run_parity.py`: General 69/69 PASS (incluso
  `std_json`), native IR79 69 SKIPPED su Linux (non è PASS);
- `tests/check_consistency.py`: PASS;
- `tests/fuzz_parser.py` (600) e `tests/fuzz_extended.py`
  (600 parser + 600 input + 50 HTTP): PASS, zero crash/hang;
- integrazioni: agent 12/12, package 39/39, leve_proof 62,
  PE64 agent emulatore 108, `bench/maturita2/test_cross.py`
  708 casi differenziali JSON/CSV: tutti PASS;
- `bench/cinque_b/test_cinque_b.py`: 14 PASS.

## Residui onesti

- ~1,11× Python sul file di bench: il divario residuo è
  allocazioni/valori boxed, non parsing.
- Evidenza PE64 solo emulatore dirty-stack; Windows reale non
  verificato.
- Sotto `intent agent` il parse è una chiamata nativa per il
  budget ops (prima: molti statement interpretati); il budget
  memoria addebita ogni allocazione in entrambi backend, il
  punto esatto di crossing può divergere per accounting PE vs
  General (già dichiarato altrove).
- Internamento chiavi solo General; PE alloca ogni chiave
  (memoria viva maggiore a parità di documento, entro cap).
- Stringa decodificata PE oltre 4 MiB → failure definita come
  `slice()`.
- `std/json.n3` resta fuori dal subset embedded/freestanding
  dichiarato (importa `bytes.n3`/`try_read_bytes`); il simbolo
  freestanding è comunque definito e coerente.
