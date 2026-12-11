# NOD3 — R3.E / N3TIR78 — Unwind metadata PE64 dimensionati

**Data:** 20 novembre 2026  
**Workspace:** D:\PROJECTS\NOD3_GP22_WIN  
**Decisione:** GO limitato sui target sperimentali --ir75-native-unwind e --ir76-native-aslr-unwind. NOD3 1.0 resta NO-GO.

## Modifiche implementate

- src/nod3_native_pe64_gp29.c: rimossi i 512 byte raw fissi di .pdata e .xdata. La .pdata usa 12 byte per RUNTIME_FUNCTION, mentre .xdata usa 20 byte per frame native più 4 per GC quando necessario e i 344 byte COFF formatter quando richiesti. Raw allineati a 512 byte, RVA a 4096 e offset .xdata calcolato dopo la vera dimensione raw .pdata.
- Il tracking dei frame native passa da 32 a 96; il numero dei record fisici puo' includere anche i 19 del formatter COFF. Il budget metadati è esplicitamente limitato a 64KiB per sezione. Il formato resta bounded, non infinito.
- src/nod3_ir43_tagged_emit.h: niente limite statico di 24 voci. Il target unwind opt-in usa il massimo di 32 funzioni del frontend typed. Lo storico IR43 resta a 16 funzioni.
- src/nod3c_unified_entry.c: --help chiarisce la differenza. Nessun nuovo flag predefinito.
- Sotto una pagina da 512 byte rimangono layout e offset storici. Test di regressione IR43/IR74/IR75 PASS.

## Evidenze effettive Windows

- MACRO_A_R3E_IR78_DYNAMIC_UNWIND_GATE.test.cjs: PASS. Una immagine con 31 funzioni General, 2 graph thunk, GC, args e 19 record formatter ha 54/54 lookup tramite RtlLookupFunctionEntry dopo rebase reale Windows. Quattro esecuzioni in parità con General C11.
- La stessa suite genera una variante al massimo frontend: 32 funzioni General più helper, 55/55 record riconosciuti dal loader dopo rebase e runtime valido.
- Dimensioni verificate sulla prima immagine: .pdata dati 648 B, raw 1024 B; .xdata dati 1048 B, raw 1536 B. Offset raw e virtual non si sovrappongono.
- MACRO_A_R3D_IR77_ALL_HELPERS_GATE.test.cjs: PASS. I 24 record precedenti sono conservati, il 25° è ora compilato ed eseguito; una sorgente con 34 funzioni viene rifiutata senza sovrascrivere l'EXE.
- MACRO_A_R3B_IR75_FRAME_VARIANTS_GATE.test.cjs e MACRO_A_R3C_IR76_FAIL_CLOSED_GATE.test.cjs: PASS con i nuovi veri limiti, eliminando le vecchie aspettative di errore sul 25° record.
- MACRO_A_R3C_IR76_COMBINED_GATE.test.cjs: PASS, ASLR ed INT3 graph con unwinding nello stesso processo realmente rilocato.
- MACRO_A_R3B_IR75_MULTIFUNCTION_GATE.test.cjs: PASS, ricorsione e frame multipli.
- MACRO_A_R3D_IR77_FORMATTER_REAL_EXCEPTION_GATE.test.cjs: PASS, quattro breakpoint nella routine formatter/CHAININFO.
- MACRO_A_R3D_IR76_GC_REAL_EXCEPTION_GATE.test.cjs: PASS, due breakpoint nel GC.
- MACRO_A_R2C_NATIVE_MULTI_PRINT_GATE.test.cjs: PASS, PE storico e GP36 preservati e confronto dual C11.
- MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.test.cjs: PASS 10/10 applicazioni originali General, con stdout e file effects storici confermati.
- MACRO_A_R3E_CLI_RELEASE_AUDIT.test.cjs: PASS, versione ancora 1.0 HOLD e help aggiornato.

Ricevuta: build_general/unified/MACRO_A_R3E_IR78_DYNAMIC_UNWIND_GATE.json. Compilatore unificato SHA-256 dopo build: 2cf97d187dbb68c0b919a41e6bc147a399c91905b0b1aae7dd3de13bb92dd9ae. GP36 congelato: edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798. ZIP GP36 congelata: 2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a.

## Limiti e condizioni di GO

I 54/55 record sono stati riconosciuti dal loader Windows, NON sottoposti tutti a un INT3 reale indipendente. Le prove di eccezione reale si riferiscono ai percorsi specifici General, graph, GC, args e formatter dei relativi gate. Non sono certificati tutti i percorsi ABI, il full SEH e le root maps di auto-GC. La .reloc usa solo padding ABSOLUTE; eventuali futuri VA assoluti richiederebbero veri fixup DIR64. Non è stato eseguito l'intero catalogo di test in un unico run. Nessuna release 1.0 qualificata.

La macrofase consigliata non è aggiungere altre feature: prima audit PE/ABI, definizione delle due linee di prodotto General C11 e PE64 preview, packaging a freddo Windows e una suite di accettazione compatta.

Vedere NOD3_FULL_PROJECT_AUDIT_2026-11-20.md.
