# NOD3 — R3.F2 / R3.G3 / R4.1 — Consolidamento Windows

**Data:** 20 novembre 2026
**Percorso:** `D:\PROJECTS\NOD3_GP22_WIN`
**Stato:** **preview Windows GO limitato, NOD3 stabile 1.0 NO-GO.**

## 1. Novità implementate

### R3.F2 — Verifica ABI Win64 (nessun cambiamento ai backend storici)

Nuovi strumenti:

- `tests/fixtures/ir80_general_body_unwind_probe.c` e gate `MACRO_A_R3F2_GENERAL_FRAME_MATRIX_GATE.test.cjs`: su un PE64 IR79 reale con 32 funzioni General, la sonda riconosce effettivamente quattro classi di frame **64, 96, 144, 240 byte** e invoca Windows `RtlLookupFunctionEntry` e `RtlVirtualUnwind` su tre profondità di stack simulate. **PASS 96/96**. Recuperati RIP/RSP e RBX/RDI/R12/RBP/R13 attesi. Non sono 96 INT3 reali.
- `tests/fixtures/ir80_real_prologue_epilogue_probe.c` e gate `MACRO_A_R3F2_REAL_PRO_EPILOGUE_GATE.test.cjs`: quattro PE64 IR79 con frame 64/96/144/240 e una funzione leaf invocata realmente. In ogni programma si inseriscono temporaneamente **8 INT3 nel prologo + 7 INT3 nell'epilogo**, si interroga `RtlVirtualUnwind`, si ripristina il byte originario, si riprende l'esecuzione e si verifica il valore. **PASS 60/60 INT3 reali** (32 prologo e 28 epilogo). Test su **una funzione leaf per classe di frame**: non è una certificazione del full SEH/all-path.

### R3.G3 — Memoria reale e confine del budget

- `MACRO_A_R3G3_NEAR_BUDGET_GATE.test.cjs`: **PASS**, IR59 e IR79 su 145 liste da 50.000 valori ciascuna, riferimenti vivi, 12.000 liste temporanee; `memory_used()` supera **45.000.000 byte** senza perdere il contenuto. Un'esecuzione per profilo: IR59 ~15,96 s, IR79 ~17,62 s. Valori indicativi, non benchmark ripetuti né dimostrazione della soglia esatta 64 MiB.
- `MACRO_A_R3G3_OOM_BOUNDARY_GATE.test.cjs`: **PASS**, IR79 tenta di trattenere 180 liste da 50.000 valori (richiesta oltre il budget nominale **64 MiB**); il processo termina con **exit 2**, senza crash, senza messaggio di successo e senza creare file. Esecuzione ~7,54 s. Questo dimostra **fail-closed** su questo caso, non il recupero dall'OOM dentro il programma.

### R4.1 — ZIP riproducibile e convalida della distribuzione

- `tests/helpers/deterministic_zip.cjs`: nuovo writer ZIP32/DEFLATE con ordine canonico dei nomi, timestamp DOS fisso, CRC32, senza dipendenze esterne. Rifiuta path traversal e nomi duplicati, senza ZIP64.
- `MACRO_A_R4_PREVIEW_PACKAGE_GATE.test.cjs`: genera due archivi dallo stesso payload con ordini di input opposti, confronta ogni byte, riesegue la generazione una seconda volta e conferma la stessa SHA. L'archivio viene **estratto davvero** con PowerShell in una cartella isolata; il compilatore estratto compila e lancia IR76 (3 combinazioni argv) e IR79 (esempio GC) con PATH privo di MSVC. Nessuna prova su un Windows privo fisicamente dei tool di sviluppo.
- Corretto il manifest: `auto_gc_combined_with_unwind:true` per il nuovo profilo IR79.

## 2. Preview privata aggiornata

`build_general/release/NOD3_R4_1_NATIVE_PREVIEW_WIN64.zip`

**Dimensione:** 329.353 byte.

**SHA-256:** `88c80274c67aa9afc876da34695a84a7f4c140993e548b2cd1b51dc8417dfbf7`.

Il vecchio `NOD3_R3G2_NATIVE_PREVIEW_WIN64.zip` è rimasto conservato come checkpoint; non sono stati cancellati file o artefatti storici.

**Difetto corretto in verifica finale:** la prima versione del nuovo script scriveva la SHA di R4.1 nel file checksum nominato R3.G2. Ho ripristinato il checksum originale R3.G2 (`ae0abf3954b7416aca1b2ea34aacc03d7c11c0ad353c9b49a7a5af1987da7a9f`), assegnato a R4.1 il proprio file `NOD3_R4_1_NATIVE_PREVIEW_WIN64_SHA256.txt` e aggiunto un controllo che **rifiuta l'alterazione del checksum storico**. La ZIP storica non è stata sovrascritta.

**SHA compilatore unificato:** `eb5de435a2937ec29beb1b9863443f35b1556dbec2d439e6468731b287507e59`.

**SHA GP36 EXE congelato:** `edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`.

**SHA GP36 ZIP congelata:** `2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`.

La generazione ZIP è riproducibile **a parità di payload e della stessa implementazione Node/zlib**, non è stata verificata bit-identica fra compilatori/OS/zlib differenti.

## 3. Gate consolidati

`build_general/unified/NOD3_R4_RELEASE_READINESS_MATRIX.json`: **15/15 ricevute coerenti** con l'hash del compilatore corrente. Il controllo `--verify` del runner di accettazione è PASS.

I gate R3.F2 (96 + 60), R3.G3 (heap 45 MB + OOM) e R4.1 sono stati eseguiti in questa sessione. I gate precedenti restano documentati dalle loro ricevute correnti; la suite complessiva storica non è stata rieseguita integralmente in un unico comando.

Comandi Windows nella radice:

```bat
RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat --verify
RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat
RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat --deep
```

`--verify` controlla hash, ricevute e ZIP **senza rieseguire i gate costosi**; le altre modalità eseguono in sequenza i gate selezionati, interrompendosi al primo errore. Non si confondano i due tipi di verifica.

## 4. Decisione strategica e blocchi rimasti

**Progressi effettivi:** x64 unwind di General verificato su 32 funzioni, frame varianti e 60 eccezioni vere; GC con molti riferimenti vivi e comportamento di OOM controllato nel caso testato; prima preview ZIP stabile in byte con distribuzione verificata dopo estrazione.

**Limiti non risolti per 1.0:**

1. SEH/ABI su **tutti** gli helper, ogni punto di fault e tutti i flussi, oltre ai siti campionati. Non abilitare IR79 come default.
2. Root/safepoint GC completi su tutte le forme di programma, fault injection e gestione dell'OOM **senza terminare il processo**. L'allocazione enorme dentro un'espressione può ancora fallire prima del safepoint successivo.
3. Policy futura dei VA assoluti e relocation `DIR64`. L'attuale `.reloc` è padding ABSOLUTE e si dipende dal codice RIP-relative.
4. Native I/O Unicode e grandi file; test filesystem ostile, diagnostiche consistenti. NOD3 non è sandbox per codice non attendibile.
5. Windows veramente pulito/VM, Linux GCC/Clang sulla stessa revisione, macOS C11, contratto pubblico tra target C11 e PE64 e licenza.
6. Benchmark riproducibile su veri programmi (compilazione, memoria, run time), non soltanto one-shot.

**Prossimo miglioramento prioritario:** audit ABI/fault sugli helper a funzioni annidate, contratti di I/O native/fallback Unicode, test cross-platform dell'emissione C11 sul medesimo commit. Evitare nuove varianti del compilatore e microtest ridondanti.

**Verdetto:** R3.F2 / R3.G3 / R4.1 **GO limitato**; NOD3 1.0 **NO-GO**.
