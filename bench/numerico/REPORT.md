# Benchmark numerico — NOD3 (std/ml.n3) vs Python puro / numpy / C

Riproducibile: `python3 bench/numerico/run.py --rounds 7`
(scrive `results.json`, stampa la tabella). File: `run.py`
(orchestratore), `nod3_bench.n3`, `py_bench.py`, `c_bench.c`,
`rsswrap.c` (RSS genuino via wait4 da processo piccolo).

## Ambiente e contendenti

- CPU AMD EPYC 9D25, 4 CPU online/affinity, AVX2+AVX-512F+FMA.
  Loadavg durante la run: ~1.7–3.6 (altri lavori sulla VM):
  i minimi sono il pavimento da contesa, le mediane la lettura
  sotto carico; entrambi riportati.
- `nod3`: std/ml.n3 come distribuito — pack array C con cloni
  SIMD runtime (AVX2/AVX-512) e thread di default (CPU online,
  cap 8; qui 4), spawn per operazione sopra soglie dichiarate.
- `nod3_1t`: `NOD3_THREADS=1` (isola il parallelismo).
- `numpy` 1.26.4 come distribuito; `numpy_1t`: thread BLAS
  pinnati a 1. **BLAS = reference netlib** (`libblas.so.3` →
  `blas/libblas.so.3.12.0`, verificato con readlink): NON una
  BLAS tuned. I numeri matmul di numpy qui sono il pavimento
  netlib (~3 GFLOPS), non numpy "tipico" con OpenBLAS/MKL.
  Vedi avvertenza sotto la tabella.
- `c_o2`: C piano, `gcc -O2 -std=c11` generico x86-64 (niente
  `-march`, niente `-ffast-math`, SSE2), 1 thread, loop da
  manuale (matmul ikj restrict, riduzioni ad accumulatore
  singolo), output fresco malloc a ogni rep come la semantica
  handle/numpy.
- `python`: Python 3.12 puro idiomatico veloce (comprehension,
  `sum()` builtin, matmul ikj su liste di righe, transpose zip).
  Niente array('d') né trucchi.
- Julia: **assente** (`which julia` vuoto). Nessuna cifra su
  Julia in questo report; confronto solo qualitativo in fondo.
- `std/numeric.n3` non esisteva a inizio blocco (condizione del
  compito: si usa ml); è comparso durante il lavoro da un altro
  blocco ed è in scrittura: non misurato, per non benchare un
  file in movimento. A controllo in sola lettura non esponeva
  ancora solve/lu/qr/eig.

## Metodo

Stesso compito, stessi dati, output verificato. Dati deterministici
identici per tutti: A[i]=(i%97)/97 (ml_pattern), B=A*0.5+0.25,
input sigmoid A*4−2, pesi checksum (j%97)/97. Dimensioni da argv
a ogni processo (niente constant-folding), warmup non cronometrato,
timing monotono in-process (startup/import esclusi, misurati a
parte), 7 round interleaved con ordine ruotato e invertito
(AB/BA generalizzato) così la contesa colpisce tutti. Reps per
invocazione: 10–30 contendenti veloci, 1–5 Python (dichiarato in
`run.py`); min+mediana su tutte le reps. RSS di picco per
invocazione via wrapper wait4. Solve lineare: **saltato
dichiarato** — std/ml.n3 non ha superficie solve/lstsq/inv e
fingere un solver a mano in .n3 misurerebbe le liste boxed, non
il pack.

Verifica output, due livelli:

1. Probe piccolo con dati diadici (denominatore 256) e pesi
   interi: checksum (somma, pesata-righe, pesata-colonne)
   scalato ×65536 è un intero esatto. **add, mul, add_row,
   transpose, matmul: bit-identici tra tutti e sei i
   contendenti** (incluso numpy e Python puro). Sigmoid/sum/
   mean/std probe entro 6e-13 relativo (limite di stampa
   format_num, non del kernel).
2. Checksum dei compiti cronometrati confrontati con tolleranza
   dichiarata 1e-9 relativo (ordine di riduzione e FMA vs
   mul+add differiscono negli ultimi ulp): differenza massima
   osservata 1.4e-12 (std_4m), stabile tra round per tutti.

## Risultati (ms, mediana (min); 7 round)

| task | nod3 | nod3_1t | numpy | numpy_1t | c_o2 | python |
|---|---:|---:|---:|---:|---:|---:|
| matmul_256 | 0.959 (0.677) | 1.332 (1.262) | 14.110 (11.944) | 13.532 (12.040) | 6.520 (5.703) | 1676.663 (1242.635) |
| matmul_512 | 3.718 (2.722) | 8.894 (8.188) | 121.222 (86.874) | 94.005 (86.425) | 58.356 (51.404) | 10923.965 (7542.595) |
| add_1m | 0.647 (0.436) | 1.567 (1.432) | 0.554 (0.423) | 0.567 (0.422) | 0.667 (0.567) | 60.956 (58.111) |
| mul_1m | 0.618 (0.435) | 1.557 (1.457) | 0.561 (0.419) | 0.558 (0.431) | 0.676 (0.568) | 60.328 (57.920) |
| sigmoid_1m | 4.090 (2.887) | 10.940 (10.626) | 3.536 (2.148) | 3.715 (2.133) | 10.511 (10.209) | 131.170 (124.573) |
| add_row_1m | 0.643 (0.424) | 1.593 (1.436) | 0.638 (0.580) | 0.637 (0.586) | 0.620 (0.587) | 76.416 (67.975) |
| transpose_1024 | 4.540 (3.122) | 12.258 (12.048) | 9.022 (8.402) | 9.207 (6.943) | 14.563 (13.948) | 31.650 (27.530) |
| sum_4m | 0.763 (0.548) | 1.702 (1.537) | 1.872 (1.789) | 1.955 (1.788) | 4.332 (4.272) | 47.492 (46.353) |
| std_4m | 1.425 (1.151) | 3.420 (3.058) | 6.574 (5.886) | 7.449 (6.851) | 8.733 (8.561) | 289.233 (283.790) |
| mean_1m | 0.299 (0.143) | 0.201 (0.160) | 0.343 (0.325) | 0.342 (0.326) | 1.080 (1.061) | 11.689 (11.483) |

Avvertenza matmul/numpy: il 25–32× su numpy è contro la BLAS
reference netlib di questa VM, non contro una BLAS tuned. Nella
stessa sessione, prima di un riavvio della VM quando l'alternative
libblas puntava a OpenBLAS-pthread, lo stesso matmul_512 numpy
misurava ~5.9 ms a 1 thread e ~1.5–2.5 ms di default (osservazione
separata, non parte della run interleaved): contro una BLAS tuned
NOD3 1t (8.19 ms min, ~33 GFLOPS) perde ~1.4× e il default
multithread (2.72 ms min) è dello stesso ordine o dietro. Il
verdetto onesto è "kernel packed serio, non BLAS tuned".

Startup (processo vuoto, mediana wall incl. wrapper; RSS picco):
nod3 3.1 ms / 2.0 MB, c_o2 3.0 ms / 1.8 MB, python 95 ms /
11.9 MB, numpy 423 ms / 33 MB (sotto carico; min 316 ms).
Binario nod3_bench 223 KB (C piano 21 KB); build nod3 9.8 s a
cache fredda (C 0.36 s), riportata a parte, non nei tempi kernel.
RSS nei compiti (picco, include setup): add_1m nod3 40 MB,
c_o2 33 MB, numpy 71 MB, python 165 MB; sum_4m nod3 33 MB,
numpy 124 MB, python 165 MB. Caveat: il picco numpy include i
temporanei int64 della generazione pattern via arange in questo
harness, e Python paga i float boxed (~28 B/elemento + liste):
il confronto RSS pulito è lo startup; nei compiti NOD3/C stanno
a ~dati puri, Python a ~5× i dati.

## Attribuzione — dove vinciamo, dove perdiamo, perché

Vinciamo:

- **Riduzioni e statistica, anche a 1 thread.** sum_4m nod3_1t
  1.54 ms min batte numpy_1t 1.79 e C piano 4.27; std_4m 1t
  3.06 contro numpy_1t 6.85 e C 8.56; mean_1m 1t 0.160 contro
  numpy 0.325. Perché: riduzione a decomposizione fissa con 8
  lane indipendenti che il clone AVX-512 impacchetta senza
  riassociare, due passate fuse per std; C piano ha un
  accumulatore singolo (catena di dipendenza), numpy std fa
  più passate. Il determinismo bit-identico a ogni thread/SIMD
  qui non costa: è la stessa decomposizione che dà velocità.
- **Transpose materializzata multithread** (3.12 ms min contro
  numpy 6.94; nota: `a.T` numpy è una vista gratuita, qui si
  misura la copia materializzata, stessa semantica del nuovo
  handle NOD3) e **add_row** (0.424 min, migliore).
- **Contro Python puro ovunque**: ~100× elementwise/riduzioni,
  ~2900× matmul_512 (mediane), 7× transpose (zip è C). È il
  confronto che conta per "programmi scritti da modelli che
  girano da soli": il pack sposta NOD3 fuori dalla classe Python.
- **Avvio e impronta**: startup da C, RSS da C, binario 223 KB,
  zero dipendenze runtime. Contro numpy/Python è un altro mondo.

Perdiamo / pari:

- **Elementwise a 1 thread**: add_1m nod3_1t 1.43 ms min contro
  C piano 0.567 e numpy 0.422 (2.5–3.4×). Il livello SIMD conta
  poco (misura extra: NOD3_SIMD=off 1.62, avx2 1.54, avx512
  1.49 ms min): è bound da traffico. Contribuisce lo scan di
  finitezza fuso per blocco (rilegge l'output: +8 MB di traffico
  su 24) che C/numpy non pagano — è il prezzo della semantica
  "mai inf/nan silenziosi". Il residuo non è attribuito fino in
  fondo (blocchi da 65536 elementi, working set per blocco oltre
  L2): serve profiling, non fatto qui. Multithread il minimo
  pareggia numpy (0.436 vs 0.423) ma la mediana sotto carico è
  peggiore (0.647 vs 0.554): spawn di 4 thread per operazione
  con loadavg ~2 si paga.
- **Sigmoid**: nod3_1t 10.63 ≈ C 10.21 (entrambi exp scalare
  libm), numpy_1t 2.13 con exp vettoriale SIMD (~5×). Anche a
  4 thread (2.89 min) restiamo dietro numpy 1 thread. Manca un
  exp vettoriale nel pack.
- **Transpose a 1 thread**: 12.05 contro numpy_1t 6.94; il
  tiling 32×32 dichiarato nel pack batte appena il C naive
  (13.95). Il multithread maschera, il kernel singolo no.
- **Matmul contro BLAS tuned** (vedi avvertenza): packed
  AVX-512 FMA da ~33 GFLOPS 1t è serio e batte C generico
  6×, ma OpenBLAS osservato stava a ~45 GFLOPS 1t.
- **Overhead per chiamata su op piccole/medie**: mean_1m
  mediana default (0.299) peggiore del 1t (0.201) pur con min
  migliore (0.143): spawn-per-op sopra soglia 131072 elementi
  è borderline a 1M. Handle+result-map in sé è trascurabile a
  queste dimensioni; il costo è thread e allocazione fresca
  (semantica immutabile: ogni op alloca il nuovo buffer, come
  numpy, a differenza di C con buffer riusato — qui C alloca
  fresco per parità dichiarata).
- **Confini di superficie** (non tempi): 2D f64 soltanto, cap
  64 handle / 4M elementi per array / 8M live totali, niente
  solve/LAPACK, broadcasting solo add_row, niente viste/slice
  in ml, niente fusione (ogni op = allocazione + passata +
  scan), niente kernel utente veloci nel linguaggio (un loop
  su liste ricade in classe Python).

## Confine vs Julia (qualitativo, nessuna cifra)

Julia assente nell'ambiente: quanto segue è confronto di
modello, non misura. Cosa manca a NOD3 rispetto al modello
Julia: dispatch multiplo con specializzazione JIT — in Julia
codice generico utente (tipi propri, funzioni proprie) gira a
velocità compilata e si fonde col resto; in NOD3 la velocità
esiste solo dentro le operazioni del pack, fuori si ricade su
liste boxed. Broadcasting con fusione (il punto in Julia fonde
catene elementwise in una passata senza temporanei; qui ogni op
materializza). Array N-d, viste, tipi numerici oltre f64
(complessi, razionali, BigFloat, sparse), LAPACK/BLAS tuned
integrati, AD, GPU, ed ecosistema pacchetti maturo (registro,
solver differenziali, ottimizzazione, statistica). REPL
interattivo per esplorazione numerica: assente per design.

Cosa NON copiamo e perché: il runtime JIT con latenza di
compilazione al primo uso e precompilazione da gestire; un
runtime/binario da centinaia di MB contro 223 KB; dispatch
dinamico e invalidazioni come complessità permanente; GC e
allocazioni implicite contro cap espliciti e controllo
(capability, budget, determinismo bit-identico tra thread e
SIMD — in Julia/BLAS i bit dipendono da thread e libreria).
La scommessa NOD3 resta: AOT C11 magro, avvio da C, risultati
riproducibili bit a bit, superficie piccola e controllata.
Copiabile senza tradirla, se si vuole crescere: solve/LAPACK
nel pack, exp vettoriale, broadcasting più generale e fusione
esplicita di catene elementwise — dentro il pack, non un JIT.
