# NOD3 — N3TIR62 / R2.A2: split e join nativi PE64

**Data:** 19 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Decisione:** **GO limitato** per `split` e `join`; **NO-GO per NOD3 1.0**, **NO-GO per auto-GC default**.

## Implementazione

`src/nod3_ir62_native_split_join.h` introduce due builtin General nel generatore diretto di codice x64 (`--ir43-native-tagged` e `--ir59-native-auto-gc`).

- `split(str, delimiter)`: delimiter non vuoto, ricerca per byte, taglio su prima occorrenza e avanzamento non sovrapposto; conserva campi iniziali, intermedi e finali vuoti. Risultato composto da stringhe managed dentro la lista segmentata esistente; non introduce un secondo contenitore.
- `join(list, separator)`: verifica il tipo stringa di **ogni** elemento e calcola preventivamente la lunghezza totale. Alloca una sola stringa managed, copia i byte dei segmenti nell'ordine corretto e controlla il limite massimo del risultato.
- Entrambi preservano i registri nonvolatili aggiuntivi R13/R14/R15 utilizzati; nessun GC durante un'allocazione, nessuna libreria o linker esterni.
- `src/nod3_ir43_tagged_emit.h`: inclusione del nuovo header, whitelist arita' 2, dispatch per i due builtin.

**Semantica:** byte UTF-8 (non codepoint); corrispondenza al General C11 sui programmi condivisi. `join` non inserisce separatore dopo l'ultimo elemento, ne' prima del primo. Risultato nativo massimo **32768 byte**; un risultato piu' lungo esce in modo controllato con codice 2. L'intero runtime native continua ad avere limiti diversi da General C11.

**Copertura della whitelist:** precedenti 21/36 builtin General + `split`, `join` = **23/36**, con limiti. `str` resta non implementato: General richiede fra l'altro `%.15g` per i numeri, mentre il formatter PE64 e' ancora vincolato a un sottoinsieme esatto a sei cifre decimali. Evitata una versione che avrebbe accettato `str` ma prodotto conversioni inesatte.

## Verifiche eseguite sul vero Windows

| Gate | Esito | Verifica |
|---|---|---|
| `MACRO_A_NATIVE_SPLIT_JOIN_R2A2_GATE.test.cjs` | PASS | 301 campi su segmenti multipli, delimitatori ripetuti, stringhe vuote, due General C11, errori runtime/type, PE storico byte-identico e GP36 immutato |
| `MACRO_A_NATIVE_SPLIT_JOIN_R2A2_UTF8_GC_GATE.test.cjs` | PASS | UTF-8 accentato/emoji/ideogrammi; `split/join` e recupero con 88000 allocazioni auto-GC; caso ridotto paritario con due General C11, manuale OOM controllato |
| `MACRO_A_NATIVE_SPLIT_JOIN_R2A2_CAPACITY_GATE.test.cjs` | PASS | `join` a 32768 byte riuscito, `split` in 32769 campi, `join` a 65536 byte respinto (exit 2) |

**Primo gate di confine scartato e corretto:** provava a creare 32768 byte usando il vecchio operatore `+`, che non li ammette. Il fixture definitivo usa `join` per costruire l'input esatto; il vecchio `+` e GP36 restano intatti. Non e' stata modificata la policy storica per far passare il test.

Le ricevute sono in:
- `build_general/unified/MACRO_A_NATIVE_SPLIT_JOIN_R2A2_GATE.json`
- `build_general/unified/MACRO_A_NATIVE_SPLIT_JOIN_R2A2_UTF8_GC_GATE.json`
- `build_general/unified/MACRO_A_NATIVE_SPLIT_JOIN_R2A2_CAPACITY_GATE.json`

## Checklist release

- [x] `split` e `join` nativi senza runtime esterno.
- [x] Lista segmentata, indice oltre 128 e conservazione degli elementi.
- [x] Empty pieces, separatori ripetuti, non-overlapping, UTF-8 byte semantics.
- [x] Parita' con due General C11 sui casi comuni e negativi runtime/statici.
- [x] Radici vive dopo raccolta auto-GC opt-in sotto pressione.
- [x] Esito controllato su risultato >32 KiB.
- [x] Compatibilita' binaria PE storico/GP36 nei gate eseguiti.
- [ ] `str(value)`: conversione generale, soprattutto `%.15g` numerico.
- [ ] I/O e ambiente Windows General: read/write/try variants/args/env.
- [ ] Nuovo formatter numerico compatibile, oltre l'attuale dominio limitato.
- [ ] General 10/10 su PE64, graph o edizione Core, radici machine-level, ASLR/unwind e package.

**Prossima macrofase:** `str` va affrontato insieme al formatter numerico (non aggirato) e poi va chiuso il primo blocco I/O WinAPI con effetti su file verificati. Priorita' assoluta resta preservare i gate N3TIR59/R1.2 e GP36.
