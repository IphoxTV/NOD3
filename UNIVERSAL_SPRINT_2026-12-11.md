# NOD3 — sprint "universale, veloce, economico per LLM" (2026-12-11)

Obiettivo dichiarato dal maintainer: linguaggio universale per tutti i sistemi
operativi, più veloce/efficace, meno dispendioso per gli LLM da
compilare/generare. Questo sprint attacca i tre fronti con modifiche
verificate, senza cambiare la semantica del linguaggio.

## 1. Velocità (runtime General)

Diagnosi misurata: valori boxed + dispatch a stringa (`n3g_binary("+",...)`),
controlli di tipo con `strcmp` a ogni assegnazione, e reset di 88 slot
temporanei a ogni statement. Loop 10M: 3,1 s (Python 2,6 s, Node 0,32 s).

Modifiche:
- `include/nod3_general_runtime.h`: `n3g_tmps_reset` esce subito sotto la
  soglia auto-GC (niente viene liberato, gli stale temp sono solo radici
  extra; il clear completo avviene prima di ogni collect). Nuovi check
  rapidi `n3g_check_int/num/bool`, `n3g_return_fast/int`,
  `n3g_div_fast/mod_fast`.
- `src/nod3_general_frontend.h`: inferenza numerica delle espressioni
  aritmetiche; quando entrambi gli operandi sono staticamente numerici il
  codegen emette aritmetica C unboxed (ordine di valutazione preservato
  via temp slot); unario `-`/`!` e condizioni `bool` senza dispatch;
  assegnazioni/parametri/return con il check più economico corretto.

Risultati (Linux, GCC 13.3, macchina condivisa, mediane):
- loop 10M: **3,1 s → 0,74 s** (~4x; Node stesso ambiente ~0,71 s)
- fib(25): ~0,10 s → **0,012–0,076 s** a seconda del carico (Python ~0,11–0,18 s)
- regressione General: **49/49 PASS** dopo le modifiche

Aggiornamento M1 (stesso giorno, prima del carico): variabili e parametri
`int`/`num`/`bool` sono ora locali C native, boxing solo ai confini
generici. Loop 10M: 0,74 → **0,076 s** (totale 3,1 → 0,076 s, ~40x;
Node stesso ambiente 0,224 s); fib(25) **0,011 s**; regressione 49/49.
Resta il divario col C nativo (~0,01 s sul loop) e le firme native per
funzioni interamente tipizzate.

## 2. Costo LLM

- `LLM_SPEC.md`: specifica completa del General in **9,3 KB (~2.400 token)**
  contro 487 KB di documentazione storica; 36 builtin con firme, limiti,
  costrutti da non usare, 3 esempi verificati eseguendoli.
- `grammar/nod3_general.gbnf`: grammatica GBNF del General per constrained
  decoding (la vecchia `nod3_v220.gbnf` descrive il DSL graph, non il General).
- `nod3c --check prog.n3`: validazione completa (parse, check statici,
  codegen) senza scrivere file né invocare il compilatore C: **~3 ms**,
  contro ~1,4 s del giro GCC. È il ciclo di riparazione per un LLM.
- Diagnostiche già buone (`file:line:col: messaggio near 'tok'`), invariate.

## 3. Universalità

- `tools/nod3.py`: runner unico Linux/macOS/Windows
  (`check` / `build` / `run`), compila il compilatore una volta e lo riusa,
  rileva cc/gcc/clang/cl.
- `CMakeLists.txt`, `Makefile`, `build.bat`, `BUILDING.md`.
- `.github/workflows/ci.yml`: matrice Linux GCC, Linux Clang, macOS Clang,
  Windows MSVC, ognuna con regressione completa.
- `tests/general_regression.py`: non più legato a `gcc` hardcoded; usa
  `$CC` o cc/gcc/clang/cl, timeout configurabile (`NOD3_TEST_TIMEOUT`).
- Rimossi riferimenti a documenti assenti dal pacchetto
  (`GP05/GP07/GP08`); `--help` rimanda a `LLM_SPEC.md`.
- Verificato qui: build GCC Linux, regressione 49/49, benchmark, runner.
  **Non verificato qui**: macOS, Clang, MSVC, ARM — li copre la CI appena
  il repo viene pushato; finché la CI non gira, restano "in linea di
  principio", non prove.

## Limiti onesti che restano (invariati)

Backend nativo PE64 solo Windows e sottoinsieme diverso dal General;
128 funzioni / 32 nel frontend tipizzato; ricorsione 256; lettura file
4 MiB (General) / 32 KiB (nativo); filename Unicode rifiutati nel nativo;
niente networking/async/closures/generics/package manager; libreria
standard minima. La 1.0 resta NO-GO finché questi gate non si chiudono.

## Prossimi passi in ordine di impatto

1. Locali native `int`/`num`/`bool` nel codegen (chiude il divario col C).
2. Push su GitHub e prima run CI multipiattaforma; correggere ciò che emerge.
3. Semantica unica: General come linguaggio, PE64 come backend dello stesso
   sottoinsieme dichiarato, con test di parità.
4. Benchmark LLM veri: stessi task a un modello con sola `LLM_SPEC.md`,
   misura token + giri di riparazione con `--check`.
5. Libreria standard e I/O oltre i limiti attuali, poi gate 1.0.
