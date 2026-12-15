# NOD3 — N3TIR47: record nominali nativi PE64 e GC transitivo

Data: 17 novembre 2026.
Workspace: `D:\PROJECTS\NOD3_GP22_WIN`.
**Gate: GO limitato al sottoinsieme qualificato. Release NOD3 1.0: HOLD.**

## Implementazione sul codice del progetto

Il compilatore `build_general/unified/nod3c_unified.exe` produce
**direttamente un eseguibile PE32+ AMD64**, senza chiamare compilatori C,
assemblatori o linker esterni nella generazione del file finale.
Il target rimane opt-in: `--ir43-native-tagged`.
La compilazione dei record usa la stessa IR `N3TIR39-v1`
del backend General: **nessuna grammatica o parser parallelo**.

Il nuovo file `src/nod3_ir47_record.h` aggiunge:
- `Person(...)`: costruttori a campi posizionali, rispettando la
  dichiarazione nominale e controllando l'arity a compile-time;
- `r.field` e `r.field = expression`, con verifica del tipo
  dell'oggetto e del campo, inclusi accessi su variabili `any`;
- passaggio e ritorno di record da funzioni con controlli runtime
  di identità nominale (non equivalenza strutturale);
- `type(record)` con il nome nominale, `print(record)` nel
  formato storico `<Person>`; uguaglianza per identità;
- oggetti annidati, alias, campi `any` e interazione con
  stringhe, liste e mappe già esistenti.

### ABI e memoria

Un valore record occupa **8 byte** con tag NaN-boxed `0x7ffe`;
il payload del riferimento usa i 48 bit inferiori.
Ogni record ha header heap
`[next:8][charged_size_low32 | nominal_id<<32 | flags:8]`,
con il flag di tipo record al bit 60 e il mark al bit 63.
Il payload è `[field_count:8][field_values:8*N]` e
conserva valori tagged completi; il tipo dei campi proviene
dalla metainformazione già raccolta dal parser General.
I campi non cambiano indirizzo e gli alias conservano identità.

Il collector in `src/nod3_ir45_gc.h` è stato esteso:
- scansione conservativa delle radici tagged nello stack;
- marcatura transitiva **attraverso liste, mappe e record**,
  inclusi valori delle mappe, chiavi stringa e campi record;
- iterazione fino a chiusura, per cicli e oggetti condivisi;
- liberazione con `HeapFree` soltanto dopo la chiusura;
- contabilizzazione `memory_used()` per i byte effettivamente
  liberati. Il byte count è ora isolato nei 32 bit bassi,
  separato da flags e identificativo nominale.

Il GC rimane **esplicito** tramite `gc()` e **conservativo**:
può non recuperare oggetti morti finché residui dello stack
somigliano a riferimenti. Non è concorrente né compattante.
Il runtime non ha ancora collezione automatica.

Il writer PE `src/nod3_native_pe64_gp29.c` usa un buffer
di **64 KiB di codice solo nel compilatore unificato per il
target tagged**. Il gate all'ingresso di `image_pe` mantiene
esplicitamente **32 KiB per tutti i percorsi storici**, prima
di creare/sovrascrivere qualsiasi file di destinazione.
L'eseguibile e lo ZIP GP36 originali restano immutati.

## Evidenze eseguite realmente su Windows

**Gate primario:**
`tests/MACRO_A_NATIVE_RECORD_GATE.test.cjs` — **PASS**.
Esegue `examples/general_ir/native_nominal_record_gc.n3`
in un vero PE64 e confronta stdout e codice di uscita con
due eseguibili General C11 compilati indipendentemente
(`--general-ir`, `--general-legacy`).

Copertura: tre tipi nominali `Person`, `Envelope`, `Other`;
nomi di campo ripetuti con ordine/tipo diverso; costruttori
e mutazioni; controllo di parametri e ritorni; stampa e
`type()`; accesso a campi via `any`; record nei contenitori;
ciclo record->lista->mappa->record; **70 record temporanei**,
`gc()>0` e `memory_used()` decrescente, stringhe vive
raggiungibili solo transitivamente.

Verificato inoltre l'eseguibile nativo per la fixture storica
`examples/general_ir/records_and_gc.n3`: stesso stdout atteso
dall'esistente gate N3TIR39, comprendendo radici lessicali,
`break/continue` e chiamate ripetute a `gc()`.

**Dieci percorsi negativi** di compile/runtime: incompatibilità
nominale, campo inesistente, valore sbagliato, arità errata,
passaggio errato via `any`, field-set e constructor dinamici
di tipo invalido, campo mancante su record dinamico,
record annidato di tipo sbagliato, builtin non supportato.
I rifiuti prima del codegen preservano il file di destinazione;
gli errori runtime terminano con codice 2.

Il comando batch `BUILD_NOD3_TAGGED_PE_WINDOWS.bat`
genera lo **stesso PE64 byte-per-byte** della CLI diretta.
È stata verificata la reale esecuzione, non solo la
compilazione del codice sorgente.

Ricevuta verificabile:
`build_general/unified/MACRO_A_NATIVE_RECORD_GATE.json`.
Il gate conserva e verifica gli SHA-256 congelati di:
- GP36 EXE:
  `edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`
- GP36 ZIP:
  `2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`

**Regressioni già eseguite in questa fase:** N3TIR46 mappe
native PASS dopo correzione del limite del code buffer;
N3TIR39 record General PASS; dual backend GP36 PASS
con **quattro PE64 byte-identici** al compilatore congelato.

## Uso

Dalla directory progetto:
```bat
BUILD_NOD3_TAGGED_PE_WINDOWS.bat
build_general\unified\nod3_tagged_record_demo.exe
```
Lo script richiede che `nod3c_unified.exe` sia già costruito,
ma **non invoca MSVC, C o linker** per generare il PE64.

Oppure:
```bat
build_general\unified\nod3c_unified.exe --ir43-native-tagged examples\general_ir\native_nominal_record_gc.n3 prova_record.exe
prova_record.exe
```

## Confini del risultato

- Codice tagged a 64 KiB; massimo **16 funzioni,
  4 parametri e 64 variabili locali per funzione**.
- Record: **1–24 campi**, nominalità controllata in
  costruttore, accessi e assegnazioni; al massimo
  **32 voci statiche totali** (letterali + 8 etichette
  private + 2 etichette per tipo nominale).
- Liste **128 elementi fissi** e mappe **32 coppie fisse**,
  senza crescita dinamica.
- Heap tracciato **64 MiB** contabilizzati; `gc()`
  esplicito e collector conservativo.
- Mancano numerosi builtin, graph nativo, I/O completo,
  stampa diretta completa dei contenitori,
  supporto a numeri stampati arbitrariamente precisi.
- Il writer PE non è ancora hardenizzato:
  **ASLR/relocazioni e metadata unwind mancanti**.
- Nessun benchmark indipendente su prestazioni,
  stress elevato o produzione Windows distribuita.
- Il corpus e i test provano **soltanto** i casi
  concretamente esercitati: non ogni programma General.

**Prossima scelta strutturale:** eliminare i limiti di 128 e
32 elementi senza invalidare gli alias nativi; poi
collettore con lookup più efficiente e trigger sicuro
di GC automatico. Solo dopo completare I/O/graph e
hardening del PE, con gate GO/NO-GO per NOD3 1.0.
