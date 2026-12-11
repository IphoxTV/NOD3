# NOD3 — R3.B / N3TIR75 — UNWIND Windows x64 verificato sul runtime reale

**Data:** 20 novembre 2026  
**Workspace:** D:\PROJECTS\NOD3_GP22_WIN  
**Decisione:** **GO limitato esclusivamente al nuovo target sperimentale `--ir75-native-unwind`**; **NO-GO NOD3 1.0**. Il default IR43, ASLR IR74 e GP36 rimangono invariati.

## Implementazione

- Nuova opzione CLI `--ir75-native-unwind`, attiva soltanto durante la generazione del PE64 tagged. Il target IR75 è separato dall'ASLR IR74 e dall'auto-GC IR59.
- Per ogni funzione General: prologo x64 canonico con salvataggio RBX, RDI, R12, RBP e R13; frame 16-byte-aligned con puntatore stabile RBP, frame per funzione fino a 240 byte. Epilogo conforme alla sintassi LEA RSP,[RBP]+POP+RET.
- Per ogni thunk graph: salvataggio RBX, RDI, R12 e R13; frame temporaneo di 2304 byte e puntatore stabile R13. Le espressioni RPN sono **incorporate nel thunk soltanto in IR75**, per evitare una sottoroutine non descritta dalla tabella unwind durante un'eccezione. IR43 e IR74 mantengono l'emissione numerica originale.
- Il PE contiene sezioni `.pdata` e `.xdata` native, con voce `RUNTIME_FUNCTION` e `UNWIND_INFO` distinta per ogni funzione General e thunk graph, ordinate per RVA. Fino a 24 voci di metadata (una pagina raw per ciascuna sezione); il compilatore rifiuta profili non rappresentabili.
- Le sezioni storiche `.text/.data` e il layout PE di IR43/IR74/GP36 non vengono modificati dal target IR75. L'EXE del nuovo target non dipende da Python, browser o un runtime C esterno.

## Evidenza Windows realmente eseguita

| Gate | Esito e portata |
|---|---|
| `MACRO_A_R3B_IR75_NATIVE_UNWIND_SMOKE.test.cjs` | **PASS:** PE con `.pdata/.xdata`, eseguibile reale con exit 10, rifiuto graph fuori profilo iniziale senza sovrascrittura |
| `MACRO_A_R3B_IR75_VIRTUAL_UNWIND_GATE.test.cjs` | **PASS:** `RtlLookupFunctionEntry` e `RtlVirtualUnwind` reali ricostruiscono RIP, RSP e cinque registri nonvolatili da frame sintetico |
| `MACRO_A_R3B_IR75_FRAME_VARIANTS_GATE.test.cjs` | **PASS:** quattro dimensioni di frame General, inclusa 240 byte; tre rifiuti espliciti fail-closed |
| `MACRO_A_R3B_IR75_MULTIFUNCTION_GATE.test.cjs` | **PASS:** quattro funzioni, parametri e ricorsione Fibonacci, stesso exit 64 e output del tagged storico; unwind di tutte le quattro funzioni verificato da Windows |
| `MACRO_A_R3B_IR75_GRAPH_UNWIND_GATE.test.cjs` | **PASS:** due thunk graph (valutazione e seek) con mappe e risultati corretti; `RtlVirtualUnwind` su entrambi |
| `MACRO_A_R3B_IR75_REAL_EXCEPTION_GATE.test.cjs` | **PASS:** breakpoint `INT3` reale in funzione General; Windows VEH riceve CONTEXT vivo, `RtlVirtualUnwind` ricostruisce chiamante e registri, poi esecuzione riprende e leaf restituisce 7 |
| `MACRO_A_R3B_IR75_REAL_GRAPH_EXCEPTION_GATE.test.cjs` | **PASS:** due breakpoint Win64 nei thunk graph subito dopo il prologo, unwind e ripresa al chiamante del processo di prova |
| `MACRO_A_R3B_IR75_GRAPH_LIVE_OPERAND_GATE.test.cjs` | **PASS:** due breakpoint Win64 dentro la valutazione RPN **con un operando temporaneo ancora sullo stack**; ricostruzione del frame tramite R13 e ritorno al chiamante, senza chiamare il runtime graph oltre il trap |
| `MACRO_A_R2C_NATIVE_MULTI_PRINT_GATE.test.cjs` | **PASS regressione:** multi-print, due C11, GP36 congelato e PE tagged storico byte-identico |
| `MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.test.cjs` | **PASS regressione 10/10:** programmi General storici in IR43, confronto exit/stdout/file effects contro oracolo dual C11 |
| `MACRO_A_R3_IR74_ASLR_LOADER_GATE.test.cjs` | **PASS regressione:** 3 PE rilocati dal loader Windows, output corretti e byte storici conservati |

Tutte le prove con eccezioni avvengono in processi di test isolati, con finestre nascoste. Il C delle sonde di eccezione è solo **harness di prova**, non entra nel runtime degli EXE NOD3.

I report JSON si trovano in `build_general/unified/MACRO_A_R3B_*.json`. I gate pertinenti controllano hash del compilatore GP36 e ZIP congelata.

## Limiti: non confondere PASS con release

- **IR75 non è ancora un target completo**: i blob helper dedicati al formatter decimale, al parser degli argomenti e all'auto-GC non hanno metadata unwind; IR75 rifiuta i programmi che li richiedono. Un graph seguito da `print` multivalore può essere rifiutato. Gli altri helper e tutti i possibili punti d'interruzione non sono ancora stati qualificati.
- Il breakpoint reale dentro il graph è stato testato fino a un operando RPN vivo. Non dimostra la propagazione completa di eccezioni SEH con gestori di linguaggio o distruttori, né una stack walk attraverso tutte le chiamate WinAPI possibili.
- `--ir75-native-unwind` e `--ir74-native-aslr` sono esperimenti **separati**; nessun target con ASLR e unwind simultanei è ancora qualificato.
- L'auto-GC rimane opt-in in IR59, con root maps e coverage macchina non certificati. Non promuovere il GC in default.
- La conformità completa dell'ABI Windows x64, inclusi allineamento di RSP in ogni istruzione e stack probing dei frame eccezionali, resta da verificare. Le prove di ripresa dopo breakpoint sono evidenza locale, non una certificazione formale di ogni frame.
- Input/file grandi, Unicode, crash recovery, pacchetto standalone e target Linux/macOS rimangono aperti.

## Prossime macrofasi

1. **R3.C:** qualificare, prima in target separato, una modalità che combini **ASLR + unwind** con cinque sezioni PE e rebase reale Windows; nessun cambio ai flag preesistenti.
2. **R3.D:** estendere il metadata coverage ai blob helper senza introdurre prologhi fittizi; eseguire eccezioni mirate nei percorsi di file, formatter, GC.
3. **R3.E:** root maps, stabilità del GC sotto fault injection e sicurezza a lungo termine.
4. **R4:** standalone Windows con test a freddo e manifest versionato.

**Verdetto:** R3.B IR75 **GO limitato**, NOD3 1.0 **NO-GO**.
