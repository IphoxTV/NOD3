# NOD3 — R3.D / N3TIR77 — Helper runtime e unwind nativo

**Data:** 20 novembre 2026  
**Workspace:** D:\PROJECTS\NOD3_GP22_WIN  
**Decisione:** **GO limitato per gli helper qualificati in `--ir76-native-aslr-unwind`**. **NOD3 1.0 NO-GO**. Nessuna promozione a default o modifica al GP36 congelato.

## Interventi effettuati nel codice

- **N69 parser argomenti:** UNWIND_INFO con due UWOP_SAVE_NONVOL per RBX/RDI salvati negli home slot. Nessuna modifica al blob parser. 7/7 casi Windows in parità con IR43; due veri breakpoint INT3 con RtlVirtualUnwind e continuazione del parsing, e un caso misto General+graph+args.
- **GC esplicito:** IR76 aggiunge un RBP stabile al prologo del collector n45. Metadata per otto registri nonvolatili, senza modificare l'emissione IR43. Esecuzione del collector in parità con IR43; due veri breakpoint INT3 prima e dopo l'allocazione scratch da 16 byte su RSP; ricostruzione del chiamante con RtlVirtualUnwind. Lo storico stress GC passa: 12 cicli e 72k temporanei, high-count fallback e OOM bounded.
- **Formatter numerico n63:** la sua immagine macchina originale di 6754 byte è stata confrontata byte-per-byte con il codice ricostruito da un vero oggetto COFF MSVC; SHA-256 del codice `e324a4046ad23db44c3a576280aa84c67384fdbc62ce74a8bb4d1c576a70a637`. Da quell'oggetto sono stati estratti **19 RUNTIME_FUNCTION, 228 byte di .pdata, 344 byte di .xdata** e **57+42 relocazioni COFF**, incluse informazioni unwind concatenate (CHAININFO), confluite nell'header `src/nod3_ir77_decimal15_unwind.h`. Il generatore PE64 applica le rilocazioni ai nuovi RVA e ordina la directory eccezioni. Non vengono simulati prologhi fittizi.
- **Formatter eseguito:** output identico a IR43. Su Windows **quattro breakpoint INT3 effettivi** verificano formatter principale, due routine numeriche e una regione con CHAININFO. `RtlVirtualUnwind` ricostruisce i chiamanti ed il calcolo prosegue.
- **Tutte le funzioni nella stessa immagine:** una funzione General + due thunk graph + GC + args + 19 record formatter = **24/24 metadata unwind**, in un unico PE64 con `.text/.data/.reloc/.pdata/.xdata`. Quattro casi CLI eseguono graph/seek, collection, GC e conversione decimale in parità con IR43. Nel medesimo processo una sonda forza il rebase occupando l'ImageBase letto **dal file su disco**, quindi verifica **24/24 RtlLookupFunctionEntry Windows** e i record chained. Il tentativo di emettere una venticinquesima voce è rifiutato senza sovrascrivere l'EXE precedente.
- **Diagnostica aggiornata:** per superamento dei 24 metadata unwind, il compilatore indica esplicitamente `IR77 unwind capacity exceeded (24 records)`. I vecchi test negativi R3.C ora verificano questo vero limite, non la precedente mancanza del formatter.

## Gate Windows realmente eseguiti

| Gate | Stato | Copertura |
|---|---|---|
| `MACRO_A_R3D_FORMATTER_METADATA_GENERATOR.test.cjs` | PASS | COFF originale .text byte-identico, metadata MSVC 19 record e relocazioni verificate |
| `MACRO_A_R3D_IR77_FORMATTER_SMOKE_GATE.test.cjs` | PASS | PE con formatter 19+1 descrittori, stessa conversione decimale di IR43 |
| `MACRO_A_R3D_IR77_FORMATTER_REAL_EXCEPTION_GATE.test.cjs` | PASS 4/4 | INT3 reali, unwind di helper numerici e CHAININFO |
| `MACRO_A_R3D_IR77_ALL_HELPERS_GATE.test.cjs` | PASS | 24/24 record risolti dal loader dopo rebase forzato, quattro casi runtime equivalenti a IR43, fail-closed per il 25° |
| `MACRO_A_R3D_IR76_ARGS_PARITY_GATE.test.cjs` | PASS 7/7 | Args parser, exact home-slot metadata |
| `MACRO_A_R3D_IR76_ARGS_REAL_EXCEPTION_GATE.test.cjs` | PASS 2/2 | INT3 reali nel parser N69 |
| `MACRO_A_R3D_IR76_ARGS_GRAPH_MIXED_GATE.test.cjs` | PASS | General+graph+args ed eccezioni sul parser nello stesso PE |
| `MACRO_A_R3D_IR76_GC_RUNTIME_GATE.test.cjs` | PASS | GC esplicito, stack frame canonico e metadati |
| `MACRO_A_R3D_IR76_GC_REAL_EXCEPTION_GATE.test.cjs` | PASS 2/2 | INT3 reali nel GC, anche dopo modifica temporanea di RSP |
| `MACRO_A_NATIVE_GC_REPEATED_GATE.test.cjs` | PASS regressione | 12 cicli GC, 72k temporanei e gestione OOM bounded |
| `MACRO_A_R3C_IR76_FAIL_CLOSED_GATE.test.cjs` | PASS | Errori graph e limite unwind 25° record, nessun overwrite |
| `MACRO_A_R3C_IR76_COMBINED_GATE.test.cjs` | PASS regressione | Rebase reale e due eccezioni graph nello stesso processo |
| `MACRO_A_R3B_IR75_MULTIFUNCTION_GATE.test.cjs` | PASS regressione | Quattro funzioni con ricorsione e frame unwind distinti |
| `MACRO_A_R2C_NATIVE_MULTI_PRINT_GATE.test.cjs` | PASS regressione | PE storico, due C11 e GP36 preservati |
| `MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.test.cjs` | PASS regressione 10/10 | Dieci programmi General originali, exit/stdout/file effects |

Le ricevute JSON di gate sono in `build_general/unified/MACRO_A_R3D_*.json`, oltre ai gate storici R2/R3. I test negativi storici R3.B e R3.C sono stati aggiornati: per la prova del 25° record usano un graph con vera dichiarazione `seek`, così il rifiuto è attribuibile alla capacità unwind e non a un errore di parsing del graph. Entrambi i gate sono stati rieseguiti PASS, senza sovrascrivere gli EXE di prova. Il codice dei harness C è esclusivamente per il testing su Windows.

## Limiti e rischi ancora non chiusi

1. **L'API lookup non prova tutte le possibili eccezioni.** Sono state testate reali eccezioni nei percorsi selezionati di General, graph, GC, N69 e formatter; non ogni istruzione, ogni frame annidato o il rilascio automatico tramite SEH completo.
2. **Limite strutturale di 24 record unwind:** è un limite deliberato dell'immagine PE64 generata (512 byte raw per .pdata e .xdata). Non è la capacità massima del formato PE o di Windows. Una futura versione dovrà supportare metadati di dimensione dinamica prima di parlare di full General.
3. **ASLR con .reloc padding-only:** il codice macchina verificato usa accessi RIP-relative; l'audit universale di eventuali indirizzi VA assoluti e i fixup DIR64 futuri non sono ancora qualificati.
4. **GC automatico distinto:** IR59 rimane opt-in separato. IR76 qualifica la chiamata GC esplicita, non root maps di tutti i safepoint o fault injection del collector sotto stress.
5. **Prodotto non finito:** full ABI/all-path stack alignment e prologhi/epiloghi in ogni scenario, SEH, Unicode/I/O grandi, cold-start standalone senza toolchain e target ELF/Mach-O per Linux/macOS restano aperti.

## Prossima macrofase

**R3.E**: sostituire il limite statico 24 con una emissione PE64 a metadata dinamici (RUNTIME_FUNCTION e UNWIND_INFO arbitrari entro budget), senza cambiare i binari storici; aggiungere audit di RVA e fixup/indirizzi assoluti; poi qualificare l'ABI Windows sotto eccezioni e input avversari. Soltanto dopo valutare packaging 1.0.

**Verdetto: R3.D GO limitato, NOD3 1.0 NO-GO.**
