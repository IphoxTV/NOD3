# Kernel2 — matmul verso BLAS tuned + pool executor (Blocco C)

Intervento su `include/nod3_pack_array.h` SOLO nelle regioni
kernel/executor esistenti (commento contratto, executor
`n3g_arr_run`, pack A/B, microkernel 512/256, compute block,
allocazione scratch), `docs/leve-parallel.md`, questa cartella
`bench/kernel2/`, e 2 stub in `bench/kernel/kernel_test.c`
(`n3g_map_cap`/`n3g_list_cap`, richiesti dalla sezione plan del
Blocco A per compilare il test diretto). NON toccati:
`std/plan.n3`, `src/nod3_general_frontend.h`, sezione plan in coda
all'header. Nessun push, niente GitHub/Action.

Riproducibile (serve una copia dell'header pre-Blocco-C,
md5 `e40cd82bc339070cd21263b2093e1c55`):

```
python3 bench/kernel2/run.py --before-header <header-before.h> --rounds 5
gcc -O2 -std=c11 -Wall -Wextra -DHDRFILE='"../../include/nod3_pack_array.h"' \
    -o /tmp/k2test bench/kernel2/test.c -lm -lpthread && /tmp/k2test
```

## Ambiente e metodo

CPU AMD EPYC 9D25, 4 CPU online, AVX-512F+FMA. **BLAS locale ora
tuned**: `/etc/alternatives/libblas.so.3` ->
`openblas-pthread/libblas.so.3` (OpenBLAS 0.3.26 pthread),
verificato con readlink in `run.py`; numpy 1.26.4 usa la stessa.
Non è più la reference netlib di `bench/numerico`.
Dati `A[i]=(i%97)/97`, `B=A*0.5+0.25`. Contendenti interleaved,
ordine ruotato/invertito per round, min-of-min / median-of-medians.
Asimmetria dichiarata: `blas` riusa il buffer output e non alloca;
nod3 include allocazione scratch packed nel tempo; `addop` include
alloc+free output fresco (semantica numpy), numpy idem.
Checksum: before==after bit-identici come stampati (add e matmul),
BLAS/numpy entro 1e-9 relativo (ordine riduzione diverso).
**Contesa VM pesante** (blocchi paralleli attivi): loadavg 5.7-9.4
durante le run. I minimi sono la lettura confrontabile, le mediane
misurano il comportamento sotto carico (dove il pool deve vincere).

## Risultati (ms, min-of-min / median-of-medians)

Matmul, 5 round, loadavg start ~5.7:

| task | before_1t | after_1t | before_4t | after_4t | blas_1t | blas_4t | numpy_1t | numpy_4t | c_o2 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| mm_256 | 1.197/3.923 | **0.717/0.868** | 1.527/4.886 | 0.790/1.218 | 0.737/0.777 | 0.780/11.038 | 0.756/0.840 | 3.515/12.104 | 9.940/72.158 |
| mm_512 | 8.268/78.037 | **5.952/15.146** | 10.965/17.237 | 5.997/12.062 | 8.931/26.525 | 10.992/19.238 | 6.030/21.746 | 11.679/26.993 | 205.998/518.548 |
| mm_1000 | 130.736/388.363 | 125.151/330.674 | 103.434/184.887 | 98.883/177.439 | **98.344/290.867** | **95.996/129.587** | 113.734/280.664 | 105.231/147.401 | 2037.887/2603.211 |

Add 1M via executor, 7 round, loadavg 7.7-9.4:

| task | before_1t | after_1t | before_4t | after_4t | numpy_1t | numpy_4t |
|---|---:|---:|---:|---:|---:|---:|
| addop_1m | 0.452/0.593 | 0.476/0.622 | 0.384/2.294 | 0.521/**0.931** | 0.427/0.573 | 0.426/0.600 |

Lettura sui minimi:

- **mm_256 1t: 1.67x** (1.197->0.717), davanti a OpenBLAS 1t
  (0.737) e numpy_1t (0.756) in questa run.
- **mm_512 1t: 1.39x** (8.268->5.952, ~45 GFLOPS), pari/davanti
  numpy_1t (6.030); il min blas_1t qui (8.931) è sotto contesa
  (in run precedenti scariche OpenBLAS 512 1t min 6.35 ms,
  ~42 GFLOPS: siamo pari, non davanti in modo stabile).
- **mm_1000 1t: 125.2 vs blas_1t 98.3 = 1.27x dietro** (era ~1.4x
  osservato); 4t: 98.9 vs blas_4t 96.0, quasi pari sui minimi,
  mediana dietro (177 vs 130) sotto contesa CPU (cap condiviso
  1.5 CPU: il scaling thread è limitato dall'ambiente, non solo
  dal kernel).
- **addop 4t mediana: 2.294 -> 0.931 ms (2.5x)** sotto carico:
  è il pool (niente spawn per op). Minimo 4t peggiore in questa
  run contesa (0.521 vs 0.384): wake condvar + contesa, dichiarato.
  1t invariato entro rumore; gap add vs numpy (~1.1x sui minimi)
  resta pavimento streaming+allocazione, vedi sotto.

## Attribuzione — cosa costava, cosa è cambiato

1. **Scratch matmul: due malloc multi-MB per op.** `pa`/`pb`
   separati = due cicli mmap/page-fault/free e allineamento 16B
   per gli stream packed. Ora **una allocazione unica 64B-allineata**
   per entrambi i pannelli. Da sola, in misura isolata interleaved:
   mm_512 1t min 8.0 -> 5.8 ms. (Cache scratch TLS riusata provata:
   pari o peggiore, e trattiene fino a 16 MiB: scartata.)
2. **Loop order compute: pannelli outermost.** Prima ogni tile
   (t,u) streamava tutti i pannelli k in sequenza: pannello B
   (kc x nc = 256 KiB) ristreemato per ogni tile-riga, A per ogni
   tile-colonna. Ora il compute block itera `pc` fuori, tile dentro:
   pannelli A (mc x kc) e B (kc x nc) restano caldi in L2 sulla
   griglia tile; gli accumulatori ricaricano da C tra pannelli
   (beta). La catena fma per elemento è identica, k ascendente,
   store/load esatto: **bit invariati** (hash determinismo stesso
   di prima, sotto).
3. **Check finitezza matmul fuso in epilogo.** Via la scan separata
   del tile: il microkernel testa gli accumulatori in registro
   (`!(|acc| <= DBL_MAX)`, cattura anche nan da inf + -inf; lane
   paddate accumulano fma(0,0,0)=0, mai falsi positivi).
4. **Pack**: A con row-pointer hoisted (via branch+moltiplicazione
   per elemento), B con `memcpy` (con clamp `valid>=0`: i tile
   oltre bordo hanno valid negativo, il loop scalare originale lo
   tollerava, memcpy no — bug trovato da ASan nel test nuovo e
   corretto prima della consegna).
5. **Pool executor persistente** al posto di spawn-per-op:
   spawn 3 worker misurati 63-93 us, wake pool 16-30 us (noop
   16 blocchi). Worker lazy, parcheggiati su condvar (niente spin:
   provato, sotto cap CPU condiviso lo spin compete col caller e
   perde), stack 256 KiB, partecipazione per slot con check-in
   esatto per generazione, run serializzate da mutex (le work
   function del pack sono foglie, mai rientrano), handler
   `pthread_atfork` che resetta il pool nel figlio (spawn processi
   via fork+exec non aspetta worker inesistenti). Beneficia anche
   la sezione plan del Blocco A, che usa `n3g_arr_run`.
   Contratto aggiornato in header e `docs/leve-parallel.md`:
   i thread ora **sopravvivono** alla chiamata, parcheggiati.
6. **Elementwise add: nessun kernel win rimasto.** Micro-varianti
   misurate: check fuso gratis (nocheck pari), unroll x8 peggiore
   (0.61 vs 0.47), prefetch neutro, max-accum peggiore, AVX2 pari.
   Il gap ~1.1x vs numpy è banda+allocazione fresca. Il residuo
   vero erano le mediane parallele = spawn, chiuso dal pool.

Blocking KC/TM/TN ritestato via `-D` (64/128/256, 8/16/32):
default 128/16/16 resta; config grandi (256/32/32) migliori a
1000 in una run ma peggiori a 512 e con meno blocchi per i thread:
non tarato su una taglia.

## Determinismo e semantica

Bit-identici a prima: matmul packed (stessa catena fma), add e
tutto il resto (executor cambia solo chi calcola i blocchi).
Verifiche: checksum before==after esatti in bench; `test.c`
packed==simple bit a bit su 12 forme (bordi mr/nr/kc/mc/nc,
skinny, 512^3) a thread 1/2/3/4 x SIMD off/avx2/on; overflow
inf-inf=nan flaggato, finito 1e300 no; caller concorrenti sul pool
(4 thread x 20 run add) corretti; fork dopo creazione pool: il
figlio completa la run. **Determinismo 18 config** (thread 1/2/4
x SIMD off/avx2/on x matmul simple/packed): un solo hash stdout
`f3b3d47878744c5a...`, **identico a quello pre-Blocco-C** riportato
in bench/kernel. Nessun confine nuovo dichiarato: la semantica
non-finite resta `non_finite_result`, invariata.

## Gate eseguiti

- `tests/numeric_integration.py`: **165/165**.
- Determinismo 18 config: 1 hash, uguale a prima.
- `make test` (general regression): **100/100 PASS**.
- `bench/kernel/kernel_test.c`: ALL OK, anche ASan+UBSan.
- `bench/kernel2/test.c`: ALL OK thread/SIMD sopra; ASan+UBSan
  pulito; TSan pulito via `setarch -R` (senza, TSan in questa VM
  muore su "unexpected memory mapping" anche su binari esistenti:
  `leve_parallel_integration.py --sanitizers` fallisce allo stesso
  modo sul suo binario TSan, ASan passa; dichiarato, non è il pool).
  Fork-test saltato sotto TSan (thread dopo fork multi-thread non
  supportati dal sanitizer).

## Leve generali (audit non-math)

- **Pool riusabile da web/task**: implementato nel pack, non
  generalizzato. `include/nod3_pack_thread.h` e il runtime hanno
  già i loro thread; un pool unico runtime-wide è territorio
  frontend/runtime (Blocco B): nominato, non fatto. Il pool pack è
  già riusato da plan (Blocco A) via `n3g_arr_run`.
- **Allocazioni**: scratch matmul unica allineata (fatto);
  output elementwise fresco per semantica immutabile (come numpy);
  cache scratch trattenuta scartata per RSS/budget. Restano
  malloc per-op in join_lookup/partials (fuori dai kernel caldi
  misurati qui): nominati.
- **Threshold parallelismo**: invariati; col pool il costo fisso
  per op scende da ~70 a ~25 us, soglie più basse per op medie
  diventano plausibili ma vanno misurate a VM scarica: nominato.

## Confine onesto

- mm_1000 1t resta ~1.27x dietro OpenBLAS 1t sui minimi contesi;
  a 512 siamo pari. Il microkernel 8x16 (16 FMA, 10 load/k) non è
  stato sostituito da forme 6x24/10x16 (rapporto load/FMA migliore
  sulla carta): prossima leva se serve, con misura dedicata.
- Scaling 4t limitato da cap CPU condiviso (1.5) + contesa altri
  blocchi: mediane 4t non sono una misura pulita del default.
- Pool: run serializzate (caller concorrenti sul pack si accodano;
  prima l'executor era rientrante ma tabella/handle già non erano
  thread-safe per allocazioni concorrenti). Thread parcheggiati
  restano vivi fino a exit: stack VA 256 KiB x worker, zero CPU.
- MSVC/ARM/macOS: pool solo Linux/pthread come prima
  (`N3G_ARR_PARALLEL`), altrove sequenziale identico; kernel
  invariati in forma, beta-load guardato dagli stessi clone.
