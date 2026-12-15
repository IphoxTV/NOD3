# NOD3 — N3TIR63 / R2.A3: str(value) nativo e formatter decimale esatto

**Data:** 19 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decisione:** **GO limitato** per `str(value)` nel tagged PE64 e per il formatter `%.15g` incorporato; **NO-GO** per NOD3 1.0 e GC automatico default.

## Sorgenti e risultato implementato

- `src/nod3_ir63_decimal15_exact.c`: convertitore pure-C di sviluppo che interpreta bit IEEE754 come rapporto esatto di interi binari e applica 15 cifre significative con arrotondamento half-even; gestisce `-0`, subnormali, estremi e forma decimale/scientifica. Aritmetica a 48 limb da 32 bit, nessuna allocazione dinamica o I/O.
- `src/nod3_ir63_decimal15_blob.h`: codice macchina x64 verificato, **6754 byte**, entry point offset **1824**, 16 riferimenti REL32 interni risolti. Il codice finito non chiama `memcpy/memset` del CRT: i riferimenti sono sostituiti con helper nel medesimo blob.
- `src/nod3_ir63_native_str.h`: dispatch per `str` su valori num/int finiti, str, bool, nil, list, map, nominal record, any. Il risultato e' una stringa managed GC, separata dall'input originale; per numeri l'output viene calcolato dal helper x64 in uno spazio tracciato di 64 byte; gli altri valori usano le rappresentazioni General (`true`, `nil`, `<list>`, `<map>`, `<Nominal>`).
- `src/nod3_ir43_tagged_emit.h`: abilita `N3B_STR/1` nel validatore, emette le chiamate e il helper numerico una sola volta per modulo in caso di presenza di `str()`. Programmi storici senza `str()` conservano lo stesso PE64 byte per byte.
- Gli EXE prodotti continuano a essere PE64 standalone; **non** richiedono MASM, compilatore C, runtime C o linker sul PC destinatario. Il blob viene rigenerato dal test di sviluppo, non durante la compilazione dei programmi NOD3.

## Evoluzione tecnica e fallimenti isolati

L'algoritmo iniziale x87 con normalizzazione per passi ha mostrato **4 differenze su 20016** rispetto a C11 `%.15g`; il successivo calcolo di potenze decimali in x87 ne aveva ancora **2**. Entrambe le varianti sono state rifiutate come insufficienti. La soluzione accettata usa un rapporto intero esatto, un confronto con potenze di 10 e rounding half-even; non si limita ad arrotondare una stima floating.

## Gate Windows realmente eseguiti

| Gate | Stato | Evidenza |
|---|---|---|
| `MACRO_A_NATIVE_DECIMAL15_R2A3_GENERATOR.test.cjs` | PASS | 20.016 valori IEEE754 in harness C11, 0 mismatch, COFF reloc interni risolti, blob generato |
| `MACRO_A_NATIVE_STR_R2A3_BLOB_GATE.test.cjs` | PASS | 100.000 campioni pseudocasuali + casi limite eseguiti **direttamente dal blob x64** in memoria RX; 0 mismatch con CRT `%.15g` |
| `MACRO_A_NATIVE_STR_R2A3_GATE.test.cjs` | PASS | PE64 NOD3 reale con 22 risultati, parita' con **due** backend General C11, arita' invalida fail-closed, EXE destinazione preservato, PE tagged storico byte-identico, GP36 immutato |
| `MACRO_A_NATIVE_STR_R2A3_AUTO_GC_GATE.test.cjs` | PASS | `str(num)` in lista/record sopravvive a 88.000 allocazioni con `--ir59`; vecchio tagged exit 2, carico ridotto uguale a due C11 |

Le ricevute JSON sono in `build_general/unified`, con prefisso `MACRO_A_NATIVE_STR_R2A3_`; il generatore stesso registra SHA-256 dell'hook macchina.

## Copertura prodotto

Whitelist native tagged: **24/36 builtin General**. Con `str` sono coperte tutte e sei le operazioni stringa General (`str, split, join, lower, contains, slice`) entro i limiti del backend. I rimanenti **12/36** sono operazioni I/O/args/env/file lock. Graph e altre differenze General restano un percorso separato.

**Avvertenze tecniche:**
- `str(num)` usa il nuovo formatter `%.15g`. `print(num)` continua a usare il vecchio formatter PE64: non sono equivalenti sull'intero dominio dei numeri.
- L'algoritmo esatto e' matematicamente fondato, ma i gate finiti non sono una prova formale dell'intera implementazione machine-code per ogni possibile input.
- Le stringhe native hanno i limiti del backend (32 KiB per stringhe ordinarie e limiti di heap), differenti dal General C11.
- L'auto-GC rimane opt-in perche' completezza delle radici machine-level e latenze near-OOM non sono qualificate.
- Mancano I/O WinAPI General, corpus nativo 10/10, graph/edizione Core esplicita, relocazioni/ASLR, unwind, fuzz e packaging di produzione.

## Riconvalida e riproducibilita' post-integrazione

Dopo gli aggiornamenti di CLI, README e gate di prodotto, sono stati rieseguiti e superati anche:
- `MACRO_A_NATIVE_SPLIT_JOIN_R2A2_GATE.test.cjs` — PASS (2 General C11, PE tagged e GP36 integri).
- `MACRO_A_NATIVE_AUTO_GC_CFG_GATE.test.cjs` — PASS (88.000 allocazioni, short-circuit e mutazione avversaria).
- `MACRO_A_NATIVE_MATH_R2A_GATE.test.cjs` — PASS (4 numerici, 2 C11 e vecchio PE identico).
- `MACRO_A_NATIVE_STR_R2A3_GATE.test.cjs` e `MACRO_A_NATIVE_STR_R2A3_BLOB_GATE.test.cjs` — PASS ripetuti.

La rigenerazione del formatter dopo la pulizia del test C ha prodotto lo **stesso identico header SHA-256 `a7f0f6b48b95758ddfb1dc34a0d570a9087a8b072bb798c6ec4a8dda3fb42042`**; blob macchina: **6754 byte**, SHA-256 della sezione codice **`e324a4046ad23db44c3a576280aa84c67384fdbc62ce74a8bb4d1c576a70a637`**. La variante x87 sperimentale scartata e il suo test di diagnostica sono stati rimossi con verifica SHA-256 preventiva.

## Checklist

- [x] Analisi e semantica C11 `str()` verificata dal codice sorgente.
- [x] Conversione esatta numerica `%.15g` senza runtime esterno nell'EXE.
- [x] 0 mismatch su 20k harness C11 e 100k blob macchina.
- [x] PE64 NOD3 end-to-end e doppio oracolo General C11.
- [x] Radici `str(num)` preservate sotto GC opt-in con 88k allocazioni.
- [x] Arità errata respinta senza sovrascrivere un EXE preesistente.
- [x] GP36, ZIP e PE storico con hash conservati nelle regressioni.
- [ ] Copertura numerica di `print(num)` su tutta General.
- [ ] R2.B: I/O WinAPI completo con test file e errori reali.
- [ ] R2.C: graph o edizione Core, corpus PE64 10/10.
- [ ] R3/R4: hardening PE e release Windows autonoma.

**Scelta successiva:** lavorare a blocchi sull'I/O General Windows con side effects verificati, senza cambiare GP36 o introdurre dipendenze in runtime; trattare in parallelo, ma separatamente, l'adeguamento di `print(num)` al formatter esatto.
