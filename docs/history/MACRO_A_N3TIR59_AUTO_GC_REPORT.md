# NOD3 — N3TIR59: safepoint certificati e GC automatico opt-in

**Data:** 18 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decisione:** **GO sperimentale confinato al flag `--ir59-native-auto-gc`**.  
**NOD3 1.0:** **NO-GO**. Il target `--ir43-native-tagged` e GP36 rimangono invariati.

## Perché esiste questa macrofase

N3TIR56/57 hanno ridotto la complessità di alcune operazioni del collector,
ma il GC rimaneva invocabile soltanto esplicitamente. Inserirlo dentro
`HeapAlloc` sarebbe insicuro: costruttori di record/list/map e
concatenazioni possono trattenere temporanei in registri non
necessariamente radicati, o avere oggetti parzialmente inizializzati.

**N3TIR59 introduce raccolta automatica solo in punti selezionati dal
compilatore, non durante l'allocazione.** Il default esplicito resta
separato. Non si afferma completezza o disponibilità production-grade.

## Implementazione

- Nuova CLI `--ir59-native-auto-gc sorgente.n3 programma.exe` e batch
  `BUILD_NOD3_AUTO_GC_WINDOWS.bat`.
- Nel frontend tipizzato `n3ir31_mark()` certifica un'etichetta IR
  soltanto dopo aver accertato **profondità zero** dello stack virtuale
  di valutazione. Il marcatore è nel metadato `value=1` dell'op
  `I31_LABEL`, ma solo per la modalità opt-in.
- **Le giunzioni di short-circuit `and/or`** sono prodotte da
  `n3ir37_join()`, non ricevono il marcatore e non attivano raccolte
  automatiche. Possono conservare operandi esterni ancora vivi.
- Il nuovo `src/nod3_ir59_safepoint_verify.h` costruisce il CFG di
  ogni funzione **dopo** l'ottimizzazione GP32, propaga indipendentemente
  la profondità dello stack virtuale e verifica uguaglianza ai merge.
  Respinge etichette sicure con profondità diversa da zero,
  underflow/overflow e salti malformati **prima di creare un PE64**.
- Nel PE64 opt-in, tutte le 64 o meno variabili locali di ciascuna
  funzione hanno uno slot inizializzato a `nil`, prima dell'ingresso
  nei safepoint e della copia dei parametri negli slot.
- Solo in quei label viene emesso un guard:
  `memory_used >= trigger` → chiamata al GC nonmoving tracciato →
  aggiornamento trigger.
- Soglia iniziale **1 MiB**; dopo raccolta, nuovo trigger uguale
  alla memoria ancora in uso **+2 MiB** (massimo 64 MiB).
  Il contatore è memorizzato in un nuovo slot della sezione PE
  e **esiste solo nel binario opt-in**.
- Il GC riutilizzato è esattamente quello N3TIR56/57: scansione
  conservativa delle radici, traccia di stringhe/liste/mappe/record,
  bit59 scanned-once, indice temporaneo per oggetti figli e
  fallback lineare; niente nuovo allocatore o dipendenza terza.

## Risultati reali sul PC Windows

### Gate N3TIR59 pressione heap — PASS

Fixture `examples/general_ir/native_auto_gc_pressure.n3`:

- **88.000 liste**, senza alcuna chiamata esplicita `gc()`;
- il **vecchio `--ir43-native-tagged`** termina come previsto
  con exit code **2** per esaurimento dei 64 MiB;
- il **nuovo `--ir59-native-auto-gc`** termina con exit code **0**;
  `memory_used()` torna sotto 3 MiB e le stringhe, la lista, la mappa
  e il record che devono restare vivi sono letti correttamente;
- la stringa temporanea del chiamante resta valida dopo una
  chiamata annidata che esegue il GC;
- sul carico comune ridotto a 12.000 iterazioni, il PE64 nativo
  opt-in, il tagged esplicito e i **due General C11** producono
  lo **stesso stdout**;
- il target tagged preesistente rimane **byte-identico**
  alla demo N3TIR55 già qualificata;
- script predefinito e CLI opt-in generano PE64 byte-identici.
  Il batch genera `build_general/unified/nod3_auto_gc_demo.exe`,
  avviato realmente con stdout corretto.

Il PE64 della fixture da 88.000 liste misura **17.408 byte**.
Sei safepoint vengono emessi nella fixture pressione heap.

Ricevuta:
`build_general/unified/MACRO_A_NATIVE_AUTO_GC_GATE.json`.

### Gate N3TIR59 short-circuit e compilatore mutante — PASS

Fixture `examples/general_ir/native_auto_gc_boolean_join.n3`:

- una prima stringa temporanea è passata come argomento mentre
  il secondo argomento viene calcolato con `false || (true && ...)`;
- la funzione annidata alloca **88.000 liste** e il GC automatico
  preserva il primo argomento, che vive sullo stack del chiamante;
- **9 etichette raggiungibili** sono certificate dal verificatore
  post-ottimizzazione; **4 giunzioni** non certificate restano senza
  GC automatico;
- i risultati sono confrontati col tagged esplicito e con entrambi
  i General C11 sul programma equivalente a 12.000 iterazioni;
- una copia isolata del compilatore è stata **modificata
  intenzionalmente** per marcare le giunzioni `and/or` come sicure:
  il nuovo verificatore la rifiuta con errore di safepoint
  a stack non vuoto, senza alterare l'eseguibile preesistente;
- compilatore originale, GP36 EXE e ZIP GP36 rimangono invariati.

Ricevuta:
`build_general/unified/MACRO_A_NATIVE_AUTO_GC_CFG_GATE.json`.

## Comandi Windows

```bat
cd /d D:\PROJECTS\NOD3_GP22_WIN
BUILD_NOD3_AUTO_GC_WINDOWS.bat
build_general\unified\nod3_auto_gc_demo.exe
```

Per un sorgente diverso:
```bat
build_general\unified\nod3c_unified.exe --ir59-native-auto-gc sorgente.n3 programma.exe
```

Per ottenere il vecchio comportamento:
```bat
build_general\unified\nod3c_unified.exe --ir43-native-tagged sorgente.n3 programma.exe
```

Non esiste alcuna promozione automatica da `--ir43` a `--ir59`.

## Limiti e NO-GO espliciti

1. La verifica post-ottimizzazione prova una proprietà precisa:
   **profondità dello stack di valutazione zero nei safepoint IR** e
   coerenza del CFG. **Non è una dimostrazione formale completa**
   di tutte le radici machine-level per ogni possibile IR/codegen futuro.
2. La raccolta **non avviene durante l'allocazione**. Una singola
   espressione o sequenza priva di label certificati può esaurire il
   budget 64 MiB e terminare con exit 2 anche in modalità opt-in.
3. Il collector resta **conservativo**: vecchi bit pattern sullo stack
   possono trattenere memoria non più raggiungibile semanticamente.
4. Non sono stati certificati tutti i percorsi del codice macchina
   né ricorsione profonda, fault injection estesa e liveness preciso
   di registri e locali su tutti i possibili programmi.
5. Il numero di safepoint dipende dalle etichette del frontend:
   non esistono ancora safepoint obbligatori per ogni intervallo
   massimo di allocazioni.
6. Il limite dell'heap è ancora 64 MiB. Il nuovo guard non è
   una politica globale di recupero all'esaurimento.
7. ASLR/unwind/PE hardening e completezza del linguaggio General
   non sono stati risolti da questa macrofase.

**GO per il prototipo opt-in, HOLD per un GC automatico predefinito.**

## Prossima macrofase proposta

**R1.2 — robustezza root/safepoint:** analisi di proprietà e provenienza
dei riferimenti a livello IR, test mirati su ricorsione, espressioni con
più costruttori e chiamate annidate, failure injection e strategia di
riduzione dei falsi positivi; solo dopo questi controlli valutare la
promozione graduale del GC automatico.

La release **NOD3 1.0** resta subordinata anche a R2 (corpus General
PE64), R3 (hardening PE64) e R4 (packaging/test puliti).
