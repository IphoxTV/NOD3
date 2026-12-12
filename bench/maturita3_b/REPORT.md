# Blocco B maturita3 — audit fresco altri domini (2026-12-12, locale, nessun push)

Metodo: 4 programmi veri scritti da LLM_SPEC + std/README +
docs/{web,data,task,sqlite} come utente esterno (niente std/*.n3 ne'
examples prima della prima stesura), gemelli Python stdlib, stessi
scenari (`misura_b.py`, token = regex `\w+|[^\w\s]` come maturita).
101 probe errori comuni (`probe/errori.py`) + probe runtime/docs/API.
Dettagli attriti: ATTRITI.md. Cure regressione: `test_b.py`.

## Programmi e numeri

| programma | dominio | NOD3 righe/token/fn | Python righe/token | token |
|---|---|---|---|---|
| cli/rotatore | CLI scan/prune/run, glob, env, lock, retry, JSON | 180 / 1958 / 167 | 142 / 1235 | 1,59x |
| web/api_todo | REST JSON, sessione, template, bearer | 122 / 1252 / 260 | 190 / 1878 | 0,67x |
| dati/etl_vendite | CSV+JSON+regex+SQLite/data_query+report | 157 / 1488 / 200 | 116 / 1201 | 1,24x |
| auto/guardiano | watcher ricorsivo, task realtime, stato atomico, lock | 139 / 1326 / 161 | 94 / 697 | 1,90x |
| **totale** | | **598 / 6024** | **542 / 5011** | **1,20x** |

17/17 scenari identici (stdout/exit/file; web 19 richieste
status/body/content-type/Allow/cookie). Web vince netto (routing/
sessione/template inclusi); CLI e automazione perdono su argparse/
pathlib/thread Python e boilerplate result-map/step-function.
Check 0,3–1,7 s; build C 0,4–30 s sotto carico condiviso (cache
invalidata da edit paralleli: numeri build non puliti, dichiarato).
Exe 220–535 KB.

## Trovato -> cura -> misura -> residuo (gravita')

1. **data_query crashava/silenzioso su spec da docs**: `order_by`
   stringa (docs non dicevano lista) = runtime crash in std;
   chiave typo `oder_by` ignorata con ok=true (righe non ordinate);
   `join: nil`, tipi sbagliati = crash. -> Validazione shape
   completa in std/data.n3: unknown keys/tipi = `invalid_spec`,
   mai crash/silenzio. Misura: 8 spec cattive definite + valida ok
   in test_b; ETL identico; blocco68 21/21. Residuo: altri API
   tipizzati (parse_json(num), cli_parse tipi) crashano ancora.
2. **Web docs mentevano**: file_write "richiesto" (falso: serve
   network+file_read, static raggiungibile da serve); spec std
   elencava 5 nomi web su ~20 pubblici (web_json/template/static/
   secret assenti: da spec sola API impossibile); duplicate route
   accettata e shadowed in silenzio; headers lowercased, errors=
   #status>=400, handler crash = server morto: non documentati.
   -> Duplicate route = false; nuovi `web_error/web_header/
   web_bearer`; spec/README/docs/web corretti con nomi e semantiche
   misurate. Misura: api_todo usa bearer/error, 19/19 richieste.
   Residuo: handler crash senza 500 (serve catch runtime o
   isolamento processo), file_read forzato senza static, no
   CORS/middleware/multipart (dichiarati), bool di route da
   controllare a mano.
3. **Restart web impossibile su TIME_WAIT**: bind senza
   SO_REUSEADDR, `address_in_use` per ~60 s dopo chiusura pulita.
   -> SO_REUSEADDR POSIX (live listener resta address_in_use;
   Windows off per semantica diversa). Misura: due avvii immediati
   stessa porta ok. Residuo: PE64/Windows invariati.
4. **try_run rifiutava argv con `"` anche su POSIX** (execvp esatto):
   `python3 -c 'print("x")'` = invalid_argv non documentato;
   stderr figlio ereditato non documentato. -> Quote check solo
   Windows; spec dichiara stderr/divergenza PE64. Misura test_b.
5. **try_set_env accettava `1BAD-NAME`** nonostante spec
   invalid_env. -> Validazione `[A-Za-z_][A-Za-z0-9_]*` runtime.
6. **format_iso(now_epoch()) crashava** (float vs int tipizzato):
   pattern piu' comune rotto; now_epoch/monotonic unita' non in
   spec. -> epoch_to_civil/format_iso accettano num (floor);
   spec: float seconds, mtime epoch sec.
7. **CLI/automazione senza verbi**: niente walk ricorsivo, mkdir-p,
   upper (lower builtin senza pari), help con descrizioni, group_by.
   -> std: `fs_walk`, `fs_mkdir_p`, `upper`, `cli_help_desc`,
   `group_by`, `count_where`; rotatore --recursive, guardiano
   ricorsivo. Misura test_b + scenari identici; lint 0 finding sui
   4 programmi. Residuo: niente stderr/eprint (errori su stdout),
   niente short-option/subcommand in cli_parse (-h posizionale),
   niente copy-file/watch inotify/random-uuid nativo, lock senza
   release, print(map/list) opaco, stringa letterale <1024B.
8. **lines() teneva \r su CRLF; sum_field crashava su righe
   ragged** (README: "fallible inputs give defined values" falso);
   format_grouped italiano produceva `1.234.567.89`. -> lines
   strip CR, sum_field missing/non-num=0, `format_grouped_dec`
   (1.234.567,89). ETL totale ora `82,95` identico Python.
9. **Errori LLM/umani** (101 probe): buoni typo var/fn/record/map-key,
   None/True; dannosi: `app`/`port` riservate -> "unknown variable"
   (+did-you-mean part/sin), float->floor, result_ok->result,
   clamp->cmp, int senza hint, parse_json/sort_num senza import
   hint, elif/switch "undefined function", metodi xs.append/s.upper
   check OK poi crash runtime, range(5) senza hint, static mismatch
   posizione 1:1, def/const/class/try repair insert-`;` dannosa,
   `${x}` silenziosamente letterale, for k in map / for c in str
   check OK crash runtime, import transitivo inquina namespace,
   plain+alias duplica funzioni (idiom 82->162 fn). -> Frontend:
   reserved name chiaro, alias int/float/elif/switch/dict/bool con
   hint, tabella std-fn->import repair (parse_json, sort_num,
   result_ok->bytes, upper->text, ~50 nomi), field-access su
   list/str/num/bool noti = errore compile con hint metodo->funzione,
   range arity hint. Misura test_b 12 casi errore. Residuo: metodo
   su variabile non annotata (tipo any, nessuna inferenza let),
   posizioni static-mismatch, repair dannose def/class, for-map/str.
10. **Docs/spec stale**: std/README IR79 256 fn (ora 1024
    tree-shaken), conteggi hash/json/csv, sha1 assente da README,
    nomi data/task/sqlite/https/kit assenti da spec, hex literal e
    trailing comma non documentati ma veri. -> Spec/README/CORE
    allineati (spec 14.631->15.5k circa con edit paralleli: +~900B
    miei, nomi prima assenti). Consistency PASS.
11. **Bug std trovato dai gate**: graphics_event `on_frame(current)`
    variabile inesistente (gate m14 blocco B rosso). -> `frame`;
    gate 35/35. Lint UNU001 falsi positivi su capture in lambda
    (handler/task): -> lettura in scope annidato conta come uso;
    tooling 35/35, lint programmi 0 finding.

## Gate

misura_b 17/17 scenari, token 6024 vs 5011 (1,20x); test_b PASS
(std+runtime+12 errori); general_regression 90/90; consistency
PASS; m14_blocco_b 35/35; superare_blocco68 21/21;
superare_tooling 35/35; lint 4 programmi 0 finding.
Macchina condivisa con blocchi paralleli che editano
frontend/runtime/spec/json: build/check tempi non puliti, gate
ri-eseguiti dopo le cure; nessun push.

## Residui principali (decisione)

eprint/stderr e random/uuid (builtin nuovi = conteggio 92/PE64),
handler web 500, tree-shaking General (import web+idiom+schema =
260 fn, build secondi), inferenza tipo let per metodi, validazione
tipi su tutti gli API result std, cli subcommand/short-option,
watch filesystem, hash file grandi (sha256 puro ~0,14 s/KiB).
