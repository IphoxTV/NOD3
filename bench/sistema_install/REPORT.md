# Sistema installazione + prebuilt (fronte E) — report

Data: 2026-12-13. Ambiente: Linux x86_64, GCC 13.3.0, CMake
3.28.3, Python 3.12.3, VM condivisa sotto carico pesante (altri
fronti in parallelo, sorgenti std/include/tools in movimento
durante le misure: i conteggi byte derivano, i tempi wall
includono il carico). Nessun push, nessuna pubblicazione, nessuna
firma. File toccati: `build.bat`, `CMakeLists.txt`, `Makefile`,
`INSTALL.md`, `tools/nod3_release.py` (nuovo),
`tests/install_layout.py`, `bench/sistema_install/` (nuovo).
Non toccati: `.github/workflows`, frontend/runtime/std/spec/README.

## Layout (unico, quattro produttori)

```
<prefix>/bin/nod3[.bat]        launcher -> ../lib/nod3/tools/nod3.py
<prefix>/bin/nod3c[.bat]       forwarder -> ../lib/nod3/bin/nod3c
<prefix>/lib/nod3/bin/nod3c    compilatore vero (lookup exe-relative ../std)
<prefix>/lib/nod3/{std,include,tools,spec,demo,examples,docs,grammar}/
<prefix>/README.md INSTALL.md BUILDING.md PACKAGES.md GENERAL_LANGUAGE.md
```

Perché il binario vero sta in `lib/nod3/bin/` e `bin/nod3c` è un
forwarder: il frontend (non toccabile) risolve `std/...` relativo
all'exe (`<exe>/../std`) e `tools/nod3.py` (non toccabile) pone
ROOT = genitore di `tools/` e cerca `ROOT/bin/nod3c`, `ROOT/std`,
`ROOT/include`. Con ROOT=`lib/nod3` entrambi funzionano senza
`NOD3_HOME` e senza modifiche; un `bin/nod3c` vero con std in
`lib/nod3/std` non risolverebbe gli import da solo. Launcher
Unix: symlink-safe (`resolve()` / loop readlink POSIX); Windows:
`%~dp0`, quoting spazi, fallback `python` -> `py -3`, exit code
propagato. Launcher byte-identici tra CMake/Make/build.bat/
nod3_release (verificato dal test su Linux; su Windows il test
confronta build.bat vs CMake).

Difetto trovato e corretto in prova: il launcher generato da
CMake si chiamava `nod3c` nella build dir e collidiva col target
(il binario sovrascriveva lo script). Ora i file generati si
chiamano `nod3-launcher`/`nod3c-forwarder` + `install(... RENAME)`.

RPATH relocabile: Linux `$ORIGIN/../..`, macOS
`@loader_path/../..`, `INSTALL_RPATH_USE_LINK_PATH FALSE`, mai
path di build. Oggi nod3c linka solo librerie di sistema: è
preparazione per una futura shared lib in `lib/`, dichiarata
come tale. Windows: nessun RPATH, lookup DLL da directory exe.

CPack: ZIP ovunque, TGZ+TXZ su Unix, nome
`nod3-<versione>-<sistema>-<arch>`, strip attivo. Solo
configurazione: niente pubblicazione, niente firma, niente
manifest/checksum (quelli sono del bundle `nod3_release.py`).
La versione in CMake è duplicata a mano da `src/nod3c.c`
(commento di sync); `nod3_release.py` la legge da `nod3c
--version` e non può derivare.

## build.bat install (MSVC, non eseguito qui)

- Parsing definito: argomento ignoto / prefix mancante / extra
  arg / `cl.exe` assente / prefix = checkout => exit 2; step
  fallito => exit 1; ok => 0. Prima: argomenti ignoti ignorati
  in silenzio.
- Prefix risolto assoluto (`%%~fI`), quoting ovunque (spazi ok),
  directory create se assenti, copie `/y`: rieseguire è
  idempotente. Non cancella file di versioni vecchie: prefix
  pulito raccomandato (dichiarato).
- Verifica finale prima del PASS: `call bin\nod3c.bat --version`
  + presenza `lib\nod3\std\json.n3` e header runtime.
- CRLF nel file e nei launcher generati.
- **Non provato su Windows** (niente MSVC/Wine qui): prova dovuta
  in CI. `tests/install_layout.py` su Windows esegue già tutto:
  `build.bat install` x2 in prefix con spazi, confronto albero e
  launcher vs CMake, manual cl, launcher run, errori d'uso = 2.
  Comandi per la CI in INSTALL.md. Workflow non toccati.

## tools/nod3_release.py (nuovo, solo stdlib)

`build|verify|all [--out DIR] [--cc CC] [--quick] [--json]`,
exit 0/1/2. Build: compila `src/nod3c.c` (cl o cc/gcc/clang),
impacchetta il layout in `nod3-<versione>-<sistema>-<macchina>.zip`
+ sidecar `.sha256`, con `MANIFEST.json` (versione dal binario,
piattaforma, compilatore C + sua versione, stato firma) e
`SHA256SUMS` (ogni altro file, formato `sha256sum -c`).
Determinismo: entry ordinate, timestamp normalizzati
(`SOURCE_DATE_EPOCH` o epoch zip 1980), permessi normalizzati
0755/0644, nessun orologio nel manifest senza
`SOURCE_DATE_EPOCH`. Verify: estrae in path con spazi, rinomina
il prefix, controlla tutti i checksum e la copertura completa,
poi smoke con env ripulita (niente `NOD3_HOME`): forwarder
`--version`, hello `std/json`+`std/cli` via launcher e via
`cc -I lib/nod3/include` manuale, demo logvault
build+scan+backup+verify (`--quick` lo salta). Guardia
path-traversal sulle entry zip.

Firma: **nessuna, dichiarata**. Manifest `signing.status:
"unsigned"` + istruzioni per piattaforma (signtool / codesign+
notarytool / GPG distaccato opzionale). Firma, notarizzazione,
licenza e pubblicazione: decisioni del maintainer, fuori scope.

## Misure (2026-12-13, VM sotto carico; `results.json`)

| cosa | valore |
|---|---|
| prefix completo | 176–178 file, ~2,27–2,34 MB |
| prefix minimo (extras OFF) | 106 file, 1,96 MB |
| `lib/nod3/bin/nod3c` | 443.168 byte |
| bundle zip (180 file) | 775.458–797.432 byte |
| CPack ZIP / TGZ / TXZ | 839.896 / 738.472 / 588.712 byte |
| cmake configure / build / install | 1,9 s / 53,5 s / 1,6 s wall |
| make install (prefix con spazi) | 24,2 s wall (include build) |
| bundle build | 17–27 s wall |
| bundle verify (con logvault) | 55–105 s wall (logvault 38–84 s) |
| determinismo | 2 build stesso albero: sha256 identico |

Nota determinismo onesta: due build dal checkout vivo hanno
differito solo in 3 file sorgente modificati in parallelo da
altri fronti (`std/ui.n3`, `include/nod3_pack_array.h`,
`tools/nod3pkg.py`) + SHA256SUMS conseguente; binario e resto
identici. Dal albero copiato/congelato del test: byte-identici.

## Prove eseguite

- `python3 tests/install_layout.py`: **81 PASS, 0 failure**,
  344,9 s wall (1m33 user). Copre: cmake+make install in prefix
  con spazi x2 (idempotenza), albero nuovo e assenza vecchio
  layout, forwarder+binario vero, manual cc con/senza `-I`,
  launcher run/build, cache per-utente, symlink entrambi i
  launcher, rename prefix con spazi, extras OFF, DESTDIR,
  uninstall, CPack ZIP, bundle build/verify/determinismo,
  albero bundle == albero cmake + manifest/sums. Sezione
  build.bat SKIP su Linux (CI Windows la esegue).
- `tools/nod3_release.py build` x2 + `verify --json`: verde,
  logvault `files=2 lines=10 malformed=1`, backup, `ok=2 bad=0`.
- `bench/sistema_install/measure.py --json`: verde, numeri sopra.

Non provato: Windows/MSVC (build.bat, launcher .bat, bundle
Windows, CPack ZIP Windows), macOS (RPATH @loader_path, bundle),
prefix read-only come root (limite noto del test, percorso
coperto via NOD3_CACHE_HOME), firma/notarizzazione (escluse).

## Confini / decisioni restanti

1. CI: collegare `tests/install_layout.py` e
   `tools/nod3_release.py all --json` ai job Windows/macOS
   (workflow non scrivibili da qui; comandi in INSTALL.md).
2. Firma/notarizzazione + licenza + pubblicazione bundle:
   decisione del maintainer; script pronti a riceverle, niente inventato.
3. Versione duplicata in CMakeLists (`NOD3_VERSION`): sync
   manuale con `src/nod3c.c` finché il frontend non la espone.
4. Layout cambiato rispetto al precedente (`std/` -> 
   `lib/nod3/std/` ecc.): chi aveva script sul vecchio prefix
   deve aggiornarli; INSTALL.md documenta solo il nuovo.
