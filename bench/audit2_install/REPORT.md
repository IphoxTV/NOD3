# Audit2 — installazione autosufficiente (fronte A)

Data: 2026-12-13. Ambiente: Linux, GCC 13.3.0, CMake 3.28.3,
Python 3.12.3, VM condivisa sotto carico (altri agenti in
parallelo): i tempi wall includono quel carico, i tempi user sono
il riferimento più stabile. Nessun push, licenza/visibilità non
toccate, `src/` non modificato.

## Problema (misurato prima)

`cmake --install build --prefix <dir>` installava solo
`<dir>/bin/nod3c`. Da solo quel binario non risolve `std/...`
senza `NOD3_HOME` verso il checkout, e il C generato include
`"nod3_general_runtime.h"`, quindi la compilazione manuale del
programma utente richiede anche `include/` con `-I`. Inoltre
`tools/nod3.py` copiato in un prefix avrebbe cercato
`build_general/nod3c` e provato a ricompilare da `src/nod3c.c`,
assente in un layout installato.

Verifica nel codice (sola lettura): il frontend risolve
`import "std/x.n3"` in ordine relativo al file importatore,
`$NOD3_HOME/std/`, exe-relative (`<exe>/std`, `<exe>/../std`,
`<exe>/../../std`), poi cwd (`src/nod3_general_frontend.h`,
`gp_import_module`/`gp_exe_dir`). Quindi `<prefix>/bin/nod3c` +
`<prefix>/std/` basta, senza modifiche a `src/`.

## Soluzione

Layout installato che rispecchia la radice del checkout
(relocabile, nessun path assoluto incorporato, `DESTDIR`
supportato):

```
<prefix>/bin/nod3c, bin/nod3 (launcher generato; nod3.bat su Windows)
<prefix>/std/*.n3 + README.md
<prefix>/include/*.h
<prefix>/tools/*.py + nod3fmt.n3
<prefix>/examples/general/ demo/logvault/ docs/ grammar/
<prefix>/README.md INSTALL.md BUILDING.md LLM_SPEC.md
         LLM_SPEC_CORE.md PACKAGES.md GENERAL_LANGUAGE.md
```

- `CMakeLists.txt`: regole di install complete,
  `NOD3_INSTALL_EXTRAS=OFF` per il prefix minimale, launcher
  generato in build dir, test `install_layout` registrato in
  CTest (nota: `ci.yml` non esegue ctest, quindi in CI non gira
  finché il coordinatore non lo collega).
- `Makefile`: `make install PREFIX=<dir> [DESTDIR=<stage>]`,
  `make uninstall PREFIX=<dir>` (rifiuta PREFIX vuoto o `/`).
  Stesso albero di CMake, launcher identico byte a byte
  (verificato dal test).
- `build.bat install <prefix>`: stesso layout su Windows/MSVC.
  **Non eseguito su Windows** in questo intervento (nessun MSVC
  qui): parità dichiarata, prova dovuta.
- `tools/nod3.py`: rilevamento layout installato (`bin/nod3c`
  presente e `src/nod3c.c` assente; un checkout con `bin/` resta
  in modalità checkout). In installato: usa il compilatore
  prebuilt senza ricompilarlo, output di default di `build`/`wasm`
  nella cwd, cache in `<prefix>/build_general/.cache/` se il
  prefix è scrivibile, altrimenti cache per-utente
  (`$NOD3_CACHE_HOME`, `$XDG_CACHE_HOME/nod3` o `~/.cache/nod3`;
  `%LOCALAPPDATA%\nod3\cache` su Windows).
- Esclusi dichiarati: `src/ tests/ bench/`, `tools/playground/`
  (demo WASM prebuilt), esempi storici IR/native diversi da
  `examples/general/`, `demo/logvault/bench-results.json`,
  `__pycache__`. Nessun file di licenza esiste, nessuno installato.

## Prove

`tests/install_layout.py` (nuovo, ermetico: copia l'albero senza
`build_general/` in /tmp, installa via CMake e via Make, poi da
cwd diversa con ambiente ripulito — niente `NOD3_HOME`, PATH
minimo — compila+esegue un programma che importa `std/json` e
`std/cli`):

- `bin/nod3c --general` + `cc -O2 -std=c11 -I<prefix>/include`
  → exe standalone, output esatto
  `{"greeting":"ciao","name":"nod3","n":42}`;
- controllo negativo: stesso `cc` senza `-I` fallisce
  (header runtime = dipendenza reale del layout);
- `bin/nod3 run/build/--version`, default `./<stem>`,
  `NOD3_CACHE_HOME`, launcher via symlink;
- rinomina dell'intero prefix e ripetizione (relocabile);
- `NOD3_INSTALL_EXTRAS=OFF`, `DESTDIR`, `make uninstall`,
  albero Make == albero CMake.
- Esito 2026-12-13: tutti i controlli PASS, 114,1 s totali
  (due compilazioni complete del compilatore incluse).

Prova manuale letterale `env -i PATH=/usr/bin:/bin` da cwd
diversa, prefix pulito: stesso output; `ldd` dell'exe standalone:
solo `libc` + `libm`. Da prefix installato rispondono
correttamente anche `nod3 fmt`, `nod3 pkg` e
`tools/nod3lint.py` (verificati singolarmente); gli altri tool
non sono stati verificati uno a uno in modalità installata e
alcuni assumono il layout checkout (`build_general/`).

## Numeri (2026-12-13, questa macchina)

| misura | valore | confine |
|---|---|---|
| prefix completo | 174 file, 1,99 MB contenuto (`du` 2,4 MB) | include esempi/demo/docs |
| prefix minimale (extras OFF) | 95 file, 1,70 MB | niente examples/demo/docs/grammar |
| `bin/nod3c` | 385.400 byte | GCC 13.3 `-O2`/Release |
| cmake configure+build+install | 1,5 + 25,1 wall (12,5 user) + 0,3 s | VM sotto carico |
| make build+install (nel test) | 28,7 s wall | idem |
| `nod3 run` probe, freddo | 10,7 s wall, 3,4 s user | dominato da `cc -O2` |
| `nod3 run` probe, cache calda | 0,49 s wall | idem |
| Python 3.12 distro qui | binario 8,0 MB + `/usr/lib/python3.12` 55 MB `du` | include test suite; non è l'installer python.org |
| Node v24 qui | binario 126,9 MB | build distro, stdlib incorporata |
| Go | non installato qui: nessun numero locale | confronto solo qualitativo in INSTALL.md |

Confronto onesto (dettaglio in `INSTALL.md`): Python/Node/Go
distribuiscono binari prebuilt e non richiedono un compilatore C
per programmi ordinari; NOD3 distribuisce sorgente, richiede un
C11 per costruire `nod3c` una volta e per compilare ogni
programma, più Python 3 per il runner `nod3` (non per `nod3c`
né per gli exe prodotti). In cambio: prefix da ~2 MB ed exe
standalone senza runtime da distribuire.

## Confini e cosa resta

- Nessuna release binaria, nessun package manager, nessuna
  licenza: invariati, decisione dell'utente/coordinatore.
- `build.bat install` e il layout CMake su Windows/MSVC non
  provati su Windows in questo intervento; il test salta la
  sezione Make su Windows e usa flag `cl` per il passo manuale.
- Prefix read-only vero non provato come root (chmod non blocca
  root): percorso cache per-utente provato via
  `NOD3_CACHE_HOME`; il ramo `os.access` resta da provare con un
  utente non privilegiato / prefix di sistema.
- Installare sopra un'installazione vecchia non rimuove file
  caduti nelle versioni nuove: documentato (prefix pulito o
  uninstall prima), come CMake/Make standard.
- Tool diversi da nod3.py/fmt/pkg/lint: verifica individuale in
  modalità installata ancora dovuta.
- CTest registra `install_layout` ma la CI attuale non esegue
  ctest: collegamento CI a carico del coordinatore.
