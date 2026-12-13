# Audit fresco D — ergonomia / sicurezza / strumenti (2026-12-13)

Base: head `e51ef03`, CI #48 verde. Ownership rispettata: solo
`tools/**`, `tests/audit-fresco/**`, `bench/audit-fresco/**` e questo
file. Nessun push, nessuna superficie di linguaggio nuova: solo
difetti veri trovati con probe ostili nuovi e corretti in modo isolato,
con test di regressione in `tests/audit-fresco/test_audit_fresco.py`
(43 check) e misure in `bench/audit-fresco/bench_audit_fresco.py`.

Metodo: probe prima/dopo su capability/intent/pkg/native/codegen/
parser, errori tipici LLM/umani, lint/fmt/repl/debugger/package tools.
Ogni riga sotto è un probe eseguito, non un'ipotesi.

## Difetti corretti (prima → dopo)

### Sicurezza / false verdi

1. **Proof cieco alle f-string** (`tools/nod3proof.py`).
   Prima: `capabilities; print(f"{read_text("x")}")` → proof `OK
   effects=0`; con root `file_read "data"` anche
   `f"{read_text("/etc/hostname")}"` passava. Gli effetti dentro
   l'interpolazione erano nascosti nel token stringa, in entrambi i
   lexer (emitter e verifier). Dopo: entrambi i lexer emettono i token
   dell'interpolazione (implementazioni indipendenti, come richiede
   l'invariante di separazione), la f-string solo-litterale si piega
   come un litterale, quella interpolata è dinamica. Effetti, path e
   host dentro `f"..."` sono ora visti e rifiutati se fuori regola.
2. **Capability `thread` assente in lint e proof.**
   Prima: `capabilities thread; try_thread_channel(1)` era rifiutato
   dal proof (`unknown capability`) pur essendo valido per il
   compilatore; il lint senza `--check` non segnalava `CAP001` per i
   `try_thread_*` e `CAP002` non copriva il legacy. Dopo: categoria
   `thread` in entrambe le tabelle del proof e del lint; `intent
   agent` + `thread` rifiutato dal proof come dal compilatore.
3. **Host intent `"*"` accettato dal proof.**
   Prima: `host "*"` provava OK, ma a runtime l'allowlist è a match
   esatto: `"*"` non è un wildcard, è un host che non matcha mai
   (verificato: connect a 127.0.0.1 rifiutato a compile-time). Dopo:
   il proof rifiuta host non hostname/IP (wildcard, scheme, porta,
   spazi) in emitter e verifier.
4. **Lint: iniezione via nome file nel wrapper di check**
   (`tools/nod3lint.py`). Prima: un modulo library chiamato
   `ok.n3"; fn _x(){return 0;} #evil.n3` con contenuto rotto veniva
   lintato come 0 findings: il nome iniettava dichiarazioni nel
   wrapper sintetico e il check girava su un altro file benigno.
   Dopo: il nome è escapato come stringa NOD3 nel wrapper; il file
   rotto produce il suo `CHECK`. Nomi con `\` e newline ora risolvono
   il file giusto invece di un errore di stringa del wrapper.
5. **Repair agent: commento trappola + azioni mancanti**
   (`tools/nod3_agent.py`). Prima: con `// capabilities;` in testa,
   il loop modificava il commento per 11 round e falliva;
   `remove_capability` e `add_capability_root` (emessi dal
   compilatore) erano `not_applicable`; il check girava in una temp
   dir rompendo gli import relativi; un host con `"` veniva
   interpolato nel sorgente riparato. Dopo: ricerca dichiarazioni
   con masking di commenti/stringhe (offset preservati), le due
   azioni implementate, check su copia sibling (import relativi
   ok), host validato hostname/IP, e rilevamento ciclo: agent+thread
   (remove→add→remove…) è riportato come `cycle_detected` in 2 round
   invece di 11 compilazioni a vuoto.
6. **FFI: iniezione e dichiarazioni non compilabili**
   (`tools/nod3ffi.py`). Prima: `--lib 'm"; print(1); //'` e
   `--prefix` analogo iniettavano codice nel file generato; un
   prototipo `int type(int x);` generava `native fn type(...)` che
   il compilatore rifiuta; prototipi duplicati in conflitto erano
   emessi entrambi; parametri duplicati (`int x, int x`) e parametro
   chiamato `graph` generavano dichiarazioni invalide; `int kr();`
   (lista parametri non specificata in C) diventava una dichiarazione
   a zero argomenti silenziosamente sbagliata; le definizioni
   `static inline` sparivano senza essere elencate; `--help` era
   "unknown option" e un header mancante era un traceback. Dopo:
   `--lib` validato come base name del compilatore, `--prefix` come
   identificatore; nomi riservati/duplicati in conflitto/K&R/`static
   inline` elencati come `skipped` con motivo; parametri duplicati
   rinominati; `--help` rc 0; errori IO puliti.
7. **Package: nomi/versioni/path di controllo**
   (`tools/nod3pkg.py`). Prima: nome `"evil\n"` valido (il `$` di
   Python matcha prima del newline finale), versione `"١.0.0"` con
   cifre Unicode valida e normalizzata in silenzio, dependency con
   newline valida, file con newline nel nome impacchettabile,
   collisione NFC/NFD (`café.n3` in due normalizzazioni = un file su
   macOS) accettata. Dopo: regex con `\Z` e cifre ASCII, caratteri
   di controllo rifiutati nei path, collisione normalizzazione
   rifiutata. Testo controllato dal registry (description,
   deprecation) è ripulito dai caratteri di controllo nell'output
   umano (niente escape terminale / righe forgiate).
8. **`gen` richiedeva un registry anche offline.** Prima:
   `nod3pkg gen schema.json --out DIR` senza dipendenze falliva con
   "--registry is required", contro la sua stessa documentazione.
   Dopo: registry opzionale per `gen` (gli errori definiti restano
   quando servono dipendenze/progetto/publish); nome funzione
   riservato (`type`) rifiutato subito e chiaramente; expect stringa
   Unicode emesso in UTF-8 invece di `\uXXXX` (non valido in NOD3).
9. **Canon: chiavi JSON duplicate e nome record**
   (`tools/nod3canon.py`). Prima: `{"a":1,"a":2}` hashava come
   `{"a":2}` in silenzio; un record con nome `"Abc\n"` decodificava
   (stesso buco `$`). Dopo: `duplicate_key` definito, regex `\Z`,
   `--help` rc 0.
10. **LSP: input malformato = crash** (`tools/nod3_lsp.py`). Prima:
    `Content-Length: abc`, messaggio non-dict, `didOpen` senza params
    e params lista uccidevano il server con traceback; una repair non
    applicabile produceva un edit con `newText: null`. Dopo: input
    malformato ignorato/chiusura pulita, cap 64 MiB sul
    Content-Length, niente edit nulli.
11. **Release verify** (`tools/nod3_release.py`): prima estraeva
    senza cap su entry duplicate (l'ultima sovrascrive), symlink o
    dimensione dichiarata (zip bomb), un `MANIFEST.json` invalido era
    un traceback, e una riga `SHA256SUMS` con `../` leggeva fuori dal
    prefix. Dopo: rifiuti definiti prima dell'estrazione, parse
    manifest come check, path sums validati. Documentato nel
    docstring che `verify` **esegue** codice del bundle: solo bundle
    fidati.
12. **Cache check** (`tools/nod3.py`): un entry symlink piantato in
    `.cache` veniva servito come OK senza controllare. Dopo: symlink
    rifiutato e contenuto validato contro la riga OK attesa per quel
    path esatto. Resta il confine dichiarato sotto.

### Ergonomia / correttezza strumenti

13. **Formatter rompeva codice valido** (`tools/nod3fmt.py`,
    `tools/nod3fmt.n3`, `tools/nod3tools_common.py`). Prima:
    `print(0x10)` → `print(0 x10)` (non compila più); `x += 2` →
    `x + = 2` (idem, trovato nel corpus: 4 file su 37 campionati
    puliti si rompevano); BOM UTF-8 (accettato dal compilatore)
    rifiutato; nel self-hosted, `f"v={m["k"]}"` veniva spezzata alla
    quote interna e riformattata in codice diverso. Dopo: letterali
    hex e operatori composti tokenizzati in tutti e tre gli scanner
    (Python, comune, e i due scanner di `nod3fmt.n3` incluso il
    percorso byte), BOM canonicalizzato via, scanner f-string
    brace-aware con stack di modi in `nod3fmt.n3`. Parità Python ↔
    self-hosted verificata a mano su hex/`+=`/BOM/f-string annidata.
14. **Lint CAP001 falso positivo su builtin shadowato.** Prima:
    `let read_text = fn(q){...}; read_text("x")` sotto
    `capabilities;` segnalava `CAP001 file_read` benché il
    compilatore lo accetti (chiamata locale). Dopo: binding
    let/var/parametri nello scope sopprimono la regola (precisione
    prima del recall, come dichiarato dal lint).
15. **Timeout non finiti**: `--timeout nan` in repl/dbg e
    `--wall-seconds nan` nell'agent passavano i controlli (`nan <= 0`
    è falso). Dopo: rifiutati/clampati come usage/quota minima.
16. **`nod3.py check --bogus x.n3`** diceva "unexpected 'x.n3'".
    Dopo: `unknown option '--bogus'`.
17. **Debugger**: programma che definisce `_nod3_show` dava
    "duplicate function" a una riga del prelude inesistente nel
    sorgente; ora errore chiaro prima di compilare, con i nomi in
    conflitto. Su programmi `intent agent` avvisa che i budget
    contano anche le print di strumentazione (un `output_bytes`
    stretto trippa sotto debugger: verificato).

## Probe che hanno tenuto (nessuna azione)

- Capability: alias di builtin (`let f = read_text`) è unknown
  variable; effetto transitivo via import rifiutato da compilatore,
  proof e lint; root sibling `data_evil/`, `data/../`, path assoluto
  → `capability_denied` a runtime e rifiuto proof del litterale;
  intent duplicato/negativo/enorme rifiutato con range; native via
  import rifiutato; lib `../evil` e symbol con iniezione rifiutati.
- Parser/errori LLM: nesting profondo errore definito con limite;
  ternario, apici singoli, `null`, `;` mancante, typo chiave mappa
  hanno repair azionabili; `let m:int = 7/2` compila (semantica del
  linguaggio, fuori ownership).
- Pkg: zip slip, path assoluto, entry duplicate in archivio rifiutati
  già prima; registry serve con allowlist e token già a posto.
- Canon: varint non minimali, chiavi non ordinate, float NaN/integrale,
  conteggi enormi, profondità: rifiuti definiti già prima.
- Serve: `--workers` fuori 1..64 rifiutato. Repl: rollback e
  capabilities in sessione corretti sui probe.

## Misure (bench/audit-fresco)

- Corpus repo: 501 file `.n3`, 2 rifiutati dal fmt (dialetto native
  legacy `std/core_math.n3`, `std/physics_kinematics.n3`, che il
  compilatore generale rifiuta a sua volta), 0 non idempotenti.
- Check-preservation campionata: 37 file puliti campionati, 0 rotti
  dal formatting dopo la correzione (4 prima).
- fmt corpus ~2,6 ms/file in processo; sintetico 2000 righe ~0,41 s
  mediano.

## Gate eseguiti

- `tests/audit-fresco/test_audit_fresco.py`: 43/43 PASS.
- `tests/leve_proof_integration.py`: 62 PASS, 0 FAIL.
- `tests/leve_canon.py`: PASS (8508 check, fuzz incluso).
- `bench/maturita/test_b2.py`: 60/60 (include byte-identità fmt su
  corpus di riferimento).
- `bench/audit-fresco/bench_audit_fresco.py --sample 40`: rc 0.
- Non completati in finestra: `bench/maturita2/test_e.py` e
  `tests/package_integration.py` (oltre 100 s sulla VM condivisa,
  nessun FAIL osservato nella parte eseguita) — da rieseguire in CI.

## Residui onesti (non corretti, fuori scope o dichiarati)

- **Dead fn / shadow nel proof e nel lint**: una fn mai chiamata che
  usa un effetto è accettata dal compilatore (reachability) ma
  rifiutata da proof e segnalata CAP001 dal lint; uno shadow di
  builtin è rifiutato dal proof ("aliasing outside subset"). È la
  direzione conservativa e dichiarata del subset, ma la divergenza
  compilatore↔strumenti resta: chi legge solo il lint vede un errore
  su codice che compila.
- **Proof subset**: `!`, `&&`, `||`, `?` sono fuori dal lexer del
  proof (rifiuto definito "outside subset"), anche se il linguaggio
  li ha. Allargare il subset è una decisione di superficie, non un
  fix isolato.
- **Debugger**: il marker `@@NOD3DBG@@` stampato dal programma
  confonde lo stream (limite già dichiarato); le watch expression
  sono codice dell'utente ed eseguono effetti a ogni hit (verificato
  `write_text` in watch, 3 esecuzioni) — sotto capabilities dichiarate
  il compilatore le governa, in legacy no.
- **Cache build/check**: la cache è fidata per costruzione (un entry
  regolare piantato con la riga OK giusta resta servito). Il fix
  copre symlink e contenuto incoerente; la fiducia nella directory
  cache resta un confine da dichiarare a chi ripristina cache da
  fonti non fidate in CI.
- **FFI**: `long`→`int` è corretto su LP64, sbagliato su Windows
  LLP64 (dove `long` è 32 bit): la mappatura è dichiarata in
  `docs/native.md`, ma lo strumento non avvisa per target. `uint64_t`
  →`int` perde il bit alto. Entrambi da decidere con la spec native,
  non da correggere in silenzio qui.
- **`gen`**: body/test dello schema sono codice NOD3 eseguito in
  verifica con accesso legacy: lo schema è codice per disegno, ma
  chi genera da schema altrui deve trattarlo come tale.
- **fmt.n3 `--docs`/fallback >1 MB**: BOM non gestito in quei
  percorsi (il percorso byte principale sì); delta dichiarato.
- **Agent repair**: `add_capability_root` radica a `"."` (stesso
  default di `add_capability`): l'autore deve restringere la root.
  `raise_budget`/`hint`/`move_path_under_root` restano riportati, non
  indovinati, come da disegno.
