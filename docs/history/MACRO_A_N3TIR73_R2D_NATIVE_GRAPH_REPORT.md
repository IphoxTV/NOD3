# NOD3 — N3TIR73 / R2.D: graph numerici nativi PE64

**Data:** 19 novembre 2026  
**Workspace Windows:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decisione:** **GO limitato R2.D, corpus General storico 10/10**. **NOD3 1.0 NO-GO**.

## Risultato principale

Dieci programmi originali `examples/general/*.n3`, incluse tre applicazioni `graph`, ora compilano con `--ir43-native-tagged` e **vengono eseguiti come PE64 diretti**. Il gate `MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.test.cjs` ha confrontato, per tutti e 10, **exit, hash SHA-256 dello stdout normalizzato e nomi/dimensioni/hash dei file prodotti** contro la ricevuta storica verificata con *entrambi* i compilatori General C11. **Risultato 10/10 PASS**, senza modificare alcuno dei dieci programmi originali. Il nuovo gate usa l'oracolo storico; i test aggiuntivi R2.D sotto riportati ricompilano due C11 nel test.

La progressione misurata è stata **R2.C: 7/10 compilati e funzionanti**, poi **R2.D: 10/10 compilati e funzionanti**. Non equivale a Full General senza limiti.

## Implementazione reale (senza runtime C esterno negli EXE)

### `src/nod3_ir73_native_graph.h`

- Il compilatore usa `GPGraph` e `N3Module` prodotti dal parser numerico originale: importa i grafi `graph ... as ...`, conserva nodi `in!` e `v!`, intervalli e vincoli `prove`. Traduce le espressioni RPN originali in istruzioni x64 SSE2 sui numeri IEEE754.
- Copre `+`, `-`, `*`, `/`, la divisione protetta `/?` e il fallback su NaN `?:`. Il contratto di `/?`: denominatore con valore assoluto sotto `1e-12`, valore non finito o risultato non finito -> NaN interno; `?:` nella **stessa espressione** può convertirlo in valore finito. Se un nodo graph espone NaN non gestito, l'esecuzione termina con codice 2, come i due C11.
- Restituisce una vera mappa managed General: una coppia per ogni nome di nodo, più `proofs_ok` e `seek_found`. Compatibile con `get`, indicizzazione, `print`, record e raccolta garbage esistenti.
- I vincoli `prove x >= y`, `prove x <= valore` sono verificati sullo stato aggiornato. L'intersezione dei vincoli diretti sugli input precede la ricerca.
- `seek` riproduce il **campionamento a coordinate** già implementato dal C11: cinque giri di 101 punti per coordinata; la modalità normale valuta senza ricercare. Il sistema restituisce *un candidato ammissibile*, **non** una dimostrazione di ottimo globale.
- Codice del grafo emesso **una sola volta per grafo e modalità** (eval/seek), con routine x64 out-of-line richiamate da General: chiamate ripetute non duplicano l'intero kernel di ricerca.
- ABI Win64 dei thunk: salvataggio e ripristino registri nonvolatili interessati, frame scratch di 2304 byte, risultato map boxed in RAX. Il codice macchina non dipende da Python, browser, C runtime o compilatore esterno sul computer che esegue l'EXE.

### Integrazione nel compilatore

- `src/nod3_ir43_tagged_emit.h`: ammissione di `I41_GRAPH`, import delle chiavi statiche, emissione di call patch verso thunk deduplicati, contabilità del numero di slot usati.
- `src/nod3_ir59_safepoint_verify.h`: delta e arità di `I41_GRAPH` nel verificatore CFG dell'auto-GC opt-in. Non costituisce ancora una prova della completezza delle radici macchina.
- `src/nod3_native_pe64_gp29.c`: array codice temporaneo da **64 KiB a 128 KiB soltanto nel backend tagged PE64**. La sezione PE rimane dimensionata ai byte effettivamente prodotti; i backend GP36 storici mantengono i precedenti limiti. L'aumento è necessario al grafico con ricerca e alla macchina managed, non un gonfiaggio fisso degli EXE.
- Slot dei letterali: fino a 64 con graph, senza modificare la politica dei programmi senza graph.

## Prove Windows eseguite

| Gate | Risultato | Verifica |
|---|---|---|
| `MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.test.cjs` | **PASS 10/10** | Dieci PE64 realmente eseguiti: stessa uscita, stesso stdout SHA e stessi file dell'oracolo storico dual-C11; sorgenti invariati |
| `MACRO_A_R2D_NATIVE_GRAPH_RUNTIME_GATE.test.cjs` | **PASS 3/3** | `graph_bridge`, `graph_gc_bridge`, `hybrid_program`, confronto individuale con doppio C11 storico |
| `MACRO_A_R2D_GRAPH_INDEPENDENT_VARIANTS_GATE.test.cjs` | **PASS** | Due nuovi moduli graph nella stessa app, min 1D, max 2D, vincoli letterali e tra variabili, stdout identico a entrambi i C11 **ricompilati** |
| `MACRO_A_R2D_GRAPH_SAFE_DIV_GATE.test.cjs` | **PASS** | `/?` + `?:`: zero, sotto `1e-12`, esattamente alla soglia, divisione ordinaria e valori negativi, confronto con due C11 **ricompilati** |
| `MACRO_A_R2D_GRAPH_NONFINITE_RUNTIME_GATE.test.cjs` | **PASS** | Nodo graph non finito senza fallback locale: exit 2 e stesso prefisso stdout di entrambi i C11. Stacktrace stderr **non** equivalente |
| `MACRO_A_R2D_GRAPH_AUTO_GC_STRESS_GATE.test.cjs` | **PASS** | Due mappe graph conservate oltre 88.000 allocazioni con auto-GC opt-in e graph riutilizzabile; tagged manuale heavy OOM; due C11 **ricompilati** sul carico ridotto |
| `MACRO_A_R2D_GRAPH_FAIL_CLOSED_GATE.test.cjs` | **PASS** | 17 nodi, 5 input o 5 moduli graph rifiutati esplicitamente; destinazione EXE preesistente **non** sovrascritta |
| Regressione `MACRO_A_R2C_NATIVE_MULTI_PRINT_GATE.test.cjs` | **PASS** | Stampa eterogenea + `assert` + due C11 e PE tagged storico byte-identico, GP36/ZIP invariati |

Ricevute JSON sotto `build_general/unified/MACRO_A_R2D_*.json`. I test usano file e processi isolati. Nei gate pertinenti vengono verificati gli hash del GP36 congelato e della ZIP GP36. **Non sono stati testati scenari reali di guasto dell'alimentazione, driver o altro sistema operativo.**

## Vincoli e risultati negativi

- **Profilo graph oggi esplicitamente limitato:** massimo **4 moduli graph importati**, **16 nodi per modulo**, **4 input numerici**, **4 variabili seek**, cap complessivo dei **64 slot letterali** e **128 KiB di code buffer tagged**. Fuori profilo: errore di compilazione anziché falsa accettazione.
- **Qualità di `seek`**: il test indipendente con vincolo accoppiato `y >= x` e funzione lineare trova un candidato ammissibile con score circa **5,1010101**, benché nella regione ammissibile ne esistano di molto migliori. **Anche il C11 originale restituisce lo stesso valore**. La compatibilità è provata; l'efficacia dell'ottimizzatore non è promossa.
- **`/?` e `?:`**: il caso con fallback nella stessa espressione è PASS. Un nodo graph che tenta di esporre `NaN` rimane errore runtime exit 2 in native e General C11. Il nativo non offre ancora la stessa diagnostica dettagliata C11 su stderr.
- **Architettura release:** il PE64 manca ancora prove complete di ASLR/reloc, unwind x64, eccezioni Windows, root maps GC attendibili e compatibilità multipiattaforma. L'auto-GC resta **opt-in**; C11 continua a essere un backend importante.
- **Durabilità file e input:** path Unicode, longpath, I/O oltre 32 KiB e crash recovery non sono qualificati. `36/36` builtin nominali e `10/10` corpus **non** certificano ogni programma o input.

## Decisione e macrofasi

- [x] IR graph numerico riutilizzando parser/RPN originale.
- [x] Valutazione generalizzabile dei nodi, prove e seek x64.
- [x] Mappe graph General e raccolta garbage integrata.
- [x] Emissione condivisa del codice graph (niente duplicazione per chiamata).
- [x] 10/10 app storiche compilate ed eseguite con output/file equivalenti all'oracolo C11.
- [x] Nuovi grafi non appartenenti al corpus confrontati con due C11.
- [x] Divisione sicura, fallback, errori non finiti, 88k allocazioni, rifiuti fail-closed.
- [ ] **R3 — hardening PE64/GC:** ASLR, reloc, unwind Win64, protezione radici, fault injection e correttezza sotto input numerici avversari.
- [ ] **R3b — qualità seek:** separare compatibilità dell'algoritmo storico da efficacia; predisporre baseline ottimizzatore e problemi a vincoli accoppiati prima di cambiare semantica.
- [ ] **R4 — prodotto:** versione 1.0, packaging standalone e prova su Windows indipendente senza toolchain; strategia futura per Linux e macOS.

**Conclusione:** **R2.D GO limitato** sul profilo e le verifiche descritte; **NOD3 Full General unbounded / NOD3 1.0 NO-GO**.
