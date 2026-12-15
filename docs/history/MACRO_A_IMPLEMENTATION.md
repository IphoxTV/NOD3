# NOD3 — Macro A: backend C11 e PE64 sullo stesso IR GP36

> Rapporto storico del primo bridge. **Stato piu' recente:** driver unico
> `n3ir37_unified_cli`, quattro esecuzioni verificate, 308 IR op,
> `--general-ir` con tagged `N3GValue` e GC. Fonte aggiornata:
> `MACRO_A_TAGGED_RUNTIME_REPORT.md`. Macro A completa HOLD.

> **Aggiornamento successivo, 17 novembre 2026:** il compiler `unified`
> usa anche `src/nod3_ir37_control_core.h`, che estende il lowering
> tipizzato con scope lessicali, cortocircuito, cicli annidati, bool, inferenza
> locale e import con alias. Gate nuovo a 300 operazioni IR PASS su tre percorsi,
> regressione GP36 PASS. Schema export ancora `N3TIR36-v1`, campo semantica
> ora `typed-control-v1`. Il presente documento descrive il primo passo;
> per lo stato aggiornato vedere `MACRO_A_CONTROL_FLOW_REPORT.md`.
Audit e implementazione: 17 novembre 2026. Stato: PASS **solo per il sottoinsieme tipizzato GP36**.
Workspace: `D:\PROJECTS\NOD3_GP22_WIN`.

## Obiettivo raggiunto
Un nuovo compilatore di sviluppo, distinto dal compilatore GP36 pubblicato, prende il
body IR N3TIR31/GP36 esistente (tokenizer e dichiarazioni General) e lo emette sia
come PE64 diretto sia come C11. Espone inoltre un export JSON versionato del modulo
dopo l'ottimizzazione GP32. Non aggiunge un terzo parser.

La realizzazione non sostituisce l'emissione `--general`: General C11 ricco ha ancora
un body parser differente. La macrofase A nel suo complesso rimane **IN CORSO**.

## File creati
- `src/nod3c_unified_entry.c`: entrypoint separato, senza alterare quello GP36.
- `src/nod3_ir36_c11_emit.h`: emettitore C11 diretto dal body IR GP36 ed export N3TIR36-v1.
- `include/nod3_ir36_c11_runtime.h`: supporto C11 degli operatori e I/O, layout stringhe, budget.
- `BUILD_NOD3_UNIFIED_WINDOWS.bat`: bootstrap MSVC x64 nella cartella `build_general\unified`.
- `tests/MACRO_A_DUAL_BACKEND_GATE.test.cjs`: un gate completo, che elimina i propri file temporanei.
- `build_general/unified/nod3c_unified.exe`: compilatore di sviluppo costruito realmente.
- `build_general/unified/MACRO_A_DUAL_BACKEND_GATE.json`: ricevuta con SHA-256 sorgenti e binari.

Nessun sorgente GP36 precedente e' stato sovrascritto. Nessun archivio storico e' stato cancellato.

## CLI
Da Visual Studio x64 Developer Command Prompt, nella root:

```cmd
BUILD_NOD3_UNIFIED_WINDOWS.bat
build_general\unified\nod3c_unified.exe --ir36-native examples\gp36_native\stable_strings.n3 output.exe
build_general\unified\nod3c_unified.exe --ir36-c11 examples\gp36_native\stable_strings.n3 output.c
build_general\unified\nod3c_unified.exe --ir36-ir examples\gp36_native\stable_strings.n3
cl /nologo /O2 /std:c11 /Iinclude /Fe:output_from_c.exe output.c
```

Il programma target PE64 e' emesso direttamente, senza toolchain esterno.
Per `--ir36-c11`, C11 e' un *formato di output* e necessita di compilatore/linker esterno.
La presenza dell'header `nod3_ir36_c11_runtime.h` e' necessaria per compilare il C generato.

## Contratto N3TIR36-v1
L'export JSON `--ir36-ir` comprende:
- Schema/versione e semantica dichiarata GP36-typed-subset.
- Limiti safe integer, memoria e lunghezza massima stringhe.
- Nomi dei file con basename ASCII; stato numerico opzionale.
- Letterali byte codificati in esadecimale, con lunghezze.
- Funzioni, tipi di ritorno/argomenti/locali, mutabilita', blocchi, stack massimo.
- Sequenza ottimizzata di istruzioni IR con opcode, tipo, argomento, immediato
  **serializzato come stringa decimale** per evitare precision loss, e linea sorgente.

Questo JSON e' un contratto di export, NON e' ancora un formato input, un ABI pubblico
stabile o l'IR dell'intero linguaggio General. La semantica binaria dei valori e' quella
del sottoinsieme GP36.

## Semantica corrente e differenze da General
| Aspetto | Typed GP36/nuovo dual backend | General storico |
|---|---|---|
| Valori | int/bool/str | num/int/bool/str/nil/any/list/map/record |
| Divisione | int -> int **solo esatta**, altrimenti errore 2 | double, puo' produrre frazioni |
| Stringhe | lunghezza byte esplicita; bytes zero-free non garantiti da I/O | C string zero-terminated, rifiuta NUL da file |
| read_text file assente | crea file vuoto (OPEN_ALWAYS) | errore runtime |
| File I/O | basename ASCII .txt, singolo writer; operazioni dirette | percorsi piu' ampi e builtin strutturati |
| Heap | HeapAlloc nativo / calloc C11, validita' fino a exit, budget nominale 64MiB | GC mark/sweep con radici ai safepoint |
| Dimensioni | 16 funzioni, 4 argomenti, 64 locali/fn, 32 KiB codice PE | limiti distinti e piu' ampi |
| Runtime C11 | Win32 verificato, rami POSIX non verificati | Windows/Linux verificati storicamente |

Nessuna promessa di parita' generale, sicurezza, prestazioni o portabilita'
nasce dalla sola coincidenza su un corpus finito. Il confronto con General e'
stato positivo su **un solo programma** che impiega costrutti comuni.

## Prove veramente eseguite sul Windows utente
Un gate integrato di circa 24 secondi, 1 suite PASS, zero fallimenti:
1. `strings-and-numeric`: concatenazione ciclica 150 iterazioni, snapshot stabili,
   due letture dal file, funzioni `str`, ricorsione, confronto stringhe e append.
   PE64 = 6144 byte; output C11 compilato MSVC = 144384 byte.
2. `bounded-state`: persistenza intero binario e chiamata funzione.
   PE64 = 2560 byte; output C11 = 139776 byte.
3. `stdin`: lettura da pipe, stampa e lunghezza identiche.
   PE64 = 2048 byte; output C11 = 139776 byte.
4. `memory-budget`: esaurimento allocazioni; entrambi terminano con exit 2,
   senza stampa di successo. PE64 = 2560 byte; output C11 = 140288 byte.
5. La variante `--general` genera ed esegue il programma n. 1: stdout
   e contenuto del file coincidono con entrambi gli altri backend.
6. `--ir36-ir` e' parseable JSON, tipizzato, con letterali esadecimali integri;
   sequenza nomi opcode uguale a `--ir36-json` GP36.
7. Per tutte le quattro fixture, gli EXE PE64 emessi dal nuovo compilatore sono
   **byte-identici** a quelli emessi da `nod3c_gp36.exe` sullo stesso sorgente.
8. Tipo map non supportato respinto senza emissione del C parziale.
9. Compiler GP36 e ZIP originale SHA-256 invariati.

Le dimensioni degli EXE sono numeri descrittivi, NON una misura di
superiorita' rispetto al C indipendente o di equivalenza delle protezioni.

## GATE e blocchi
- **GO**: doppio backend typed subset, export N3TIR36-v1, regressione GP36.
- **HOLD**: Macro A piena (l'intero General non percorre ancora lo stesso body IR).
- **HOLD**: Macro B (GC nativo e list/map/record), Macro C (PE sicuro/ASLR/unwind),
  Macro D (benchmark serio e release).
- **HOLD**: NOD3 1.0.

## Prossima implementazione sostanziale
Trasformare il body parsing di General in un lowering semantico comune invece
di mantenere parser separati. Definire una rappresentazione tagged per
int/num/bool/str/nil, le radici GC e il modello errori; solo dopo estendere
collezioni e runtime PE. Non aggiungere op isolati all'emettitore prima di
risolvere questa convergenza. Il target PE64 rimane indipendente da MSVC per il
programma compilato; self-hosting e' un obiettivo distinto.
