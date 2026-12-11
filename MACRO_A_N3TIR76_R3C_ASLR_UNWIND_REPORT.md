# NOD3 — R3.C / N3TIR76 — ASLR e unwind insieme in PE64

**Data:** 20 novembre 2026  
**Workspace Windows:** D:\PROJECTS\NOD3_GP22_WIN  
**Decisione:** **GO limitato SOLO per il nuovo target sperimentale `--ir76-native-aslr-unwind`; NOD3 1.0 NO-GO.**

## Risultato: un unico PE64 con cinque sezioni

L'emitter produce su esplicita richiesta:

    cd /d D:\PROJECTS\NOD3_GP22_WIN
    build_general\unified\nod3c_unified.exe --ir76-native-aslr-unwind examples\general_ir\ir75_recursive_unwind.n3 build_general\unified\ir76_demo.exe
    build_general\unified\ir76_demo.exe

Il file ha le sezioni **.text, .data, .reloc, .pdata e .xdata**. Una nuova intestazione PE da 1024 byte contiene i cinque section header. Gli RVA e gli offset raw della rilocazione precedono correttamente le tabelle di unwind, senza sovrapposizioni:

- **.reloc**: directory base relocation di 12 byte (512 byte raw file-aligned), DYNAMIC_BASE|HIGH_ENTROPY_VA abilitati, NX_COMPAT preservato.
- **.pdata**: una struttura RUNTIME_FUNCTION per ogni funzione General e thunk graph supportato, fino a 24 entry.
- **.xdata**: strutture UNWIND_INFO per i prologhi x64 realmente emessi (RBP frame General e R13 frame graph).
- **.text/.data**: byte-identici rispetto alla generazione IR75 di unwind dello stesso programma testato. I vecchi target IR43, IR74, IR75 e GP36 non hanno subito modifiche al formato o alla modalità predefinita.

**Limitazione architetturale ancora aperta:** la .reloc contiene due entry IMAGE_REL_BASED_ABSOLUTE di padding e non contiene fixup DIR64 per ipotetici futuri VA assoluti. Il codice attuale verificato usa riferimenti RIP-relative e funziona rilocato; questo non certifica eventuali nuove istruzioni che incorporino indirizzi assoluti.

## Gate Windows eseguiti e risultati

| Gate | Risultato | Evidenza |
|---|---|---|
| `MACRO_A_R3C_IR76_COMBINED_GATE.test.cjs` | **PASS** | Compilatore e due sonde C native costruiti sul PC; confronto IR74/IR75/IR76 dello stesso programma graph, che esegue valutazione, seek e input da stdin, con stdout ed exit uguali |
| Immagine combinata a 5 sezioni | **PASS** | RVA, flags, dimensioni e ordine sezioni verificati, directory reloc e unwind non sovrapposte, .text/.data IR76 identiche a IR75 |
| Loader Windows reale | **PASS** | Nuovo EXE caricato fuori dalla base preferita, output graph dopo rebase identico e codice d'uscita 0 |
| RtlLookupFunctionEntry + RtlVirtualUnwind | **PASS 4/4** | Nella nuova immagine vengono riconosciute e verificate due funzioni General e due thunk graph |
| **Stessa istanza: rebase + eccezioni** | **PASS** | Sonda `ir76_graph_rebased_real_exception_probe.c` legge l'ImageBase **dal PE su disco prima del load** e occupa quel range, forzando Windows a collocare il PE altrove; nel **medesimo processo rilocato** vengono generati due veri INT3 dentro graph/seek, mentre un operando RPN è ancora sullo stack; unwind e ripresa corretti |
| `MACRO_A_R3C_IR76_REAL_LEAF_EXCEPTION_GATE.test.cjs` | **PASS** | Breakpoint reale su funzione General IR76, VEH + RtlVirtualUnwind, ripresa con risultato numerico 7 |
| `MACRO_A_R3C_IR76_FAIL_CLOSED_GATE.test.cjs` | **PASS 4/4** | 17 nodi, 5 input, 5 moduli graph e formatter helper non supportato rifiutati; vecchio EXE preservato |
| `MACRO_A_R3C_IR76_README_SMOKE_GATE.test.cjs` | **PASS** | Il comando documentato nel README compila realmente `ir75_recursive_unwind.n3` in un PE64 a 5 sezioni, avviato su Windows con output `N3TIR75` e exit 64 |
| `MACRO_A_R3B_IR75_MULTIFUNCTION_GATE.test.cjs` | **PASS regressione** | Quattro funzioni ricorsive e relative metadata nel vecchio IR75 |
| `MACRO_A_R3B_IR75_GRAPH_LIVE_OPERAND_GATE.test.cjs` | **PASS regressione** | Due INT3 graph IR75 con valore RPN vivo sullo stack |
| `MACRO_A_R3_IR74_ASLR_LOADER_GATE.test.cjs` | **PASS regressione 3/3** | Loader Windows riloca tre PE storici in modo indipendente |
| `MACRO_A_R2C_NATIVE_MULTI_PRINT_GATE.test.cjs` | **PASS regressione** | Output di IR43 e dual C11, PE tagged byte-identico e GP36 invariato |
| `MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.test.cjs` | **PASS regressione 10/10** | Corpus General storico, confronto exit, stdout SHA-256 ed effetti file contro oracolo dual-C11 |

La sonda iniziale di rebase confrontava erroneamente l'ImageBase **in memoria** con l'indirizzo caricato: Windows aveva aggiornato l'header in memoria e il confronto risultava inutilizzabile. Il gate è stato corretto leggendo il valore dal **file PE originario su disco**, occupando quella regione con VirtualAlloc ed effettuando il confronto con il mapping reale. La prova finale **stessa istanza rilocata + breakpoint** è PASS; i tentativi intermedi falliti restano esplicitamente registrati nel lavoro, non sono considerati risultati finali positivi.

Ricevute JSON sotto `build_general/unified/`:
- `MACRO_A_R3C_IR76_COMBINED_ASLR_UNWIND_GATE.json`
- `MACRO_A_R3C_IR76_REAL_LEAF_EXCEPTION_GATE.json`
- `MACRO_A_R3C_IR76_FAIL_CLOSED_GATE.json`
- `MACRO_A_R3C_IR76_README_SMOKE_GATE.json`

## Limiti: non dichiarare la release completa

1. **Full General non qualificato con IR76:** formatter decimale, parser argomenti e auto-GC usano blob helper esterni che non hanno descrittori unwind. Il compilatore rifiuta i programmi che li richiedono anziché generare un eseguibile con stack walk apparentemente affidabile ma falso.
2. Le sonde con INT3 intercettano eccezioni controllate e recuperano i frame, ma non dimostrano **gestori SEH di linguaggio**, crash recovery generale o ogni caso ABI/call frame.
3. Il nuovo IR76 **non promuove il GC**: auto-GC IR59 rimane un esperimento opt-in separato. Root maps complete, fault injection del collector, guard page e ownership sono aperti.
4. Il formato .reloc senza DIR64 funziona nei campioni RIP-relative verificati ma non ha controllo automatico completo contro future VA assolute.
5. Unicode, file oltre 32KiB, certificazione I/O sotto fault e packaging Windows standalone a freddo rimangono aperti. Linux/macOS richiedono target binari propri.

## Prossime macrofasi

- **R3.D — helper unwind coverage:** individuare tutte le funzioni out-of-line emesse dal compilatore (formatter `n63`, arg parser `n69`, auto-GC `n45`) e fornire descrizioni soltanto quando i prologhi e gli epiloghi sono realmente compatibili; testare eccezioni nei relativi corpi macchina.
- **R3.E — relocation/ABI gate:** verifiche statiche dei riferimenti a VA assoluti, allineamento dello stack lungo ogni WinAPI call, guard-page/fault-injection.
- **R3.F — GC affidabile:** root maps qualificate e benchmark comportamentali, prima di decidere se abilitare auto-GC di default.
- **R4 — prodotto:** build portabile firmabile, cold-start fuori ambiente MSVC, artefatti versionati e release gates indipendenti.

**Verdetto:** R3.C IR76 **GO limitato**, **NOD3 1.0 NO-GO**.
