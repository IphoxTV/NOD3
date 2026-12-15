# NOD3 — N3TIR65 / R2.B2: file I/O fallibile nel PE64 nativo

**Data:** 19 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decisione:** **GO limitato R2.B2** per `try_read_text` e `try_write_text`; **NO-GO NOD3 1.0**, GC automatico ancora opt-in.

## Implementazione e comportamento

Il nuovo `src/nod3_ir65_try_file_io.h` emette direttamente codice x64 per due ulteriori builtin General:

- `try_read_text(path)`: apre con `CreateFileA`, controlla la dimensione, il budget heap e i byte NUL, legge tramite `ReadFile` e chiude l'handle. I fallimenti attesi restituiscono una **mappa**, senza terminare l'EXE.
- `try_write_text(path,data)`: crea/tronca e scrive tramite `CreateFileA`/`WriteFile`; controlla il numero effettivo di byte scritti e `CloseHandle`. Anche l'errore di apertura/scrittura restituisce una mappa, senza exit.
- Shape identica a General C11: `{"ok":bool, "value":any, "error":str|nil}`. Le tre chiavi sono inserite nell'ordine canonico. Successo lettura: `value` contiene la stringa; successo scrittura: `value` contiene il numero di byte; errore: `value=nil`.
- Gli errori esercitati includono `not_found`, `open_failed`, `binary_unsupported`, `too_large` e `memory_budget`. Sono emesse e disponibili anche le categorie `read_failed` e `write_failed` per errori delle API e chiusure anomale.
- La mappa usa il sistema esistente `n46_new_map` / `n46_map_set`, gli stessi segmenti GC-managed e lo stesso controllo esatto delle chiavi. Nessun runtime C o libreria di terze parti nell'EXE generato.
- `GetLastError` viene aggiunta agli import **KERNEL32 esclusivamente quando l'IR contiene `try_*` file**, per distinguere `ERROR_FILE_NOT_FOUND` e `ERROR_PATH_NOT_FOUND` dagli altri errori di apertura. Altrimenti la IAT e il PE tagged preesistente restano byte-identici.
- L'implementazione con `try_*` ha un budget di **48 slot stringa/record incluse 10 stringhe private di chiavi/errori**; tutti i programmi tagged senza `try_*` conservano la whitelist precedente di **32 slot**.

### Correzione di sicurezza contestuale N3TIR64

Il precedente helper `n64_validate_path` assumeva la disponibilita' di un byte NUL *oltre* il payload allocato di una stringa managed: non era garantito dal layout dell'heap. `src/nod3_ir64_native_file_io.h` ora valida **solo i byte appartenenti alla stringa**, quindi `n64_path_copy` li copia in un buffer Win64 temporaneo da 260 byte con terminatore esplicito. Si evita di leggere oltre i limiti di un'allocazione e di passare a `CreateFileA` un buffer non terminato. L'intervento e' usato dai quattro builtin N3TIR64 e dai due N3TIR65, senza cambiare GP36 e il suo percorso storico.

## Gate Windows realmente eseguiti

| Gate | Esito | Evidenza |
|---|---|---|
| `MACRO_A_NATIVE_TRY_FILE_R2B2_GATE.test.cjs` | **PASS** | `try_read_text/try_write_text`, valori/errori strutturati, file reali UTF-8, due General C11 identici su stdout/side effects; import condizionale; GP36 e vecchio PE tagged invariati |
| `MACRO_A_NATIVE_TRY_FILE_R2B2_BOUNDARIES_GATE.test.cjs` | **PASS** | 9 casi: file mancante, binario con NUL, 32768 byte letti, 32769 respinti come `too_large`, file vuoti, path vuoto, cartella mancante e recupero dopo errori; doppio C11 sul file binario; errori di tipo non sovrascrivono l'EXE |
| `MACRO_A_NATIVE_TRY_FILE_R2B2_AUTO_GC_GATE.test.cjs` | **PASS** | mappe `ok/value/error` annidate in una lista sopravvivono a 88000 allocazioni `--ir59` opt-in; il vecchio collector manuale termina per budget; caso ridotto identico ai due C11, compresi i byte del file |
| `MACRO_A_NATIVE_TRY_FILE_R2B2_BUDGET_GATE.test.cjs` | **PASS** | vicino ai 64 MiB di heap, `try_read_text` restituisce `memory_budget` senza exit e senza alterare i byte del file |
| Regressioni R2.B1 e N3TIR63/N3TIR59 | **PASS** | roundtrip I/O, boundary, file letterali GP35, ricorsione+GC, formatter `str` e certificazione CFG del GC automatico |

Le ricevute JSON sono archiviate in `build_general/unified/MACRO_A_NATIVE_TRY_FILE_R2B2_*.json`; tutti i file di test sono stati creati in directory isolate ed eliminati dopo le prove. Le comparazioni dei programmi nativi e C11 riguardano i casi condivisi verificati: **non** provano parita' globale.

### Differenze e rischi residui

- La lettura nativa resta limitata a **32768 byte**, contro i 4 MiB General C11. Un file da 32769 byte produce `too_large` in native, non un successo come nel C11.
- I percorsi usano **CreateFileA**, code page ANSI, massimo 259 byte e nessun NUL interno. Il percorso Unicode/Win32 lungo non e' ancora completo.
- `try_write_text` e' fallibile ma **non atomica**: in caso di errore durante una scrittura, la destinazione potrebbe essere stata troncata o modificata. Non equivale a `try_write_text_atomic`.
- Alcuni errori di API molto rari (come una failure di `GetFileSize`) possono essere classificati nel bucket `too_large` anziche' `seek_failed`; serve test/handling separato.
- L'esaurimento di memoria totale durante la costruzione della mappa di risposta o errori di tipo dinamici invalidi restano errori fatali; il caso ordinario `memory_budget` e' stato esercitato e passa.
- Il GC automatico rimane **sperimentale**: non e' stata completata una prova formale di tutte le radici macchina, ne' ASLR/unwind/PE hardening.

## Riconvalida finale dopo consolidamento — 19 novembre 2026

Dopo aggiornamento di `--help`, README, matrice e release gates, sono stati rieseguiti **4/4 gate N3TIR65**, tutti **PASS**. E' stato rieseguito anche `MACRO_A_NATIVE_FILE_IO_R2B_LITERAL_GATE.test.cjs`: **PASS** su GP35 storico, nuovo tagged PE64 e due backend C11. In precedenza erano stati rieseguiti con PASS anche R2.B1 roundtrip/boundary/auto-GC, formatter `str` N3TIR63 e GC CFG N3TIR59.

Durante la regressione era emerso un test R2.B1 diventato obsoleto, che considerava `try_read_text` non supportato. Ora verifica il rifiuto di `try_write_text_atomic` (realmente non ancora disponibile), senza sovrascrivere l'EXE preesistente; il gate R2.B1 e' tornato PASS.

Queste prove qualificano i casi esercitati, non costituiscono una prova esaustiva dei codici di errore WinAPI, della sicurezza contro interruzione di alimentazione o della compatibilita' General completa.

## Checklist R2.B2

- [x] Due builtin fallibili nativi con mappa `ok/value/error` e risultati C11 concordi sui casi comuni.
- [x] Distinzione `not_found` da `open_failed` con import `GetLastError` condizionale.
- [x] Path dinamico copiato in modo NUL-safe prima della chiamata WinAPI.
- [x] Prove negative e boundary, file reali, no interruzione su failure attese.
- [x] Caso near-OOM qualificato `memory_budget`, file originale intatto.
- [x] Radici di mappe annidate preservate su 88000 allocazioni GC opt-in.
- [x] GP35/GP36 e PE tagged preesistente preservati.
- [ ] Le 6 primitive General mancanti: `read_stdin`, `try_parse_int`, `try_write_text_atomic`, `try_claim_file_lock`, `args`, `env`.
- [ ] Full General PE64 corpus 10/10, graph o edizione Core, hardening x64 PE, GC root maps, release 1.0.

**Whitelist native: 30/36 builtin General**, con limitazioni dichiarate.

**Prossima macrofase R2.B3:** affrontare `try_parse_int` insieme a `read_stdin` e poi `args/env`, lasciando `try_write_text_atomic` e il locking in un blocco distinto con criteri sui side effect e sulle collisioni. Non dichiarare GO globale finche' i gate M1-M4 di NOD3 1.0 non sono superati.
