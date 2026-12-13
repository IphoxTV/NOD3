# Perf residui (task C, 2026-12-13): fib / closure / matmul / compile / token freddo

Ownership rispettata: `bench/perf-residui/**`, `LLM_SPEC_CORE.md`, questo
file. Nessun codice core toccato (runtime/frontend/tools erano in mano ad
altri task in parallelo; `include/nod3_general_runtime.h` è stato toccato
alle 20:54 durante la sessione, invalidando PCH/cache a metà misure).
Niente push.

## Metodo e confine

Workload con N da argv (`bench/perf-residui/workloads/*.n3`), build una
volta via `tools/nod3.py` (default -O2 + PCH + program cache), poi run
interleaved round-robin con ordine ruotato, stdout verificato identico
dentro ogni famiglia a ogni rep (`bench.py`, `rerun_runtime.py`).
Sessione condivisa con gli altri task: load average 2–15 su 4 core
durante le misure. I numeri assoluti sono di sessione; contano i rapporti
interleaved e i minimi. `results_runtime.json` (reps 9, load ~2→5) è la
sessione runtime di riferimento; `results.json` è la sessione compile
(reps 3, load ~6). Una prima sessione reps 7 è stata uccisa perché due
bench giravano in concorrenza sullo stesso build dir: scartata.

## Runtime (median / min ms, reps 9 interleaved)

| workload | N | median | min |
|---|---:|---:|---:|
| fib_int (`n:int->int`) | 30 | 11.7 | 7.2 |
| fib_dyn (senza annotazioni) | 30 | 111.8 | 94.8 |
| closure_lambda (var capture) | 3e6 | 1285 | 1025 |
| closure_lambda_typed (let+int) | 3e6 | 1210 | 1071 |
| closure_direct (fn int) | 3e6 | 26.3 | 22.6 |
| closure_inline (niente chiamata) | 3e6 | 79.3 | 23.9 |
| matmul_nested ijk | 192 | 295.6 | 235.0 |
| matmul_flat_ijk | 192 | 281.0 | 208.8 |
| matmul_flat_ikj | 192 | 385.5 | 308.9 |
| matmul_flat_ikj_row (basi riga) | 192 | 365.8 | 277.0 |

Checksum identici per famiglia (fib 832040, closure 5999979,
matmul 42463891).

### Attribuzione

- **fib**: annotare `int` vale ~10–13×. Il generato int è una funzione
  C nativa i64 inline (`n3g_nfn_fib`, `enter_depth`+tick per chiamata,
  aritmetica checked i64); il dyn resta boxed `N3GValue` con
  enter/roots. Leva programma già documentata in CORE ("int hot loops"):
  confermata, nessuna azione core.
- **closure**: la lambda costa ~0.34–0.42 µs/chiamata sopra inline
  ((1025−24)/3e6 … (1285−79)/3e6), ~45× la fn diretta tipata.
  Annotare la lambda e catturare `let` invece di `var` sposta ~6%:
  il costo non è l'annotazione. Nel generato ogni chiamata fa
  `__fn_dispatch1` (enter_roots + tick + check id/env) **e** lambda
  (enter_roots), aritmetica boxed (`n3g_binary`, `n3g_mod_fast` su
  double), e le locali del main finiscono in celle-lista
  (`n3g_list_get_i`/`n3g_b_set_i` per leggere/scrivere `s`/`i` a ogni
  giro) perché una lambda è in scope. Leva core (prototipo, non
  applicata: frontend/desugar fuori ownership): devirtualizzare la
  chiamata quando il callee è una lambda `let`-bound nota al call site
  (chiamata diretta alla lambda, salta dispatch+un enter), e/o fast
  path enter senza registrazione roots per frame senza allocazioni.
  Rischio: semantica di riassegnazione/shadowing, profondità ricorsione
  e nomi frame negli stack trace — da fare con differential test tipo
  `bench/debolezze/test_closure_dispatch.py`, non a caldo.
- **matmul**: flat ijk batte nested (~5–11%) e ikj è **più lento**
  di ijk (~35–47%): in ikj l'inner loop fa read-modify-write su
  `C[ci+j]` a ogni iterazione, e nel generato il set è generico boxed
  (`n3g_b_set` con indice boxed `n3g_num(i64_double(...))`,
  `n3g_iadd_boxed_r`, `n3g_imul_boxed`), mentre ijk accumula in una
  locale `int` e scrive una volta. Hoist delle basi riga: ~5%, dentro
  il rumore. Leva programma: flat + accumulatore locale (ijk).
  Leva core (prototipo): `n3g_list_set_i` specializzato per indice int
  (il get `_i` esiste già, il set no) e load elemento unboxed con
  check quando il contesto è int — semantica identica solo con check
  di tipo/valore intero e stesso errore OOB; tocca frontend+runtime,
  fuori ownership e con altri task sul runtime: report, non patch.

## Compile time (reps 3, load ~6; assoluti di sessione)

| misura | median ms |
|---|---:|
| nod3c emit fib_int (C generato 3.7 KB) | 15.8 |
| nod3c emit idiom_prog (C generato 238.8 KB) | 121.3 |
| gcc -O2 fib_int.c (no PCH, diretto) | 5077 |
| gcc -O1 fib_int.c | 3708 |
| gcc -O3 -march=native fib_int.c | 10292 |
| gcc -O2 idiom_prog.c (no PCH, diretto) | 7531 |
| gcc -O1 idiom_prog.c | 2387 |
| gcc -O3 -march=native idiom_prog.c | 15011 |
| build e2e miss, PCH caldo | 5202 |
| build e2e miss, `NOD3_NO_PCH=1` | 8628 |
| build e2e miss, `--opt1` | 8381 |
| build e2e cache hit | 243 |

- PCH/cache **esistono già** (`tools/nod3.py`: PCH keyed by header +
  define + compiler + flags, program cache keyed by C generato):
  PCH caldo −40% sul miss idiom, cache hit ~0.24 s (prima rep 6.5 s:
  invalidazione da header toccato dall'altro task). Nessuna azione.
- Il costo è gcc sull'header runtime (~220 KB, tutto static) +
  std inlinata nel generato (idiom 238.8 KB di C per un programma di
  6 righe), non nod3c (emit ≤0.12 s anche sotto carico).
- `-O3 -march=native` raddoppia il compile: non è una leva default.
  `-O1` grezzo compila 27–68% più veloce ma `--opt1` e2e qui non lo
  mostra (8.4 s ≈ no-PCH): anomalia non attribuita in questa sessione
  (PCH per-flag freddo e/o invalidazioni da header in movimento);
  da rimisurare a repo fermo prima di toccare `tools/nod3.py`.
  Confine dichiarato, non un fix.

## Token freddo: LLM_SPEC_CORE.md

4462 → 4312 char (−150, −3.4%; proxy tok ~chars/4: 1116 → 1078),
**aggiungendo** contenuto che mancava o era sbagliato:

- Corretta la nota firme idiom: prima diceva `=(xs,fn)` per tutto,
  ma `group_sum`/`group_count`/`sum_by`/`col` prendono **indici di
  riga**, `sum_field` una chiave, `count_by` i valori. Ora la nota
  distingue fn-arg vs idx. Aggiunto `col` (mancava dalla lista).
- Compressione a graffe dei nomi (`try_{read_text,...}`,
  `sort_{by,desc_by,with}`, `{sum,average,min,max}_num`, …): nomi
  tutti recuperabili, verificati meccanicamente.
- Nessuna trappola rimossa; ripristinate le due frasi esatte che
  `tests/check_consistency.py` pretende (bare if/while, shadowing).

Gate: `bench/perf-residui/check_spec.py` PASS — ogni nome std/builtin/
try_* del CORE espanso dalle graffe esiste in `std/*.n3` o nelle
sorgenti frontend/runtime, e 3 programmi scritti dal solo CORE
(`spec_programs/p_core|p_traps|p_idiom.n3`: esempio, trappole
missing-key/`has()`/`/` float/`%` int/capture let-vs-var/f-string/
result `?`/sort, firme idiom reali) girano con stdout atteso.
`tests/check_consistency.py` PASS. Nessun codice cambiato, quindi
regressione generale non rieseguita (head CI48 già verde).

## Leve applicate / non applicate

Applicata (sicura, misurata): riduzione+correzione CORE con gate.
Leve programma documentate dai numeri: `int` nei loop caldi (fib
10×), flat+accumulatore locale (matmul), fn diretta invece di lambda
nel loop caldo (closure 45×) — già coerenti col CORE.
Non applicate (prototipo+report sopra): devirtualizzazione dispatch
lambda, `list_set_i`/load unboxed, anomalia `--opt1` e2e. Tutte
toccano file fuori ownership o in mano ad altri task in parallelo.

## Follow-up leve core (2026-12-13 sera)

Ownership: `include/nod3_general_runtime.h`,
`src/nod3_general_frontend.h`, `bench/perf-residui/**`,
`tests/perf-residui/**`, questo file. Niente push.

### Applicate

1. **Set specializzato** (`n3g_list_set_i` + `_num`/`_d`): il frontend
   emetteva la forma con indice scalare solo per indice letterale
   (celle closure); ora vale per ogni indice kind-3 provato intero,
   con container/indice/valore sequenziati left-to-right come la
   forma boxed. Valore kind-3/kind-1 resta unboxed (`_num`/`_d`,
   finite-check prima di bounds, stessa precedenza d'errore della
   boxatura dell'argomento). Non-lista o indice non-exact ricadono
   nel generico `n3g_b_set`: messaggi identici (map con indice int
   -> "expected a string", ecc.).
2. **Load elemento unboxed con check**: `n3g_list_get_i_int` in
   contesto `int` (`var aik: int = A[i]`, get incluso) e
   `n3g_list_get_i_pair` in aritmetica int×elemento / elemento×int
   (`C[i] + aik*B[j]`): stessi errori nello stesso ordine (bounds,
   poi "type mismatch: expected int" / "expected a number";
   frazionari e past-bound fluiscono nella pair come prima).
   Container variabile semplice non viene più copiato in un tmp
   prima dell'indice (una variabile catturata legge via cella,
   complessa e sequenziata come prima; uno slot piano non è
   modificabile dall'espressione indice) — questo da solo taglia
   copie tmp nel loop closure (celle `s`/`i`/`n`).

### Misure A/B interleaved (base vs nuovo, stessa sessione, N da argv)

Sessione condivisa, load ~3; contano rapporti interleaved/minimi.
`bench/perf-residui/ab.py`, reps 11, stdout verificato a ogni rep.

| workload | N | base med/min ms | nuovo med/min ms | delta med/min |
|---|---:|---:|---:|---:|
| matmul_flat_ikj | 256 | 558 / 508 | 407 / 349 | **-27% / -31%** |
| matmul_flat_ijk | 256 | 374 / 347 | 365 / 332 | -2% / -4% |
| closure_lambda_typed | 6e6 | 1401 / 1335 | 1218 / 1164 | **-13% / -13%** |
| fib_int | 30 | 6.5 / 6.2 | 6.4 / 6.2 | neutro |

Incrementali: solo set (L1) ikj N=192 -22%/-33%; load unboxed (L2)
sopra L1 a N=256 -4%/-4%. ikj nuovo (407) è ora vicino a ijk nuovo
(365): il read-modify-write non paga più set generico boxed.

### Scartate con misura / rischio

- **Tick-skip dispatch sintetico** (fuori agent mode): prototipo
  misurato, **+11% median** vs L2 a N=6e6 (layout/inlining), revert.
- **Enter fast-path dispatch** (`enter_native` senza roots):
  prototipo neutro median, min peggiore (1788/1713 vs 1801/1391,
  reps 11 N=6e6), revert. Anche a parità, la prova GC non chiude
  in questa ownership: l'oggetto fn è radicato solo nel frame
  dispatch oltre al caller, e l'ingresso thread
  (`n3g_thread_set_dispatch`) è fuori ownership.
- **Devirtualizzazione lambda let-bound**: vive nel desugar
  (`src/nod3_closure_desugar.h`, fuori ownership) e cambia
  profondità di ricorsione osservabile (2 frame/chiamata, limite
  256) e nomi frame nei trace; non applicata. Il guadagno closure
  sopra viene da set/load, dispatch intatto.

### Differenziali e gate

`tests/perf-residui/test_set_load_closure.py`: 25 programmi
(valori, bounds/invalid/frazionario/past-bound, tipi elemento,
set su map/any/num, precedenza errore valore-vs-bounds, ordine di
valutazione con mutazione via capture di container/indice,
closure let/var/riassegnazione/arity/non-fn/ricorsione/trace).
Dump completo (rc, stdout, stderr con trace) **identico** tra
compilatore baseline pre-leve e nuovo. Regressione General
100/100, consistency PASS, parity General 79/79 PASS (native IR79
SKIPPED su Linux, non PASS).
