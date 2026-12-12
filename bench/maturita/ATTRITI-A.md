# Attriti A — programma vero multi-modulo (audit maturità NOD3)

Data: 2026-12-12. Metodo: programma scritto da utente esterno usando solo
`LLM_SPEC.md`, `BUILDING.md`, `std/README.md` e `docs/idee.md` (per
`schema_validate`); sorgenti `src/`, `include/`, `std/*.n3` mai letti né
modificati. Nessun push. Programma: gestionale magazzino/ordini in
`bench/maturita/` (CLI 14 comandi, importa CSV prodotti + JSON
clienti/ordini, validazione schema+referenziale, report/elenco/fattura
con IVA e sconto, evasione con controllo scorte/credito e movimenti,
riordino per fornitore, statistiche ABC/mese/top clienti, export CSV,
persistenza JSON atomica, autotest 72 asserzioni). Gemello Python con
stessa architettura e stesso comportamento in `bench/maturita/python/`.

## Numeri (misura.py, risultati/misure.json)

| Misura | NOD3 | Python | Rapporto |
|---|---:|---:|---:|
| File sorgente | 7 | 7 | — |
| Righe totali | 2.163 | 1.970 | +9,8% |
| Righe di codice (no vuote/commenti) | 1.959 | 1.669 | +17,4% |
| Byte sorgente | 71.525 | 71.506 | ~pari |
| Token stimati (regex `\w+\|[^\w\s]`) | 21.988 | 18.299 | +20,2% |
| Funzioni definite | 137 | 137 | pari |
| Check/byte-compile | 0,63 s | 0,075 s | 8× |
| Build completo | 19,0 s (C generato 934.431 byte, exe 738.856) | — | — |
| 33 scenari piccoli (totale) | 0,50 s | 2,62 s | NOD3 5,3× più veloce |
| `report` ×20 (stato piccolo) | 0,23 s | 1,60 s | NOD3 6,9× più veloce |
| 7 scenari medi 1.500 prod./150 cli./800 ord. | 56,5 s | 0,94 s | NOD3 60× più lento |
| `valida` grande 5.000/500/3.000 (stato 1,49 MB) | 162,6 s | 0,31 s | NOD3 530× più lento |
| `parse_json` solo, 1,49 MB | 169,7 s | 0,067 s | ~2.500× |
| `parse_csv` solo, 389 KB / 5.001 righe | 8,5 s | 0,063 s | ~135× |

Verifica: **40/40 scenari** (33 piccoli + 7 medi, inclusi errori,
importazione invalida, evasioni rifiutate) con stdout byte-identico e
stesso codice di uscita; file prodotti (`stato.json`, `export.csv`,
`autotest_stato.json`, `stato_medio.json`) identici per sha256.
Anche `valida` sul dataset grande: output identico (2.085 righe).

Nota onestà sul confronto righe: il Python è stato scritto a specchio
(stessa convenzione result-map, stesse conversioni manuali) per garantire
output identico; un Python idiomatico con eccezioni/`asdict`/
comprehension sarebbe più corto, quindi +17% righe di codice è un
**limite inferiore** del divario reale, non una stima centrale.

## Attriti ordinati per gravità

### P1 — bloccanti per un programma vero

1. **`parse_json` è quadratico e rende inutilizzabile la persistenza
   JSON oltre poche centinaia di KB.** 422 KB di stato = ~8,5 s a ogni
   comando che carica lo stato; 1,49 MB = 162–170 s. Lo scaling è
   coerente con O(n²) ((422/1494)² × 170 ≈ 13,6 s, misurato 8,5 s).
   Workaround adottato: nessuno possibile lato utente se lo stato è JSON
   via std; il programma è corretto ma a scala reale (5.000 prodotti)
   ogni invocazione CLI costa minuti. È l'attrito dominante dell'audit:
   senza un parser JSON nativo/lineare, "gestionale vero" non regge.
   Anche `parse_csv` è lento (389 KB in 8,5 s) ma un ordine di grandezza
   meno grave.
2. **Dedup degli import sensibile alla profondità della cartella.**
   Entry in `bench/maturita/` che importa `cli` (std) mentre i moduli in
   `bench/maturita/moduli/` importano `csv`/`json` →
   `ERROR bench/maturita/std/bytes.n3:24:1: duplicate function, graph or
   record type near '('`. Il messaggio indica un file inesistente
   (`bench/maturita/std/bytes.n3`) e non la causa. Workaround trovato
   per bisezione: spostare `import cli;` dentro `moduli/util.n3`, così
   tutti gli import std partono dalla stessa profondità. Un utente
   esterno senza bisezione resta bloccato su un errore incomprensibile.
3. **Il tetto PE64 (256 funzioni) è già superato dalla sola std.**
   Il programma compila General con 353 funzioni/19 moduli, di cui 137
   nostre: la std importata (text/list/sort/format/datetime/cli/regex/
   schema/csv/json/test) ne consuma ~216. Sul backend nativo resterebbero
   ~40 funzioni per l'utente: un programma multi-modulo realistico è
   General-only di fatto, senza che spec/README lo dicano in questi
   termini (il README avvisa solo che importare "diversi moduli" di
   solito rientra). Non verificabile su Linux (PE64 è Windows-only),
   dedotto dai tetti dichiarati in `LLM_SPEC.md`.
4. **Capability transitive sugli import, non sulle chiamate.**
   `import json;`/`import csv;` tirano dentro `bytes.n3`, che contiene
   `write_bytes_file` → senza `file_write` dichiarato:
   `ERROR .../std/bytes.n3:164:12: capability not declared: file_write
   required by try_write_bytes`, anche se il programma non scrive mai
   byte. Chi dichiara le capability minime per un tool di sola lettura
   viene respinto per codice morto della std. (Il repair suggerito
   `add_capability` aiuta, ma allarga i permessi oltre il necessario.)
5. **Capability root relative alla cwd, non al programma.**
   Con `capabilities file_read "bench/maturita", ...` il programma
   funziona solo lanciato dalla radice del repo; da `bench/maturita/`
   con `--stato lavoro/stato.json` → `capability_denied`, mentre il
   gemello Python funziona da ovunque. Non c'è modo documentato di
   ancorare le root alla posizione dell'eseguibile/sorgente: per una CLI
   distribuibile è un vincolo strutturale, e l'errore non spiega che il
   problema è la cwd.

### P2 — costi quotidiani misurati

6. **Nessuna eccezione: propagazione manuale degli errori ovunque.**
   Conteggio nel sorgente NOD3: 77 controlli `["ok"]`, 75 accessi
   `["value"]`, 56 `ris_ok`/`ris_err`. Ogni chiamata fallibile costa
   2–4 righe di plumbing; il Python a specchio ne ha meno (48/45) solo
   grazie a comprehension e helper, e con eccezioni ne avrebbe ~zero.
   È la singola voce di boilerplate più grande.
7. **Chiave mappa sbagliata = `nil` silenzioso, errore runtime
   fuorviante.** Scritto per errore `r["errori"]` invece di `r["error"]`
   in 21 punti del main: `check` passa, a runtime
   `[NOD3 runtime] expected a number at main()` (per `"ERRORE: " + nil`),
   senza file:linea e con messaggio che non nomina la chiave. In un
   linguaggio con record nominali, le result-map non tipizzate sono
   l'anello debole: un typo diventa un crash lontano dalla causa.
8. **`to_json` rifiuta i record: conversioni manuali per ogni entità.**
   5 record × coppia `*_a_mappa`/`*_da_mappa` ≈ 130 righe in
   `modelli.n3`, più la validazione schema separata. Python:
   `dataclasses.asdict` è una riga (qui replicato a mano solo per
   parità). Manca anche un costruttore record da mappa con valori
   nominati: il costruttore posizionale con 9 campi è fragile al
   riordino.
9. **Niente globali/costanti.** Aliquote IVA, stati ordine, 5 schemi
   JSON, intestazione CSV: 10 funzioni "costante" che ricostruiscono
   liste/mappe a ogni chiamata (`schema_prodotto()` viene richiamata per
   ogni record convertito: 5.000 allocazioni di schema per un import).
   `let COSTANTE = 42;` a top level con `fn main` →
   `top-level statements with fn main`. Workaround: funzioni; costo:
   rumore e allocazioni.
10. **Ordinamento solo per `num`/`str`: merge sort generico a mano.**
    Record e mappe non sono ordinabili con la std documentata
    (`sort_by` di idiom esiste ma senza firma in spec/README, vedi 13).
    Scritto un merge sort con comparatore fn-value (~30 righe con
    `sottolista`/`concatena`) e ~15 comparatori lambda nei report.
    Funziona e le lambda con cattura sono comode, ma è infrastruttura
    che ogni programma vero deve riscrivere.
11. **Niente interpolazione stringhe, niente `a[i]=v`, niente
    ternario/`++`.** Conteggio: 172 concatenazioni `"..." +`, 201
    `push(`, 18 `set(` per assegnazioni indicizzate. Gli errori di
    parse per queste forme sono secchi (`a[0] = 9` →
    `expected ';' ... near '='`; `i++`/`? :`/`${}` →
    `unexpected character`) e non dicono quale forma usare invece,
    anche se la spec le elenca come assenti.
12. **`schema_validate` non dice quale campo ha fallito.**
    Errori reali dal dataset invalido: `ordine 2: schema ordine non
    valido`, `ordine 3: schema ordine non valido` — priorità fuori
    range, data inesistente, stato ignoto e campo extra sono
    indistinguibili. `repairs[]` esiste ma il formato delle voci non è
    documentato in `docs/idee.md` (una riga), quindi non è usabile da
    utente esterno; campo "opzionale" assente → `ok=false` comunque
    (tutti i campi sembrano richiesti). Risultato: validazione manuale
    duplicata accanto allo schema per avere messaggi utili.
13. **Documentazione std incompleta proprio sui moduli "idiomatici".**
    `LLM_SPEC.md` e `std/README.md` elencano i nomi di `idiom`
    (schema_of, schema_check, sort_by, group_sum, report_table, …)
    senza firme né esempi. Probe: `schema_of([{"a":1}])` ritorna
    `<map:0>` senza spiegazione. Da utente esterno ho rinunciato a
    idiom e riscritto aggregazioni/report/sort a mano: è esattamente
    il boilerplate che idiom doveva eliminare. I moduli con tabelle di
    firme (csv/json/cli/text/list/sort/format/datetime/regex/test)
    invece si usano senza sorprese.
14. **Build lento per il ciclo di sviluppo.** Check 0,63 s (la spec dice
    "validate, ms": vero per programmi piccoli, non per 353 funzioni),
    build completo 19 s e 934 KB di C generato per 2.163 righe utente:
    la std importata domina. `tools/nod3.py run` ricompila il C a ogni
    invocazione (probe da 92 funzioni: 9,6 s); il flusso sensato
    build-una-volta + exe non è quello suggerito per primo dalla spec.
    In compenso l'exe è veloce: a stato piccolo batte Python 5–7× per
    invocazione (startup ~0).

### P3 — frizioni minori e limiti dichiarati incontrati

15. **Nessuno stderr.** `eprint` → `undefined function`. Errori e output
    normale condividono stdout: per una CLI è una limitazione vera
    (pipe, `--json` inquinabile), aggirata con prefisso `ERRORE:` e
    codici di uscita manuali.
16. **`check` non valida un modulo libreria da solo.**
    `nod3.py check moduli/util.n3` →
    `required: fn main() with zero parameters`. Per bisezionare serve un
    entry temporaneo che importa il modulo.
17. **Stringhe byte: `len`/`lower`/pad contano byte, lower solo ASCII.**
    Nomi con accenti si allineano male nelle tabelle e la ricerca
    case-insensitive non piega le maiuscole accentate. Il Python ha
    dovuto replicare la semantica a byte per output identico. Dichiarato
    in spec, ma in un gestionale italiano si incontra subito.
18. **Numeri: solo double, interi per convenzione.** Prezzi in centesimi
    interi gestiti a mano (`floor((a*pct+50)/100)`), divisione sempre
    float, `str(1e20)` = `1e+20`. Nessun errore incontrato, ma ogni
    calcolo monetario richiede disciplina che un tipo `int` vero o un
    decimale esatto di serie toglierebbe (exact esiste in idee, senza
    firme utilizzabili da docs).
19. **Namespace piatto con nomi fusi.** Tutti gli import plain fondono i
    nomi: con 19 moduli e ~216 funzioni std il rischio collisione è
    reale; ho prefissato i nomi utente in italiano per evitarlo.
    L'alias `as` esiste ma rende ogni chiamata qualificata.
20. **Nessun file di progetto/manifest.** Entry, moduli, capability e
    percorso di build (`build_general/<basename>`, collisione se due
    programmi si chiamano `main.n3`) sono convenzioni implicite; il
    README del programma deve spiegare da dove lanciarlo (vedi 5).
21. **Limiti di scala dichiarati vicini:** lettura file ≤4 MiB (lo stato
    grande è 1,49 MB: a ~15.000 prodotti lo stato non si ricarica più),
    letterali stringa <1.024 byte (testo aiuto spezzato in 20 `push`),
    ricorsione ≤256 (merge sort ok, discesa su dati annidati da
    sorvegliare).

## Cosa ha funzionato bene (evidenza, non cortesia)

- Autotest 72/72 e scenari corretti al primo run completo dopo la
  bisezione import: la semantica documentata (record, lambda con
  cattura, result-map, csv/json/cli/datetime/regex/format/test) è
  quella reale; nessun crash, nessun comportamento a sorpresa nei
  moduli con firme documentate.
- `check` con repair (`add_capability`, `insert_before`) nei casi in
  cui scatta è genuinamente utile.
- Scrittura atomica, lock, capability e result-map danno un modello di
  errori coerente: il programma non ha mai dovuto inventare convenzioni
  proprie oltre a riusare `{"ok","value","error"}`.
- Prestazioni dell'eseguibile a dati piccoli: migliori di Python per
  invocazione CLI; il collo di bottiglia è solo la std interpretata
  (parser JSON/CSV in NOD3 puro), non il codice generato.
