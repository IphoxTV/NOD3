**Avviso GP34 (16 novembre 2026):** documento storico; non prova compatibilita o release GP34. Consultare README.md e PROJECT_CURRENT_STATUS.md per il percorso nativo corrente.

# NOD3 General — Perimetro della release stabile (decisione di prodotto)

Data: 15 novembre 2026. Stato del checkout: **GP21, versione 2.3.0-rc.7-dev verificata su MSVC x64 con 49/49 casi anche /W4 /WX; Linux sui nuovi byte GP21 HOLD. La 1.0 resta HOLD.** Il checkpoint RC6/GP18, verificato su MSVC, GCC e Clang, resta conservato per rollback.

## Prodotto da stabilizzare

Il prodotto principale è il **compilatore NOD3 General verso C11**, invocato tramite:

```sh
nod3c --general programma.n3 programma.c
```

Il C11 generato è compilato con un toolchain nativo supportato (MSVC x64 su Windows, GCC o Clang su Linux). I programmi NOD3 eseguono funzioni, ricorsione, condizioni, cicli, moduli, record nominali, liste, mappe, operazioni sui file e possono richiamare i grafi numerici NOD3. La semantica delle funzioni e dei valori è descritta in `GENERAL_LANGUAGE.md` e, in forma compatta per LLM, in `LLM_SPEC.md` (i documenti storici GP05/GP07 non sono inclusi in questo pacchetto).

**Non verranno aggiunti nuovi backend o dipendenze come prerequisito della prima release stabile del nucleo generale.** La generazione di C11 è parte dell'implementazione; non è promessa la compatibilità del codice C generato come ABI pubblica tra versioni.

## Confini espliciti

1. **NOD3 General CLI:** incluso nel perimetro della release. Gli input `.n3`, le diagnostiche, la semantica di `main`, le API standard e i codici di uscita costituiscono la superficie da stabilizzare.
2. **Motore numerico storico:** preservato e distribuito, ma `prove` resta un verificatore parziale e `seek` non garantisce un ottimo globale. I suoi backend WASM, WGSL e JIT hanno test separati e non estendono automaticamente la copertura del linguaggio generale.
3. **Live Studio e Boss Lab:** conservati come **strumenti sperimentali**. Il Live Studio HTML utilizza `tokenizeToRpn`, `rpnToWgsl`, `synthesizeWgslComputeShader` e `parseAndRenderImpl`: costituisce quindi un percorso JavaScript di parsing/generazione distinto da `nod3c --general`. Non sarà descritto come IDE completo del linguaggio generale né come frontend semanticamente equivalente prima di un gate di parità dedicato.
4. **Memoria:** garbage collector tracciante a safepoint e `gc()` esplicito. Nessuna promessa di assenza universale di use-after-free, esaurimento memoria o pause GC.
5. **Tipi:** `any` è dinamico. Il type checker anticipa errori dimostrabili, ma non garantisce un sistema statico completo. `int` conserva i limiti della rappresentazione numerica IEEE-754 già documentati.
6. **I/O e concorrenza:** le API I/O restituiscono mappe `ok/value/error`; la scrittura atomica protegge la sostituzione, non la sequenza lettura–modifica–scrittura. GP18 introduce `try_claim_file_lock` (un lock cooperativo per processo, prima della lettura) nelle due app campione. Writer legacy o non cooperativi restano un rischio. GP20 introduce una dimostrazione separata di operation ID salvati nello stesso file del contatore; **non** migra le app GP18 e limita il registro a 1.024 voci. Non esistono sandbox, transazioni ACID, backup o garanzie di durabilità dopo blackout.

## Invarianti di release

- Gli stessi **49 casi GP07** devono passare sulla *stessa versione dei sorgenti* con MSVC x64, GCC e Clang; un cambio del compilatore richiede una nuova matrice, non il riuso delle ricevute GP07.
- Parser ed emitter rifiutano input invalidi in modo controllato, senza lasciare un C parziale accettato.
- I programmi condivisi (file I/O, moduli, grafi, record, GC) passano le regressioni pratiche e i controlli di memoria disponibili.
- `--version` e `--help` riflettono esattamente la release e non menzionano un checkpoint superato. **In GP08 `--version` mostra `2.3.0-rc.1`: incoerenza GP05 corretta e verificata con MSVC, GCC e Clang.**
- Una release distribuita è riproducibile, ha manifest SHA-256 verificato dopo estrazione e una documentazione che distingue il supportato dall'esperimentale.

## Prossimo gate di chiusura

Il gate GP08 multipiattaforma è **PASS** (49/49 MSVC, 49/49 GCC, 49/49 Clang; 20 ripetizioni Windows). L'incoerenza della CLI è risolta, e 33 builtin hanno firme controllate fra parser, runtime e contratto. Una modifica futura del compilatore richiede una nuova matrice Windows/Linux.

**Decisione:** congelare il perimetro del linguaggio generale C11 e non fare dell'unificazione con Live Studio un blocco indiscriminato. La release 1.0 resta **HOLD**: il contratto è ancora candidato (il documento storico GP08 non è incluso in questo pacchetto) e la sicurezza generale dei programmi non è dimostrata. La release candidate 2.3.0-rc.1 è verificata sul codice effettivamente distribuito.
