# NOD3 — N3TIR74 / R3.A — ASLR sperimentale PE64

Data: 19 novembre 2026. Workspace: D:\PROJECTS\NOD3_GP22_WIN.

**Decisione: GO limitato per --ir74-native-aslr opt-in. NOD3 1.0 NO-GO.** I percorsi storici --ir43-native-tagged, --ir59-native-auto-gc e GP36 non sono stati promossi o sostituiti.

## Evidenza iniziale

Il gate MACRO_A_R3_PE_IMAGE_SECURITY_AUDIT.test.cjs ha ispezionato ed eseguito 3 PE64:
- PE AMD64 con .text RX, .data RW, NX_COMPAT dichiarato.
- Assenti DYNAMIC_BASE, .reloc e la directory eccezioni/unwind .pdata/.xdata.
- ImageBase preferito 0x140000000. Non basta il solo flag NX per certificare DEP in ogni scenario.

Il precedente MACRO_A_R3_ASLR_LOADER_EXPERIMENT.test.cjs aveva dimostrato in una copia PE isolata che un blocco .reloc di 12 byte con 2 entry ABSOLUTE e DYNAMIC_BASE/HIGH_ENTROPY_VA bastava al loader Windows per collocare il programma graph a 0x7ff785dd0000, con output conservato.

## Implementazione nel compilatore reale

- src/nod3c_unified_entry.c: nuovo comando --ir74-native-aslr e stato opt-in dedicato; il reset è esplicito dopo l'emissione, senza cambio delle modalità legacy.
- src/nod3_ir36_c11_emit.h: selezione del nuovo target dentro il solo frontend tagged PE64.
- src/nod3_native_pe64_gp29.c: terza sezione .reloc da 512 byte raw, directory base relocation da 12 byte, flag DYNAMIC_BASE e HIGH_ENTROPY_VA, SizeOfImage e numero sezioni coerenti. Le sezioni .text e .data conservano i byte dell'emissione stabile.

Comando di prova Windows:

    cd /d D:\PROJECTS\NOD3_GP22_WIN
    build_general\unified\nod3c_unified.exe --ir74-native-aslr examples\general\graph_bridge.n3 build_general\unified\graph_aslr.exe
    build_general\unified\graph_aslr.exe

**Attenzione tecnica:** .reloc contiene SOLO due entry IMAGE_REL_BASED_ABSOLUTE di padding; non contiene fixup DIR64. L'implementazione attuale usa indirizzamenti RIP-relative per codice/dati e nei campioni osservati non richiede VA assoluti. Non è però certificato che ogni futuro emitter manterrà tale vincolo. Il nuovo flag resta opt-in e deve essere accompagnato da ulteriori controlli statici e runtime prima della promozione a default.

## Gate realmente eseguiti

| Gate | Esito | Evidenza |
|---|---|---|
| MACRO_A_R3_PE_IMAGE_SECURITY_AUDIT.test.cjs | PASS audit, release NO-GO | Tre PE originali caricati; header NX e sezioni W^X, nessun ASLR/unwind |
| MACRO_A_R3_ASLR_LOADER_EXPERIMENT.test.cjs | PASS | Rebase reale con copia isolata, output graph conservato |
| MACRO_A_R3_IR74_ASLR_LOADER_GATE.test.cjs | PASS 3/3 | Esecutivi reali core, graph e lock/atomic rilocati dal loader Windows a 0x7ff7d0bb0000, 0x7ff79bd60000 e 0x7ff6f0fe0000, tutti diversi dalla base preferita |
| MACRO_A_R3_IR74_GENERAL_10_RUNTIME_GATE.test.cjs | PASS 10/10 | Dieci programmi General originali nel nuovo target: exit, SHA-256 stdout ed effetti file in parità con ricevuta storica dual-C11; sezioni .reloc e flag ASLR/NX controllati |
| MACRO_A_R3_IR74_FAIL_CLOSED_GATE.test.cjs | PASS | Limiti graph 17 nodi, 5 input, 5 moduli; errore senza sovrascrittura EXE precedente |
| MACRO_A_R2C_NATIVE_MULTI_PRINT_GATE.test.cjs | PASS regressione | PE tagged storico byte-identico, GP36 e ZIP invariati |
| MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.test.cjs | PASS 10/10 regressione | Tutti i programmi General storici restano funzionanti nel default tagged |

Ricevute in build_general/unified: MACRO_A_R3_PE_IMAGE_SECURITY_BASELINE.json, MACRO_A_R3_ASLR_LOADER_EXPERIMENT.json, MACRO_A_R3_IR74_ASLR_LOADER_GATE.json, MACRO_A_R3_IR74_GENERAL_10_RUNTIME_GATE.json, MACRO_A_R3_IR74_FAIL_CLOSED_GATE.json.

**Correzione durante il consolidamento:** la prima versione del gate 10/10 IR74 sovrascriveva la ricevuta R2.D perché utilizzava lo stesso nome. Il gate è stato corretto con destinazione JSON distinta; entrambi i gate sono stati rieseguiti PASS e hanno rigenerato ricevute indipendenti. I programmi originali non sono stati modificati.

## Limiti e criteri di rilascio

1. **Unwind Windows x64 assente:** nessun .pdata/.xdata, stack walking, SEH e unwinding su frame nativi non qualificati.
2. **GC non promosso:** IR74 usa GC esplicito, mentre --ir59-native-auto-gc rimane un esperimento separato opt-in. Non sono stati combinati.
3. **ASLR non universale:** tre rebase reali e 10/10 app con output corretto non dimostrano la correttezza di ogni futura istruzione emessa; i fixup non sono completi per eventuali future VA assolute.
4. **Hardening e distribuzione:** audit root maps, comportamento sotto eccezioni, input/file grandi e Unicode, crash recovery e packaging su Windows indipendente ancora aperti.
5. **Piattaforme:** gli EXE sono PE64 Windows. Linux e macOS richiedono un diverso formato binario e un percorso di target dedicato.

## Prossime macrofasi

- R3.B: inventario delle funzioni native e dei prologhi, generazione di unwind .pdata/.xdata corretta e verifica reale con Windows, senza dichiarare GO con soli header.
- R3.C: audit delle istruzioni contenenti riferimenti VA assoluti, fault injection e rebase di ogni nuovo opcode/feature.
- R3.D: root maps e sicurezza dell'auto-GC prima di valutare un eventuale default.
- R4: versione 1.0, pacchetto portabile e prova a freddo fuori dalla toolchain di sviluppo.

**Conclusione: R3.A GO limitato per --ir74-native-aslr. NOD3 1.0 NO-GO.**
