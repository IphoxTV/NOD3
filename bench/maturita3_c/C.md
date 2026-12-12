# Blocco C maturita3 — audit fresco: strumenti, prestazioni, sicurezza, PE64

Locale Linux 2026-12-12, nessun push. VM condivisa/rumorosa
(1,5 CPU): tempi assoluti variano; confronti interleaved/mediane
dove conta. Gate: `bench/maturita3_c/test_c.py` (18 PASS),
regressione 90/90, consistency PASS, fuzz 600 + extended
3000/600/200 0 crash, package 39/39, agent 12/12, tooling
35/35, m14 packs 13/13, maturita2 test_e 32/32, fmt test_b2
60/60, PE64 agent emulatore 108 PASS. Parita' General: vedi
report finale (native SKIPPED su Linux, non PASS).

## Strumenti

Trovato: REPL/debugger compilavano `-O0 -g` con gcc di default;
il runtime header (~166 KB) domina ogni TU (hello: gcc `-O0 -g`
~622 ms, clang `-O0` ~254 ms, clang+PCH ~135 ms interleaved;
gcc PCH piu' lento, scartato; a `-O2` PCH non guadagna).
Debugger strumentava ogni statement anche per un solo
breakpoint. Lint sequenziale, fmt un file per processo e
concat quadratica su statement lunghi, test sequenziale.
Due bug di cache: chiave build senza pack header (exe stale
dopo cambio solo-pack) e `COMPILER_SOURCES` senza
`nod3_runtime.h`/`nod3_live_studio.h` ma con il runtime
generale (compiler stale / rebuild inutili).

Cura: fast path in `tools/nod3.py` (clang `-O0` + PCH chiave
header+define pack, fallback plain poi compiler default; `CC`
esplicito rispettato; cache key con mode+compiler+tutti gli
header `include/*.h`; tmp unici per thread). REPL e debugger
su fast path. Debugger break-only (solo linea breakpoint;
`statements_executed: null`). Lint `--jobs N` output identico.
Fmt multi-file con modo esplicito, rc aggregato, `format_src`
a parti. `nod3.py test --jobs N` risultati in ordine file.

Misura: REPL 5 chunk 6,85 s -> 1,02 s (PCH calda; 1,43-2,11 s
nelle run del gate sotto carico). Dbg loop 200k: break-only
0,38-0,40 s totale, `--trace` 0,90-1,19 s. Lint `std/`
5,68 s -> 2,83 s (`--jobs 4`, output byte-identico, 31 finding
in 59 file invariati). Fmt `--check std/*.n3` 0,23 s contro
3,76 s loop di processi; lista 50k su una riga 1,57 -> 0,14 s,
output byte-identico su corpus 344 file `.n3`.

Residuo: REPL resta una compilazione C per chunk (niente
interprete duplicato, dichiarato); `--trace` resta un print
per statement; jobs opt-in (cwd condivisa nei test).

## Prestazioni casi reali

Trovato/misura (nessuna cura oltre gli strumenti, dichiarato):
startup exe hello 1,21 ms; `nod3.py run` cached ~198 ms e
`check` ~191 ms (startup Python domina). IO 200 write+read
piccoli + 1 MB: 9,9 ms. Stringhe concat quadratico 20k +
split/join/replace/slice: ~914 ms (lint QUA003 lo segnala;
nessuna rope proposta). JSON 682 KB: ~165 ms/parse contro
Python ~17 ms (~10x; era ~484 ms prima delle cure A2 sulle
slice singleton, verificate non duplicate). Web quick
(harness esistente, VM rumorosa): status 1722 req/s p50
3,31 ms (Node 2027/3,39, Python 334/48,16), WS 14074 msg/s,
CPU 1w 184 req/s (Node 140). Residuo: JSON resta ~10x
Python (mappe a scansione lineare), wrapper Python ~190 ms.

## Sicurezza capability/pack ostili

Trovato (probe ostili confermati prima della cura):
1. SQLite: con root `data`, `ATTACH` e `VACUUM INTO` scrivevano
   file arbitrari fuori root; `load_extension` gia' negato.
2. HTTPS: con sole `capabilities network`, `ca_file` leggeva
   qualsiasi PEM su disco (oracolo esistenza/validita').
3. Symlink dentro root ancorata `./data` usciva dalla root
   fuori da agent mode (plain root idem).
4. Pack loader Windows: `LoadLibraryA` cercava anche cwd/PATH
   (DLL hijack; sqlite gia' System32-only). Non testabile su
   Windows vero qui.
5. Pkg: nessun cap entry zip / dimensione archivio, collisioni
   case-insensitive, nomi riservati Windows, trailing dot/space.

Cura: authorizer SQLite a ogni open (deny ATTACH/DETACH/
VACUUM INTO/load_extension -> `sqlite_not_authorized`, VACUUM
semplice ok, libreria senza authorizer = unavailable);
`ca_file` sotto `file_read` root (kind 2, `""` = system store,
rootless = any-path esplicito, legacy invariato); root
ancorate symlink-risolte sempre su POSIX; loader Windows
`LOAD_LIBRARY_SEARCH_SYSTEM32 | APPLICATION_DIR`; pkg cap
320 entry / 40 MiB, riservati/trailing/collisioni rifiutati.

Misura: probe prima scrivevano `secret.db`/`vacuum.db`, dopo
`sqlite_not_authorized` e nessun file; ca fuori root
`capability_denied`, ca vuoto `connect_failed`, ca in root
caricato; symlink ancorato `capability_denied`, file normale
ok. Gate in `test_c.py`.

Residuo dichiarato: plain root non-agent resta lexical
(symlink legittimi verso fuori cwd non rotti); Windows/WASI/
PE64 lexical; loader Windows verificato solo da codice/stub,
non su Windows vero; native decl resta trust boundary
(firma C non verificabile).

## PE64 trace/root (emulatore)

Trovato: trace agent solo nomi funzione; root ancorata
denied silenzioso a runtime.

Cura: tabella file dedup (32 x 256 B) + fileidx/defline per
funzione + linea corrente per frame aggiornata dal tick
(statement line in `ecx`); trace `at name() (file:line)` +
riga frames-total, byte-identica a General nel gate
emulatore (108 PASS; casi time-budget normalizzano solo il
numero di linea al crossing, proprieta' wall-clock anche tra
due run General). Root ancorata su PE64: rifiuto compile-time
definito che nomina divergenza e alternativa, solo quando un
cap_check per quella root e' emesso (root dichiarata senza IO
raggiungibile compila ancora).

Residuo: frame con file oltre tabella = name-only; PE64
non-agent senza trace (costo per call); evidenza solo
emulatore Unicorn (dirty stack 0xAA), Windows vero non
verificato; errori runtime non-budget PE64 restano exit 2
silenzioso.
