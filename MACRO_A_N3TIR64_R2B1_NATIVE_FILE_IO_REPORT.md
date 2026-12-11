# NOD3 — N3TIR64 / R2.B1: file I/O General diretto nel PE64

**Data:** 19 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decisione:** **GO limitato** per quattro builtin WinAPI; **M2 e NOD3 1.0 ancora NO-GO**. GC automatico resta opt-in.

## Nota successiva — N3TIR65 / R2.B2, 19 novembre 2026

Il rapporto R2.B1 resta il checkpoint storico. N3TIR65 ha corretto un'assunzione di sicurezza nel pathname: gli input managed **non garantiscono un byte NUL oltre la lunghezza**. Ora si copiano i byte validati in un buffer Win64 temporaneo, con terminatore scritto esplicitamente. N3TIR65 ha inoltre completato `try_read_text` e `try_write_text`, aggiungendo test mappe `ok/value/error`, errore heap `memory_budget` e due oracoli General C11. Il gate negativo di R2.B1 ora rifiuta `try_write_text_atomic`, non piu' `try_read_text`. Rapporto attuale: `MACRO_A_N3TIR65_R2B2_TRY_FILE_IO_REPORT.md`.

## Implementazione verificata

**Nuovo `src/nod3_ir64_native_file_io.h`:**

| Builtin | Realizzazione x64 | Contratto nativo |
|---|---|---|
| `read_text(path)` | `CreateFileA`, `GetFileSize`, allocazione gestita N3TIR44, `ReadFile`, `CloseHandle` | file obbligatoriamente esistente, massimo **32768 byte**, risultato stringa managed; rifiuta byte NUL, errori e letture corte |
| `write_text(path,text)` | `CreateFileA` con `CREATE_ALWAYS`, `WriteFile`, `CloseHandle` | crea/tronca, restituisce il numero di byte; **non atomico** come il contratto General C11 `fopen("wb")` |
| `append_text(path,text)` | `CreateFileA` con `FILE_APPEND_DATA`/`OPEN_ALWAYS`, `WriteFile`, `CloseHandle` | crea se manca, appende, restituisce i byte scritti |
| `file_exists(path)` | `CreateFileA` con `OPEN_EXISTING`, `CloseHandle` | false per file mancante e per path vuoto/troppo lungo; true soltanto se l'apertura riesce |

Gli import WinAPI erano gia' presenti nella tabella IAT del compilatore; **non** sono stati aggiunti runtime, DLL esterne, linker o compilatori necessari per gli EXE prodotti. Ogni file viene aperto con handle locale e chiuso sul percorso riuscito; gli errori non recuperabili terminano l'eseguibile con codice 2.

**Scelte di sicurezza e limiti espliciti:**
- Input path da stringa N3TIR43 non deve contenere byte NUL incorporati ed e' lungo **1..259 byte** per open/read/write/append. **Dal fix N3TIR65** viene copiato in un buffer Win64 locale con terminatore esplicito, senza letture oltre l'allocazione managed.
- `file_exists("")` o con path oltre 259 byte restituisce **false**, in parita' con C11 nei gate.
- `CreateFileA` utilizza la code page ANSI di Windows; la portabilita' dei percorsi Unicode non e' qualificata. I **contenuti** Unicode UTF-8 dei file sono invece preservati byte per byte nel test.
- `read_text` native e' limitato a **32 KiB**, mentre General C11 consente file fino a 4 MiB: una divergenza nota dell'edizione native ridotta. Non esistono letture troncate spacciate per riuscite.
- `write_text/append_text` non garantiscono atomicita' in caso di arresto/errore fisico. Il contratto per il ripristino sicuro appartiene alle future `try_write_text_atomic` e journaling, non e' stato aggiunto surrettiziamente.
- Gestione degli errori dei builtin `try_read_text`/`try_write_text` resta aperta: devono restituire mappe strutturate con `ok/value/error` senza exit e richiedono un percorso separato.
- Nessuna raccolta GC viene chiamata durante l'apertura, scrittura, lettura o costruzione della stringa; la raccolta opt-in puo' avvenire solo ai safepoint IR.

**Frontend:** `src/nod3_ir37_control_core.h` non utilizza piu' il vecchio ottimizzatore GP35 per `read_text("literal")`, `write_text("literal", ...)`, `append_text("literal", ...)` se il target e' tagged nativo. I target GP35 storici e i backend C11 mantengono il percorso precedente. `src/nod3_ir43_tagged_emit.h` abilita soltanto questi quattro builtin con arita' verificata e conserva il rifiuto degli IR `I35` di file I/O non ammessi.

## Gate Windows eseguiti

| Test | Esito | Evidenza |
|---|---|---|
| `MACRO_A_NATIVE_FILE_IO_R2B_GATE.test.cjs` | **PASS** | roundtrip su file reale; path dinamico, UTF-8, creazione, lettura, riscrittura, append e `file_exists`, due General C11 concordi sull'output e SHA-256 finale del file |
| `MACRO_A_NATIVE_FILE_IO_R2B_BOUNDARIES_GATE.test.cjs` | **PASS** | 12 fixture: file mancante, percorso genitore mancante, binary NUL, file 32768 byte letto integralmente, 32769 byte respinto, file vuoto, append-crea, scrittura vuota, path vuoto; `file_exists("")` e path lungo concordi con due C11 |
| `MACRO_A_NATIVE_FILE_IO_R2B_AUTO_GC_GATE.test.cjs` | **PASS** | read/write/append dentro 24 frame ricorsivi, stringa letta conservata attraverso 88000 allocazioni con `--ir59`; vecchio tagged esaurisce heap, caso ridotto concorde con entrambi i General C11 su stdout e contenuti disco |
| `MACRO_A_NATIVE_FILE_IO_R2B_LITERAL_GATE.test.cjs` | **PASS** | chiamate file I/O letterali usate come istruzioni autonome con esiti identici nel **GP35 storico**, PE64 tagged e due General C11; file di output identico |

Ogni gate ha eseguito gli EXE Windows con subprocess invisibili e directory di prova isolate, cancellate al termine. Le ricevute JSON si trovano in `build_general/unified` con nomi `MACRO_A_NATIVE_FILE_IO_R2B_*.json`; hash delle baseline GP36 e ZIP e, nei gate pertinenti, PE tagged storico verificati.

## Riconvalida dopo il consolidamento

Al termine degli aggiornamenti dell'emitter, del messaggio `--help` e della selezione del frontend, i quattro gate R2.B1 sono stati **rieseguiti** e sono risultati **4/4 PASS**. Il gate delle condizioni limite include inoltre tre compilazioni negative (tipo errato in `file_exists`, `try_write_text_atomic` non ancora disponibile, `args` non disponibile): ogni chiamata viene rifiutata con exit 2 **senza sovrascrivere un EXE preesistente**.

Non e' stato eseguito `GP36_FINAL_ACCEPTANCE.test.cjs` perche' il test contiene operazioni di pulizia distruttiva sui propri stage e oggetti storici. Le suite eseguite hanno invece controllato senza modifiche gli hash GP36/ZIP, e il gate letterale ha verificato il comportamento operativo GP35.

## Avanzamento prodotto

**Whitelist native tagged: 28/36 builtin General**, con nuovi `read_text`, `write_text`, `append_text`, `file_exists`. Gli **8 residui** sono: `try_read_text`, `try_write_text`, `read_stdin`, `try_parse_int`, `try_write_text_atomic`, `try_claim_file_lock`, `args`, `env`. La whitelist non rappresenta ancora la completezza semantica General.

`str(num)` ora utilizza formatter esatto `%.15g` N3TIR63; `print(num)` mantiene la limitazione storica. Graph, corpus 10/10 PE64, root maps, relocazioni/ASLR, unwind, PE security e packaging Windows sono ancora aperti.

## Checklist vincolante

- [x] I/O WinAPI nativo 4 builtin senza nuove dipendenze runtime.
- [x] Nessuna modifica al compilatore GP36, nessun cambio alle API importate dagli EXE.
- [x] Test file reali e byte-for-byte vs entrambi C11.
- [x] Errori di percorso/file/binary input e limiti 32KiB espliciti, no troncamenti.
- [x] I/O con ricorsione profonda e GC sperimentale sotto carico.
- [x] Percorsi letterali e dinamici corretti; vecchio GP35 verificato.
- [ ] Portare i builtin fallibili `try_*` con mappe strutturate (senza process exit).
- [ ] `args`, `env`, `read_stdin` completi e codifica/percorso Unicode.
- [ ] `print(num)` su tutto il dominio numerico con il nuovo formatter.
- [ ] R2.C corpus 10/10 sul target native / possibile edizione Core.
- [ ] R3 sicurezza PE64 e dimostrazione delle radici macchina, R4 release 1.0.

**Prossima decisione:** R2.B2 deve trattare `try_read_text/try_write_text` come un unico contratto di risultato a mappa, riusando un sottoinsieme verificato degli helper N3TIR64. Non cambiare in modo non necessario il layout dell'heap o introdurre dipendenze per sole convenienze di implementazione. **NOD3 1.0 resta NO-GO.**
