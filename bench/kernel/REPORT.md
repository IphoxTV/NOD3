# Kernel numerici — elementwise, sigmoid/tanh, transpose

Intervento solo su `include/nod3_pack_array.h` (+ questa cartella
`bench/kernel/`). Nessun push, niente GitHub. Header precedente
copiato in `/tmp/nod3-kernel-backup/nod3_pack_array.h.orig`
(md5 `a4407941f12990185f865d2cac4aa765`) prima di toccarlo; i
binari "before" sono stati buildati da quell'header. Header nuovo
md5 `e40cd82bc339070cd21263b2093e1c55`.

Riproducibile:

```
python3 bench/kernel/run.py --before-bin <nod3_bench before> \
    --before-tanh-bin <tanh_bench before> --rounds 7
gcc -O2 -std=c11 -Wall -Wextra -o /tmp/kernel_test \
    bench/kernel/kernel_test.c -lm && /tmp/kernel_test
```

## Metodo

Stesso compito/dati di `bench/numerico` (riusa `nod3_bench.n3`,
`c_bench.c`, `py_bench.py` numpy; tanh ha contendenti propri in
questa cartella, stessa formula dati `pattern*4-2`, output fresco
per rep). 7 round interleaved con ordine ruotato/invertito,
contendenti: `nod3_before_1t`, `nod3_after_1t`, `nod3_after`
(thread default), `c_o2` (gcc -O2 generico, 1 thread), `numpy_1t`.
CPU AMD EPYC 9D25, 4 CPU online, AVX-512F+FMA. **Loadavg durante
la run ~2.0–4.7 (altri lavori sulla VM)**: le mediane sono sotto
contesa pesante (il multithread in mediana è peggiore del 1t per
spawn+contesa), i **minimi** sono la lettura confrontabile; entrambi
riportati. Checksum verificati in `run.py`: add/mul/add_row/
transpose before==after esatti come stampati, tutti entro 1e-9
relativo tra contendenti.

## Risultati (ms, mediana (min); 7 round)

| task | nod3_before_1t | nod3_after_1t | nod3_after | c_o2 | numpy_1t |
|---|---:|---:|---:|---:|---:|
| add_1m | 1.921 (1.507) | 0.626 (0.493) | 2.143 (0.446) | 0.909 (0.572) | 0.601 (0.441) |
| mul_1m | 1.930 (1.453) | 0.615 (0.532) | 1.975 (0.392) | 0.697 (0.578) | 0.595 (0.427) |
| sigmoid_1m | 21.513 (10.698) | 1.538 (1.475) | 2.842 (0.845) | 19.926 (10.509) | 6.025 (2.217) |
| tanh_1m | 80.567 (16.545) | 2.081 (1.833) | 3.847 (1.453) | 83.374 (16.735) | 2.609 (2.050) |
| add_row_1m | 1.623 (1.408) | 0.409 (0.311) | 1.642 (0.266) | 0.676 (0.585) | 0.725 (0.586) |
| transpose_1024 | 35.261 (12.102) | 2.105 (1.085) | 2.718 (0.663) | 72.325 (14.215) | 12.758 (6.922) |

Lettura sui minimi, 1 thread, after vs before / vs C / vs numpy:

- **add_1m 3.1×** (1.507→0.493); batte C piano (0.572), resta
  1.12× dietro numpy (0.441). mul_1m 2.7× (1.453→0.532), stesso
  quadro (C 0.578, numpy 0.427, 1.25× dietro).
- **add_row_1m 4.5×** (1.408→0.311); batte C e numpy (0.585) 1.9×.
- **sigmoid_1m 7.3×** (10.698→1.475); batte numpy_1t (2.217) 1.5×.
- **tanh_1m 9.0×** (16.545→1.833); batte numpy_1t (2.050) e il C
  libm (16.735) 9.1×.
- **transpose_1024 11.2×** (12.102→1.085); batte numpy_1t (6.922)
  6.4× e il C naive (14.215) 13×.

Il divario elementwise 1-thread 2.5–3.4× di `bench/numerico` è
chiuso: restiamo pari/dietro numpy solo su add/mul puri (~1.1–1.25×
sui minimi, mediane pari), davanti su tutto il resto misurato qui.

## Attribuzione — cosa costava, cosa è cambiato

1. **Lo scan di finitezza separato era quasi tutto il costo
   elementwise.** Micro-misure isolate (1M add, interleaved):
   loop AVX-512 nudo 0.46–0.57 ms; + scan separato a blocchi da
   64K = 1.39–1.51 ms; lo scan da solo nella vecchia forma
   (flag scalare OR-accumulato, catena di dipendenza seriale)
   0.69–0.89 ms. Non era (solo) il traffico +8 MB: era la catena
   seriale sul flag + seconda passata. Ora il check è **fuso nel
   loop produttore**: gli input sono finiti per invariante del
   pack, quindi add/sub/mul/scale/shift possono andare non-finiti
   solo per overflow a ±inf (mai NaN) e `|r| > DBL_MAX` è un test
   esatto, OR-accumulato come maschera vettoriale e testato una
   volta a fine kernel. Kernel espliciti AVX-512/AVX2 unroll ×4,
   baseline scalare a 4 accumulatori. Stesso conto per add_row.
   Lo scan separato residuo (tile matmul, rowsum, finish) è stato
   riscritto nella forma compare-in-registro: 0.19–0.25 ms/1M
   contro 0.69–0.89. (Mai OR degli esponenti: falsi positivi
   quando esponenti finiti diversi OR-ano a tutti-uno; c'è un
   test trappola in `kernel_test.c`.)
2. **Allineamento 64B dei buffer array** (over-alloc malloc +64 e
   align-up, base salvata per `free`): il kernel AVX-512 su
   buffer malloc allineati 16B perdeva ~15%. Trappola misurata:
   `aligned_alloc(64, 8 MiB)` in glibc mmap-a pagine zero fresche
   a ogni op (add_row bimodale 0.36/4.7 ms); l'over-alloc resta
   nel riuso heap di malloc ed è portabile anche MSVC.
3. **Exp vettoriale proprio** (`expm(z)=exp(-z)`, z≥0: è l'unica
   forma che serve a sigmoid/tanh/softmax). Range reduction
   Cody-Waite (ln2_hi con 21 bit bassi a zero, `k*ln2_hi` esatto),
   polinomio Taylor pari/dispari fino a r^14/r^13 in FMA, scaling
   2^-k in due moltiplicazioni esatte (subnormali fino a
   exp(-745.13) prodotti, oltre → 0 esatto dichiarato). Sigmoid/
   tanh in **una passata fusa** (exp+add+div in registri; numpy
   `1/(1+exp(-a))` materializza temporanei per op). Tanh usa un
   numeratore `1-e` accurato vicino a zero (dai pezzi del
   polinomio per k=0): senza, cancellazione ~12 cifre decimali
   per x→0. Softmax usa lo stesso expm scalare, ordine di somma
   per riga invariato.
4. **Transpose staged 32×32**: righe del tile lette contigue in
   buffer stack (memcpy), righe di output scritte contigue dal
   buffer; la trasposizione vera avviene in L1. Prima: tile
   diretto con scritture strided singole (12.0 ms, appena meglio
   del naive). Un transpose in registri 8×8 AVX-512 provato in
   micro-bench era più lento (2.8–3.0 ms) dello staged
   (0.93–1.25 ms) ed è stato scartato.

## Semantica e determinismo — cosa è preservato, cosa è dichiarato

- **Bit-identici a prima**: add/sub/mul/scale/shift/relu/add_row/
  transpose (stessa operazione per elemento, check esatto, copia
  esatta; checksum before==after esatti, test bit vs riferimento
  scalare in `kernel_test.c`).
- **Dichiarato diverso da libm**: sigmoid/tanh/softmax non usano
  più `exp()`/`tanh()` libm. Bound misurato su griglie dense
  (`kernel_test.c`, vs libm): **expm ≤2 ulp** (0..740),
  **sigmoid ≤3 ulp**, **tanh ≤5 ulp** (max rel 6.4e-16; vicino a
  zero max rel 3.7e-16 da 2^-300 a 1). Dichiarato nel commento
  dell'header. `docs/ml.md` non è stato toccato (fuori scope):
  non prometteva bit libm, ma va aggiornato alla prossima
  occasione per dichiarare il bound anche lì.
- **Determinismo thread/SIMD preservato**: lo stesso polinomio,
  nello stesso ordine di operazioni FMA, a ogni livello —
  scalare `fma()` (correttamente arrotondata), clone scalare
  hardware-FMA, AVX2+FMA, AVX-512F+FMA — come già il matmul.
  `NOD3_SIMD` capa la larghezza vettoriale, non la forma del
  polinomio (il clone scalare-FMA gira comunque se la CPU ha FMA).
  Divisioni IEEE correttamente arrotondate a ogni livello.

## Test eseguiti

- `bench/kernel/kernel_test.c` (stub runtime, kernel interni
  diretti): accuratezza sopra; bit scalare == scalare-FMA ==
  AVX2 == AVX-512 per sigmoid/tanh su 100003 elementi con estremi
  (±0, ±1000, ±1e308, 1e-300); elementwise bit vs riferimento;
  overflow rilevato in testa/metà-vettore/coda per
  add/mul/scale/shift; trappola OR-esponenti non flaggata; scan
  inf/NaN; transpose forme dispari (37×53, 1×100, 100×1, 33×31…)
  vs riferimento; softmax righe somma 1, range estremo senza NaN;
  overflow via superficie pubblica = `non_finite_result`, input
  intatto. **ALL OK**, anche sotto ASan+UBSan
  (`-fsanitize=address,undefined`, `ASAN_OPTIONS=detect_leaks=0`:
  LeakSanitizer non gira sotto ptrace in questa VM, dichiarato;
  controlli address/UB attivi).
- **Regressione generale: 100/100** (`make test`, PASS).
- **Determinismo bench/julia**: `determinism.n3` (contiene tanh)
  in 18 config thread 1/2/4 × SIMD off/avx2/on × matmul
  simple/packed: **un solo hash** stdout
  (`f3b3d47878744c5a…`, 947813 byte) in tutte.
- **Leve integration con sanitizers**: 15 config thread×SIMD
  bit-identiche, clang AVX-512 bit-identico a GCC, taskset
  oversubscribed identico, e2e T=1/T=4 identico, ASan+UBSan e
  TSan puliti a T=4. **RESULT PASS**.

## Confine onesto

- add/mul puri 1t restano ~1.1–1.25× dietro numpy sui minimi
  (mediane pari sotto carico): è il pavimento streaming
  (24 MB traffico + allocazione fresca); AVX2 in micro-bench era
  pari/più veloce dell'AVX-512 a 1M su questa VM ma pari a 4M e
  256K, quindi il dispatch resta AVX-512 (scelta principled, non
  tarata su una taglia). Non-Temporal stores provati: più lenti
  qui e dannosi per il riuso, scartati.
- Multithread: minimi migliori del 1t ovunque, mediane pessime
  sotto loadavg ~4 (spawn per op + contesa); non è una misura
  pulita del default, serve una run a VM scarica per quello.
- Senza FMA hardware il percorso scalare `fma()` è corretto ma
  lento (chiamata libm per passo Horner, ~90 ms/1M sigmoid in
  micro-bench contro 10.5 libm exp): dichiarato nell'header,
  stesso confine del matmul. CPU AVX2 senza FMA ricadono lì.
- Softmax non è vettorizzata lungo la riga (expm scalare-FMA,
  ordine somma preservato): più veloce di libm exp ma non
  misurata qui come task; righe lunghe restano da vettorizzare
  se servirà, decidendo l'ordine di riduzione.
- MSVC/ARM/macOS non provati in questa sessione: intrinsics
  guardati da `N3G_ARR_SIMD_CLONES`, fallback scalare con
  `ldexp`, over-alloc portabile; la build clang su Linux è
  verificata bit-identica (leve integration).
- Dimensioni piccole/medie e overhead per chiamata non
  rimisurati: soglie parallelismo invariate.
