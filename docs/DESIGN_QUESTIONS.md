# Design questions — modi NOD3-nativi, non copie (2026-12-12)

Ordine del maintainer: non copiare Lua né altri linguaggi. Per ogni mancanza:
problema vero? soluzione sfruttando ciò che NOD3 ha e gli altri no
(permessi a capacità, result-map, chiusure, desugaring condiviso,
pacchetti hash, --check ms, spec compatta, framebuffer proprio, db
tabellare, task cooperativi)? E se la risposta sta nello strumento?

## Risposte prototipate e testate in questo batch

1. **Classi/generics/serializzazione** → *schema come dati*
   (`std/schema.n3`). Problema vero: validare e serializzare forme,
   non gerarchie. Una mappa dichiarativa valida, pulisce, applica
   default/range e serializza via JSON; gli errori portano `repairs`
   machine-readable che un LLM applica senza indovinare. Costo spec:
   una riga + mini-spec. Generics veri: scartati, costo tipi enorme
   per problema che lo schema risolve.
2. **Eccezioni** → *errori come valori con riparazione*. Già result-map;
   schema/template aggiungono `missing_key:nome`, repair hints. Un
   LLM ripara dal dato, non da stack trace. Eccezioni: scartate.
3. **Decimali/bigint** → *pacchetto exact* (`std/exact.n3`): decimale
   esatto arbitrario come mappa {sign,digits,scale}, add/sub/mul/cmp
   esatti (0.1+0.2=0.3, interi oltre 2^53). Nucleo numerico intatto.
4. **Widget GUI** → *UI dichiarativa come dati* (`std/ui.n3`): albero
   di nodi-mappa abbassato a comandi framebuffer propri; hit-test puro.
   Stesso albero headless (hash nei test), finestra, backend futuri.
   Toolkit imperativo: scartato, è la copia da evitare.
5. **Fusi orari** → *regole come dati* (`std/zone.n3`): zona = mappa
   regola (fixed, EU DST), aritmetica pura su datetime. Niente
   database tz dipendenza; transizioni storiche fuori scope dichiarato.
6. **Formatter/LSP/doc** → *processo, non linguaggio*
   (`tools/nod3fmt.py`): layout canonico idempotente + docgen dai
   commenti. Output LLM diffabile, esempi verificabili. LSP: rimandato,
   serve umani non LLM.
7. **Pacchetto gratis, modo nostro** (`std/kit.n3`): URL encode/decode,
   HMAC-SHA256 (core hash riusato su byte list, vettore noto ok),
   UUID da entropia *come dato* del chiamante (la capacità resta
   visibile nel punto che legge /dev/urandom, niente autorità
   ambientale nascosta), INI subset, template con chiave mancante =
   errore definito mai vuoto silenzioso, statistiche, set/queue sopra
   map/list esistenti senza nuovi tipi.

## Valutate, non prototipate (motivo)

- **Regex completa**: il subset con budget anti-catastrofico è già la
  risposta NOD3 (mai hang); lazy/backref/lookahead aumentano spec e
  rischio ReDoS. Scartata finché un caso reale la esige.
- **Compressione**: derivarla da grammatiche è ricerca vera, non
  batch; zlib via native fn tipizzata è già possibile oggi con
  `capabilities native`. Nessun modulo nostro finché non batte quello.
- **UDP/IPv6, cookie/streaming, WebSocket, TLS server, audio,
  immagini**: richiedono builtin/pack nuovi su entrambi i backend o
  differenze piattaforma; cookie/auth base sopra http esistente è
  gratis ma non prototipato qui per priorità. WebSocket sopra task
  cooperativi + frame propri è la direzione dichiarata.
- **Thread**: GC non thread-safe; task cooperativi con budget
  deterministici sono già la risposta. Thread veri scartati.
- **Registro pacchetti**: grafo hash offline-first già presente;
  registro in rete è prodotto sociale (moderazione/nomi), decisione
  il maintainer post-dimostrazione.
- **Mobile/embedded**: confini misurati M14 invariati; WASM ponte.
  Nessuna copia di SDK altrui senza decisione investimento.
- **Capacità come dati verificati da --check**: già realtà
  (capabilities dichiarative); estenderle a quote CPU/memoria è il
  prossimo passo naturale, richiede runtime enforcement.

## Costo spec

LLM_SPEC principale: +2 righe (moduli idee). Dettagli in
docs/idee.md, caricati solo da chi usa i moduli. Nucleo, builtin (90)
e semantica invariati.
