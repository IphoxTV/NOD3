# NOD3 GP36 — Heap strings e funzioni con ritorno str

17 novembre 2026. Eseguito sul Windows 11 dell'utente.

## Architettura

GP36 usa lo stesso parser e IR condiviso N3TIR-body-v2. Aggiunge modalita' opt-in --ir36-native / --ir36-json, HeapAlloc(HEAP_ZERO_MEMORY) tramite import Windows e accounting 64 MiB nominali. Ogni read_stdin, read_text e concat GP36 alloca un oggetto separato [uint64 lunghezza][bytes]; il vecchio storage statico GP35 viene ignorato solo in GP36.

Le funzioni possono accettare parametri str e ritornare str; la memoria rimane valida fino all'uscita dal processo. Valori letterali sono immobili nella sezione dati. Nessun garbage collector o rilascio esplicito: il budget impedisce crescita illimitata.

## Verifica

Il gate GP36_HEAP_GATE.test.cjs ha compilato ed eseguito un PE64 nativo con 150 concatenazioni ripetute, valori salvati indipendenti, due letture successive dello stesso callsite dopo cambio del file e confronti per contenuto, con parametri e ritorni str. La verifica ha provato anche l'esaurimento del budget tramite 12000 concatenazioni: uscita 2, senza continuazione silenziosa. Il compiler in modalita' GP35 ha emesso PE byte-identico al compiler precedente per la fixture note.

Compilatore verificato 470528 B; EXE nativo della prova 5120 B. Nessuna affermazione di superiorita' di velocita' contro C ottimizzato.

## Rischi e NO-GO

Non c'e' recupero della memoria durante il processo; massima lunghezza singola lettura/concat <32768 B; tetto allocazioni nominali 64 MiB. Assenti list/map native, gestione unicode completa, streaming robusto, transazioni concorrenti e crash recovery generale. Backend PE senza relocations/ASLR, Win64 unwind certificato, ELF64 Linux o self-hosting. Codice PE fisso a 32768 B.

Verdetto: GP36 GO sperimentale per valori str stabili; NOD3 1.0 HOLD.
