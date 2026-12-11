# NOD3 — Macro A: IR dinamico N3TIR38-v1

> **Rapporto storico, precedente a N3TIR39.** Il nuovo `root-clear`
> aggiunge istruzioni all'IR dinamico: il gate N3TIR38 adesso conta
> **156 op IR**, non 146. Il gate continua a essere PASS con 7 invalidi
> respinti. Il rapporto corrente su record e radici GC è
> `MACRO_A_NOMINAL_RECORD_REPORT.md`.
Data: 17 novembre 2026. Workspace: `D:\PROJECTS\NOD3_GP22_WIN`.
Stato: **GO limitato** per la compilazione del sottoinsieme dinamico verso
General C11; **HOLD** per PE64 tagged, tutto General e release NOD3 1.0.

## Modifiche reali
- `src/nod3_ir37_control_core.h`: stessa pipeline lexer/import/signatures/body
  per il typed IR precedente e le estensioni `num`, `nil`, `any`,
  `list` e `map`. Il lowering trasporta letterali numerici IEEE754
  lossless come bit su immediate int64, `nil`, builtin delle collection,
  indicizzazione `list[index]`/`map[key]`, operazioni dinamiche
  (+, confronti, uguaglianze), stampa e funzioni tipizzate dinamiche.
- Builtin concretamente implementati nel bridge: `list`, `map`, `push`,
  `get`, `set`, `has`, `str`, `type`, `assert`, `len`,
  `gc` e `memory_used` (questi ultimi sulla semantica runtime General).
- `src/nod3_ir37_general_emit.h`: backend C11 su `N3GValue` preesistente,
  con stack/local come radici per il collector, emissione dei nuovi opcode e
  chiamata builtin con valutazione esplicita e ordine degli argomenti.
- `src/nod3_ir36_c11_emit.h`: export condizionale:
  `N3TIR36-v1` per il sottoinsieme storico; `N3TIR38-v1` per i programmi
  dinamici, con semantica `typed-dynamic-v1`, tipi completi, nomi builtin,
  immediati numerici, profilo di allocazione/aritmetica tagged e
  `supported_targets: [\"general-ir\"]`.
- **Fail closed:** per IR dinamico, `--ir36-native`, `--ir36-c11` e
  `--ir36-json` storico **rifiutano prima di toccare la destinazione**.
  Non esiste un falso PE64 dinamico. Rimane compatibile il PE64 di GP36.
- `src/nod3c_unified_entry.c`: `--help` aggiornato per distinguere il
  percorso dinamico dal PE64.
- Ottimizzazione GP32 storica immutata. Evitata la perdita del tipo bool
  assegnando un literal a `any` (opcode `bool-constant`).
  Literal frazionari non integrali diretti in `int` respinti a compile-time,
  mentre un risultato dinamico passa il type-check runtime General.

## Corpus riproducibile
`examples/general_ir/dynamic_values.n3` (sorgente reale usato nel gate).
Contiene: funzione `any` che restituisce stringa/nil, funzione `num`,
booleane in variabile `any`, `list(2,4,6)`, `push/get/index`,
`map/set/has/index`, conversione `str/type`, assert, confronto a nil,
short circuit, stampa valori dinamici e ritorno main 0.

## Prova eseguita realmente
Gate `tests/MACRO_A_DYNAMIC_IR_GATE.test.cjs`: **1 suite PASS, 0 FAIL**.
Compiler `unified` ricostruito da MSVC x64 e realmente eseguito.
IR ottimizzato: **146 operazioni**. Il binario C11 generato da
`--general-ir` ha eseguito la fixture con stdout byte-equivalente
(a normalizzazione CRLF/LF) al binario C11 del parser General storico.
Risultati verificati anche contro output letterale previsto.

`--ir36-native` e `--ir36-c11` rifiutano l'input dinamico e lasciano
**inalterati gli SHA-256 di due file destinazione preesistenti**.
`--ir36-json` storico rifiuta la serializzazione impropria.
Sette programmi invalidi respinti senza output:
1. chiave stringa per indice di list;
2. `push` applicato a map;
3. arita' `get` errata;
4. assegnazione list a bool;
5. literal frazionario diretto in int;
6. argomento frazionario diretto in parametro int;
7. `assert` con tipo numerico al posto di bool.

Compilatore GP36 e ZIP ufficiale SHA-256 invariati. La ricevuta reale e':
`build_general/unified/MACRO_A_DYNAMIC_IR_GATE.json`.

## Regressione delle fasi precedenti
`tests/MACRO_A_DUAL_BACKEND_GATE.test.cjs`: mantiene GP36 byte-identico
su 4 binari PE64, con file, stdin, budget e ricorsione.
`tests/MACRO_A_SCOPED_GENERAL_GATE.test.cjs`: programma GP37 precedente
(308 IR op), 4 percorsi concordi, 5 errori rifiutati, prova GC C11 tagged
(17.000 concatenazioni) e divisione 7/2 secondo i profili previsti.
Le regressioni sono state rieseguite dopo N3TIR38.

## Confine dell'implementazione
**Non e' full General:** il parser storico `--general` continua a generare
direttamente C11 per la grammatica piu' ampia, con record/graph e molti altri
builtin non convertiti in IR. Nessun runtime tagged o GC implementato nel
PE64 nativo; quest'ultimo resta scalar/str con heap monotono.
GC nel target C11 tagged e' quello storico, non un nuovo collector.

Budget statici ancora distinti: max 16 funzioni, 4 parametri, 64 slot locali,
128 slot stack e massimo 4096 op per funzione nel typed IR; non e' pari ai
limiti del General storico. Il collector del bridge registra l'intero array
locali come radici conservative: i valori usciti da scope non vengono ancora
azzerati sistematicamente e possono restare trattenuti sino a fine funzione.
La sicurezza/robustezza definitiva richiede analisi dei lifetimes e safepoint.
Nessun hardening PE64/ASLR/unwind, benchmark comparabile o qualifica Linux.
Il JSON e' un export diagnostico versionato, non un ABI stabile di input.

## Decisione di progetto
La successiva macrofase non deve aggiungere fork di parser. Deve convergere
l'intero corpo General su un IR comune con lifetimes e GC root tracking
esplicito, introdurre `record` e gli altri builtin necessari; quindi
implementare la rappresentazione dinamica nel PE64, senza sacrificare
la baseline congelata GP36. **NOD3 1.0: HOLD.**
