# Fronte D — token a freddo + run fresco preparato (2026-12-13)

Metodo token: stime `ceil(byte/4)` + conteggio parole; nessun
usage provider. Numeri con attribuzione e confine: il run fresco
nuovo è **preparato e sigillato, non eseguito** (l'autore non è
fresco); le sole risposte scorate sono reference dell'autore,
dichiarate non indipendenti.

## Core L0: 4.607 → 4.345 B (-262, -5,7%)

| | prima | dopo |
|---|---|---|
| `LLM_SPEC_CORE.md` | 4.607 B, 424 parole, ~1.152 tok | **4.345 B, 396 parole, ~1.087 tok** |
| contesto 12 prompt llm_fresh | 65.249 B / ~16.316 tok | 62.105 B / ~15.527 tok |
| prefisso comune 12 prompt | 5.013 B | 4.751 B |
| totale stimato 12 task* | 18.984 tok; prefisso-una-volta 5.190 (1,43× Python 3.636) | ~18.191 tok; prefisso-una-volta ~5.123 (1,41×) |

\* Contesto ricalcolato sui prompt rigenerati; output riusato
dalle risposte fresh2 esistenti (10.654 B) — non è una nuova
misura di first-shot. Prompt/sigillo llm_fresh rigenerati
(`make_prompts.py`, seal OK, manifest `3ed78e63…`).

### Tagli (rischio dichiarato)
Nomi rimossi dal core (restano in L2/L1, ma la foglia con solo
L0 non può usarli — se il task li richiede: fail o invenzione):
builtin `gc memory_used getpid monotonic asin acos atan sinh
cosh tanh`, `try_cwd try_claim_file_lock`, std `is_sorted_num
is_sorted_str sha1`; prosa: riga tools, decls L1 nel Top,
`import "pkg:name"`, esempio count_by, limiti sqlite/arr,
range sleep/exit, cap stdin. Tenuti: tutte le trappole
verificate (bare if/while e shadowing verbatim — ancore
consistency), tutti i 56 nomi idiom (gate `bench/maturita/
test_b4.py` li esige in core: è il pavimento ~700 B che impedisce
tagli più profondi senza rilassare quel gate), builtin/std
essenziali.

### Aggiunte (trappole mancanti, verificate sul compilatore)
Sintassi lambda nell'esempio (`fn(x){...}` non era dichiarata);
`args()` = lista str senza nome programma; `read_stdin()` =
tutto stdin; `not`/`!`; riservati non ovvi `in/app/clock/port/
prove/seek/void/capabilities/native/intent` (probe: `let app=1`
e `let clock=1` rifiutati); `%` solo operandi int (float =
errore runtime, prima "int fmod" ambiguo); `map_list` esplicito
(prima shorthand ambiguo `map/filter_list`); glosse
`chars/lines/words` (lines scarta l'empty finale, words =
whitespace); `print()` = riga vuota.

### Verifica core ridotto
- `tests/check_consistency.py` PASS; `bench/llm_fresh/
  test_spec_levels.py` PASS (budget, ancore, L1≤1.700 B,
  selettore, prefisso, seal, 4 probe core, check cache);
  gate docs test_b4 replicato PASS (56/56 idiom in core/L2).
- 3 programmi nuovi scritti solo dal core ridotto
  (`probes/q01..q03`, autore non indipendente): record+lambda+
  sort_desc_by → `book=10,mug=10,pen=6 26`; args+stdin+count →
  `blue:1 green:1`; json/csv/result-`?` → `false not_found ana
  true`. Tutti eseguiti OK.

## L1 mini-spec: derive corrette
Gate nuovo `check_spec_names.py` (PASS): ogni nome snake_case in
L0/L1 è builtin reale (`gp_builtins`, 92) o fn std reale (574
def); nomi std del core raggiungibili via quell'import
(transitivo; idiom=79). Correzioni: agent.md abbreviazioni
dichiarate + `try_set_env/try_write_bytes` pieni; cli-fs
`fs_mkdir_p`; data.md `data_col_*` espanso nei 7 nomi reali
(anche in L2); task.md rimossa riga `idee: kit/exact/ui/zone`
(fuori dominio, nessun nome: 505→481 B); ml.md+L2 aggiunti
`ml_zeros ml_ones ml_rand ml_softmax_rows ml_normalize_rows`
(in std/README, assenti da L1/L2). Copertura: i nomi L1 sono
tutti reali e raggiungibili dagli import di dominio; le fn di
modulo non nominate in L1 sono quasi tutte helper interni
(`*_err/*_ok/...`). L2: 13.218→13.375 B (solo nomi aggiunti).
L1 dopo: agent 1.335, cli-fs 1.622, data 1.651, db 598,
gfx 520, ml 460, net-web 1.073, task 481, INDEX 600 B.

## Run fresco nuovo: `fresh/` (pronto per il coordinatore)
8 task nuovi difficoltà crescente (g01 stats, g02 word count,
g03 top scores, g04 config merge, g05 orders JSON, g06 grid
components, g07 sessions, g08 RPN), prompt autosufficienti
(solo L0+task / Python senza spec), attesi sigillati separati
in `tasks.json`, scorer con check/build/run e feedback repair,
README protocollo con confini (stessa famiglia se foglie
Muse, operator-attested). Dry-run reference autore: 8/8+8/8,
contesto NOD3 41.264 B vs Python 5.408 B. **Non eseguito** con
foglie fresche: lo lancia il coordinatore.

## Fuori proprietà, da aggiornare dal coordinatore
- `README.md:8` cita core "4,607 bytes" → 4,345.
- Gate test_b4: se si vuole core <4,3 KB, rilassare l'obbligo
  dei 56 nomi idiom in L0 (nomi rari: report_*/schema_*/
  stats_line/group_sum/... ~350 B) — decisione di misura, non
  fatta qui.
