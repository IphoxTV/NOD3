# Blocco cinque-a — ridieta spec + boilerplate CLI/automazione (2026-12-12, locale, nessun push)

Backup pre-intervento: `~/workspace/nod3/backup-cinque-a/`
(spec, core, std/README+cli/idiom/fs/path/json/task, campioni maturita3_b).
Regressione: `bench/cinque_a/test_cinque_a.py` (idiom, probe spec,
scenari rotatore/guardiano vs Python). Token = regex `\w+|[^\w\s]`
come misura_b (commenti inclusi).

## 1. LLM_SPEC ridietata

| | righe | byte | token regex | token stimati (byte/4) |
|---|---|---|---|---|
| prima | 193 | 15.595 | 4.330 | ~3.899 |
| dopo | 172 | 13.157 | 3.617 | ~3.289 |
| delta | -11% | **-15,6%** | **-16,5%** | -610 |

Il netto include le firme dei 16 idiom nuovi del punto 2 (~900 byte
di documentazione aggiunta): la dieta lorda sul testo preesistente
e' ~-21%. Tagli: sezioni Shape/Types/Statements fuse, firme std
senza tipi ripetuti (dettaglio in std/README, arity comunque
compile-checked), commenti builtin essenziali, puntatori docs
accorpati in una riga, esempio rimosso (resta in LLM_SPEC_CORE).
Conservazione verificata da script: 92/92 nomi builtin nella
sezione Builtins (set identico, consistency PASS), 242/242 nomi
std pubblici elencati prima presenti dopo, trappole/repair/
capabilities/limiti mantenuti in forma telegrafica (reserved,
near-miss map-key, plain+alias duplica, legacy eccetto
native/graphics, ancoraggio PE64, handler web crash, data_query
invalid_spec, ecc.).
Prova: 3 programmi nuovi scritti solo con nomi/semantiche della
spec ridietata (`spec_probe_cli/auto/dati.n3`: cli_main+cli_spec+
fs_files+sort_desc_by, run_watch+fs_snapshot+diff_keys+json-file,
record+group_by+`?`): check OK e run con output atteso, in
regressione. CORE aggiornato con i nomi nuovi (5.298 -> 5.471 B).

## 2. Boilerplate CLI/automazione: idiom di prima classe

Dove si perdeva: argparse tipizzato/default/required/help unico,
pathlib rglob+stat, subprocess, json load/dump atomico, thread
heartbeat, result-map annidate. Nuovi verbi nei moduli esistenti
(sedi naturali, nessun modulo nuovo):

- `std/cli.n3`: `cli_spec(argv,spec)` — una tabella
  `[name,"str|int|num|flag",default,desc(,min)]` = parse+tipi+
  default+required(nil)+minimo+help; valore piatto opts+positional;
  errori definiti `missing_option:/invalid_value:/invalid_spec`
  (spec malformata mai crash). `cli_usage(prog,spec)`,
  `cli_main(argv,prog,cmds,labels)` dispatch sottocomandi
  (help/-h, sconosciuto/parse -> `<error>: ..` exit 2, etichette
  i18n), `env_or`, `arg_at`, `run_out` (try_run appiattito
  `{ok,exit,out=trimmed,error}`), `run_retry(cmd,t,n,on_attempt)`,
  `exit_code`, `claim_lock(p,prefix)`.
- `std/fs.n3`: `fs_files(dir,pat,recursive,min_size)` ->
  `[{name,size,mtime}]` ordinati, glob su basename, dir escluse;
  `fs_snapshot(dir,pat)` -> name->mtime ricorsivo.
- `std/idiom.n3`: `diff_keys(a,b)` change-set watcher,
  `sort_desc_by` stabile (pre-sort asc = tie-break).
- `std/json.n3`: `read_json_file`, `write_json_atomic`.
- `std/task.n3`: `run_watch(cycles,interval,fn(cycle)->bool)`
  task lavoro realtime + heartbeat, valore `{tick,cycles}`.

Campioni riscritti, stessi scenari/output del gemello Python
(17 scenari cli+guardiano in regressione, help rotatore identico
byte a byte a prima; messaggi d'uso invalidi ora codici definiti
`invalid_value:--x`/`missing_option:--x` con prefisso `errore:`,
exit 2, come da SPEC):

| programma | prima righe/token | dopo righe/token | Python | token vs Python |
|---|---|---|---|---|
| cli/rotatore | 180 / 1.958 (1,59x) | 105 / 1.103 | 142 / 1.235 | **0,89x** |
| auto/guardiano | 139 / 1.326 (1,90x) | 80 / 679 | 94 / 697 | **0,97x** |

Entrambi ora sotto Python in token, righe e byte. Costo spec delle
firme conteggiato nel punto 1; firme complete in std/README
(cli/fs/json/task/idiom).

## Gate

- `test_cinque_a.py`: 32/32 (idiom assert incl. spec malformate,
  cli_main, probe spec, 17 scenari vs Python). Trovato e curato in
  regressione un hang vero: `run_watch` con intervallo 0 chiudeva
  il task lavoro dopo 1 ciclo e l'heartbeat girava per sempre;
  ora yield tra cicli, assert dedicato (4 cicli a intervallo 0).
- `bench/maturita3_b/test_b.py` PASS; consistency PASS (92 builtin
  identici); general_regression 90/90 con CC=gcc e 90/90 CC=clang;
  parity General 69/69 (native IR79 SKIPPED su Linux, dichiarato);
  fuzz_parser 300 casi 0 crash/timeout.
- Lint: 0 finding su campioni+probe; QUA003 residui in std/cli.n3
  (cli_help) e std/task.n3 (deadlock names) preesistenti, stesse
  righe nel backup.

## Residui

- cli_spec: niente short-option/accumulo lista/tipo data; `-h`
  gestito da cli_main, posizionale in cli_parse (documentato).
- run_watch tick realtime non deterministico (come thread Python;
  scenari normalizzano tick).
- Config JSON con tipi sbagliati: crash a valle resta (schema e'
  il verbo, non applicato al campione).
- Spec: firme std senza tipi; chi scrive da spec sola puo' sbagliare
  un'arita' std non ovvia e correggerla dal check/repair o README.
- fn count programmi invariato in sostanza (196 rotatore/guardiano:
  import cli in guardiano compensato da path transitivo via fs).
