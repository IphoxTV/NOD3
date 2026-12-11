# NOD3 — R1.2: IR safepoint integrity and auto-GC robustness

**Date:** 2026-11-19  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decision:** **GO limitato per le correzioni del percorso opt-in `--ir59-native-auto-gc`**. **HOLD** sulla dimostrazione di completezza delle radici, **NO-GO** per il GC predefinito e **NO-GO NOD3 1.0**.

## Modifiche effettivamente integrate

1. `src/nod3_ir59_safepoint_verify.h`: un'istruzione IR richiede ora anche un numero minimo di operandi, oltre alla corretta profondita' dopo l'effetto. Esempio: `CONST; ADD` con un solo operando viene respinto invece di risultare falsamente bilanciato. E' inoltre respinto il fallthrough raggiungibile oltre l'ultima istruzione di una funzione senza `RETURN` o salto.
2. `src/nod3_ir59_auto_gc.h`: la soglia di riattivazione diventa `used + min(2 MiB, ceil((64 MiB-used)/2))` dopo una raccolta; se `used == budget`, viene richiesta crescita positiva di 1 byte per evitare raccolte ripetute senza progresso allo stesso label. Il collector resta invocato **solo nei safepoint certificati** e **mai durante l'allocazione**.
3. Nuove regressioni Windows `tests/MACRO_A_NATIVE_AUTO_GC_R12_GATE.test.cjs`, `..._R12_RECURSIVE_GATE.test.cjs` e `..._R12_LIVE_HEAP_GATE.test.cjs`; fixture `native_auto_gc_recursive_roots.n3` e `native_auto_gc_live_heap.n3`. Nessuna dipendenza esterna in runtime.
4. La modifica e' limitata a due header sperimentali e ai nuovi test/documenti; nessuna modifica intenzionale a GP36 o al percorso standard `--ir43-native-tagged`.

## Gate Windows eseguiti e risultati

| Gate | Esito | Evidenza |
|---|---|---|
| R1.2 malicious IR | PASS | Crea compilatore mutante isolato, inietta `CONST; ADD` con stack corto, rifiuto prima dell'output; sentinel preservata; Windows PE sano eseguito; GP36 integro |
| N3TIR59 pressione GC | PASS | 88.000 liste senza `gc()`, tagged manuale exit 2, auto exit 0; due General C11 concordi; PE storico byte-identico |
| N3TIR59 short-circuit CFG | PASS | 88.000 liste, 2 C11, giunzioni non sicure respinte, GP36 integro |
| R1.2 ricorsione | PASS | 24 frame, 88.000 allocazioni, radici string/list/map/record mantenute; vecchio tagged exit 2 |
| R1.2 segmenti vivi | PASS | 25 liste di 50.000 elementi = 1.250.000 elementi; 12.000 temporanei; entrambi i backend exit 0; conservazione degli elementi indicizzati |

Le regressioni sono state realmente eseguite su Windows il 19 novembre 2026; le ricevute della ricorsione e della prova segmentata sono in `build_general/unified/MACRO_A_NATIVE_AUTO_GC_R12_*_GATE.json`. La prova del verificatore e' riproducibile tramite test Node.

## Esplorazioni non promosse

- **High-live estremo:** 74 liste da 100.000 elementi hanno superato 33 secondi e il processo e' stato terminato dal timeout. Nessuna prova di corruzione, ma neppure PASS di prestazioni/memoria.
- **A/B soglia sotto 8 MiB in compilatori isolati:** nei primi due confronti la politica precedente e quella adattiva hanno entrambe terminato con successo; un terzo tentativo e' stato interrotto per timeout della compilazione isolata. **Non esiste ancora un vantaggio A/B dimostrato.** Il test sperimentale omonimo e' marcato SKIP per evitare falsa certificazione.

## Checklist vincolante prossima macrofase

- [x] Verifica dei minimi operandi IR e fail-closed su mutazione avversaria.
- [x] Rifiuto fallthrough raggiungibile nel CFG.
- [x] Politica di soglia nel generatore PE64 opt-in, con regressione funzionale.
- [x] Gate ricorsione e pressione 88.000 allocazioni.
- [x] Gate liste segmentate e 1,25 milioni di valori conservati.
- [x] Compatibilita' storico `--ir43` e GP36 nelle suite eseguite.
- [ ] A/B riproducibile che dimostri beneficio della politica adattiva sotto pressione near-budget.
- [ ] Radici machine-level per ogni opcode/safepoint, incluse registrazioni spill, frame profondi e call ABI.
- [ ] Bound sulla distanza allocativa tra due safepoint e recovery quando una singola espressione esaurisce il budget.
- [ ] Stress 10.000 cicli; fault injection e fail-safe sotto OOM.
- [ ] Matrice General / native PE64, hardening PE64 (ASLR/unwind) e package pulito.

**Prossima scelta strategica:** non continuare micro-ottimizzazioni del collector senza benchmark. Completare la proprieta' di sicurezza delle radici e poi avanzare R2 (General nativo), R3 (hardening PE) e R4 (release).

**Risultato:** R1.2 **correzioni qualificate sul sottoinsieme testato**, ma **nessuna promozione del GC automatico come default**.
