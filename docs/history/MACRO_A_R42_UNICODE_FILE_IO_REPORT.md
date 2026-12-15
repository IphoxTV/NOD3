# NOD3 — R4.2: integrità dei percorsi file, build verificata e preview Windows

**Data:** 20 novembre 2026  
**Workspace:** `D:\PROJECTS\NOD3_GP22_WIN`  
**Gate:** **PREVIEW WIN64 GO limitato / NOD3 1.0 NO-GO**.

## 1. Difetto reale riprodotto

Su Windows, il backend nativo IR79 passava i nomi UTF-8 alla WinAPI ANSI `CreateFileA`. Le operazioni `try_write_text` segnalavano erroneamente successo creando **un filename differente**: `café.txt` → `cafÃ©.txt`; `日本語.txt` → `æ—¥æœ¬èªž.txt`; `emoji_🙂.txt` → `emoji_ðŸ™‚.txt`.

È un bug di correttezza dei dati, non un semplice problema di visualizzazione. Il test `MACRO_A_R42_UNICODE_PATH_AUDIT.test.cjs` conserva la prova empirica pre/post.

## 2. Correzione realmente implementata

Finché non è disponibile un percorso WinAPI wide qualificato, il **solo profilo sperimentale IR79** ora rifiuta preventivamente i filename contenenti byte non ASCII (≥0x80), prima di chiamare le funzioni WinAPI-A.

| API NOD3 in IR79 | Comportamento su filename UTF-8 non ASCII |
| --- | --- |
| `try_write_text`, `try_read_text` | `{ok:false, value:nil, error:"invalid_path"}` |
| `try_write_text_atomic`, `try_claim_file_lock` | errore strutturato `invalid_path`, nessun file sbagliato |
| `file_exists` | `false`, senza apertura di un possibile filename alterato |
| `read_text`, `write_text`, `append_text` | rifiuto controllato, exit 2, senza effetti sui file |

Sorgenti modificati: `src/nod3_ir64_native_file_io.h`, `src/nod3_ir65_try_file_io.h`, `src/nod3_ir70_native_lock.h`, `src/nod3_ir71_native_atomic.h` e `src/nod3_ir43_tagged_emit.h`. È stato corretto anche il budget delle stringhe statiche (`invalid_path` addizionale, limite 13 per IR79) dopo una regressione reale `unknown relocation kind` trovata e riprodotta. **Il backend IR43 storico non è stato modificato**, ma conserva il comportamento ANSI sui filename: non va usato con nomi non ASCII.

**Non è supporto Unicode completo.** Occorre implementare e qualificare API `CreateFileW`, `MoveFileExW`, `DeleteFileW`, conversione strict UTF-8→UTF-16, path limits e fallimenti coerenti, prima di accettare filename Unicode.

## 3. Test effettivi PASS

- `MACRO_A_R42_UNICODE_FAIL_CLOSED_GATE.test.cjs`: 3 filename reali (accenti, giapponese, emoji) × 5 operazioni fallibili; tre API dirette rifiutate; file Unicode preesistenti e sentinel invariati; nessun nome errato/temp/lock creato; scrittura/lettura/sostituzione atomica con filename ASCII PASS.
- `MACRO_A_R42_FILE_CAP_CONTRACT_GATE.test.cjs`: filename ASCII con **contenuti UTF-8** conservati anche in scrittura atomica; lettura esatta di 32.768 byte PASS; 32.769 byte → `too_large`; embedded NUL → `binary_unsupported`, senza troncamento.
- `MACRO_A_R42_LEGACY_PE_PARITY_GATE.test.cjs`: binario IR43 storico **byte-identico** a quello archiviato, GP36 EXE e ZIP invariati.
- Regressioni ripetute sul compilatore R4.2 ufficiale: corpus General 10/10 dual C11; R3.F 3 PE e 8 corruzioni; R3.D 24 unwind; IR79 ASLR+GC+unwind 26 record e INT3 reali; R3.F2 **60 INT3 reali**, oltre a **96** casi sintetici; `try_* ` legacy 9 casi con due oracoli C11; OOM >64MiB exit 2 senza crash.
- `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat --quick`: PASS, replay realmente eseguito di Unicode, file-size, IR43, corpus 10/10, ZIP, poi readiness; `--verify`: PASS, **controlla ricevute e hash** senza rieseguire il lavoro.

Le prove sono selezionate, non una certificazione di ogni caso del linguaggio o di tutti gli helper.

## 4. Compilatore corrente: MSVC Release da sorgenti e rollback

L'originale `BUILD_NOD3_UNIFIED_WINDOWS.bat` ha superato due volte i timeout durante un'intensa attività contemporanea di altre compilazioni MSVC sul PC (individuate anche processi IphoxOS); tali processi **non sono stati terminati**.

È stata quindi configurata una build isolata CMake MSVC 19.51/VS18 x64 in `build_general/r42_cmake_source` e `build_general/r42_cmake_build` con C11, `/O2 /MT /W4 /WX /Brepro`. **Compilazione CMake Release PASS**, candidata verificata indipendentemente, poi promossa all'eseguibile corrente `build_general/unified/nod3c_unified.exe`.

**SHA-256 del compilatore R4.2:** `cef7c53f4c390c1f9c40995273ab4461ab1cfc64e224a8727c7b5b171f5f8c13`.

Il precedente compilatore è preservato in `build_general/rollback/nod3c_unified_pre_R42_df8395109d868569.exe`; SHA-256 `df8395109d8685696d4f3ee3c55e9764cba14773e37681bf39b883f5ecab5088`.

GP36 EXE immutato: `edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`. GP36 ZIP immutata: `2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`.

La ricevuta del candidato contiene SHA-256 dei 10 file di build/sorgente verificati. La matrice R4.2 controlla che corrispondano ancora al disco, per rifiutare la promozione di ricevute associate a sorgenti successivamente modificati.

## 5. Preview privata distribuibile R4.2

`build_general/release/NOD3_R4_2_NATIVE_PREVIEW_WIN64.zip`

- **Dimensione:** 330.894 byte.
- **SHA-256:** `8faccd18e4df40a503ef7de4dad43c3216e481b9effd77864f52caa126718370`.
- Include compiler e esempi IR76, IR79, graph e `examples/unicode_guard.n3`, README che esplicita ASCII-only per i filename IR79, checksum per ciascun payload.
- ZIP byte-deterministica nello stesso ambiente Node/zlib; estrazione, build IR76/IR79, esecuzione Unicode-guard **PASS** senza MSVC nel PATH.
- R4.1 e R3.G2 e i relativi checksum/rollback sono stati preservati. Nessuna licenza pubblica dichiarata; nessun test su una installazione Windows realmente pulita.

## 6. Gate operativo aggiornato

`build_general/unified/NOD3_R42_RELEASE_READINESS_MATRIX.json`: **14 ricevute con lo stesso SHA-256 del compilatore R4.2**, backup storico verificabile e file ZIP inalterato, PASS limitato. La precedente `NOD3_R4_RELEASE_READINESS_MATRIX.json` resta uno **snapshot storico R4.1**, non prova della build attuale.

```bat
RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat --verify
RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat --quick
RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat
RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat --deep
```

`--verify` verifica solo receipt; `--quick` riesegue un sottoinsieme reale; default estende la copertura; `--deep` aggiunge stress più oneroso. Il vecchio runner è nel percorso `build_general/rollback/RUN_NOD3_PREVIEW_ACCEPTANCE_pre_R42.bat`.

## 7. Bloccanti ancora aperti

**NOD3 1.0 NO-GO**: (1) WinAPI-W con filename UTF-8 decodificati correttamente e test cross-codepage; (2) letture native >32KiB e I/O su file avversari/cambiamenti concorrenti, senza troncare; (3) full ABI/SEH e tutti i siti GC safepoint; (4) installazione Windows pulita e backend General C11 Linux/macOS stessa revisione; (5) contratto linguistico, licenza, versioning pubblico, benchmark applicativi. Storico IR43 conserva limiti/bug ANSI: non dichiararlo sicuro per filename Unicode.

**Decisione:** R4.2 **GO preview ristretta**: eliminato il falso successo sui filename Unicode nel profilo IR79. Non dichiarare Unicode supportato, né promuovere NOD3 1.0.
