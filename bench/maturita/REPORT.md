# Audit maturità NOD3 — 2026-12-12

Metodo: gestionale vero multi-modulo scritto da spec/docs come utente
esterno (2.163 righe, gemello Python, output identico 40/40), 64 probe
errori, analisi corpus 224 file. Dettagli: ATTRITI-A/B/C.md.
Nessun push: decisione del maintainer. Base CI verde e36e0fb.

## Numeri di partenza
- Codice: NOD3 2.163 righe / 21.988 token vs Python 1.970 / 18.299
  (+9,8% righe, +17,4% righe codice, +20,2% token). 10 task idiomatici:
  1,16x token. NOD3 vince dove idiom ha il verbo, perde su merge/
  comprehension/propagazione errore/enumerate.
- Spec: 13.356 -> 14.662 byte (+1.306: sugar, did-you-mean, firme
  idiom, schema). Builtin invariati 92.

## Attrito -> cura -> guadagno -> residuo (gravità)
1. parse_json/csv quadratici (1,49MB 169,7s; causa: len/slice O(n)
   runtime) -> std riscritta chunk+join, semantica identica, diff.
   1.911 casi 0 diff -> parse_json 729ms (~233x), parse_csv 134ms,
   to_csv >1000x, valida grande 162,6->11,1s. Residuo: ~11x Python;
   oggetto k chiavi O(k^2) (mappe scan lineari); stringhe runtime
   senza lunghezza memorizzata = causa radice da curare nel runtime.
2. Dedup import per profondità cartella (duplicate function in file
   inesistente) -> identità percorso canonico -> gestionale con cli
   check OK 356 fn. Residuo hardlink.
3. Falso verde strumenti (argomenti extra ignorati) -> rifiuto rc2,
   --version/help, -o, cache run 0,79->0,078s, test runner isolato,
   fmt --check/diff/stdin. test_b2 60/60.
4. SQLite exec parametri mancanti = NULL silenzioso -> invalid_params
   entrambe direzioni, mai NULL.
5. Ergonomia: a[i]=v/m[k]=v, for i,x / k,v (desugaring condiviso,
   C identico), did-you-mean con nome/posizione/repair, repair dannosa
   eliminata. Gestionale: -36 token campione; guadagno leggibilità.
6. idiom 31->39 fn, sort_by/unique O(n log n) (2715->~4-15ms,
   8199->77ms), schema nomina campo+errors+repairs documentati,
   firme in README/spec.
7. Errori runtime senza file:linea (0/25) -> NON curato: design pronto
   (tick_at frontend, +2,8/3,5% tick esistente; forzare nativi +12-16%)
   decisione del maintainer sul costo.
8. Non curati dichiarati: tetto PE64 256 fn consumato da std (~216/
   353 gestionale), capability transitive/cwd, typo chiave mappa
   silenzioso, niente lint/REPL/debugger generale, propagazione errore
   2,04x Python (operatore ? = semantica nuova, decisione), esempi
   corpus non allineati allo zucchero (~10% token, costo spec zero).

## Gate
test_b1 differenziale+oracle, b2 60/60, b3 27 GCC+Clang, b4 15/15,
regressione 90/90 GCC+Clang, parità General 69/69 (IR79 SKIPPED
Linux), consistency PASS, fuzz 600 0 crash.
