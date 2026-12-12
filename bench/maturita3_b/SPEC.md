# Blocco B maturita3 — programmi veri, altri domini (2026-12-12)

Metodo: scritti da LLM_SPEC.md + std/README.md + docs/{web,data,task,sqlite}.md
come utente esterno (niente lettura di std/*.n3 ne' examples/ prima della
prima stesura). Gemelli Python stdlib con stesso comportamento osservabile.
Attriti annotati in ATTRITI.md mentre accadono, non a posteriori.

## 1. cli/rotatore — CLI + automazione file/processi
- `aiuto` / nessun argomento: aiuto, exit 0.
- `scan [--dir D] [--pattern GLOB] [--min-size N] [--json]`:
  file (non dir) in D che matchano il glob e size>=N, ordinati per nome.
  Testo: `nome size iso_mtime` per riga + `totale N file B byte`.
  JSON: lista di {name,size,mtime} su una riga.
  D default: env ROTATORE_DIR, altrimenti `.`.
- `prune [--dir D] --keep N [--pattern GLOB] [--yes]`:
  tiene gli N piu' recenti (mtime desc, nome asc a parita'), cancella gli
  altri solo con --yes (default dry-run). Righe `cancella nome` /
  `cancellato nome`, poi `tenuti K cancellati M`.
- `run [--timeout MS] [--retries N] [--lock FILE] -- cmd args...`:
  esegue senza shell, ritenta su exit!=0 fino a N tentativi totali,
  stampa stdout del figlio e `tentativo I exit X`; exit finale = exit
  del figlio. Con --lock prende il lock cooperativo prima.
- Errori d'uso (comando/opzione ignota, valore mancante/invalido,
  dir inesistente): `errore: ...`, exit 2. Errori operativi: exit 1.

## 2. web/api_todo — REST JSON + sessione
Avvio: `api_todo PORT MAXREQ` (MAXREQ richieste poi esce pulito).
- GET /health -> {"ok":true}
- GET /todos[?done=true|false] -> lista [{id,title,done}]
- POST /todos {"title": str non vuota} -> 201 todo; invalido 400 {"error":...}
- GET /todos/:id -> todo o 404 {"error":"not_found"}
- PUT /todos/:id {"done": bool} -> todo o 404
- DELETE /todos/:id -> {"deleted":id} o 404
- POST /login form user=... -> sessione cookie; GET /me -> {"user":...|nil}
- GET /pagina/:nome -> HTML con nome escapato
Stato in memoria. Python: http.server ThreadingHTTPServer, stesse rotte.

## 3. dati/etl_vendite — ETL CSV+JSON -> SQLite + report
Input: vendite.csv (data,regione,prodotto,qta,prezzo), tassi.json
(regione->moltiplicatore), log.txt (righe `ORD-<n> email=... totale=...`).
- Valida righe CSV (data ISO, qta int>0, prezzo num>=0, regione nota):
  righe invalide contate e riportate, non fatali.
- Aggrega per (mese, regione): ordini, qta, ricavo = qta*prezzo*tasso.
- Scrive aggregati in SQLite (tabella aggregati) e li rilegge con
  query dichiarativa/SQL ordinata per ricavo desc.
- Report testuale tabella + riga totali con percentuali; export JSON.
- Dal log: estrae con regex ordini validi, conta email uniche.
Exit 2 su input mancante/illeggibile, 0 altrimenti.

## 4. auto/guardiano — automazione: watcher + job con retry
Config JSON: {"dir": D, "pattern": GLOB, "cmd": [argv...],
"cicli": N, "intervallo_ms": M, "timeout_ms": T, "stato": FILE}
- Ogni ciclo: elenca file matchanti con mtime; se insieme/mtime cambiati
  rispetto allo stato salvato (JSON atomico), esegue cmd (try_run/subprocess)
  e registra {ciclo, cambiati, exit} nello stato; altrimenti `invariato`.
- Task cooperativi (NOD3) / thread+queue (Python) per heartbeat in parallelo:
  conta tick durante i cicli, stampa `tick K` alla fine (K deterministico
  in virtual time NOD3; Python: solo presenza, normalizzato nel confronto).
- Lock file per tutta l'esecuzione: secondo avvio concorrente exit 1.
