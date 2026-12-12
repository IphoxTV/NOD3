# Maturita2 — report finale (2026-12-12, locale, nessun push)

Cinque blocchi (A runtime, B PE64, C token/idiom, D
capability/typo, E tools; dettaglio in `A.md`–`E.md`) più
integrazione cross-blocco. Per ognuno dei 7 punti originari:
attrito → cura → misura → residuo onesto.

## 1. Trace errori file:linea

- **Attrito**: errore runtime senza posizione; debug alla cieca.
- **Cura** (A): frame con file+linea, trace max 12 frame +
  `... (N frames total)`, anche import multi-modulo. Cross:
  runtime freestanding allineato (`n3g_enter_at/tick_at` ecc. in
  `include/nod3_freestanding_runtime.h`, verificato: exit 2,
  trace con file:linea); test stderr esatto aggiornati
  (`superare2_int64_integration` 41/41).
- **Misura**: 25/25 probe errore con file:linea corretti
  (`test_a`).
- **Residuo dichiarato**: PE64 stampa solo nomi funzione
  (l'IR non registra il file per funzione; stderr è fuori dal
  contratto di parità in `TARGETS.md`). Integrazione agent
  `ops_budget_stderr`: messaggio/nomi/ordine/exit/stdout/audit/
  file identici, posizioni normalizzate nel test con motivo
  scritto (`superare2_pe64_agent_integration` 116 PASS,
  `docs/agent.md` aggiornato). Non è byte-identical: è dichiarato.

## 2. Stringhe con lunghezza, mappe hash, parse_json/csv

- **Attrito**: `len(str)` e lookup mappa lineari; parse_json
  1,49 MB ~578 ms e peggiorato (+16,6%) dopo il blocco A perché
  `std/json.n3` lavorava a chunk per-carattere.
- **Cura** (A): lunghezza memorizzata (len O(1) entrambi i
  target), hash lazy + cache letterali, mappe hash da 16 entry.
  Cross: `std/json.n3` e `std/csv.n3` riscritti de-chunk
  (invariante cur-char, una slice 1-char per byte, classificazione
  via tabella `contains`, `obj[key]=val`, to_json/to_csv
  analoghi), semantica/error code/depth/algoritmo numeri
  identici. Tick/cache runtime fuori perimetro std: non toccati.
- **Misura** (stesso harness, CPU mediana, run interlacciati
  prima/dopo, 2026-12-12):
  - JSON sintetico 1.490.048 B: **653 → 463 ms CPU/parse
    (−29%)**; Python `json.loads` stesso file **9,7 ms**
    → residuo **~48x Python**.
  - CSV `grande_prodotti` 389.420 B: **120 → 106 ms/parse
    (−12%)**; Python `csv` **5,6 ms** → ~19x.
  - Differenziale nuovo `test_cross.py`: **708 casi PASS**
    (400 JSON validi random vs oracolo Python canonico,
    duplicati/escape/surrogati/numeri edge/depth 64 ok-65
    too_deep/stringa 100k/oggetto 5000 chiavi, ~60 errori JSON
    incl. control raw e byte non supportati, 200 CSV random vs
    Python csv + edge/errori). Bug trovato dal differenziale e
    corretto: EOF in stringa non terminata loopava
    (`contains(tab,"")` è true).
- **Residuo onesto**: il collo è strutturale std-only: una slice
  allocata per byte + GC ≈ metà del tempo (diagnosi: GC spento
  solo per misura dimezza circa). Avvicinare Python richiede
  lavoro runtime fuori perimetro: cache singleton slice 1-char
  ASCII, primitiva byte nativa, o interning letterali frontend.
  Split-tokenizer scartato: la validazione byte-non-supportati
  non è esprimibile in bulk senza rischio semantico.

## 3. Tetto PE64 256 → 1024 + tree-shaking

- **Attrito**: gestionale 432 fn > tetto 256: PE64 inutilizzabile
  su programmi veri con std importata.
- **Cura** (B): tetto 1024 (`N3IR31_MAX_FUNCTIONS`), tree-shaking
  profili tagged (solo raggiungibili da main, letterali
  compattati). Cross: `TARGETS.md` allineato (1024, code buffer
  4 MiB, fixup/patch 65536, frame unwind ≤560 split-alloc,
  closure ceiling 1024), consistency checker aggiornato.
- **Misura**: gestionale IR79 432 → **371 fn**, exe 2,71 MB,
  12 scenari emulatore identici a General (`test_b` 76 check).
- **Residuo**: evidenza emulatore Unicorn, **non Windows vero**;
  closure dispatch conservativo (lambda morte restano
  raggiungibili); pool letterali 2048; simulazione unwind
  strutturale, non verificata su Windows.

## 4. Token: idiom/result, sugar

- **Attrito**: gestionale 21.988 token vs Python 18.299 (+20,2%);
  boilerplate result/sort/lookup scritto a mano ovunque.
- **Cura** (C): idiom 39 → 52 fn (`ok_map/ok_then/err_prefix/
  first_err/all_ok`, `extend_list/find_by/index_by/sort_with/
  cmp_num/cmp_str/sorted_keys/sum_field`, `sort_by` num-or-str);
  sugar `a[i]=v`, `for i,x` / `for k,v` documentati in spec.
- **Misura** (rimisura cross, `bench/maturita/misura.py`):
  **40/40 scenari output identico a Python, 0 differenze, file
  identici**; token NOD3 **19.860** vs Python **18.299 (+8,5%)**,
  righe 1.878 < 1.970, funzioni check 429 (20 moduli).
- **Residuo**: +8,5% token resta; chiuderlo richiede altre cure
  sintattiche, non dichiarate fatte.

## 5. Capability: raggiungibilità + root ancorata

- **Attrito**: import morto forzava capability; root `./data`
  relativa alla cwd (fragile, aggirabile cambiando cwd).
- **Cura** (D): enforcement per raggiungibilità da main; root
  `./data` ancorata alla srcdir a compile-time; PE64
  **fail-closed** sulle root ancorate (divergenza dichiarata in
  spec/TARGETS/docs).
- **Misura**: `test_d` 44/44; 0 nuovi fail su 344 file .n3.
- **Residuo**: PE64 non supporta root ancorate (rifiuta, non
  degrada in silenzio); root check PE64 lessicale (no symlink).

## 6. Typo chiave near-miss

- **Attrito**: `m["nomee"]` su mappa chiusa = nil silenzioso.
- **Cura** (D): near-miss su mappe staticamente chiuse = errore
  compile-time; probe dinamica con `has()`.
- **Misura**: in `test_d` 44/44, 0 falsi positivi sul corpus.
- **Residuo**: solo mappe staticamente chiuse; mappe dinamiche
  restano runtime (dichiarato in spec).

## 7. Tools: lint / REPL / debugger + census std

- **Attrito**: nessun lint/REPL/debugger; census std 153 finding.
- **Cura** (E): `tools/nod3lint.py`, `nod3repl.py`, `nod3dbg.py`,
  `docs/tools-maturita.md`. Cross sul census (riprodotto 152
  dopo de-chunk):
  - **QUA001 ritirata** (61 finding): `len(str)` è O(1) su
    entrambi i target dopo il blocco A — regola falsa, rimossa
    da lint/docs/test.
  - UNU001 x4 corretti; QUA002 veri corretti (`exact_make`,
    `format_grouped`, kit `template_render` riscritto a indice;
    nota: template che finisce `{{` prima crash OOB runtime,
    ora errore definito `invalid_template` — cambio dichiarato).
  - QUA003 veri input-sized convertiti a parts+join (web
    escape/template/url-decode/b64, db escape/unescape/save,
    base64/hex/url encode, kit hex/ini, regex_replace, idiom
    words, pad_left/right).
- **Misura**: lint std **153 → 28 finding** (QUA003 25, QUA002 2,
  UNU001 1; 2 sono fixture `parity_*_case.n3`, quindi 26 nella
  std di libreria). `test_e` 32/32.
- **Residuo accettato con motivo** (26 libreria): bounded per
  costruzione — bytes `string_of_bytes` path <32 (join ≥32
  esiste), cli help (numero opzioni), data SQL builder (spec
  query, non dati), hash 8 word fissi, http body cap
  256/294 KiB a chunk 8 KiB, task names, web b64 padding ≤3,
  web header names, web ws header ≤10 B; QUA002 web x2 falsi
  (slice-coda eseguita una volta). REPL ~1,5 s/eval e debugger
  record/replay ~9-10x overhead: dichiarati, non nascosti.

## Spec/docs (cross)

`LLM_SPEC.md` **14.662 → 14.631 byte (−31)**, `LLM_SPEC_CORE.md`
**5.076 → 5.076 (invariato)**, builtin invariati: aggiunte righe
per `a[i]=v`, `for i,x/k,v`, verbi idiom/result nuovi, trace
file:linea, capability raggiungibilità + root ancorata +
divergenza PE64 fail-closed, typo chiave, `memory_used`
cambiato, PE64 1024 tree-shaken, len O(1)/mappe hash; tagliati
commenti altrove per difendere i byte. `TARGETS.md`,
`COVERAGE.md`, `ROADMAP.md`, `docs/agent.md` allineati.
Consistency PASS.

## Bug trovato dai gate (cross)

`tools/nod3proof.py` contava le stringhe letterali `"{"`/`"}"`/
`"("` come struttura (confronto su `val` senza `kind`): il nuovo
`std/json.n3` (confronto `c == "{"` senza `"}"` corrispondente)
rompeva `leve_proof`. Causa corretta alla radice in tutti i siti
di conteggio struttura (emit + verify, ~25 siti): ora richiede
`kind == "pun"`. Era anche un rischio di solidità: una stringa
`"{"` poteva falsare il conteggio. Rerun: **62 PASS, 0 FAIL**.

## Gate finali (2026-12-12, macchina condivisa)

| Gate | Esito |
|---|---|
| Build GCC + Clang `-Wall -Wextra -Werror` | OK entrambi |
| Regressione General GCC | 90/90 |
| Regressione General Clang | 90/90 |
| Parità General | 69/69 (native IR79 SKIPPED su Linux, non PASS) |
| Consistency | PASS |
| Fuzz parser 600 + extended | 0 crash/timeout, errori definiti |
| test_a / test_b / test_c / test_d / test_e | OK / 76 / 16 / 44 / 32 |
| test_cross (nuovo) | 708 differenziali PASS |
| agent / pe64_agent / package | 12/12 / 116 / 39/39 |
| web | 46/47 sotto carico gate (timeout server), **rerun 47/47** |
| idee | 15/15 |
| leve parallel/proof/uncertain/locality/canon | PASS / 62 (dopo fix proof) / 8/8 / 10/10 / PASS 8508 |
| maturità b1–b4 | OK / 60 / 27 / 15 |
| int64 / mobile-embedded | 41/41 / 20 PASS + 2 SKIP dichiarati |
| Benchmark loop10M / fib25 (N da argv) | CPU mediana 6,9 ms / 1,8 ms, output corretti |
| Gestionale misura.py | 40/40 identici, 19.860 vs 18.299 token |

Nessun push. Residui principali per decisione: primitiva byte/
slice-singleton runtime per JSON, Windows vero per PE64, trace
PE64 con file:linea, REPL/debugger più leggeri.
