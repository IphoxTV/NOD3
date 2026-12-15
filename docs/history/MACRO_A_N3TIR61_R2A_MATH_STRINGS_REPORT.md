# NOD3 — R2.A: native General math and string builtins (N3TIR61)

**Data:** 19 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decisione:** **GO limitato** per sette nuovi builtin native tagged PE64, **NO-GO** per parita' General completa e NOD3 1.0.

## Implementazione reale

Nuovo `src/nod3_ir60_native_math.h`:
- `sqrt(x)`: SSE2 `sqrtsd`, finite guard, errore exit code 2 sui negativi; -0 preservato.
- `abs(x)`: pulizia del bit di segno, anche -0.
- `floor(x)` e `ceil(x)`: x87 `frndint` con control word salvata/ripristinata; nessun vincolo SSE4.1 aggiunto, tutti i valori finite IEEE754 possono essere arrotondati senza conversione a int64.

Nuovo `src/nod3_ir61_native_strings.h`:
- `lower(str)`: stringa managed tracciata nuova, conversione ASCII A-Z per byte, altri byte UTF-8 invariati.
- `contains(str,str)`: confronto esatto di sottosequenza di byte, incluso needle vuoto. Nessuna allocazione.
- `slice(str,from,end)`: indici numerici finiti/integrali, 0 <= from <= end <= lunghezza in byte, indice <=10.000.000. Risultato managed nuovo, massimo 32.768 byte.

`src/nod3_ir43_tagged_emit.h` include i due nuovi moduli, estende solo la whitelist di builtin e la selezione di emissione. Nessun nuovo linker, runtime C o dipendenza di distribuzione; output .exe ancora generato direttamente dall'emitter.

**Contabilità:** whitelist native tagged passa da 14 a **21/36 builtin General**, con limiti. I 15 rimanenti sono soprattutto conversione `str`, `split`/`join`, primitive I/O e ambiente. Graph resta un obiettivo separato.

## Gate eseguiti sul vero Windows

| Test | Esito | Copertura |
|---|---|---|
| `MACRO_A_NATIVE_MATH_R2A_GATE.test.cjs` | PASS | 4 matematici PE64, valori negativi, -0, frazioni, 2 General C11, errori runtime e statici |
| `MACRO_A_NATIVE_STRINGS_R2A_GATE.test.cjs` | PASS | lower/contains/slice PE64, stringhe vuote, riferimento conservato dopo GC, limiti/errore indici, 2 General C11 |
| `MACRO_A_NATIVE_STRINGS_R2A_AUTO_GC_GATE.test.cjs` | PASS | stringhe vive in lista dopo 88.000 allocazioni, `--ir59` exit 0, vecchio `--ir43` exit 2; caso ridotto paritario |

I primi due gate ricompilano `nod3c_unified.exe`, compilano ed eseguono eseguibili PE64 veri e confrontano con **due backend General C11**. I test di compilazione fallita proteggono il target esistente. Tutti controllano SHA-256 di GP36 e della ZIP; il binario integrato storico tagged e' byte-identico nei gate di compatibilita'.

Ricevute:
- `build_general\unified\MACRO_A_NATIVE_MATH_R2A_GATE.json`
- `build_general\unified\MACRO_A_NATIVE_STRINGS_R2A_GATE.json`
- `build_general\unified\MACRO_A_NATIVE_STRINGS_R2A_AUTO_GC_GATE.json`

## Limiti dichiarati

- Native string `lower` e `slice` hanno un limite di risultato **32 KiB**; General C11 puo' gestire stringhe piu' lunghe nei limiti dell'heap. Questa e' una limitazione native esplicita, non parita' completa.
- `lower` conserva i byte UTF-8 non ASCII, come il General C11. Il trattamento di valori con byte NUL interno richiede una specifica comune: General C11 usa stringhe C, PE64 usa stringhe length-prefixed.
- Il formato numerico PE64 storico resta limitato; un `sqrt` matematicamente corretto puo' produrre una frazione non direttamente stampabile dal formatter nativo. Non rivendicare parita' completa della stampa numerica.
- Nessuna attivazione del GC automatico come default: `--ir59` e' sperimentale, mentre `--ir43` mantiene raccolta esplicita.
- Non sono ancora risolti ASLR/unwind PE64, heap >64 MiB, root maps formali, I/O nativo, graph e corpus General 10/10 sul PE64.

## Checklist di convergenza

- [x] 4 funzioni matematiche native implementate e confrontate con 2 C11.
- [x] 3 funzioni stringa native con GC managed, errori runtime e C11.
- [x] Prova combinata stringhe + auto-GC 88.000 allocazioni.
- [x] Preservazione GP36 / ZIP e byte-identita' PE tagged storico.
- [ ] Altri builtin stringa `str`, `split`, `join`: richiedono scelta semantica e gestione collezioni.
- [ ] Numeri: formatter generale senza rifiuti su frazioni valide.
- [ ] I/O General su WinAPI e errori di sistema reali.
- [ ] Graph native o edizione Core esplicita.
- [ ] Corpus completo 10/10 PE64 nativo, hardening, pacchetto 1.0.

**Decisione per il passo successivo:** evitare di aggiungere funzioni isolate senza parita'. Affrontare il blocco coerente di `str/split/join` solo dopo aver definito limite e semantica esatta dei byte; poi R2.B I/O WinAPI e R3 PE64 hardening. NOD3 1.0 rimane **NO-GO**.
