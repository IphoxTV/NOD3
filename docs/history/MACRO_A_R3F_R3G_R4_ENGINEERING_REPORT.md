# NOD3 — R3.F / R3.G / R4 — Consolidamento operativo

**20 novembre 2026 — D:\\PROJECTS\\NOD3_GP22_WIN**

**Decisione verificata:** **PREVIEW WIN64 GO LIMITATO; NOD3 1.0 NO-GO.**
Tutte le verifiche nuove sono state eseguite sul PC Windows. Il nucleo GP36 e il vecchio IR43 non sono stati promossi o sostituiti. Nessuna prova Linux/macOS o su Windows pulito esterno alla macchina è stata effettuata.

## 1. Codice effettivamente modificato

- `src/nod3_native_pe64_gp29.c`: controllo strutturale finale dei record RUNTIME_FUNCTION per **tutti** i profili unwind, non solo quando compare il formatter COFF. Ordine, assenza di sovrapposizioni, intervalli validi in `.text`, RVA allineati in `.xdata`. Un errore blocca la generazione **prima** dell'operazione di sostituzione dell'EXE. Gli eseguibili già validi continuano a essere prodotti; R3.E 54/55 e R3.D 24/24 restano PASS. Il controllo non aggiunge fixup DIR64.
- `tests/helpers/pe64_validator.cjs`: validatore esterno del formato PE64 per il profilo NOD3. Verifica header, sezioni, allineamenti, virtual/raw extent, IAT, directory eccezioni, records/chaining, flag NX/W^X e tipo delle relocation.
- `tests/MACRO_A_R3F_PE_IMAGE_INTEGRITY_GATE.test.cjs`: tre profili compilati realmente ed eseguiti, più otto immagini mutate intenzionalmente (troncamento, NX, SizeOfImage, overlap raw, dimensione exception, RVA unwind, overlap pdata, relocation invalida), rifiutate dal validatore. **PASS 3/3 + 8/8**. Sul test combinato: 24 frame, 14 record chained. I test di corruzione sono su buffer PE in memoria, non simulano errori del compilatore.
- `tests/MACRO_A_R3G_GC_ROOT_MATRIX_GATE.test.cjs`: nuovi scenari con record→mappa→lista, ricorsione di 3/8/16 livelli e 8k/26k/64k iterazioni di oggetti eliminabili. **PASS 3/3**; funzionalità del caso piccolo confrontata con IR43 e due C11. Il valore `memory_used` è volutamente confrontato come proprietà separata: non deve essere identico fra backend senza e con GC automatico.
- `tests/MACRO_A_NATIVE_AUTO_GC_CFG_GATE.test.cjs`: ricevuta completata con SHA-256 del compilatore e delle due baseline GP36. Il test esistente continua a rifiutare il frontend mutato che marca un safepoint non sicuro.
- `tests/MACRO_A_R4_PREVIEW_PACKAGE_GATE.test.cjs`: packaging ZIP con manifest dei payload SHA-256 e smoke in cartella estratta, PATH senza MSVC. Il compilatore distribuito costruisce un PE64 che gira in tre casi di argv.
- `tests/MACRO_A_R4_RELEASE_READINESS_GATE.test.cjs`: **10 ricevute coerenti con lo stesso hash del compilatore**, verifica SHA del ZIP e decisione esplicita di non-promozione a 1.0.
- `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat`: esecuzione automatica seriale dei gate core, sicurezza, GC e packaging; `--verify` verifica soltanto le ricevute correnti; `--deep` aggiunge stress heap esteso. `--verify` ha superato uno smoke reale.

## 2. Evidenze runtime rieseguite

| Gate | Risultato | Che cosa prova |
| --- | --- | --- |
| R3.E IR78 | PASS | 54/54 e 55/55 RtlLookupFunctionEntry dopo vero rebase, quattro run C11 parity |
| R3.C real loader | PASS | due eccezioni graph INT3 reali con ASLR+unwind nello stesso processo |
| R3.D all helpers | PASS | 24 entry + 25° supportato, 34 funzioni rifiutate senza overwrite |
| R3.F PE integrity | PASS | 3 immagini valide e 8 input PE corrotti respinti |
| R2.D General corpus | PASS 10/10 | codice nativo e output/file effects del corpus storico |
| R3.G live roots | PASS 3/3 | riferimenti conservati attraverso 64k iterazioni e 16 livelli |
| R3.G CFG | PASS | safepoint indebito respinto con mutazione del compilatore |
| R3.G recursion | PASS | 24 frame ricorsivi, 88.000 allocazioni |
| R3.G graph auto-GC | PASS | graph e mappe conservate attraverso 88.000 allocazioni |
| R4 ZIP | PASS | archivio estratto, compilatore e tre esecuzioni funzionanti |
| R4 readiness matrix | PASS ristretto | 10 ricevute legate all'hash del compilatore, stable 1.0 NO-GO |

**Importante:** `RtlLookupFunctionEntry` 55/55 **non** sono 55 fault reali indipendenti. Il gate di integrità PE **non** è un validatore generale di PE maliziosi né una prova universale di ABI.

## 3. Artefatto attuale

`build_general/release/NOD3_R3F_NATIVE_PREVIEW_WIN64.zip`

- Dimensione: **324.008 byte**.
- SHA-256: `c6ec98db4603bb800464826bc0912fe92fc5cda23e656eef155cfe56be7a46d1`.
- Contiene `nod3c.exe`, `README_PREVIEW.txt`, sorgente esempio NOD3, modulo graph e `MANIFEST.json` con checksum.
- La prova di estrazione crea ed esegue `application.exe` in una cartella separata dal checkout, con PATH privo della toolchain. Questo **non** equivale a testare un'installazione pulita o un PC privo fisicamente di Visual Studio.
- Pacchetto **privato sperimentale**, non una release distribuita pubblicamente; la licenza per distribuzione non è stata definita.
- Il precedente pacchetto R3.E è stato preservato come checkpoint, non eliminato.

**Compilatore SHA-256 attuale:** `9057aed42736cbee001528f58b4771bef9ba50d5dd5734bc0981b92d816b4192`.

**GP36 EXE immutato:** `edfd8d7faf7bc2e6151cdd73d4d921204cff4594ed0edbc4fc93096f8f958798`.

**GP36 ZIP immutato:** `2d0db7ff6a9991a899b9ad27ac661eaedefd8aefa4216b07f6d4bc7d214ea49a`.

## 4. Confini di prodotto e decisioni non eludibili

**Chiusi in questo passaggio:** emissione di metadati PE verificabili per i casi provati, controllo finale fail-closed, nuova copertura GC dei riferimenti vivi, ZIP privata eseguibile e gate di release meccanicamente ripetibile.

**Ancora aperti prima di 1.0:**
1. ABI Win64 per ogni prologo/epilogo, nested frame e punto di eccezione; verifica full SEH e gestione corretta dei fault.
2. Policy dei futuri riferimenti VA assoluti e relativa emissione/validazione di fixup `DIR64`; l'emitter corrente usa accessi RIP-relative e una relocation table solo padding.
3. Auto-GC IR59 e profilo IR76 ASLR+unwind **non qualificati nella stessa modalità**; root completeness e fault injection per ogni safepoint non dimostrati.
4. Unicode path, I/O grandi e file ostili; niente sandbox per sorgenti non attendibili.
5. Contratto ABI/API, numerazione versione stabile, licenza pubblica e rilascio riproducibile bit-identico non qualificati.
6. Cold-start in Windows pulito e CI/regressioni dello stesso codice C11 su Linux; macOS non testato.
7. Benchmark rappresentativi compilation/time/heap e uno scenario applicativo NOD3 indipendente dal corpus storico.

Non aumentare artificiosamente il numero dei test, né dichiarare GO stable. È ragionevole proseguire con fault injection, strumenti ABI e hardening runtime prima di qualsiasi ulteriore backend macchina.

## 5. Come riprodurre

Da prompt Windows nella cartella progetto:

```bat
RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat
```

Per verificare esclusivamente **ricevute esistenti**, senza rieseguire tutti i gate:

```bat
RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat --verify
```

Per aggiungere un ulteriore stress heap:

```bat
RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat --deep
```

Matrice aggregata: `build_general/unified/NOD3_R4_RELEASE_READINESS_MATRIX.json`.

**Stato finale: PREVIEW GO LIMITATO / NOD3 1.0 NO-GO.**
