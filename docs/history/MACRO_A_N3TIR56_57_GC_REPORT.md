# NOD3 — R1, N3TIR56–N3TIR57: garbage collector PE64

**Data:** 18 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decisione:** **GO limitato** alle ottimizzazioni del GC esplicito; **NO-GO NOD3 1.0**.

## Lavoro reale nel compilatore Windows

Sono state introdotte due modifiche al collector PE64 NaN-boxed, preservando
l'ABI tagged, le identità degli oggetti, i record nominali, le mappe a
bucket e la vecchia release GP36.

### N3TIR56 — scandire un contenitore una volta sola

`src/nod3_ir45_gc.h` usa il **bit 59** dell'header per segnare che un
oggetto raggiungibile è già stato scandito durante la raccolta.
Il bit 63 resta il mark, i bit 60–62 restano i tipi e il nominal ID
occupa solo i bit 32–39. Un contenitore visitato non viene ripercorso
nei successivi passaggi della chiusura transitiva. Al termine della
sweep, **mark e scanned sono azzerati per ogni superstite**.

Questo riduce la ripetizione delle scansioni, ma non elimina da solo il
costo della ricerca dell'allocazione per ogni figlio.

**Confronto A/B N3TIR56:** due compilatori isolati, con indice N3TIR57
disabilitato in entrambi; unica differenza semantica la gestione bit59.

| Profondità del grafo | Senza bit59 | Con bit59 |
|---|---:|---:|
| 128 | 51,60 ms | 38,75 ms |
| 256 | 106,56 ms | 40,95 ms |
| 384 | 237,42 ms | 37,23 ms |

Tempi wall-clock del **processo Windows completo**, mediane di tre
esecuzioni dopo warmup. La misura non isola il solo tempo CPU del GC.

### N3TIR57 — indice temporaneo adattivo degli oggetti

`src/nod3_ir57_gc_index.h` costruisce **durante `gc()`** una tabella
hash open-addressed di puntatori agli header delle allocazioni gestite.
La chiave canonica è **l'indirizzo del payload = header + 16**, identico
sia in inserimento che in lookup. Ogni match è verificato per indirizzo
esatto. I bucket non cambiano l'ownership né sono usati come radici.

Politica:
- da **4.096 a 262.144 allocazioni** usa una tabella di capacità power-of-two
  pari ad almeno 2 volte gli oggetti, a **8 byte per slot**;
- overhead temporaneo fra circa **64 KiB e 4 MiB**;
- sotto il limite, oltre il limite o se `HeapAlloc` fallisce:
  **fallback** alla precedente ricerca lineare esatta;
- la tabella è allocata col process heap, usata solo durante GC e
  liberata con `HeapFree` prima del ritorno.

Questa memoria temporanea **non entra nel contatore**
`memory_used()`, che contabilizza soltanto gli oggetti gestiti.
La proprietà dei segmenti rimane sulla lista originale `tagged_next`;
l'indice non sposta né trattiene gli oggetti.

Una prima versione aveva un bug concreto: inseriva usando l'header
mentre cercava usando il payload, provocando liberazioni errate e
access violation. È stata corretta, qualificando **16 combinazioni**
di profondità/allocazioni, anche quelle che prima fallivano.

**Confronto A/B N3TIR57:** due compilatori isolati, stesso bit59 e
stesso codice eccetto la soglia che disabilita l'indice nell'oracolo.

| Grafo / allocazioni temporanee | Ricerca lineare | Indice adattivo |
|---|---:|---:|
| profondità 384 / 10.000 | 150,57 ms | 100,34 ms |
| profondità 768 / 10.000 | 284,28 ms | 163,82 ms |
| profondità 64 / 33.000 | 377,72 ms | 133,04 ms |

Ogni caso ha output identico. Tempi di processo con overhead Windows,
**non** benchmark CPU isolati; non promettere tali speedup per ogni
carico. I carichi sotto 4.096 oggetti seguono appositamente il fallback.

## Qualifiche eseguite

**N3TIR56 grafi profondi — PASS**
- catena di **769 oggetti ciclici** e **10.000 iterazioni temporanee**;
- conservazione transitiva di liste, record, mappe e cicli;
- `gc()` ripetuti e memoria effettivamente recuperata;
- due programmi General C11 indipendenti, stdout identico.

**N3TIR57 stress di raccolta — PASS**
- **12 cicli**, ciascuno con **6.000 iterazioni** che allocano lista +
  stringa: circa **144.000 allocazioni temporanee** totali;
- 24 invocazioni esplicite `gc()`;
- memoria dopo ogni raccolta inferiore alla soglia verificata,
  alias e contenuti vivi non corrotti;
- **270.000 stringhe** prima della raccolta, esercitando il fallback
  superiore all'indice (262.144 oggetti);
- saturazione heap 64 MiB: il PE termina con **exit code 2**, senza
  esito falsamente positivo o corruzione osservata;
- parità con entrambi i runtime General C11; release GP36 immutata.

**Regressioni di compatibilità PASS:** collector storico stringhe,
record nominali e mappe, eseguibile integrato N3TIR55,
quattro PE64 GP36 storici byte-identici, corpus General C11 10/10
(20 eseguibili, incluse verifiche side effect).

## Ricevute e sorgenti

- `build_general/unified/MACRO_A_NATIVE_GC_DEEP_GATE.json`
- `build_general/unified/MACRO_A_NATIVE_GC_AB_GATE.json`
- `build_general/unified/MACRO_A_NATIVE_GC_INDEX_GATE.json`
- `build_general/unified/MACRO_A_NATIVE_GC_REPEATED_GATE.json`

Fixture:
`examples/general_ir/native_gc_deep_graph.n3`,
`examples/general_ir/native_gc_repeated_cycles.n3`.

Hash GP36 compilatore congelato:
`edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`.

Hash ZIP GP36:
`2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`.

## Verifiche di consolidamento e decisione N3TIR58 (18 novembre 2026)

Dopo N3TIR57 ho rieseguito sul compilatore attivo:

- `MACRO_A_NATIVE_GC_INDEX_GATE`: **PASS** su quattro carichi e
  due compilatori isolati (indice attivo contro fallback lineare).
  A profondità 384 con 10.000 iterazioni: **150,84 → 95,61 ms**.
  A profondità 768 con 10.000 iterazioni: **273,14 → 161,35 ms**.
  Il caso con grafo piccolo e molte allocazioni non è migliorato:
  **152,12 ms** lineare, **164,23 ms** indicizzato.
- `MACRO_A_NATIVE_GC_INDEX_AB_GATE`: **PASS** su 2.000, 10.000
  e 20.000 iterazioni. Le mediane dell'ultima acquisizione sono
  **84,19 → 63,91**, **293,84 → 169,68**, **1.110,25 → 351,30 ms**.
- `MACRO_A_NATIVE_GC_RECYCLE_GATE`: **PASS**, sei cicli da
  6.000 iterazioni e due `gc()` per ciclo; radici in record e
  cicli mappa, recupero della memoria e fallback successivo
  concordi con due eseguibili General C11.
- `MACRO_A_NATIVE_GC_REPEATED_GATE`: **PASS**, dodici cicli di
  allocazioni, 270.000 oggetti in fallback e budget 64 MiB che
  termina con exit code 2 in saturazione.
- `MACRO_A_NATIVE_INTEGRATED_GATE` e
  `MACRO_A_DUAL_BACKEND_GATE`: **PASS**, integrazione e quattro
  PE64 GP36 byte-identici. Nessuna modifica a GP36.

I tempi citati sono wall-clock di processi Windows, con startup e
rumore ambientale. Non sono misure isolate del solo GC.

### N3TIR58: esperimento scartato — NO-GO

Ho sperimentato anche l'uso dell'indice per scandire lo stack
una sola volta, anziché verificare gli stessi stack slot per ogni
allocazione. Tutti gli output erano corretti ma il benchmark A/B
non ha dato un vantaggio riproducibile.

In due acquisizioni indipendenti, le mediane al carico di 20.000
iterazioni sono state:

| Acquisizione | Radici tradizionali | Radici indicizzate |
|---|---:|---:|
| Prima | 349,67 ms | 915,78 ms |
| Seconda | 331,60 ms | 346,14 ms |

La prima acquisizione ha mostrato una forte anomalia; la seconda
non conferma comunque un miglioramento. **La strada N3TIR58 non
è stata promossa nel compiler attivo.** Ho rimosso il suo ramo
machine-code e il relativo helper: il GC conserva l'indice
N3TIR57 per i *figli* e la scansione tradizionale delle *radici*.

I dati grezzi della seconda prova sono in
`MACRO_A_NATIVE_GC_ROOT_AB_GATE.json`; la decisione
`NO_GO` è registrata separatamente in
`MACRO_A_NATIVE_GC_ROOT_DECISION.json`.
Il test associato verifica che codice respinto non venga
inavvertitamente riabilitato.

Questo è un rifiuto **basato sul risultato**, non una funzione
incompleta da dichiarare operativa.

## Limiti ancora aperti

- Il GC è **esplicito**. Non si raccoglie durante `HeapAlloc` e non
  esistono ancora stack map e safepoint verificati per oggetti
  temporanei in costruzione. **Non attivare GC automatico prematuramente.**
- I root sono conservativi: valori residui nello stack possono
  mantenere vive allocazioni morte. Non è garantito recupero perfetto.
- Gli oggetti sopra la soglia o la tabella non allocabile ricadono
  sul lookup lineare; non è stato provato costo O(n) dell'intera GC.
- I benchmark registrano wall-clock di processo, non CPU o latenza
  isolata: una qualifica per 1.0 deve separare queste componenti.
- Il PE64 manca ancora di ASLR/relocazioni/unwind completi, e il
  linguaggio General nativo resta incompleto.

**Scelta strategica R1 successiva:** rappresentazione verificabile delle
radici vive e dei temporanei di espressione nei safepoint del compilatore;
successivamente GC automatico *solo dopo* gate che garantiscano nessuna
raccolta prematura di oggetti raggiungibili. Obiettivi e NO-GO restano
in `NOD3_1_0_RELEASE_GATES.md`.

**NOD3 1.0 — NO-GO.**
