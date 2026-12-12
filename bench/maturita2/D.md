# Blocco D — capability transitive/cwd, typo chiave mappa

Perimetro rispettato: solo sezioni capability/check di
`src/nod3_general_frontend.h`, `bench/maturita2/test_d.py`, questo
report. `std/schema.n3` non serviva toccarla (il summary statico
legge le sue chiavi dal sorgente). Runtime header, tools, spec,
esempi intatti. Nessun push.

## 1. Capability transitive: raggiungibilita', non fiducia

Prima: l'enforcement scansionava ogni token di ogni modulo
importato. `import json;` per solo parsing con
`capabilities file_read "data";` veniva respinto per
`try_write_bytes` in `std/bytes.n3` (codice morto): la
dichiarazione doveva allargarsi oltre cio' che il programma puo'
fare (ATTRITI-A #4).

Ora, in `gp_d_cap_preprocess` (frontend, intorno al pass
capability esistente, non modificato):

- call graph per riferimenti di nome da `main`/script top-level:
  chiamate dirette, transitive, funzione passata come valore
  (callback), closure che la chiama, alias qualificato
  `E.scrivi()` risolto via tabella alias, nomi uguali in namespace
  diversi risolti same-namespace -> plain -> tutti (conservativo);
- gli effect builtin (`gp_cap_required`) dentro funzioni
  irraggiungibili sono rinominati intorno al pass e ripristinati
  dopo: non forzano la dichiarazione;
- un effetto raggiungibile importato resta errore compile se
  main/intent non lo dichiara, con lo stesso repair
  `add_capability`;
- un modulo importato continua a non poter dichiarare
  `capabilities`/`intent`/`native` (verificato ostile);
- senza `main` e senza script, tutto conta raggiungibile: una
  libreria checkata da sola resta stretta.

Misura: `import json` + sola lettura ora passa e gira;
`write_bytes_file` raggiungibile da std resta negato senza
`file_write`.

Limite dichiarato: risoluzione per nome, non per tipi. Un locale
che oscura il nome di una funzione con effetti, o due funzioni
omonime non risolvibili, contano raggiungibili (falso rifiuto
possibile, mai falso permesso). Riflessione non esiste nel
linguaggio; un effetto in branch morto `if (false)` resta negato
(statico, corretto).

## 2. Root ancorate: `./data` = directory del sorgente

Prima: root e path erano entrambi relativi alla cwd; lo stesso
programma da un'altra cwd leggeva altri file in silenzio o
`capability_denied` senza spiegazione (ATTRITI-A #5).

Ora:

```nod3
capabilities file_read "./data", file_write "./data";
fn main() { return try_read_text("data/a.txt"); }
```

- `./` nella dichiarazione ancora la root alla directory del
  file principale, catturata a compile time (realpath /
  GetFullPathNameA); i path si scrivono come prima
  (`data/a.txt`, accettato anche `./data/a.txt`, normalizzato
  anche per la validazione literal di intent);
- root piana `"data"` resta cwd-relative: semantica storica,
  corpus e parity invariati; il contrasto e' testato;
- traversal `../`, `data/../`, path assoluti e il marcatore
  interno `@/data/...` restano `capability_denied`;
- intent agent: lettura ancorata ok da qualsiasi cwd, symlink
  dentro la root ancorata che esce = `capability_denied`
  (risoluzione sul percorso ancorato, come prima su cwd);
- duplicato `./data` + `"data"` = errore duplicate root;
  `./../data` respinto.

Implementazione: la root ancorata e' conservata come `@/data`;
l'emitter General genera `n3g_cap_check_anchored` che risolve
contro la srcdir. Divergenza dichiarata: backend che non
implementano l'ancoraggio (PE64 IR79, bridge IR37) vedono la
root `@/data`, non la matchano mai e negano: fail closed, mai
reinterpretazione silenziosa cwd-relative. Da dichiarare in
spec/TARGETS dal blocco spec (qui vietato toccarla): sintassi
`./`, semantica, divergenza PE64.

Nota onesta: ancorare alla srcdir di compile time significa che
il binario distribuito senza sorgente punta alla directory di
build. E' la semantica chiesta ("relative a file"); ancorare
all'eseguibile sarebbe un'altra sintassi/decisione.

## 3. Typo chiave mappa: errore dove determinabile

Prima: `r["errori"]` = `nil` silenzioso, crash lontano
(ATTRITI-A #7); `m.nome` su mappa = errore runtime generico;
`c.nme` su record tipizzato = errore compile senza suggerimento
e posizione sbagliata.

Ora un pass statico nel frontend (`gp_d_key_check`, dopo
namespace rewrite, prima di sugar/closure: stessa vista per
General e PE64) traccia per funzione le mappe a insieme di
chiavi staticamente chiuso:

- literal `{"nome": ...}`, `map()` + `set(m,"k",v)` / `m["k"]=v`
  con chiavi letterali, alias `let n = m`;
- result-map `try_*` = `{ok,value,error}`;
- summary di ritorno interprocedurale a fixpoint: funzione i cui
  return costruiscono tutti lo stesso insieme (intersezione),
  incluse catene `result_ok -> parse_json -> schema_from_json` e
  `schema_validate` = `{ok,value,error,errors,repairs}`;
- escape conservativo: passaggio a funzione ignota, set con
  chiave dinamica, store in collezione, riassegnazione ignota,
  shadowing lambda/for chiudono il controllo da quel punto in
  poi (le letture precedenti restano controllate).

Regole:

- lettura near-miss (`m["nme"]`, `get(m,"nme")`, `has(r,"errori")`,
  `parse_json(...)["errori"]`) su mappa chiusa = errore compile
  con file:linea:colonna della chiave, did-you-mean e repair
  `replace_token`. Near-miss = distanza di edit entro soglia o
  drift di prefisso <= 2 (`okay` -> `ok`);
- chiave assente lontana = probe legale, nessun errore;
- `m.nome` su mappa nota/annotata/result = errore con repair
  verso `m["nome"]` (e did-you-mean se near-miss);
- record noto (annotazione, costruttore, ritorno tipizzato):
  `c.nme` errore con did-you-mean, `c["nome"]` errore che
  suggerisce `c.nome`; stessi messaggi migliorati nei siti
  esistenti di `gp_primary`/assegnazione campo, posizione sul
  token campo;
- creare una chiave near-miss con set/assegnazione resta legale
  (`error` poi `errors`): si controllano le letture, non le
  scritture.

Runtime invariato e definito: chiave assente legge `nil`;
chiave presente con valore `nil` si distingue con `has(m,"k")`
(false/true testati). Nessun cambio semantico nel corpus.

Falsi positivi misurati: `--check` su tutti i 344 file `.n3`
del repo prima/dopo: 267 ok / 77 fail in entrambi, zero nuovi
fallimenti, zero nuovi ok. Il probe intenzionale di una chiave
near-miss resta l'unico falso positivo possibile per design:
l'errore dice di usare `has()` per sondare.

Limiti dichiarati: chiavi > 24 o scope > 512 dichiarazioni =
controllo saltato (conservativo); accesso annidato
`r["value"]["nme"]` non tracciato; summary con un return ignoto
o `nil` = nessun controllo; unione delle chiavi su
riassegnazioni note (puo' mancare un typo, mai inventarlo).

## Gate

- `bench/maturita2/test_d.py`: 44/44 (ostili transitive/callback/
  closure/alias/intent, ancoraggio da cwd diversa, symlink
  agent, typo su literal/result/schema/record, probe legali).
- Regressione General: 90/90.
- Parita': General 68/69, IR79 SKIPPED (Linux). L'unico FAIL
  `std_db` e' un errore cc nel runtime header
  (`n3g_str` memcpy array-bounds), file di altro blocco in
  parallelo, non toccato qui.
- Consistency: 1 incoerenza `N3IR31_MAX_FUNCTIONS=1024` vs
  TARGETS 256, blocco B parallelo; nessuna voce di questo blocco.
- Fuzz parser 600: 0 crash; 2 timeout >2s su seed web/idee con
  macchina satura dai blocchi paralleli (casi rieseguiti singolarmente:
  errore pulito/OK, user time ~0,2s). Da rigirare a macchina libera.
- Compiler build GCC e Clang `-Wall -Wextra -Werror` pulite.

## Decisioni per il parent/spec

1. Documentare in spec: root `./` ancorata a srcdir compile-time,
   divergenza PE64 fail-closed, reachability capability,
   regola typo near-miss e probe con `has()`.
2. Valutare ancoraggio all'eseguibile come sintassi separata se
   serve distribuzione binaria.
3. `tools/nod3proof.py` parsa la dichiarazione da sorgente: con
   root `./data` la prova deve dichiarare l'ancoraggio (tools
   fuori perimetro qui).
