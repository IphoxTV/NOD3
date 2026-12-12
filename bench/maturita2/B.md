# Blocco B maturità2 — tetto funzioni PE64 + tree-shaking

Audit di partenza (`bench/maturita/REPORT.md`, punto 8): tetto PE64
256 funzioni consumato dalla std (~216/353 nel gestionale), mai
curato. Entrambe le cure applicate: tetto alzato **e** tree-shaking.
Nessun push. Perimetro rispettato: solo emitter nativo/unified in
`src/` (frontend `nod3_general_frontend.h` solo letto), questo
report e `test_b.py`. Runtime header, std, tools, spec non toccati.

## Cure

1. **Tetto 256 → 1024 funzioni** (`N3IR31_MAX_FUNCTIONS` in
   `nod3_ir37_control_core.h`), allineato a `GP_MAXFUNC` di General:
   il tetto nativo non è più sotto quello General. A cascata:
   frame unwind `N75_MAX_FRAMES` 320 → 1088 (1024 fn + 24 thunk
   graph + GC + args + 4 thunk agent = 1054 worst case; metadata
   .pdata/.xdata resta sotto il budget 64 KiB), tabella nomi agent
   256 → 1024 slot (layout `.data` agent spostato di conseguenza,
   offset tutti simbolici), messaggi/help aggiornati. Il modulo IR
   è `calloc` su heap; ~100 KiB di address space per funzione,
   toccati solo per le funzioni parsate.
2. **Tree-shaking** (`n3ir37_tree_shake` in `nod3_ir36_c11_emit.h`),
   solo profili PE64 tagged (IR43/59/74/75/76/79/80), dopo il parse
   IR e prima di ottimizzazione/emissione. Raggiungibilità esatta a
   questo livello: unico ingresso `main`, unico riferimento diretto
   `I31_CALL`; le closure passano da `__fn_dispatch` generato che
   chiama direttamente ogni lambda/wrapper. Ordine originale
   preservato, target di chiamata e `main_index` rimappati, pool
   letterali compattato ai soli referenziati (`I35_LITERAL`).
   General/C11/JSON invariati byte a byte. Diagnostica:
   `NOD3_NO_TREE_SHAKE=1` disattiva (A/B), `NOD3_TREE_SHAKE_REPORT=1`
   stampa conteggi su stderr.

Blocchi reali incontrati compilando il gestionale in IR79, curati
nello stesso perimetro emitter (ognuno era un rifiuto preesistente
per programmi General validi):

3. **`main` che ritorna `any`/`nil`/`num`** rifiutato dal validate
   IR43 (esigeva `int`): il gestionale ha `fn main()` senza
   annotazione. Conversione exit-code identica a General: nil → 0,
   numero intero 0..255 → codice, altro (bool/str/list/map/record/fn
   sono pattern NaN non finiti) → exit 2.
4. **Frame > 240 byte** (>24 locali; `esegui_autotest` ne ha 36):
   `UWOP_SET_FPREG` codifica l'offset in un nibble (max 240).
   Prologo a allocazione spezzata per frame 241..560: 5 push,
   `sub rsp,240`, `lea rbp,[rsp+240]`, `sub rsp,frame-240`; record
   UNWIND_INFO da 24 byte (10 slot) invece di 20. RBP, offset
   locali/parametri, bound GC ed epilogo identici alla forma
   piccola. Simulazione unwind strutturale nel test.
5. **Fallthrough `while(true){...return...}`** rifiutato dal
   verificatore auto-GC IR59: è la forma di std json/csv/regex.
   La profondità stack alla label di uscita è verificata come le
   altre; la trap di fallthrough dell'emitter (reset RSP da RBP,
   ExitProcess 2) è esattamente il "missing return" exit 2 di
   General. Gli altri profili tagged lo accettavano già.
6. **`var x = nil` senza annotazione** inferito `nil` dall'IR
   tipizzato, poi ogni riassegnazione era mismatch: è il pattern
   placeholder dinamico di General e del desugaring `for i, x in`
   (`var __k=nil; __k=keys(s)`). Ora inferisce `any`; annotazione
   esplicita `:nil` resta `nil`.
7. **Buffer emitter**: codice 1 MiB → 4 MiB (`N_CODE`, solo IR43),
   fixup/check e tabelle patch 32768 → 65536 (`N_FIX`,
   `N43_PATCH_CAP`). Il gestionale shakato emette 2,66 MB di
   `.text` e più di 32768 runtime-check.

## Numeri misurati

Gestionale attuale (evoluto durante il blocco per il lavoro
parallelo su idiom/moduli: 432 funzioni totali; alla prima misura,
prima della riscrittura, 356 → 319):

| misura | prima | dopo |
|---|---|---|
| funzioni gestionale IR79 | rifiuto (>256) | 432 → **371** shakate |
| letterali | — | 1712 → 1641 |
| exe IR79 | — | **2.712.064 B** shake, 3.052.032 B no-shake (−11%) |
| tempo compile IR79 (mediana 5, CPU condivisa) | — | 1,29 s shake, 1,33 s no-shake |
| `.text` / `.data` / `.pdata` / `.xdata` | — | 2.660.978 / 35.440 / 4.704 / 7.824 B |

Tree-shaking su programma piccolo che importa text/list/sort/json
e usa solo `trim`: funzioni **54 → 3**, letterali 156 → 5, exe
410.112 → **12.800 B**. Anche il profilo legacy IR43 (tetto 16)
ora accetta quel programma dopo lo shaking (3 funzioni): è la
semantica attesa del tree-shaking, dichiarata.

Confine tetto: catena di 1024 funzioni raggiungibili compila
(exe 499.712 B, ~1 s), 1025 rifiutata dal frontend
(`GP_MAXFUNC`, stesso bound).

## Verifica

`PYTHONNOUSERSITE=0 python3 -u bench/maturita2/test_b.py` →
**ALL PASS (76 check)**, di cui:

- probe emulatore Unicorn esistente (`tests/superare2_pe64_agent_
  integration.py`, hook ristretto alla pagina stub in test_b:
  semantica identica, ordini di grandezza più veloce): main
  int/num/nil/any (+str/bool/300 → exit 2), catena 400 e confine
  1024/1025, frame 40 locali + simulazione unwind da .pdata/.xdata,
  while(true), missing-return exit 2, shaking std con A/B
  dimensione, closure con lambda in funzione morta, programma
  agent piccolo;
- **gestionale IR79 in emulatore vs General**, 12 scenari
  (aiuto, autotest, importa, report, elenco, ordini, fattura,
  evadi --simula, valida, stats, export, comando sconosciuto):
  stdout, exit code e file prodotti **identici byte a byte** in
  tutti. Nessun builtin pack usato (https/sqlite/gfx/ml assenti
  dal gestionale): nessuna divergenza pack da dichiarare.

Regressioni:

- unified stub build + ASan/UBSan (`test_b.py --skip-gestionale
  --asan`): PASS, inclusa emissione gestionale e catena 400 sotto
  sanitizer;
- fuzz parser: 600 casi, 0 crash/timeout;
- parità General: **68/69** — `std_db` fallisce in cc con
  `-Werror=array-bounds` dentro `include/nod3_general_runtime.h`
  (modificato dal blocco parallelo durante la run; fuori dal
  perimetro B, il lato General non passa dal mio codice). Nativo
  SKIPPED su Linux come da harness, non PASS;
- integrazione agent emulatore: fallisce `ops_budget_stderr`
  perché General ora stampa la traccia con `(file:linea)` (blocco
  A) e la traccia PE64 ha solo i nomi funzione. Integrazione
  cross-blocco da chiudere dal genitore: o la traccia PE guadagna
  le posizioni, o il confronto dichiara la divergenza.

## Residuo onesto

- **Evidenza emulatore, non Windows vero.** In particolare il
  record unwind a allocazione spezzata è provato da simulazione
  strutturale, non da `RtlVirtualUnwind` reale: la verifica
  Windows resta dovuta (come già per tutto l'unwind sperimentale).
- Shaking conservativo sulle closure: una lambda creata in una
  funzione morta resta viva finché un indirect call tiene vivo
  `__fn_dispatch` (che chiama ogni callable). Corretto, non
  minimale: potare i rami morti del dispatch è lavoro futuro.
- Tipi record non shakati (bound `GP_MAXTYPE`, 2 slot letterali
  ciascuno); pool letterali ancora cappato a 2048 slot totali
  (gestionale 1641 dopo shaking: programmi più grandi lo
  colpiranno), ops/funzione 4096, locali 64, label 512 invariati.
- Nuovi tetti dichiarati: codice 4 MiB, fixup/patch 65536. Un
  programma al tetto 1024 funzioni con corpi grandi li colpisce
  prima del tetto funzioni: fail-closed con messaggio, non
  troncamento.
- Exe gestionale 2,7 MB: dominato da `.text` (2,66 MB, ~7,2 KB
  per funzione) — verbosità del codegen tagged con check, non
  del tetto. Ridurlo è ottimizzazione emitter separata.
- RSS compiler sul gestionale ~525 MiB di picco figlio misurato
  sotto contesa: dominato dai token frontend preesistenti; il
  modulo IR a 1024 funzioni aggiunge address space toccato solo
  per le funzioni parsate (~45 MB a 432 funzioni).
- Inferenza tipi IR ancora più stretta di General fuori dal caso
  nil (`var y = 1; y = "s"` rifiutato in IR79, valido in
  General): divergenza preesistente del subset tipizzato, non
  toccata.
