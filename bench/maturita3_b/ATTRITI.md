# Attriti Blocco B (annotati mentre accadono)

## CLI rotatore (da spec/docs)
1. Nessun stderr: `print` solo stdout, nessun eprint in spec. Errori CLI
   finiscono su stdout, rompono pipe/`--json`. Workaround: nessuno.
2. `try_stat` mtime: spec non dice unita'/tipo. Sonda: secondi epoch num
   intero, `format_iso(mtime)` ok. `now_epoch()` invece float con frazione
   (spec tace), `monotonic()` secondi float (spec tace unita').
3. `try_run`: stderr del figlio ereditato (non catturato, non documentato);
   argv con carattere `"` -> `invalid_argv` (non documentato; `python3 -c
   'print("x")'` impossibile). Comando mancante -> `spawn_failed`.
4. Lock: nessun rilascio in spec; seconda claim stesso processo ->
   `lock_already_held` (nome non in spec, che cita `lock_busy|...`);
   value=nil.
5. `cli_help`: formato non documentato, nessuna descrizione opzioni,
   nessun subcommand/short-option (`-h` da gestire a mano), opzioni
   ripetute: last wins (documentato), nessun accumulo lista.
6. `print(list/map)` opaco (`<list:2>`): debug richiede to_json (import
   json) anche per stampare una struttura.
7. Costo import: CLI piccola con cli+fs+path+idiom+json+datetime+format
   = 166 funzioni, build C ~6 s, exe 199 KB. Check 0,56 s.
8. `fs_glob` solo nomi non ricorsivo: scan ricorsivo = scrivere walk a mano
   con try_list_dir+try_stat+path_join; nessun mkdir-p/copy/rename-overwrite.

## Web api_todo
9. `app` e `port` riservate: dichiarazione accettata, uso =
   "unknown variable" + did-you-mean part (repair dannosa).
10. Lista condivisa non si puo' accorciare in place (push/set, niente
    shrink): DELETE richiede stato in map {"todos": [...]}.
11. 259-260 funzioni, build C ~10-25 s sotto carico: import
    web+idiom+schema; General compila tutto, niente tree-shaking.
12. docs/web: file_write dichiarato richiesto, falso (network+
    file_read basta; file_read forzato da static raggiungibile).
13. Route duplicate accettate, prima vince in silenzio; bool di
    web_route/secret/max_body ignorabili in silenzio.
14. Handler crash runtime = server morto exit 2, niente 500.
15. Headers lowercased, errors=#status>=400, 404/405 text/plain:
    non documentati. Template chiavi ignote/nested = vuoto silenzioso.
16. Restart stessa porta: address_in_use su TIME_WAIT (no REUSEADDR).
17. Spec std web: 5 nomi su ~20 pubblici; transitivo parse_json via
    web non documentato, helper interni inquinano namespace.

## Dati etl
18. data_query: order_by lista non detto in docs/data (crash),
    chiave typo ignorata ok=true, join nil crash, order_desc str crash.
19. format_grouped italiano impossibile (1.234.567.89).
20. lines() tiene \r CRLF; sum_field crash su campo mancante;
    schema_validate pesante per riga, validazione manuale scelta.
21. parse_iso/format_iso: now_epoch float crash in format_iso int.
22. Regex gruppi mancanti nil, $10=gruppo1+"0", niente \b/lazy
    (invalid_regex definito, ok). JSON/CSV errori senza posizione.

## Automazione guardiano
23. Task step-function: stato condiviso in map, boilerplate vs
    thread Python (token 1,90x). mtime 1s: cambi same-second persi
    se snapshot solo mtime. Niente watch inotify, polling fs_glob
    non ricorsivo (ora fs_walk). Lock file resta, nessun release.
24. Config JSON senza schema: tipi sbagliati = crash a valle.

## Probe errori/docs (101 casi)
25. Dannosi: float->floor, result_ok->result, clamp->cmp, in->sin,
    def/const/class/try repair insert-";", static mismatch a 1:1,
    long-string error dumpa la stringa, duplicate fn senza nome.
26. Silenziosi: "${x}" letterale, for k in map / for c in str check
    OK crash runtime, metodi su var non annotata crash runtime,
    count_by collisioni 1/"1", cli -h posizionale, data unknown key.
27. Veri non documentati: hex 0x10, trailing comma, import
    transitivo, plain+alias duplica funzioni (82->162).
28. API incoerenti: format_* str vs parse_* result, schema_check vs
    schema_validate shape/errori, min_num nil vs average_num 0,
    web_route bool vs web_serve result, db_* vs sqlite_* nomi,
    append_text senza try_, lower senza upper (curato), pad_left
    multi-char sfora width, clamp invertito ritorna lo.
