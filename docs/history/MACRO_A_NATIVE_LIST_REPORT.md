# NOD3 — N3TIR45: liste native PE64 e garbage collection transitiva
Data: 17 novembre 2026.
Workspace: `D:\PROJECTS\NOD3_GP22_WIN`.

**Esito: GO limitato al sottoinsieme qualificato. NOD3 1.0 HOLD.**

## Implementazione sul codice reale

### Lista heap nativa, ABI tagged a 64 bit
`src/nod3_ir45_list.h` introduce il tag NaN-boxed
`0x7ffc000000000000` per i riferimenti a liste. Ogni lista è un
oggetto non mobile gestito dal backend Windows PE64 con layout:

```text
[ next (u64) ][ allocation_bytes | kind | mark (u64) ]
[ length (u64) ][ 128 elementi tagged da 8 byte ciascuno ]
```

Le stringhe restano nella stessa lista di allocazioni, ma con tag
`0x7ffb...` e layout dati distinto. Le operazioni implementate
direttamente in codice macchina sono `list(...)`, `push(l,v)`,
`get(l,i)`, `set(l,i,v)`, `len(l)` e `l[i]`.
Le liste contengono `num/int/bool/nil/str/any` e altre liste,
senza copiare o cambiare la rappresentazione degli elementi.

La capacità di **128 elementi per lista** è fissa, verificata
al momento di `push`; oltre il limite l'eseguibile fallisce con
codice 2. Si conserva l'identità delle liste per gli alias e il
confronto per identità; i cicli sono possibili e non implicano
automaticamente una perdita di riferimento.

### GC mark/sweep a chiusura transitiva
`src/nod3_ir45_gc.h` sostituisce, nel solo backend tagged,
la vecchia scansione diretta delle stringhe con **tre fasi**:

1. Marcare i blocchi che hanno un riferimento tagged diretto
   nello stack attivo (variabili, argomenti e stack espressioni).
2. Propagare iterativamente i mark ai riferimenti contenuti
   nelle **liste marcate**, fino al punto fisso. Il contenuto
   può essere una stringa o un'altra lista, anche in presenza
   di alias e cicli. Solo dopo questa fase è sicuro liberare.
3. Scollegare e liberare tramite `HeapFree` soltanto i blocchi
   ancora non marcati; pulire il bit mark dei sopravvissuti
   e aggiornare i byte contabilizzati in `memory_used()`.

Il GC è **conservativo**: parole residue nello stack possono
trattenere oggetti morti. È **esplicito** (solo `gc()`),
non concorrente e non generazionale. La ricerca delle allocazioni
è lineare e la chiusura può avere costo quadratico o peggiore
su molti oggetti: non è stata qualificata la scalabilità.

Il budget heap contabilizzato è 64 MiB come nel backend tagged
precedente. Header di allocazione e bit di kind/mark non fanno
parte dei valori visibili al programma.

### Compatibilità e routing
N3TIR45 estende `--ir43-native-tagged`; nessuna modifica al nome
CLI e nessuna promozione del backend a default.
La tabella privata di letterali tagged passa a sette simboli
(`false,true,nil,num,bool,str,list`). Per questo il compilatore
di sviluppo riserva 20 slot per il tagged, di cui **13** per
letterali sorgente. Il limite del percorso GP36 resta **16**:
il test verifica esplicitamente che il diciassettesimo letterale
venga respinto senza alterare un file di destinazione.

`--ir36-ir` dichiara il backend tagged come opt-in e riporta
il supporto alle liste, la capacità fissa, la chiusura transitiva
e l'assenza di stampa diretta delle liste.
`BUILD_NOD3_TAGGED_PE_WINDOWS.bat` usa adesso la fixture delle
liste/GC come demo predefinita e **non invoca MSVC o linker**.

## Gate eseguito sul PC Windows

`tests/MACRO_A_NATIVE_LIST_GATE.test.cjs`: **PASS**.

- Fixture: `examples/general_ir/native_list_transitive_gc.n3`.
- Prodotto PE32+ AMD64 nativo da **25.088 byte**,
  senza compilazione C nel percorso nativo.
- Output dello stesso programma confrontato con **due oracoli**
  indipendenti: `--general-ir` e `--general-legacy` compilati
  in C11 con MSVC; stessi risultati osservabili.
- Verificati: liste annidate, indexing concatenato, mutazioni
  attraverso alias, confronto per identità, ciclo di lista,
  stringhe vive soltanto in liste annidate dopo `gc()`,
  80 liste temporanee e diminuzione di `memory_used()`.
- **Sei percorsi negativi**: capacità esaurita, indice oltre
  lunghezza, indice negativo, chiave stringa, mappe non supportate,
  builtin `range` non supportato. Gli errori attesi
  provocano uscita 2 o rifiuto prima della scrittura.
- Script batch e CLI generano **PE byte-identici** per lo stesso
  programma; PE precedenti congelati invariati.
- Quattro PE64 GP36 emessi nella regressione di compatibilità
  precedentemente eseguita risultano byte-identici alla baseline;
  dopo il cambio di bound, un gate specifico verifica ancora
  che GP36 non accetti più di 16 letterali.
- Ricevuta: `build_general/unified/MACRO_A_NATIVE_LIST_GATE.json`.

Regressioni dopo l'implementazione: N3TIR44 GC stringhe PASS,
N3TIR43 scalari tagged PASS, N3TIR42 SSE2 PASS,
corpus General 10/10 PASS; **GP36 congelato SHA-256**
`edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`,
ZIP SHA-256
`2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`.

## Limiti: ciò che non è ancora NOD3 1.0

- Le liste hanno **capienza fissa 128** e non sono semanticamente
  equivalenti alle liste General, che possono crescere molto di più.
- `print(list)` diretto non è implementato nel PE64 tagged
  (errore a runtime); `type(list)`, `len(list)`,
  gli accessi ai singoli elementi sono supportati.
- Non ci sono ancora mappe, record, graph, I/O General completo,
  stringhe illimitate o garbage collection automatica.
- Il writer PE nativo manca ancora di rilocazioni/ASLR,
  metadata unwind e qualifica di sicurezza/produzione.
- Non sono stati eseguiti benchmark indipendenti, stress
  multi-processo o certificazioni prestazionali.

**Prossima macrofase:** oggetti map/record senza duplicare il collector;
introduzione di tipi di oggetto e tracing transitive dei loro campi.
Successivamente, crescita dinamica delle liste con alias stabili e
GC proporzionale al numero di oggetti; completamento dei builtin
e hardening/benchmark prima di valutare un GO per NOD3 1.0.
