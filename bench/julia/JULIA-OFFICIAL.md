# Julia — dati ufficiali di velocità (ricerca web, solo locale)

Data di consultazione: 2026-12-14. Nessuna cifra inventata: ogni numero qui
sotto è copiato da una fonte citata con URL verbatim. Dove la fonte non
dichiara hardware/versione/data, è scritto esplicitamente «non dichiarato».

## 1. Risultati correnti — JuliaLang/Microbenchmarks (sito risultati)

- Repo ufficiale: https://github.com/JuliaLang/Microbenchmarks
- Sito risultati (link «View results» del README del repo):
  https://julialang.github.io/Microbenchmarks/dev/benchmarks
- Dati grezzi CSV: https://julialang.github.io/Microbenchmarks/dev/benchmarks.csv
- Versioni CSV: https://julialang.github.io/Microbenchmarks/dev/versions.csv
- Note di metodo: https://julialang.github.io/Microbenchmarks/dev/notes/

Condizioni dichiarate dalle fonti (consultate 2026-12-14):

- Versioni: Julia **1.13.3**, C/Fortran **gcc 13.3.0** (versions.csv).
- Hardware: «All languages were run on the same machine:
  `AMD EPYC 9V45 96-Core Processor`» (pagina risultati); runner GitHub
  Actions `ubuntu-24.04` x86_64, un solo job per tutti i linguaggi (notes).
- Metodo: algoritmi identici, seriale/single-core; ogni benchmark eseguito
  5 volte internamente e si riporta il minimo; la CI esegue l'intera suite
  3 volte (`PASSES=3`), quindi il tempo finale è il migliore di fino a
  15 misure; i linguaggi JIT (Julia, Numba) hanno un warmup prima delle
  5 iterazioni cronometrate, per escludere la compilazione; thread forzati
  a 1 (`JULIA_NUM_THREADS=1`, `OPENBLAS_NUM_THREADS=1`, ecc.) (notes).
- «The Julia results depicted above do not include compile time» (notes).
- Il workflow che produce i risultati pubblicati è
  `benchmarks-single-runner.yml`: installa/compila tutto prima, poi esegue
  la suite tre volte di fila e tiene il miglior tempo per benchmark
  (README del repo). Il workflow `benchmarks.yml` per-linguaggio NON è
  pubblicato perché i job possono cadere su CPU diverse (README).
- Data di esecuzione della run pubblicata: **non dichiarata** nella pagina
  risultati né nei CSV estratti; la pagina è stata consultata il 2026-12-14
  e il repo risultava aggiornato di recente. Non attribuire una data precisa.

### Tabella compiti (correnti, Julia 1.13.3 vs C gcc 13.3.0, AMD EPYC 9V45)

Tempi assoluti dal CSV grezzo (unità ms secondo l'intestazione «Time (ms)»
della pagina risultati); rapporto «Relative to C» dalla tabella Julia della
stessa pagina (minore = meglio; C = 1,00×).

| Compito (nome attuale) | Nome storico | Julia (ms) | C (ms) | Julia/C |
|---|---|---:|---:|---:|
| `recursion_fibonacci` — Fibonacci(20) doppiamente ricorsivo | `fib` | 0.021823 | 0.006329 | 3.45x |
| `iteration_pi_sum` — somma serie alternata, loop annidati | `pi_sum` | 4.439836 | 4.443884 | 1.00x |
| `recursion_quicksort` — quicksort su 5.000 numeri casuali | `quicksort` | 0.249646 | 0.244856 | 1.02x |
| `userfunc_mandelbrot` — Mandelbrot su griglia | `mandel` | 0.031197 | 0.031948 | 0.98x |
| `matrix_statistics` — statistiche su matrici casuali 5×5, 1.000 iterazioni | `rand_mat_stat` | 2.31481 | 1.45793 | 1.59x |
| `matrix_multiply` — prodotto di due matrici casuali 1.000×1.000 (BLAS) | `rand_mat_mul` | 21.192758 | 26.76487 | 0.79x |
| startup | — | vedi §4 | — | — |

Descrizioni dei benchmark: tabella «Benchmarks» del README del repo.
Note rilevanti: `matrix_multiply` chiama la routine di matmul ovvia di
ciascun linguaggio, per Julia BLAS/OpenBLAS (notes); `matrix_statistics`
è «less BLAS-dependent» e prova le operazioni matriciali del linguaggio
stesso (notes). Quindi il vantaggio 0,79× su `matrix_multiply` è in larga
parte una misura della libreria BLAS e della sua configurazione, non del
solo compilatore Julia; simmetricamente il C qui usa la stessa classe di
libreria. Il codice non è scritto per la massima prestazione assoluta, ma
per confrontare algoritmi e pattern identici (notes; stessa avvertenza
sulla pagina julialang.org, §2).

Lettura onesta dei correnti: Julia è alla pari con C su loop numerico
(`pi_sum` 1,00×), quicksort (1,02×) e Mandelbrot (0,98×); è circa
3,45× più lenta di C sul Fibonacci doppiamente ricorsivo (chiamate di
funzione piccole e numerosissime); è 1,59× più lenta sulle statistiche di
piccole matrici; più veloce nel matmul BLAS (0,79×) con il caveat sopra.

## 2. Pagina storica julialang.org/benchmarks (Julia v1.0.0)

- URL: https://julialang.org/benchmarks/
- La pagina stessa avverte: «The benchmark results here are a bit dated.
  For a more up to date benchmark, see the Microbenchmarks site.»
- Condizioni dichiarate: Julia **v1.0.0**, Rust 1.27.0, Go 1.9,
  Java 1.8.0_17, JavaScript V8 6.2.414.54, Matlab R2018a, Anaconda
  Python 3.6.3, R 3.5.0, Octave 4.2.2, SciLua v1.0.0-b12; C e Fortran con
  gcc 7.3.1, miglior tempo tra -O0 e -O3; OpenBLAS v0.2.20 per le
  operazioni matriciali (Mathematica: Intel MKL); Python usa NumPy v1.14.0
  per `matrix_statistics`/`matrix_multiply`.
- Hardware: singolo core, Intel Core i7-3960X 3.30GHz, 64GB DDR3 1600MHz,
  openSUSE LEAP 15.0 Linux.
- «Note that the Julia results depicted above do not include compile time»;
  asse verticale normalizzato sul C.
- I valori numerici di quella run stanno nel grafico/CSV collegato e NON
  sono stati estratti in questa ricerca: qui non vengono riportati per non
  trascrivere a occhio un grafico. Usare la pagina solo come riferimento
  storico di metodo/hardware, non come fonte di numeri correnti.

## 3. Vecchi risultati Julia 0.4.0 su Xeon — distinzione e caveat di fonte

La tabella storica più citata (Julia **0.4.0**, singolo core, Intel Xeon
E7-8850 2.00 GHz, 1 TB DDR3 1067 MHz, Linux; tempi relativi a C = 1,0,
minore = meglio) NON è più presente in forma ufficiale su julialang.org
(la pagina attuale mostra la run v1.0.0 del §2). In questa ricerca è stata
ritrovata solo in una riproduzione secondaria (libro «Learning Julia»,
pubblicato 2017-11-24):

- URL della riproduzione:
  https://www.oreilly.com/library/view/learning-julia/9781785883279/622f70f5-0515-4c5a-9b47-49cdf99ac1dd.xhtml

Valori Julia 0.4.0 relativi a C in quella riproduzione:

| Compito (nome storico) | Julia 0.4.0 / C |
|---|---:|
| `fib` | 2.11 |
| `pi_sum` | 1.00 |
| `quicksort` | 1.15 |
| `mandel` | 0.79 |
| `rand_mat_stat` | 1.66 |
| `rand_mat_mul` | 1.02 |

(Contesto nella stessa tabella: Python 3.4.3, R 3.2.2, MATLAB R2015b,
Go go1.5, Java 1.8.0_45.)

Caveat: è una fonte secondaria che riproduce la vecchia tabella ufficiale;
trattarla come riferimento storico, non come dato ufficiale corrente.
Confronto 0.4/Xeon → 1.13.3/EPYC: cambiano versione di Julia (0.4.0 →
1.13.3), CPU (Xeon E7-8850 2,00 GHz → AMD EPYC 9V45), compilatore C di
riferimento e metodo (il metodo corrente è best-of-15 con warmup, §1).
I rapporti a C restano confrontabili solo in senso qualitativo: es. `fib`
passa da 2,11× a 3,45× rispetto al C contemporaneo, il che NON significa
che Julia sia diventata più lenta in assoluto (il C e l'hardware sono
cambiati); significa che su quel pattern il divario relativo col C
contemporaneo è cresciuto. I tempi assoluti tra le due ere non sono
confrontabili.

## 4. Startup / TTFX — perf.julialang.org

- Panoramica: https://perf.julialang.org/
- Tabella startup: https://perf.julialang.org/db/ci-timing/ttfx_startup

Dalla panoramica (consultata 2026-12-14; la pagina riporta dati aggiornati
di recente, ultimo commit citato 1.15.0-DEV.1268, confronto nightly vs
1.14.0-beta2.124 — quindi build di sviluppo, non una release stabile):

- «Time to start julia, and to precompile, load and run a set of packages
  and representative workloads.»
- First session (precompile + load + run): **6.72s**; Following sessions
  (load + run): **0.16s**.
- Scomposizione (geomean per metrica, ultima build): Startup **22.7 ms**,
  Precompile **5.87s**, Load **0.08s**, Run **0.12s**, Warm **0.04s**.
- Definizione dichiarata: «startup (julia -e '')», poi geomean di ciascuna
  metrica nell'ultima build, variazione vs build di 7 giorni prima.
- Hardware della panoramica: **non dichiarato** nel testo estratto.

Dalla tabella `ttfx_startup` (dati dal 2026-11-12; fonte dichiarata:
JuliaCI/julia-ci-timing):

- Definizioni: `startup` = secondi dallo spawn di
  `julia --startup-file=no -e ''` alla sua uscita; `startup_repl` =
  secondi dallo spawn di un julia interattivo su pseudo-terminale al primo
  prompt `julia>`.
- Metodo: per arm, il più basso tra i blocchi ABBA della mediana di
  ciascun blocco; righe estratte con `runs` = 60.
- Valori tipici nelle righe estratte (arm `head`): `startup` ≈
  **0.066–0.069 s**, `startup_repl` ≈ **0.128–0.132 s**, con outlier
  visibili (es. 0.1239 s / 0.1259 s; 0.074 s / 0.1663 s) e alcune righe
  successive con `startup_repl` ≈ 0.067 s. Sono righe di job CI diversi:
  versione/build e hardware per riga **non dichiarati** nel testo estratto.
- Discrepanza da non nascondere: la panoramica riporta Startup 22.7 ms,
  la tabella righe ~67 ms per una definizione apparentemente simile
  (`julia -e ''`). Le fonti estratte non dichiarano abbastanza (build,
  macchina, aggregazione esatta) per riconciliarli: riportare entrambi con
  le rispettive definizioni, non farne una media e non scegliere il più
  favorevole.

Interpretazione: lo startup nudo è dell'ordine delle decine di ms, ma il
costo reale per l'utente è il TTFX con pacchetti: prima sessione con
precompilazione ~6,72 s (geomean sui workload rappresentativi), sessioni
successive ~0,16 s. Qualsiasi confronto di startup con NOD3 deve
dichiarare quale delle due cose misura (processo nudo vs prima esecuzione
con librerie) e su quale hardware.

## 5. Docs ufficiali — Performance Tips (metodo e latenza)

- URL: https://docs.julialang.org/en/v1/manual/performance-tips/

Punti rilevanti per interpretare i numeri sopra (documentazione v1,
consultata 2026-12-14):

- Il codice critico per le prestazioni deve stare dentro una funzione;
  evitare globali non tipizzate (il loro tipo può cambiare, ostacolando
  l'ottimizzazione); funzioni type-stable; separare i kernel
  (function barriers); attenzione alle allocazioni heap segnalate da
  `@time`, quasi sempre sintomo di problemi di type-stability.
- Misura: la prima chiamata compila; «You should not take the results of
  this run seriously». Per benchmark seri la docs rimanda a
  BenchmarkTools.jl, che valuta la funzione più volte per ridurre il rumore.
- Latenza/TTFX: «The first time a julia method is called it … will be
  compiled». Esempio ufficiale: prima chiamata `@time @eval foo()` =
  0.252395 seconds con 98.12% compilation time; seconda chiamata =
  0.000156 seconds. La precompilazione con workload rappresentativi
  (PrecompileTools.jl, cache `pkgimage`) riduce «time to first execution»
  (TTFX). Esempio di caricamento pacchetti nella docs: `using Plots` =
  1.795602 seconds totali nell'esempio riportato (valore illustrativo della
  docs, hardware non dichiarato: non usarlo come misura).
- BLAS: Julia usa la propria copia di OpenBLAS; thread controllati da
  `OPENBLAS_NUM_THREADS` — rilevante per `matrix_multiply` (§1), dove la
  suite corrente forza 1 thread.

## 6. Caveat generale per il confronto con NOD3

1. Hardware diverso = numeri assoluti non confrontabili. I rapporti a C
   sono interni a ciascuna run (stessa macchina, stesso C): è l'unica
   grandezza trasferibile, e solo qualitativamente tra ere diverse.
2. I microbenchmark escludono compile time e startup (warmup, §1): un
   confronto end-to-end deve aggiungere startup/TTFX (§4) da entrambi i
   lati, con la stessa definizione.
3. Best-of-15 su runner CI condiviso: valori ottimistici rispetto a una
   singola esecuzione a freddo su macchina carica; replicare lo stesso
   protocollo (minimo di N, warmup dichiarato) o dichiarare la differenza.
4. `matrix_multiply` misura soprattutto BLAS; `matrix_statistics` misura
   di più il linguaggio. Non sommarli in un unico «voto matrici».
5. `fib` ricorsivo è il punto debole relativo di Julia (3,45× C): pattern
   di chiamate piccole; non generalizzarlo a loop numerici, dove è a
   parità (1,00×).
6. Versioni: correnti = Julia 1.13.3 / gcc 13.3.0 su AMD EPYC 9V45;
   storici = 1.0.0 su i7-3960X (§2) e 0.4.0 su Xeon E7-8850 (§3, fonte
   secondaria). Citare sempre la coppia versione+hardware insieme al numero.
