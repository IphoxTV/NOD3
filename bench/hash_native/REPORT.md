# Hash-native — FNV-1a/SHA-1/SHA-256 nativi (2026-12-12, locale, nessun push)

## Decisione di superficie: zero

Nessun builtin pubblico nuovo (conteggio resta 92). `sha256`,
`sha1`, `sha1_bytes`, `fnv1a32` in `std/hash.n3` e
`sha256_bytes` in `std/kit.n3` (quindi anche `hmac_sha256`)
chiamano la primitiva interna `__hash(value, kind)` con kind
letterale 0..4 (stesso pattern di `__json_parse`/`__cap_check`),
implementata in:

- General: runtime C `n3g_hash`
  (`include/nod3_general_runtime.h`), più variante freestanding
  (`include/nod3_freestanding_runtime.h`, stesso testo);
- PE64 IR79: emitter asm specializzato per kind
  (`src/nod3_ir87_native_hash.h`), compressione inline con
  schedule/round in loop, nessuna subroutine, nessun nuovo
  frame di unwind.

`hash_and`/`hash_xor` restano in `std/hash.n3` (pad HMAC in
kit); gli altri helper interpretati sono rimossi (12 → 6
funzioni). `std/hash.n3` non importa più `bytes.n3`;
`std/canon.n3`, che lo usava transitivamente, importa
`bytes.n3` direttamente. Spec: `LLM_SPEC.md`
13.191 → 13.214 byte (+23), `LLM_SPEC_CORE.md` 5.479 → 5.487
(+8); consistency PASS.

## Semantica preservata (verificata, non dichiarata)

Stesso contratto di prima: result map `{"ok","value","error"}`,
hash sui byte della stringa, byte fuori dall'insieme supportato
(tab/LF/CR, ASCII stampabile, 128..191, 194..244) =
`unsupported_byte`; `sha256_bytes` su lista accetta 0..255 e
rifiuta il resto con `invalid_byte` (inclusi bool/nil/str/
frazionari). Nessuna capability: calcolo puro, verificato anche
sotto dichiarazione `capabilities file_read "."` su entrambi i
backend. Input già in memoria (cap stringa/lista a monte);
blocchi compressi in streaming sull'input con stato extra O(1)
(un blocco da 64 byte), nessuna copia e nessuna allocazione di
padding: input grandi non costano memoria extra. Sotto
`intent agent` è una chiamata nativa per il budget ops (prima:
molti statement interpretati; stesso spostamento dichiarato di
`__json_parse`), l'allocazione del risultato è addebitata al
budget memoria come ogni altra.

## Misure (stesso harness prima/dopo, `bench/hash_native/bench_hash.py`)

VM condivisa 1,5 CPU, mediane; corpus demo identico a
`demo/logvault/bench.py` (20 file × 2.000 righe, 1.877.670 B),
report e manifest byte-identici a Python prima e dopo.

Demo logvault (il collo era il checksum FNV interpretato):

| Misura | Prima | Dopo | Python (dopo) |
|---|---|---|---|
| backup (primo, hash 1,88 MB) | 5,69 s | 0,0091 s | 0,597 s |
| backup invariato | 5,47 s | 0,0077 s | 0,538 s |
| verify | 5,32 s | 0,0071 s | 0,412 s |
| scan 40k righe | 0,427 s | 0,437 s | 0,158 s |
| build exe (codegen+gcc) | 20,4 s | 16,8 s | — |
| exe | 614.184 B | 585.384 B | — |

Backup ~625× più veloce di prima e ~65× più veloce
dell'equivalente Python (il cui FNV è un loop per byte; lo scan
resta ~2,8× più lento di Python, invariato e dichiarato).

Micro (64 KiB, ms/hash, mediane di round interlacciati):

| Hash | Prima | Dopo | Python | Speedup |
|---|---|---|---|---|
| fnv1a32 | 363,9 | 0,146 | 11,6 (loop byte) | ~2.500× |
| sha256 | 2.492,9 | 0,562 | 0,076 (hashlib) | ~4.400× |
| sha1 | 1.094,7 | 0,714 | 0,068 (hashlib) | ~1.500× |

Non è una vittoria su hashlib: SHA resta ~7–10× sopra Python
(hashlib usa le istruzioni SHA hardware; qui è C scalare
portabile più validazione byte e result map per chiamata).
FNV è ~79× più veloce del loop Python equivalente.

## Prove (`bench/hash_native/test_hash_native.py`, 14 check)

- Vettori noti NIST SHA-1/SHA-256 (vuoto, `abc`, 56 B, 112 B) e
  FNV di riferimento.
- Differenziale esatto vs std interpretato precedente (backup
  rinominato): 84 stringhe, lunghezze di confine 0..200
  (55/56/57/63/64/65/119/120/127/128/129 incluse), unicode,
  tab/LF/CR: output byte-identico.
- Differenziale vs Python `hashlib`/`hmac`: stringhe casuali
  seedate, liste di byte (tutti i 256 valori, attraversamenti
  di segmento 128/129/300/1000), HMAC con chiave lunga/vuota.
- Errori definiti: `invalid_byte` per 256/-1/1,5/"a"/true/nil/
  lista annidata; `unsupported_byte` via harness C su byte
  grezzi (NUL/controlli/192/245..255) che nessun letterale
  NOD3 può contenere.
- PE64 IR79 in emulatore Unicorn dirty-stack vs General:
  stdout/exit byte-identici su corpus, errori+HMAC, file da
  200 KiB + lista da 100.000 byte, programma con capabilities.
- Fuzz ostile: 2.000 record di byte grezzi casuali (tutti i
  kind, lunghezze di confine) via harness C ASan/UBSan contro
  oracolo Python; input grande 4 MiB (cap `read_text`) contro
  hashlib. Mai crash/hang: lavoro lineare, stato O(1).

Gate di regressione (2026-12-12, tutti eseguiti):
- build compilatore GCC e Clang `-Wall -Wextra -Werror`: OK;
  build unified PE64 GCC/Clang: OK (warning `-Werror`
  preesistenti in file non toccati; zero warning da
  `nod3_ir87_native_hash.h`);
- `tests/general_regression.py`: PASS 90 check con GCC e Clang;
- `tests/parity/run_parity.py`: General 69/69 PASS (incluso
  `std_hash`), native IR79 69 SKIPPED su Linux (non è PASS);
- `tests/check_consistency.py`: PASS;
- `tests/fuzz_parser.py` (600) e `tests/fuzz_extended.py`
  (600 parser + 600 input + 200 HTTP): PASS, zero crash/hang;
- `demo/logvault/test_logvault.py`: PASS;
- `bench/hash_native/test_hash_native.py`: 14 PASS.

## Residui onesti

- SHA scalare ~7–10× sopra hashlib (niente SHA-NI/NEON: il
  runtime resta C11 portabile senza dipendenze né intrinsic
  specifici di piattaforma; un pack accelerato sarebbe un
  fronte separato).
- Evidenza PE64 solo emulatore dirty-stack; Windows reale non
  verificato.
- Nessuna API di streaming: l'input deve già stare in una
  stringa (≤4 MiB da `read_text`) o in una lista (≤1M byte);
  dentro quel confine la compressione è in streaming O(1).
  Hashare un file più grande richiede ancora di leggerlo a
  pezzi e concatenare, o `sha256_bytes` su liste parziali non
  componibili: dichiarato, non nascosto.
- Sotto `intent agent` il costo ops di un hash grande è una
  chiamata nativa (il deadline temporale resta il confine
  reale); stesso residuo dichiarato di `__json_parse`.
- `hash_and`/`hash_xor` restano interpretati per i pad HMAC
  (128 chiamate su byte singoli: trascurabili rispetto alla
  compressione ora nativa).
