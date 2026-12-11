# NOD3 — N3TIR70–71 / R2.B4: lock di processo e file atomico PE64

**Data:** 19 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decisione:** **GO limitato** sui due builtin con casi Windows qualificati; **NOD3 1.0 rimane NO-GO**.

## Funzioni sviluppate direttamente nel PE64

**`try_claim_file_lock(path,wait_ms)`** — `src/nod3_ir70_native_lock.h`

- Apertura `CreateFileA` con `GENERIC_READ|GENERIC_WRITE`, condivisione **zero** e `OPEN_ALWAYS`.
- L'handle viene registrato in una cella dati privata dell'EXE e resta aperto fino all'uscita; una seconda chiamata, anche con un altro pathname, produce `lock_already_held`.
- Condivisione negata da Windows: `lock_busy` dopo 0..5000 ms, con tentativi distanziati di 10 ms tramite `Sleep`; altri errori di apertura: `lock_open_failed`.
- Timeout negativo, frazionario o sopra 5000 ms: `invalid_timeout`. Path vuoto, NUL interno o maggiore di 259 byte: `invalid_path`.
- Risposta canonica `{ok:bool,value:any,error:str|nil}`; valore riuscito `nil`. Nessun file lock cancellato e nessun rilascio prima della fine del processo. Non e' un lock distribuito.

**`try_write_text_atomic(path,data)`** — `src/nod3_ir71_native_atomic.h`

- File temporaneo nella stessa directory con nome `<path>.nod3tmp.<pid-hex-8>.<tentativo-hex-2>`; 64 tentativi di `CreateFileA(CREATE_NEW)` esclusivo, senza troncamenti di file temporanei gia' esistenti.
- Scrittura completa con `WriteFile`, verifica del numero di byte, `FlushFileBuffers`, `CloseHandle`, quindi **solo dopo** `MoveFileExA(REPLACE_EXISTING|WRITE_THROUGH)`. Successo: mappa con numero di byte scritto.
- Apertura impossibile o 64 collisioni: `temp_open_failed` senza toccare la destinazione; sostituzione impossibile: `replace_failed`; problemi di write/flush/close: `write_failed`. I percorsi impossibili: `invalid_path`.
- Errori dopo aver creato un temporaneo: tentativo esplicito di `CloseHandle` ove necessario e `DeleteFileA` del **solo temporaneo posseduto**. Mai cancellare il target in caso di errore.
- Nome ASCII/ANSI senza NUL e massimo **239 byte** (20 byte riservati al suffisso). Input dati rimane limitato ai Text managed nativi (in pratica fino a 32 KiB).

Entrambe usano soltanto KERNEL32, non includono CRT negli EXE, non richiedono linker o runtime sul computer destinatario. Nuovi import condizionali `Sleep`, `FlushFileBuffers`, `GetCurrentProcessId`; `GetLastError` era gia' condizionale. I programmi che non usano queste API non acquisiscono import aggiuntivi.

## Difetto di linker trovato e corretto

L'estensione delle stringhe private a 19 nomi/chiavi/errori aveva reso possibile una collisione **tra ID delle rilocazioni**, non tra indirizzi reali del PE: `F35_LITERAL_BASE=240` con 64 literal poteva occupare il simbolo `F35_NEWLINE=290` e deviare la stampa su un carattere di lunghezza, per esempio `0x0E`.

In `src/nod3_native_pe64_gp29.c` gli identificatori `F35_BUFFER_BASE=400`, `F35_NEWLINE=420` sono ora separati dai 64 slot literal `240..303` e dai simboli GC/WinAPI `310..330`. Una **verifica di intervalli a compilazione** impedisce regressioni. Gli ID sono esclusivamente interni al compilatore: il vecchio PE tagged rimane byte-identico nel gate, GP36 e la ZIP congelata preservati.

La whitelist del PE64 e' nominalmente **36/36 builtin General**. Default 32 slot, per try non-B4 48 (12 privati), per atomic/lock 64 (19 privati).

## Verifiche Windows realmente eseguite

| Gate | Esito | Evidenza |
|---|---|---|
| `MACRO_A_NATIVE_LOCK_R2B4_GATE.test.cjs` | **PASS** | un solo lock/EXE, file aperto esclusivamente, secondo lock rifiutato, due C11 in parita' |
| `MACRO_A_NATIVE_LOCK_R2B4_COMPETITION_GATE.test.cjs` | **PASS** | proprietario nativo e tre concorrenti (native + due C11) rifiutati; dopo uscita proprietario tutti acquisiscono |
| `MACRO_A_NATIVE_LOCK_R2B4_TIMEOUT_GATE.test.cjs` | **PASS** | 0..5000ms strict integer, negative/fractional/overflow, invalid path, attesa reale 50 ms contro lock vivo, due C11 |
| `MACRO_A_NATIVE_ATOMIC_R2B4_GATE.test.cjs` | **PASS** | file reali creati/sostituiti, UTF-8, directory assente, path invalido, zero temp residui, due C11; GP36 e PE storico invariati |
| `MACRO_A_NATIVE_ATOMIC_R2B4_ADVERSARIAL_GATE.test.cjs` | **PASS** | **8 scrittori simultanei**, contenuto finale integro; collisione del nome temporaneo con file preesistente preservato; **64/64 candidati occupati**: no commit e temp intatti; target bloccato: `replace_failed`, file vecchio preservato e successivo commit riuscito |
| `MACRO_A_NATIVE_ATOMIC_LOCK_R2B4_AUTO_GC_GATE.test.cjs` | **PASS** | risultati di lock+write memorizzati in list/map e ancora validi dopo **88.000 allocazioni** con `--ir59` auto-GC; tagged manuale heavy OOM; caso ridotto in parita' con due C11 |

I gate operano su file isolati sotto `build_general/unified`, senza modificare dati dell'utente. Le ricevute JSON sono presenti nello stesso folder: `MACRO_A_NATIVE_{LOCK,ATOMIC}*R2B4*.json`.

## Limiti NON qualificati

1. **Durabilita' fisica dopo power loss:** `FlushFileBuffers` e `MoveFileExA(...WRITE_THROUGH)` non dimostrano da soli che hardware/controller/filesystem abbiano reso persistente ogni singolo metadato. Non e' stato eseguito un vero test di arresto improvviso dell'alimentazione.
2. **Pulizia in caso di anomalie non recuperabili:** se `DeleteFileA` fallisce, un temporaneo puo' restare; in tal caso la funzione non riporta un commit riuscito. Crash durante la scrittura puo' lasciare un temporaneo incompleto. Non esiste ancora una scansione/recovery dei file orfani.
3. **Contesa su stato logico:** la sola sostituzione atomica non serializza transazioni read-modify-write. I processi devono usare uno stesso lock stabile *prima* di leggere/modificare lo stato.
4. **Sicurezza path:** directory locali fidate, WinAPI ANSI, niente sandbox, reparse-point/junction non qualificati e pathname max239/259 byte.
5. **Parita' General:** 36/36 indica soltanto presenza dei builtin, **non** completa equivalenza semantica. Restano differenze su file >32 KiB, `print(num)`, graph, argv Unicode, memoria/limiti.
6. **NOD3 1.0:** mancano corpus PE64 General 10/10, ASLR/reloc, unwind x64, analisi formale delle root GC e verifica del pacchetto Windows standalone; GC automatico ancora opt-in.

## Decisione / prossima macrofase

- [x] Lock interprocesso reale, timeout e one-lock-per-process.
- [x] Atomic write: CREATE_NEW con collision retry, flush, close e rename.
- [x] File precedente protetto nelle condizioni di errore esercitate.
- [x] Test 8 scrittori + 64 collisioni + destinazione bloccata.
- [x] GC opt-in con risultati strutturati sopravvissuti e doppio oracolo C11.
- [x] Rilocazioni PE protette con assertion di disgiunzione a compile-time.
- [ ] **R2.C:** catalogare 10 programmi di General, eseguire quelli validi sul PE64 oppure dichiarare un'edizione Core con motivazioni misurate.
- [ ] **R3:** PE64 ASLR/reloc/unwind, test robustezza root maps e sicurezza in presenza di guasti.
- [ ] **R4:** packaging e smoke test su installazione Windows indipendente.

**GO limitato R2.B4. NOD3 1.0 NO-GO.** Nessun tentativo di promuovere l'auto-GC sperimentale a comportamento predefinito.
