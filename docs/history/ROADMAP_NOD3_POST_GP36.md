# NOD3 — Piano macro di sviluppo dopo GP36

## R4.2 — Correttezza file I/O Windows e ZIP attuale (20 novembre 2026)

**Eseguito:** riprodotto un difetto concreto di Unicode (IR79 `CreateFileA` con UTF-8 creava il nome sbagliato mentre `try_write_text` indicava success). Intervento fail-closed **solo su IR79**, nome ASCII obbligatorio fino al backend WinAPI-W; API `try_*` restituiscono `invalid_path`, `file_exists` → `false`; nessuna corruzione dei file originali. Regressioni old IR43 binario byte-identico e GP36 invariato. Test contenuti UTF-8, 32KiB esatti, 32KiB+1 e NUL PASS. Sorgenti MSVC Release compilati e candidati verificati, compiler corrente promosso con rollback. ZIP R4.2 deterministica creata e provata; matrice **14 receipt PASS ristretto**, stabile 1.0 NO-GO.

**Prossima sequenza motivata per valore e rischio:**

1. **R4.3 — Unicode filenames reali:** conversione UTF-8→UTF-16 *strict* e WinAPI-W per read/write/exists/atomic/lock, prima in profilo opt-in; reject invalid UTF-8, NUL, path troppo lunghi, traversal e collisioni, con comportamento di errore coerente. Conservare fallback ASCII fail-closed fino a quando i test reali sono sufficienti.
2. **R4.4 — File I/O grande e affidabile:** eliminare il limite nativo di 32KiB con reader a blocchi, budget di heap reale e nessun troncamento o successo parziale; test su file che cambiano durante la lettura e errore di close/write.
3. **R4.5 — Prodotto:** una mini-app NOD3 end-to-end che legge/elabora/salva file realmente, misura compile/run/RAM e confronta General C11 / IR79 per il sottoinsieme dichiarato.
4. **R4.6 — Validazione multipiattaforma:** stessa revisione del generatore C11 con GCC/Clang Linux, poi macOS; PC Windows davvero pulito, confezionamento con licenza/versione pubblica definita.
5. **R3.F3/R3.G4 — Sicurezza runtime:** coprire ulteriori siti SEH/ABI e root/safepoint GC con fault injection; nessuna promozione del default prima dei gate completi.

**Checkpoint:** `MACRO_A_R42_UNICODE_FILE_IO_REPORT.md`; `NOD3_R42_RELEASE_READINESS_MATRIX.json`. Conservare gli artefatti R4.1 e GP36.

---

## Archivio del piano precedente — R4.1

## R3.F2 / R3.G3 / R4.1 — Sviluppo verificato 20 novembre 2026

**GO limitato preview / stable 1.0 NO-GO.** Completati: unwind 96/96 su 32 frame General e 60 INT3 reali prologo/epilogo con frame 64/96/144/240; GC IR59/IR79 con 145 liste vive oltre 45 MB; OOM >64MiB gestito con exit2; ZIP riproducibile `NOD3_R4_1_NATIVE_PREVIEW_WIN64.zip` con 15 ricevute legate allo stesso compiler SHA.

**Priorità della prossima macrofase (senza nuovi backend):**
1. **R3.F3 — ABI/fault:** estendere i fault reali a funzioni annidate e helper multipli, validare allineamento stack e guardie, documentare i limiti full SEH e impedire promozione implicita. Audit dei VA assoluti prima di ogni fixup DIR64.
2. **R3.G4 — GC:** root completeness sui percorsi non coperti, gestione dell'OOM a livello semantico (se il linguaggio la prevederà) e benchmark separato della costruzione liste dal costo di mark/sweep.
3. **R4.2 — Prodotto:** test su Windows pulito reale, feature/limiti C11 vs PE64 espliciti, file I/O Unicode e oltre 32 KiB con regressioni controllate, una vera piccola app end-to-end.
4. **R4.3 — Portabilità e release:** GCC/Clang Linux sulla stessa revisione, macOS C11 dove disponibile, versioning/licenza, release candidate con pacchetto e SHA stabili.
5. **Igiene:** consolidare report e gate storici, non cancellare senza rollback e senza miglioramento misurabile.

**Evidenza:** `MACRO_A_R3F2_R3G3_R4_1_REPORT.md`; `NOD3_R4_RELEASE_READINESS_MATRIX.json`. Il comando `--verify` usa ricevute, non un rerun integrale.

---

## Archivio precedente — R3.G2 / IR79

## R3.G2 / IR79 + R4 preview — avanzamento 20 novembre 2026

**Eseguito e verificato:** il nuovo profilo opt-in IR79 combina GC automatico a safepoint CFG, ASLR reale e unwind Win64. Windows PASS su tre carichi auto-GC pesanti, all-helpers con 26/26 lookup dopo rebase, 2 fault collector, 2 fault graph RPN e 4 formatter/CHAININFO; confronto General C11 ridotto PASS. I profili legacy rimangono invariati. Il nuovo ZIP R3G2 è stato estratto e provato senza MSVC nel PATH: **11 ricevute con la stessa SHA**, preview GO limitato, **stable 1.0 NO-GO**.

**Priorità non eludibili ora:**
1. **R3.F2:** copertura strutturale dei percorsi Win64 ABI, fault anche nei prologhi/epiloghi, SEH, policy assoluti/DIR64, crash diagnosi senza falsa sicurezza.
2. **R3.G3:** profondità e completezza GC root/safepoints, fault injection, comportamento vicino a 64 MiB e decisione esplicita sull'auto-GC di default.
3. **R4.1:** I/O Unicode e grandi file con rifiuti sicuri, mini-app reale end-to-end e misure RAM/CPU/compile.
4. **R4.2:** Windows pulito e matrice stessa revisione GCC/Clang Linux (poi macOS C11); contratto pubblico per C11 vs PE64, versione e licenza.
5. **R4.3:** riduzione del debito dei test/report storici senza perdere rollback e baseline; nessun altro backend prima di questi gate.

Rapporto `MACRO_A_R3G2_IR79_COMBINED_REPORT.md`. Accettazione: `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat`. Pacchetto: `build_general/release/NOD3_R3G2_NATIVE_PREVIEW_WIN64.zip`.

---

## Archivio: piano precedente R3.F/R3.G/R4

## R3.F / R3.G / R4 — checkpoint implementato 20 novembre 2026

**Preview Windows GO limitato; Stable 1.0 NO-GO.**

L'emissione PE64 ora verifica ogni RUNTIME_FUNCTION prima dell'output, anche senza il formatter; validatore esterno PASS su 3 immagini reali e 8 immagini corrotte. Sono PASS tre nuovi scenari record/map/list con root vive in ricorsione e le precedenti prove auto-GC CFG/graph/88k. Il primo pacchetto nativo privato è stato estratto e utilizzato senza compilatore MSVC nel PATH; dieci ricevute di release sul medesimo compilatore e relativa matrice sono coerenti.

**Prossima sequenza, in ordine di rischio e valore:**
1. **R3.F2 — ABI/fault safety:** profilare stack alignment, epiloghi, diverse posizioni di fault nelle funzioni e negli helper; verificare sistematicamente l'uso di RVA RIP-relative e introdurre/verificare DIR64 prima di qualunque VA assoluto.
2. **R3.G2 — Memoria:** integrare e qualificare auto-GC con ASLR+unwind in un nuovo profilo opt-in oppure mantenere modalità separate; stress roots con fault injection/OOM e budget near-limit.
3. **R4.1 — Distribuzione:** macchina Windows realmente pulita, manifest/versioning e scelta licenza, mini-app end-to-end, regressioni Windows stesso hash su backend C11 e PE64.
4. **R4.2 — Portabilità:** riproduzione General C11 con GCC/Clang Linux e poi macOS; nessun target ELF/Mach-O nativo prima del consolidamento.
5. **R4.3 — Manutenzione:** ridurre report/test storici senza perdere evidenze, misurare performance compile/runtime/RAM su carichi reali, pulizia artefatti solo dopo rollback.

Report: `MACRO_A_R3F_R3G_R4_ENGINEERING_REPORT.md`. Runner: `RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat`. Ricevute: `build_general/unified/NOD3_R4_RELEASE_READINESS_MATRIX.json`. Stable 1.0 non è stata promossa.

---

## Archivio: R3.E / N3TIR78

## R3.E / N3TIR78 — 20 novembre 2026

**GO limitato sul nuovo dimensionamento PE64 unwind, NOD3 1.0 NO-GO.** Rimosso il vincolo artificiale di 24 record e di 512 byte raw fissi nelle sezioni .pdata/.xdata. Fino a 32 funzioni typed sul solo target unwind opt-in, con budget esplicito per tracking/metadata; limite storico IR43 a 16 preservato. **Windows PASS 54/54 e 55/55 lookup** dopo reale rebase, inclusi COFF formatter, graph, args e GC; programmi in parità con General C11. 25° record ora supportato, frontend oltre 32 funzioni rifiutato senza overwrite. Regressioni IR43, IR75, IR76, R3.D e GP36 PASS.

**Audit trasversale:** il prodotto corrente è un compilatore reale, non una demo, ma il nodo non è un ulteriore backend. General C11 è il percorso portabile; PE64 è una preview nativa con profilo più limitato. Mancano una matrice pubblica delle differenze, cold-start della distribuzione, hardening ABI/SEH/GC, Unicode e una CLI versionata per una release. L'inventario misura 55 file sorgenti, 132 script test, 97 esempi .n3 e 44 .obj temporanei nella radice.

**Nuova sequenza operativa con criteri di uscita:**
1. **P0 Contratto:** scegliere e documentare due target espliciti, General C11 Candidate e Native PE64 Preview; tabella feature/limiti verificata, CLI coerente, archiviare la cronologia per ridurre documentazione contraddittoria.
2. **P0 Prodotto Windows:** ZIP preview IR78 senza sovrascrivere GP36, manifest SHA-256, smoke avviato su Windows senza developer prompt/toolchain e guida minima.
3. **P1 Sicurezza:** matrice ABI Windows con stack alignment e unwind su fault, audit dei VA assoluti/reloc DIR64, robustezza heap/GC e fault injection di filesystem. Nessun attivazione auto-GC come default senza evidenza.
4. **P1 Release gate:** runner aggregato piccolo per compilazione, dual-C11, corpus 10/10, parser invalidi, Win64 loader e crash smoke; stesso hash compilatore per tutti i risultati.
5. **P2 Universalità:** test GCC/Clang Linux del C11 sulla stessa revisione, macOS C11 dove accessibile; non introdurre ELF/Mach-O native prima di una preview Windows realmente utilizzabile.
6. **P2 Igiene:** classificare 132 suite tra gate release e prove storiche, archiviare 40 report cronologici, pulire i 44 .obj solo dopo revisione.

**Non dichiarare stable 1.0** sulla base delle 55 lookup Windows o delle 10 applicazioni General. Fonti: MACRO_A_N3TIR78_R3E_DYNAMIC_UNWIND_REPORT.md, NOD3_FULL_PROJECT_AUDIT_2026-11-20.md.

---

## Archivio storico

## R3.D / N3TIR77 — Helper runtime Windows x64, 20 novembre 2026

**GO limitato, release 1.0 NO-GO.** Il percorso sperimentale IR76 ora include metadata di unwind autentici per parser `args()`, GC esplicito e formatter numerico `n63`. Per il formatter, i **19 record originali COFF MSVC** con unwind concatenato (344 byte .xdata, 57+42 rilocazioni) sono importati senza modificare il vecchio codice macchina. Sono PASS **2 INT3 N69, 2 INT3 GC, 4 INT3 formatter** con Windows RtlVirtualUnwind. IR43, IR74 e IR75 rimangono invariati nelle regressioni; GP36/ZIP preservati.

Un unico PE64 combina **General + graph/seek + args + GC + formatter** e riempie **24/24 RUNTIME_FUNCTION**. Una sonda carica realmente l'immagine fuori dall'ImageBase preferito e ne riconosce tutti i 24 record con l'API Windows. Quattro casi di argv/execution coincidono con IR43; il 25° record genera errore esplicito, senza sovrascrivere il file destinazione.

**Rischi rimanenti:** metadata limitati staticamente a 24 voci, audit generale fixup VA/ASLR non completo, SEH/all-path ABI non certificati, auto-GC IR59 separato, limiti I/O e portabilità ancora aperti. Nessuna promozione a default.

**Macrofasi successive (per valore):**
1. **R3.E — Metadata dinamici:** sostituire il limite fisso da 512 byte di .pdata/.xdata e 24 voci con sezioni dimensionate dai record effettivi; mantenere i layout IR43/IR74/IR75 precedenti byte-identici e testare rifiuti su budget realistici.
2. **R3.F — Audit PE/ABI:** verificare e indicizzare ogni riferimento a VA assoluti; fixup DIR64 dove necessari, stack alignment e unwind effettivo nei call path, faults e guard pages. Non attivare mitigazioni solo a livello header.
3. **R3.G — GC:** qualificare root maps e safepoint automatici senza regressioni funzionali, benchmark utili e budget affidabili.
4. **R4 — Prodotto:** pacchetto portabile, cold-start Windows senza toolchain, documentazione, versioning e target Linux/macOS separati.

Rapporto: MACRO_A_N3TIR77_R3D_RUNTIME_HELPERS_REPORT.md.

---

## R3.C / N3TIR76 — 20 novembre 2026

**GO limitato sul nuovo target --ir76-native-aslr-unwind.** Nel *medesimo* PE64, cinque sezioni .text/.data/.reloc/.pdata/.xdata, output graph+seek dopo un vero rebase Windows, e metadata di unwind per due funzioni General e due thunk graph. Una sonda più rigorosa legge ImageBase dal PE **prima del mapping**, occupa l'indirizzo preferito e forza il rebase nella propria istanza: due eccezioni INT3 reali nel calcolo graph con operandi temporanei RPN vengono risolte con RtlVirtualUnwind e l'esecuzione riprende. Un INT3 in funzione General IR76 PASS. Quattro compilazioni fuori profilo rifiutate senza sovrascrivere il target.

**Conservazione:** .text/.data IR76 identiche a IR75 sul campione; IR43 e IR74 in regressione PASS, GP36/ZIP congelati. Nessuna combinazione attiva automaticamente nel default.

**Rischi ancora aperti:** .reloc con sole ABSOLUTE padding, quindi non ancora auditing DIR64 completo dei futuri riferimenti VA; formatter/args/GC helper blobs privi di metadata unwind rifiutati; SEH completo, root maps, ABI e interruzioni su ogni path non qualificate. **NOD3 1.0 NO-GO.**

**Macrofasi seguenti:**
1. **R3.D:** censire ogni funzione macchina out-of-line (formatter n63, args n69, collector n45), introdurre UNWIND_INFO solo con prologhi/epiloghi certificabili, real Windows exception tests per ogni blob prima di dichiarare GO.
2. **R3.E:** analisi automatica degli indirizzi assoluti e fixup, allineamento stack su chiamate WinAPI, fault injection.
3. **R3.F:** root maps complete e GC opt-in reso affidabile; valutare poi eventuale default.
4. **R4:** 1.0 portabile, manifest/artefatti controllati, cold Windows smoke e road-map target Linux/macOS distinti.

Rapporto MACRO_A_N3TIR76_R3C_ASLR_UNWIND_REPORT.md. Gate NOD3_1_0_RELEASE_GATES.md.

---

## R3.B / N3TIR75 — 20 novembre 2026

**GO limitato sul nuovo target sperimentale --ir75-native-unwind.** Il compilatore produce .pdata/.xdata autentiche, una voce per funzione General (RBP stabile) e per graph thunk (R13 stabile). I blocchi graph RPN sono inline in IR75 per non attraversare una sottoroutine interna senza metadati. Supportati fino a 24 frame/thunk per immagine, 240 byte locali per funzione General e 2304 byte per thunk graph.

**Evidenze:** RtlLookupFunctionEntry e RtlVirtualUnwind Win64 su quattro frame General; quattro funzioni con ricorsione e metadata distinti; evaluate/seek graph; **un vero INT3** in funzione General con ricostruzione CONTEXT e ripresa; **due eccezioni reali** nei graph thunk e **due interruzioni durante l'RPN con valore vivo sullo stack**, con R13 come frame pointer. I programmi fuori profilo falliscono senza sovrascrivere gli eseguibili. Regressioni IR43 (10/10 corpus), IR74 ASLR (3/3 real loader rebase), PE tagged/GP36 (hash invariati) PASS.

**NO-GO persistenti:** helper runtime per formatter/args/auto-GC ancora senza metadata unwind, SEH e full ABI non qualificati, nessun ASLR+unwind simultaneo, GC automatico non di default.

**Macrofasi operative successive:**
1. **R3.C — ASLR + unwind nello stesso PE64 opt-in:** header e cinque sezioni coerenti, verifica con vero loader randomized e RtlVirtualUnwind dopo rebase; mantenere IR43/IR74/IR75 e GP36 immutati.
2. **R3.D — unwind completo degli helper:** coprire formatter, command-line parser e auto-GC con metadata sulle vere routine (nessuna tabella fittizia); errori e interruzioni nei percorsi I/O e numerici.
3. **R3.E — GC e fault tolerance:** radici garantite, ASAN-like/guard page, backup e I/O su filesystem ostili.
4. **R4 — prodotto:** release portabile, cold-start Windows senza toolchain, versione stabile e target Linux/macOS propri.

**NOD3 1.0 NO-GO.** Rapporto MACRO_A_N3TIR75_R3B_WINDOWS_UNWIND_REPORT.md.

---

## R3.B / N3TIR75 — Audit iniziale dei frame reali, 19 novembre 2026

**PASS per inventario, NO-GO per unwind.** Analizzati tre PE64 compilati su Windows con MACRO_A_R3B_UNWIND_FRAME_AUDIT.test.cjs: core 2 prologhi; graph e graph-ASLR 1 prologo ciascuno più 2 thunk. Tutti hanno directory eccezioni 0/0 e nessuna .pdata/.xdata. Il test registra RVA, signature dei prologhi e dimensioni di frame ma non simula un unwinder né certifica tutti i percorsi.

**Lavoro necessario:** descrivere ogni prologo in UNWIND_INFO, gestire stack alignment e frame pointer delle funzioni General, distinguere le routine graph che salvano R13/R12/RDI/RBX e le valutazioni RPN con stack dinamico, includere helper runtime e safepoint. Solo dopo generare .pdata/.xdata e verificare RtlVirtualUnwind/stackwalk reale con eccezioni in punti scelti, insieme alla regression 10/10. Nessuna promozione a NOD3 1.0 finché questo gate resta NO-GO.

---

## R3.A — N3TIR74, 19 novembre 2026

**GO limitato: ASLR sperimentale opt-in senza variazioni al default.** --ir74-native-aslr genera una sezione .reloc, DYNAMIC_BASE e HIGH_ENTROPY_VA. Windows ha effettivamente rilocato **3 EXE** emessi dal compilatore (core, graph/seek, lock/atomic), senza cambi all'output; .text e .data sono byte-identiche ai PE tagged stabili. Il corpus General **10/10** è PASS anche nel target ASLR su exit, SHA-256 dello stdout ed effetti file; i limiti graph sono fail-closed. GP36 e il PE tagged storico sono preservati.

La .reloc contiene due entry ABSOLUTE di padding e non fixup DIR64. I campioni funzionano perché usano indirizzamenti RIP-relative: non è ancora provato che ogni helper futuro eviti VA assolute. Il PE è anche privo di .pdata/.xdata, quindi **non va promosso a default**.

**Macrofasi successive:**
1. **R3.B — unwind Windows x64:** censimento delle entrypoint e degli stack frame, produzione di .pdata/.xdata verificata con il loader e stack walking reale, senza header-only fixes.
2. **R3.C — sicurezza relocation:** controllo delle istruzioni che referenziano VA assoluti, fault injection su memoria, guard page, I/O, lock/atomic e regressioni ASLR in ogni nuovo emitter.
3. **R3.D — root maps e GC:** prova della correttezza delle radici con grafi, ricorsione e call frame; auto-GC resta sperimentale e opt-in.
4. **R4 — release:** pacchetto 1.0, smoke test a freddo senza toolchain, target Linux/macOS separati dal PE64 Windows.

**NOD3 1.0 NO-GO.** Rapporto: MACRO_A_N3TIR74_R3A_ASLR_REPORT.md.

---

## R2.D — N3TIR73, 19 novembre 2026

**GO limitato: 10/10 programmi General originali compilano ed eseguono in PE64 nativo**, con exit, stdout SHA-256 e file effects identici alla ricevuta storica dei due backend General C11. Tre applicazioni `graph` erano non native in R2.C e sono ora operative senza modifiche al corpus.

**Nuovo nucleo graph:** RPN del parser originale -> istruzioni x64 SSE2, mappe General managed, `prove`, `seek` campionato 5 giri × 101 punti/asse, ricerca condivisa per grafo e modalità, `/?` e `?:`. 4 moduli / 16 nodi / 4 input / 4 assi seek come limiti dichiarati. Il code buffer del tagged passa da 64 a 128 KiB, con sezione PE sempre dimensionata ai byte effettivi. GP36 e codici storici senza graph preservati.

**Validazioni esterne al corpus:** due grafi nuovi min1D/max2D in un programma, variabili con vincoli accoppiati, 5 casi divisione protetta/fallback e errore nonfinito, tutti comparati con **due C11 ricompilati**. Graph maps + auto-GC opt-in sopravvivono a 88.000 allocazioni; limiti graph sopra soglia rifiutati senza toccare EXE destinatario. **Seek non garantisce ottimo globale**: il test 2D ha scoperto lo stesso optimum locale anche nei due C11.

**Prossime macrofasi con GO/NO-GO:**
1. **R3.A — audit effettivo PE64**: verificare caratteristiche e sezioni dei PE generati (`DllCharacteristics`, `.reloc`, `.pdata/.xdata`, stack/heap, DEP, load config) e comportamento loader Windows; introdurre ASLR/reloc solo con prova vera su EXE avviati, senza toccare GP36 e PE storici. Nessuna dichiarazione di sicurezza con soli byte di header.
2. **R3.B — ABI, unwind e root maps**: unwind Windows x64 e root scope, preservazione nonvolatile, root GC su chiamate graph/recursione/allocazione e controesempi avversari. Auto-GC rimane opt-in finche' non dimostriamo sicurezza.
3. **R3.C — errori e robustezza**: path/file Unicode, oltre 32 KiB, crash/rollback, input numerici non finiti e stacktrace diagnostico.
4. **R3.D — seek migliore, separato dalla compatibilita' C11**: usare benchmark a vincoli accoppiati; distinguere il solver storico (campionato) da un nuovo algoritmo migliorato con criterio quantitativo e senza confondere GO della parita' con GO dell'ottimizzazione.
5. **R4 — release prodotto**: pacchetto standalone, ripetibilita' e smoke test su Windows pulito, versionamento/CLI stabile, progettazione port Linux/macOS (il PE64 non e' universale).

**NOD3 1.0: NO-GO.** Rapporto `MACRO_A_N3TIR73_R2D_NATIVE_GRAPH_REPORT.md`.

---

## R2.C — N3TIR72, 19 novembre 2026

**GO limitato sui programmi General senza graph:** la copertura PE64 è passata da **1/10 compilazioni** a **7/10 compilazioni** sul corpus storico autentico, con **7/7 esecuzioni** in parita' con i codici d'uscita, stdout SHA-256 e file effects verificati dalla ricevuta storica dual-C11. I 3/10 esclusi usano tutti `graph`, ancora C11-only.

Interventi diretti:
- `print(a,b,...)` emette valori nell'ordine valutato con spazi e una sola newline, liste/mappe con cardinalita', record nominali e formatter numerico esatto a 15 cifre. `print()` e `print(x)` mantengono il codice storico.
- `assert(bool,messaggio)` supporta il secondo parametro e stampa la prima riga d'errore su stderr, exit 2; la stacktrace completa General C11 resta da implementare.
- Rifiuto graph specifico nel validatore PE64 (non sovrascrive EXE preesistenti). I due gate nuovi di print/assert verificano anche due C11 contemporanei e il PE storico invariato.

**Prossime macrofasi con criteri misurabili:**
1. **R2.D — native graph:** partire dalla rappresentazione numerica del graph esistente (nodi `in!`/`v!`, prove `prove`, operatore `seek`). Realizzare un lowering generalizzabile, non un kernel hardcodificato per parabola; restituire mappe equivalenti e verificare i tre programmi graph contro i due C11. Obiettivo 10/10 compilazioni ed esecuzioni reali, non solo whitelist.
2. **R3 — PE e GC:** hardening reloc/ASLR, unwind Windows x64, radici GC, guasti I/O/heap e validazione con input avversari.
3. **R4 — prodotto:** pacchetto standalone con prova su Windows senza toolchain e manifest di file/versione, documentazione esplicita su Full General vs profilo Core.

**NOD3 1.0 NO-GO**. Rapporto `MACRO_A_N3TIR72_R2C_GENERAL_CORPUS_REPORT.md`.

---

## R2.B4 — N3TIR70–71, 19 novembre 2026

**GO limitato e whitelist nominale 36/36 builtin General nel PE64.** Implementati `try_claim_file_lock` (handle esclusivo WinAPI fino alla fine del processo, timeout max 5000 ms, `lock_busy` a contesa) e `try_write_text_atomic` (CREATE_NEW e 64 collision retries su temp PID+indice, WriteFile/FlushFileBuffers/CloseHandle, MoveFileExA con replace+write-through, cleanup del solo temporaneo privato sugli errori gestiti). Nessuna nuova dipendenza runtime degli EXE.

**Sei gate Windows R2.B4 PASS:** lock unico, 3 concorrenti e rilascio al termine, timeout 50 ms misurato e invalidi, atomica con dual General C11 e file reali, 8 scrittori + 64 collisioni/temporanei preesistenti + destinazione bloccata e invariata, lock+atomic insieme con 88000 allocazioni auto-GC opt-in e dual C11 sul caso ridotto. GP36 e PE tagged storico restano congelati.

**Hardening del codice:** corretta collisione fra ID delle relocation literal/newline causata dalla tabella 64 slot e aggiunta guardia statica nel compilatore. Limiti: atomic path ANSI max239 byte, lock path max259, file managed <=32 KiB, possibile temp orfano su crash, power-loss non dimostrato. **36/36 e' soltanto copertura nominale della whitelist**, non equivalenza Full General o certificazione 1.0.

**Prossime macrofasi:**
1. **R2.C — matrice corpus General nativo**: inventariare 10 programmi storici, classificare i linguaggi e le risorse necessarie, tentare emissione PE64, confrontare output/exit/side-effects contro due C11; dove il target non supporta graph o tipi specifici, proporre edizione Core delimitata e verificabile.
2. **R3 — hardening di sicurezza PE64**: relocazioni+ASLR, unwind x64 corretto, root maps e GC default, errori/rollback sotto fault injection, fuzzing su I/O e file temporanei.
3. **R4 — release prodotto**: manifest e ZIP standalone, smoke test a freddo senza toolchain, archivi congelati, versione/CLI stabile.

**NOD3 1.0: NO-GO.** Rapporto `MACRO_A_N3TIR71_R2B4_ATOMIC_LOCK_REPORT.md`.

---

## R2.B3 — N3TIR66–69, 19 novembre 2026

**GO limitato:** implementati e verificati in PE64 `try_parse_int`, `read_stdin`, `env` e `args`. Parser interi ±2^53−1, stdin Windows fino a 1 MiB, ambiente ASCII/ANSI e command line con quote/backslash MSVC; tutti senza runtime C. Il parser `args` e' un blocco x64 da 698 byte senza rilocazioni esterne, emesso solo quando usato. Corretto stack probing a pagine per la scratch area da 32 KiB.

**Gate Windows PASS:** parsing (13 casi, due C11), stdin (1 MiB esatto, overflow/NUL/EOF, due C11), variabili d'ambiente (nome dinamico/vuota/mancante, due C11), argv MSVC (7 casi), `args` (7 casi e 301 argomenti multi-segmento con due C11), integrazione di tutte le funzioni con 88000 allocazioni e GC opt-in (due C11 sul carico ridotto). GP36 e PE tagged storico conservati.

**Whitelist: 34/36 builtin General**. Mancano `try_write_text_atomic` e `try_claim_file_lock`, con rischi di persistenza/contesa che non vanno semplificati. Il limite nativo di `read_text` resta 32 KiB, `env/args` sono ANSI con limiti, `print(num)` non copre tutto General, auto-GC resta opt-in. NOD3 1.0 ancora **NO-GO**.

**Prossime macrofasi:**
1. **R2.B4 — persistenza concorrente e atomica**: `try_write_text_atomic` e `try_claim_file_lock`; collisione doppio processo, cleanup temporanei, replace, fail injection e side-effects verificabili.
2. **R2.C — corpus/prodotto**: inventario 10/10 General nativo o scelta esplicita di edizione Core per limitazioni di tipo/graph.
3. **R3 — hardening**: ASLR/reloc PE, unwind x64, dimostrazione root maps/GC, test avversari file/heap.
4. **R4 — release**: pacchetto Windows indipendente e gates a freddo.

**NOD3 1.0: NO-GO.** Rapporto `MACRO_A_N3TIR69_R2B3_INPUT_ENV_REPORT.md`.

---

## R2.B2 — N3TIR65, 19 novembre 2026

**GO limitato:** `try_read_text` e `try_write_text` nativi ritornano mappe `ok/value/error`, non terminano il programma sugli errori I/O attesi e preservano file reali. `GetLastError` entra nella IAT KERNEL32 solo quando l'IR contiene `try_*`; gli EXE precedenti restano byte-identici. Risolta anche l'assunzione di un byte NUL fuori dal payload managed con copia sicura del pathname nel frame Win64.

**Test Windows PASS:** due General C11 su successo/file mancanti/file binari, 9 casi negativi/confini, mappe annidate vive dopo 88000 allocazioni auto-GC opt-in con confronto C11 sul caso ridotto; prova near-OOM `memory_budget` senza processo terminato. GP35/GP36 storici verificati e regressioni di matematica/GC/I/O precedenti superate.

**Whitelist: 30/36 builtin General**, restano 6: `read_stdin`, `try_parse_int`, `try_write_text_atomic`, `try_claim_file_lock`, `args`, `env`. Il read nativo e' limitato a 32 KiB, i path sono ANSI <=259 byte, write e' non atomico. La semantica General completa e i gate 1.0 restano **NO-GO**.

**Prossimi macro-obiettivi:**
1. **R2.B3 — input/ambiente**: `try_parse_int`, `read_stdin`, `args`, `env`; confronto input stdin, command line e process environment con General C11, inclusi overflow e codifica.
2. **R2.B4 — persistenza sicura**: `try_write_text_atomic`, `try_claim_file_lock` con collisioni, durabilita' e cleanup controllati.
3. **R2.C — corpus/prodotto**: 10/10 PE64 General o scelta documentata di edizione Core; graph separato.
4. **R3/R4 — sicurezza e distribuzione**: ASLR/reloc, unwind, GC roots, fuzzing, package standalone con smoke test a freddo.

**NOD3 1.0: NO-GO.** Rapporto `MACRO_A_N3TIR65_R2B2_TRY_FILE_IO_REPORT.md`.

---

## R2.B1 — N3TIR64, 19 novembre 2026

**GO limitato:** quattro builtin file I/O nativi `read_text`, `write_text`, `append_text`, `file_exists` riusando WinAPI gia' importate in PE64. Test reali Windows PASS: path dinamici/literal, UTF-8, file creati e modificati, limiti read 32 KiB, casi negativi, ricorsione 24 frame e 88000 allocazioni GC opt-in. Output/byte files uguali a due General C11 sui casi comuni. GP35 storico, GP36 e PE tagged preesistenti preservati.

**Whitelist: 28/36 builtin General**, restano 8 funzioni di tipo `try_*`, stdin, args/env, parser interi e lock. Il PE64 native mantiene limiti espliciti diversi dal General C11: lettura max 32 KiB, percorsi ANSI `CreateFileA` <=259 byte e write non atomica. Non considerare completa la semantica General o la release 1.0.

**Prossime macrofasi:**
1. **R2.B2 — I/O fallibile**: `try_read_text` e `try_write_text` con mappa di risultato `ok/value/error` e codici coerenti General, senza terminazione del processo. Test missing file, errori WinAPI, budget GC e file reali.
2. **R2.B3 — input e ambiente**: `read_stdin`, `args`, `env`, `try_parse_int` e Unicode path; `try_write_text_atomic` e `try_claim_file_lock` con invarianti sul disco.
3. **R2.C — prodotto/corpus**: 10/10 PE64 General o scelta di edizione Core esplicita; graph separato.
4. **R3/R4 — hardening/distribuzione**: ASLR e reloc, unwind x64, root maps/GC, fuzz, package Windows standalone testato a freddo.

**NOD3 1.0: NO-GO.** Rapporto: `MACRO_A_N3TIR64_R2B1_NATIVE_FILE_IO_REPORT.md`.

---

## R2.A3 — N3TIR63, 19 novembre 2026

**GO limitato:** `str(value)` e' nativo PE64 per numeri finiti, stringhe, bool, nil, liste, mappe e record; conversione `%.15g` tramite algoritmo intero esatto incorporato nel binario, senza dipendenze C a runtime. Confronti Windows PASS: 20k C11, 100k valori macchina, 22 esempi PE64 confrontati con due General C11 e 88k allocazioni auto-GC. GP36 e il PE storico sono rimasti byte-identici nei gate pertinenti.

**Whitelist:** **24/36 builtin General**; completate le sei funzioni di stringa. Restano **12 funzioni** di I/O e ambiente. La stampa `print(num)` e' ancora limitata dal formatter storico ed e' distinta da `str(num)`; la parita' completa di General non e' ancora GO.

**Prossime macrofasi:**
1. **R2.B — WinAPI I/O**: leggere/scrivere/appendere testo con errori reali e percorsi sicuri; poi operazioni try, args/env/stdin; salvare e confrontare side effects dei programmi C11.
2. **R2.C — Corpus e linguaggio**: 10/10 programmi General in PE64 o decisione esplicita Core edition; graph come workstream separato.
3. **R3 — PE64 security**: ASLR/reloc, unwind, metadata, permessi, fuzzing; completare verifica dei GC root/safepoint.
4. **R4 — Release Windows**: pacchetto standalone pulito e gates di rilascio a freddo.

**NOD3 1.0: NO-GO.** Rapporto: `MACRO_A_N3TIR63_R2A3_EXACT_STR_REPORT.md`.

---

## R2.A2 — N3TIR62, 19 novembre 2026

**GO limitato:** `split` e `join` ora funzionano nel PE64 nativo senza runtime/linker esterno. I gate Windows confermano 301 segmenti, UTF-8, 88.000 allocazioni con GC automatico opt-in, parita' con due General C11 e soglia stringa a 32 KiB con errore controllato oltre limite. GP36 e vecchio PE tagged preservati.

**Whitelist:** 23/36 builtin General, non parita' del linguaggio. `str` richiede un formatter numerico come General `%.15g` (il precedente formatter PE64 non basta); non inserirne una versione inesatta.

**Prossimi macro-obiettivi:**
1. R2.A3: convertitore numerico General e `str` completo con casi exponent/rounding confrontati con entrambi i C11.
2. R2.B: I/O Windows (read/write/try, append, args/env) con file/exit e negative tests reali.
3. R2.C: corpus 10/10 PE64 General o edizione Core esplicita; decidere graph.
4. R3: hardening PE (ASLR, unwind, import, buffer/sections) e fuzz. R4: package Windows standalone qualificato.

**NOD3 1.0: NO-GO.** Dettagli: `MACRO_A_N3TIR62_R2A2_SPLIT_JOIN_REPORT.md`.

---

## R2.A — N3TIR61, 19 novembre 2026

**GO limitato:** implementati 7 builtin General diretti PE64: `sqrt/abs/floor/ceil` e `lower/contains/slice`. Entrambi i gate nuovi concordano con **due** backend General C11; il test di integrazione stringhe/GC preserva valori vivi dopo 88.000 allocazioni senza `gc()` esplicito. Tutti i test reali PASS; GP36 e PE storico tagged byte-identici nei controlli dedicati.

**Matrice:** 21/36 builtin nativi. `str/split/join` sono le operazioni stringa residue; 12 funzioni I/O/ambiente, graph e formatter numerico hanno requisiti di release ancora aperti. La sicurezza dei safepoint macchina e' ancora NO-GO per attivare il GC automatico come default.

**Prossime macrofasi:**
1. R2.A2: chiudere le stringhe General restanti `str/split/join`, mantenendo semantica e limiti chiari.
2. R2.B: I/O WinAPI nativo e errori reali, con confronti di file e processi.
3. R2.C: separare graph nativo o Core in modo esplicito; corpus PE64 10/10 su target finale.
4. R3 hardening PE64 (ASLR/unwind, permessi, fuzz); R4 package Windows autonomo.

**Report:** `MACRO_A_N3TIR61_R2A_MATH_STRINGS_REPORT.md`. **NOD3 1.0 NO-GO.**

---

## R1.2 — N3TIR60, 19 novembre 2026

**GO limitato:** verificatore post-ottimizzazione ora controlla anche arita' minima degli operandi e rifiuta fallthrough raggiungibile. Nuova soglia GC adattiva al budget residuo nel solo target `--ir59-native-auto-gc`. Le prove eseguite su Windows includono il compilatore mutante respinto, 88.000 allocazioni, 24 frame ricorsivi e 1,25 milioni di elementi in catene segmentate. Il tagged storico e GP36 restano congelati.

**HOLD rigoroso:** l'A/B della soglia e' inconclusivo; 7,4 milioni di elementi hanno superato 33 secondi di runtime. Nessuna prestazione near-budget certificata, nessuna dimostrazione completa delle radici macchina, nessuna attivazione auto-GC per default.

**Macrofasi, senza microversioni inutili:**
1. **R1.3 — chiusura sicurezza:** prova delle radici nei punti macchina, controllo della massima distanza allocativa dai safepoint, OOM/fault injection e carichi bounded.
2. **R2 — General PE64:** matrice builtin vs C11, stringhe/matematici e I/O a blocchi, corpus General nativo 10/10 oppure scelta esplicita di edizione Core.
3. **R3 — hardening PE:** relocazioni/ASLR, unwind Win64, permessi e fuzz input.
4. **R4 — delivery:** build pulita standalone, pacchetto integrale, test Windows da percorso Unicode e release gates.

Rapporto verificabile: `MACRO_A_N3TIR60_R12_SAFETY_REPORT.md`.
**NOD3 1.0: NO-GO.**

---

## R1.1 — N3TIR59, 18 novembre 2026

**GO sperimentale:** GC automatico solo su safepoint
parser-certificati e CFG-verificati dopo l'ottimizzazione.
Il percorso `--ir59-native-auto-gc` è separato dal
tagged esplicito `--ir43-native-tagged`.

Sono PASS: 88.000 liste senza GC esplicito (vecchio
backend exit 2, nuovo completato), caller-root annidato
in espressione `and/or`, parità di output con due
General C11 sul sottoinsieme, mutazione avversaria del
frontend **respinta prima dell'emissione PE**,
GP36 immutato e vecchio tagged byte-identico.

**R1 non conclusa:** completare verifica di radici
native e durata massima senza safepoint, ricorsione e
fault injection; il GC automatico non viene ancora
promosso a modalità predefinita. Rapporto
`MACRO_A_N3TIR59_AUTO_GC_REPORT.md`.

**R2:** parità con General su PE64 (stringhe, I/O, graph).  
**R3:** sicurezza PE64: ASLR, unwind, limiti.  
**R4:** pacchetto Windows standalone e release candidate.

**NOD3 1.0 — NO-GO** fino ai gate M1–M4.

---

## Archivio delle tappe precedenti

## R1: checkpoint N3TIR57 — 18 novembre 2026

**Completata la parte di ottimizzazione del GC esplicito (GO limitato).**
Il collector scansiona ogni oggetto vivo al massimo una volta per ciclo
e costruisce, quando conveniente, un indice temporaneo adattivo
per cercare i figli per indirizzo esatto. Il fallback lineare è
conservato; nessuna nuova dipendenza, nessun cambiamento a GP36.
Qualifica con 769 oggetti ciclici, oltre 10.000 temporanei, 12 cicli,
270.000 stringhe, saturazione heap, due C11 indipendenti, A/B compilatori
isolati: **PASS**.

**N3TIR58 NO-GO:** un'ottimizzazione ulteriore della scansione
delle radici è stata misurata in A/B e scartata perché non
produce benefici affidabili. Non entra nel prodotto; nessuna
crescita di complessità senza risultato verificato.

**R1 non è conclusa.** Il prossimo grande obiettivo è eliminare i
rischi di radici incomplete negli oggetti in costruzione: definire
stack map/safepoint, dimostrare conservazione delle radici, poi
solo eventualmente attivare GC automatico e qualificarne costi/limiti.

**R2:** builtin General, I/O e graph nativi; corpus 10/10 su PE64.
**R3:** ASLR/rilocazioni, unwind e audit di sicurezza PE64.
**R4:** release candidate, benchmark e pacchetto Windows standalone.

Evidenze `MACRO_A_N3TIR56_57_GC_REPORT.md`; gate
`NOD3_1_0_RELEASE_GATES.md`. **NOD3 1.0 HOLD.**

---

## Archivio dei checkpoint precedenti


## Roadmap di rilascio aggiornata — 18 novembre 2026

**Stato N3TIR55: GO sul sottoinsieme integrato, NO-GO 1.0.**

Sono stati completati nella stessa macrofase: indice hash PE64
a 256 bucket con parità delle collisioni (N3TIR51),
enumerazione di chiavi ordinate (N3TIR52), stampa nativa
di liste/mappe (N3TIR53), `range()` fino a 100.000 elementi
(N3TIR54) e programma integrato N3TIR55. Tutti i gate
sono PASS, con eseguibili Windows veri e oracoli General C11.

Il backend ora supporta operazioni prima mancanti, ma
**non è ancora General completo e non è production-hardened**.

**Obiettivi di lungo periodo con GO/NO-GO:**
1. **R1 — GC:** indicizzazione dei blocchi gestiti,
   latenza prevedibile, GC automatico solo a safepoint,
   stress allocazioni e heap exhaustion.
2. **R2 — semantica General:** stringhe, numerici, I/O,
   graph e test del corpus storico **su PE64 nativo**,
   non soltanto con C11.
3. **R3 — PE sicurezza:** relocazioni/ASLR effettivi,
   metadata unwind, permessi sezioni, fault injection e fuzzing.
4. **R4 — distribuzione 1.0:** benchmark, release candidate,
   test Windows pulito, documentazione e pacchetto verificato.

**Gate misurabili:** `NOD3_1_0_RELEASE_GATES.md`.  
**Evidenze:** `MACRO_A_N3TIR51_55_REPORT.md`.  
**NOD3 1.0 HOLD** finché R1–R4 non superano i gate.

---

## Archivio roadmaps/checkpoint precedenti


## Checkpoint N3TIR49 — 18 novembre 2026

**Completato e qualificato:** cache `tail_raw` e dimensione
totale nella radice delle liste/mappe native segmentate.
`push(list)` e `len(list/map)` non percorrono più
la catena. GC transitivo, alias e identità conservati.
**Gate PASS:** PE64 39.936B, 8.194 elementi/130 coppie,
due General C11 equivalenti, tre errori runtime, script
byte-identico. Regressioni N3TIR48, N3TIR47, N3TIR46 e
GP36 (quattro PE64 byte-identici) PASS.
Rapporto `MACRO_A_NATIVE_CACHED_REPORT.md`.

**Prossima macrofase:** benchmark riproducibili a più dimensioni
prima di ottimizzare il codice; poi indice di lookup per mappe
senza rompere la semantica delle chiavi e riduzione dei costi
del GC. Completare I/O/graph e hardening PE.
**NOD3 1.0 HOLD.**

---

## Archivio delle tappe precedenti


## N3TIR48 — GO limitato alla crescita segmentata (17 novembre 2026)
**Implementato, eseguito e confrontato:** liste e mappe
che crescono oltre un singolo segmento mantenendo
invariato l'oggetto iniziale. Linked segment tagged
nel GC: preservazione transitiva attraverso record,
mappe, liste, alias e cicli.
**Gate PASS:** PE64 57.856B, 311 elementi lista,
91 coppie mappa, 2 backend General C11 concordi,
3 errori runtime verificati e batch/CLI byte-identici.
Regressioni GP36 (4 PE64 congelati), N3TIR45,
N3TIR46, N3TIR47 e GC stringhe PASS.
Report `MACRO_A_NATIVE_GROWABLE_REPORT.md`.

**Decisione operativa successiva:** metadati `tail`
e `total_length` nell'oggetto radice, per ridurre
il costo di `push` e `len` sulle catene;
successivamente benchmark su dimensioni maggiori,
lookup di mappe più efficiente e GC meno costoso.
Solo dopo completamento graph/I/O General,
hardening PE64 ASLR/unwind e gate per la release.
**NOD3 1.0 HOLD.**

---

## Archivio delle tappe precedenti


## N3TIR47 — GO limitato al PE64 con record nominali
**Implementato e verificato (17 novembre 2026):** record
nominali con ABI tagged `0x7ffe`, ID del tipo in header,
costruttore/lettura/scrittura, controllo runtime dei
tipi dei campi, parametri e ritorni, `type()` e
stampa nominale. GC mark/sweep esplicito esteso con
chiusura attraverso campi record, liste e mappe,
inclusi cicli. **Gate PASS:** PE64 eseguito contro
due oracoli General C11, seconda fixture N3TIR39,
10 negativi, emissione batch byte-identica.
Regressioni N3TIR46 mappe, N3TIR39 C11 e GP36
quattro PE64 byte-identici PASS.
Report `MACRO_A_NATIVE_RECORD_REPORT.md`.

**Decisione prossima macrofase:** eliminare limiti
artificiali dei contenitori senza rompere identità
e GC. Analizzare indirection degli slot, crescita
heap e progressione della capacità; poi ottimizzare
il collector e aggiungere trigger automatici sicuri
ai confini fra istruzioni. Completare builtin/graph,
ASLR/unwind e benchmark prima di un gate 1.0.
**NOD3 1.0 HOLD.**


## Checkpoint qualificato: N3TIR46 PE64 mappe native (17 novembre 2026)
**Implementato e verificato:** ABI NaN-boxed per mappe,
`map/get/set/has/len/[]` in istruzioni AMD64 dirette,
ricerca e sostituzione chiavi stringa, alias e contenitori
ciclici, GC esplicito con chiusura transitiva nei valori
di liste e mappe. Gate PE64 **PASS**: 34.304B,
due backend C11 oracolo con stesso output, sei negativi,
70 mappe temporanee create e recupero memoria verificato, batch senza linker
byte-identico alla CLI. Regressioni GP36 (4 PE64 identici),
N3TIR45 e N3TIR43 PASS.
Rapporto `MACRO_A_NATIVE_MAP_REPORT.md`.

**Prossima macrofase necessaria:** record nominali heap
con controllo runtime dei tipi e tracing GC dei campi,
senza duplicare il collector. Solo dopo: crescita dinamica
delle liste e delle mappe, strutture indicizzate con ricerca
più efficiente, builtin I/O/graph, hardening ASLR/unwind,
benchmark indipendenti e gate release 1.0.
**NOD3 1.0 HOLD.**


## Qualifica N3TIR45 — 17 novembre 2026
**Implementato e verificato:** liste PE64 native con heap
e rappresentazione tagged in 64 bit; `list/push/get/set/len/[]`,
identità e alias; collector mark/sweep esplicito esteso
a riferimenti transitivi attraverso liste annidate e
cicliche. **Gate PASS:** PE64 25.088B, due oracoli General
C11 con output concorde, 80 liste temporanee, memoria
liberata, 6 negativi; batch senza linker byte-identico.
GP36 congelato e limite 16 letterali preservati.
Report `MACRO_A_NATIVE_LIST_REPORT.md`.

**Decisione successiva:** rappresentazioni native distinte
per mappe e record con chiusura GC sui rispettivi campi;
poi crescita delle liste senza perdere identità/alias e
collector più efficiente. Dopo: completamento builtin/I/O,
graph nativi, hardening PE64 (ASLR/unwind), benchmark
riproducibili e gate della release 1.0. **NOD3 1.0 HOLD.**


## Nuova qualifica — N3TIR44 tagged PE64 + heap GC
**Fatto e qualificato:** NaN-boxing su slot di 8 byte,
valori `int/num/bool/nil/str/any`, heap stringhe nativo
tracciato e collector esplicito mark/sweep conservativo,
via `HeapAlloc/HeapFree`. Gate PE64 reali PASS con due
oracoli General C11, memoria liberata e radici preservate;
script senza linker equivalente byte-per-byte.
Regressioni precedenti GP36/N3TIR42/General tutte PASS.
Report `MACRO_A_NATIVE_GC_REPORT.md`.

**Decisione maggiore:** non simulare liste/mappe/record come
stringhe nativamente. Serve rappresentazione heap distinta
e tracing transitive dei valori contenuti, altrimenti il GC
potrebbe liberare oggetti vivi referenziati solo dai container.
Prossimo blocco: layout heap/tag per collections e record,
GC sui grafi con alias/cicli, poi IO/graph native, completamento
semantico, ASLR/unwind e benchmark indipendenti.
La soglia per NOD3 1.0 resta **HOLD**.


## Nuovo checkpoint — N3TIR42 PE64 numerico diretto
**Risultato:** e' stato scritto un secondo emettitore PE64 direttamente
dal body IR comune, usando SSE2 e tipi numerici `int/bool/num`
come slot double di 64 bit. Nessun compilatore/linker C necessario
per generare il PE. Supporta funzioni/ricorsione, controllo di flusso,
IEEE-754, modulo firmato per numeri interi e stampa numerica delimitata.
Gate principale e matrice numerica **PASS** (1+6 PE64 numerici
prodotti realmente e confrontati con General C11, 8 negativi nel
gate principale), compatibilita' GP36, dinamico General e corpus C11 PASS.
Rapporto `MACRO_A_NATIVE_NUMERIC_REPORT.md`.

**Decisione tecnica:** il backend numeric-only non si puo' estendere
a record/mappe/GC tramite semplici opcode numerici senza introdurre
una rappresentazione tagged e root lifetimes nativi. Prossima
macrofase: (1) definire ABI/tag e gestione memoria native;
(2) emettere radici/lifetime e GC con gate differenziali;
(3) portare gradualmente record/collection/graph dal C11 al PE64;
(4) hardening PE, benchmark e gate 1.0 indipendente.
GP36/ZIP rimangono immutabili; **1.0 HOLD**.


## Stato piu' recente — N3TIR41, 17 novembre 2026
**Corpus General storico: 10/10 abbassamenti all'IR condiviso,
20/20 esecuzioni con parita' di stdout, codice d'uscita e file
SHA-256 rispetto a General storico.** Due nuovi gate PASS
(`MACRO_A_GENERAL_CORPUS_COVERAGE`,
`MACRO_A_GENERAL_CORPUS_RUNTIME_GATE`).
**Nove gate PASS complessivi.** La qualifica non include programmi
arbitrari fuori dal corpus: prima di promuovere il routing a default
servono test sistematici sugli edge case, controlli di errore e
firme/import e una policy di fallback circoscritta.

Il body IR comune supporta ora graph numerici importati, alias/seek,
metadata JSON, output C11 tagged che riutilizza il kernel numerico
preesistente. Rafforzate le radici GC durante chiamate annidate a
funzioni, builtin e costruttori. **Nuovo routing volontario**
`--general-auto`: preferisce IR, fallback dichiarato al General storico;
`--general` rimane legacy fino a qualifica differenziale piu' ampia.
**Sette gate PASS:** tre graph/GC (203,33,137 IR), routing con
2 eseguibili reali e selezione corretta, 36 builtin (407),
record (159), dinamico (156), quadruplice (308) e GP36
(4 PE64 byte-identici). Report `MACRO_A_GRAPH_ROUTING_REPORT.md`.

**Gate maggiore successivo:** aumentare realmente la copertura semantica
del body IR confrontandolo con la suite General pubblica e identificando
le classi di fallback rimaste. Promuovere il router a default solo
dopo un gate di parita' ampio e riproducibile. Poi progettare e
qualificare un runtime tagged con GC sul PE64 nativo, quindi
hardening Windows e benchmark indipendenti. NOD3 1.0 HOLD.


## Macro A, fase 40 — ultimo avanzamento verificato
**36 builtin General, 23 funzioni nella fixture, 24 argomenti,
407 operazioni IR PASS** contro General storico. Nuovo postfix
generale per campi e indice, `else if`, `return;`, stampa variadica,
espressioni usate come istruzioni. Capacita' del tagged: 32 funzioni,
24 parametri e 128 stringhe letterali. Guardie PE64 preservate.
Regressioni PASS: record 159 IR, dinamico 156 IR, controllo comune 308 IR,
4 PE64 byte-identici a GP36. Report `MACRO_A_FULL_BUILTIN_REPORT.md`.

**Prossimo gate maggiore:** portare tutti i corpi del General storico
sul lowering condiviso, incorporare i costrutti/graph residui e
usare una suite differenziale General storico vs IR. Richiedere
un fallback esplicito per casi ancora non coperti, senza cambiare
silenziosamente le semantiche dei programmi. Poi runtime PE64 tagged
e GC, hardening PE, benchmark su misura/velocita' e NOD3 1.0.
I checkpoint successivi nel file documentano stati precedenti.


## Ultima qualificazione: N3TIR39 (17 novembre 2026)
Record nominali, costruttori, campi, mutazioni, firme tipizzate e rilascio delle radici GC al termine degli scope e su `break/continue` implementati sul backend General C11 tagged. Gate dedicato PASS: 146 operazioni IR, 13 clear e 8 invalidi respinti. Regresioni PASS: N3TIR38 (156 op), N3TIR36 (308 op), GP36 (4 EXE byte-identici).
Rapporto: `MACRO_A_NOMINAL_RECORD_REPORT.md`. **Macro A COMPLETA HOLD:** General storico ha ancora un body parser distinto, il PE64 non ha ABI tagged, record o GC.
Prossima macrofase: migrare il General completo su un unico body IR, tracciare lifetimes delle radici, colmare le operazioni mancanti; poi runtime nativo tagged/GC e gate di equivalenza General→PE64. Solo dopo hardening PE e benchmark seri per 1.0.


## Aggiornamento Macro A — N3TIR38-v1, 17 novembre 2026 (storico)
Questa sezione documenta lo stato precedente ai record e ai rilasci
`root-clear` della successiva fase N3TIR39. Il gate dinamico è stato
ripetuto dopo l'estensione: **156 op IR, PASS**. Per le priorità attuali
fa fede `MACRO_A_NOMINAL_RECORD_REPORT.md`.
Il nuovo IR trasporta `num`, `nil`, `any`, `list`, `map`, indice,
builtin collection e operazioni dinamiche verso il runtime General C11
con valori tagged. Nuovo gate PASS: 146 op IR; output identico al
General C11 storico; 7 input invalidi rifiutati; PE64 e bounded C11
**fail-closed** senza sovrascrivere file. La regressione GP36 e' ancora
vincolante. Report: `MACRO_A_DYNAMIC_IR_REPORT.md`.

**Prossimo vero gate di completamento:** unificare il frontend General
intero (oggi `--general` usa ancora il suo body parser/emettitore C
diretto), esplicitare lifetimes/radici GC, includere record e builtins
mancanti, poi runtime nativo tagged con GC e hardening PE64. Evitare
microfeature su altri parser o promessa di native parity prematura.

## Stato piu' recente — 17 novembre 2026 (tagged runtime bridge)
Completata una fase sostanziale di Macro A **per il sottoinsieme**: un unico
driver N3TIR tipizzato e ottimizzatore emettono PE64, C11 bounded, C11 General
tagged e JSON. Il nuovo C11 General-IR usa `N3GValue` e radici GC effettive.
Prova integrata PASS su 4 percorsi (308 operazioni IR); differenziali
divisione frazionaria / recupero memoria (17.000 concatenazioni) PASS.
La regressione GP36 PE byte-identica PASS. Rapporto completo
`MACRO_A_TAGGED_RUNTIME_REPORT.md`.
**Macro A COMPLETA ancora HOLD**: frontend General completo differente.
Prossima fase: tipo `num` distinto, `nil/any/collections` e IR condiviso
con tutto General; poi runtime nativo tagged con GC e PE hardening.
Evitare l'accumulo di fork con singole estensioni non integrate.
Data audit: 2026-11-17. Workspace: D:\PROJECTS\NOD3_GP22_WIN.
Stato: roadmap. Il primo audit era solo analisi; le implementazioni successive sono
documentate nei report Macro A e non modificano lo storico GP36.

**Avanzamento 17 novembre 2026:** il lowering tipizzato separato ha aggiunto
scope, shadowing, short-circuit, `break`/`continue`, bool, inferred locals
e import alias. 300 operazioni IR su un programma reale con stdout identico
fra PE64, IR->C11 e General->C11; 5 invalidi respinti. Regressione GP36
con 4 binari PE byte-identici PASS. File e receipt in
`MACRO_A_CONTROL_FLOW_REPORT.md` e `build_general/unified`.
**Macro A completa HOLD**: General usa ancora un body parser diverso e mancano
`num/any/nil/list/map/record` nel nativo. Evitare microestensioni del fork
`nod3_ir37_control_core.h`: la prossima grande fase deve convergere sul
vero lowering General condiviso e una rappresentazione di valori coerente.
Decisione: GP36 congelato come riferimento; NOD3 1.0 HOLD.

## Evidenze lette nel checkout corrente
- GP36 è un compilatore bootstrap costruito da MSVC che genera direttamente EXE Windows AMD64, senza chiamare compiler/linker C per il programma target. --general resta un generatore C11.
- GP36: valori str [uint64 byte length][bytes] con HeapAlloc indipendente, letterali in .data, budget nominale 64 MiB e massimo 32767 byte per risultato dinamico; nessuna liberazione in-process.
- General C11 possiede gia' il GC mark/sweep a safepoint, gli oggetti dinamici (list/map/record) e un piu' ricco I/O; non e' lo stesso runtime del target PE.
- GP36 usa tokenizer e dichiarazioni del frontend General, ma il corpo passa dal parser N3IR31 e dal relativo emettitore, non da una rappresentazione completa e comune al General C11.
- Limiti nativi letti: 16 funzioni, 4 parametri, 64 locali per funzione, 4096 operazioni IR per funzione, 32768 byte di codice PE, 16 letterali stringa, 12 file .txt con basename ASCII.
- Semantica non ancora equivalente: General usa valori dinamici e operazioni numeriche con double (incluse divisioni non integrali); IR native GP36 impone int/bool/str e divisione esatta su interi. Le firme e i builtin ammessi differiscono.
- Le ricevute GP36 descrivono test riusciti; non sono un nuovo test. Il benchmark indipendente GP33 mostrava C idiomatico piu' rapido sui due workload, non e' un benchmark GP36.
- Il report GP33 segnala l'assenza di una cartella .git al suo checkpoint; la presente interfaccia non permette di leggerla direttamente: verificare Git prima di qualsiasi sviluppo.
- GP36 non ha ancora relocazioni/ASLR, metadata unwind Win64 qualificati, code buffer dinamico, Linux ELF64 o self-hosting.

## Obiettivo di prodotto e confine 1.0
Prodotto prioritario: NOD3 General Core che generi EXE Windows x64 direttamente e compili applicazioni reali, non soltanto piccoli esempi numerici. La generazione diretta del target NON implica che il compilatore sia self-hosted; quest'ultimo requisito e' separato.
Non dichiarare parita' totale con General o 1.0 finche' il corpus di funzionalita' dichiarato non passa su entrambi i backend. Non promettere superiorita' su C senza un benchmark indipendente su semantica e protezioni equivalenti.

## MACRO A — Un solo linguaggio, frontend e IR coerenti
Implementazione:
1. Congelare i sorgenti GP36 e i relativi SHA; verificare/inserire controllo versione locale non distruttivo e aggiungere un manifest delle limitazioni correnti.
2. Produrre una rappresentazione di corpo canonica dai sorgenti General: scope lessicali, firme, tipizzazione, controllo di flusso, valutazione sinistra-destra, short-circuit, chiamate/ritorni. Eliminare la divergenza dei due body parser come fonte di verita'.
3. Definire in un documento versionato la semantica di int/num/bool/str/nil, errori e conversioni, inclusa la divisione, prima del codegen. Progettare una rappresentazione a valori tagged adatta sia ai dati dinamici sia alle future radici GC.
4. Far consumare lo stesso IR semantico al backend C11 e al PE64; utilizzare eventuali ottimizzazioni del sottoinsieme numerico come percorso specializzato, non come semantica diversa.
Gate A unico: una suite end-to-end di programmi NOD3 significativi condivisi fra General+C11 e PE64, con identici stdout, exit, effetti su file e rifiuto di input invalidi; includere branching, chiamate annidate, tipi e divisioni con risultati non interi. Se un costrutto non ha ancora supporto, il compilatore lo rifiuta esplicitamente, mai con miscompilation.
NO-GO A: due body parser restano fonti divergenti, o il native non e' semanticamente equivalente per il subset dichiarato.

## MACRO B — Runtime nativo gestito e General Core utilizzabile
Implementazione:
1. Allocatore oggetti tipizzati con limite totale, overflow checks, errori coerenti, tracciamento radici (locali, temporanei, argomenti, ritorni e frame), raccolta mark/sweep a safepoint coerente con General. Non copiare direttamente le funzioni C11 nell'EXE: riusare semantica e invarianti, adattando le implementazioni alle API native.
2. Stringhe con lunghezza esplicita, byte UTF-8, comportamento documentato su input/escape e I/O; eliminare i tetti arbitrari di 32767 byte tramite buffer dinamici limitati da budget, senza troncamento. Usare API Windows Unicode per i path quando richiesto.
3. List/map/record con aliasing, mutazione, radici e cicli, e i builtin General piu' utili (len, get, set, push, keys, join, split, ecc.).
4. File/stdin e diagnostiche di successo/errore secondo un unico contratto, evitando duplicazioni del codice di emissione WinAPI e scritture silenziosamente parziali.
Gate B unico: applicazioni rappresentative di General (moduli, ricorsione, collezioni, record, file e GC) compilate in PE64 e confrontate con il backend C11; un test di durata con oggetti morti, cicli, file reali ed esecuzione ripetuta deve mostrare memoria riutilizzata e dati sempre validi, entro il budget dichiarato.
NO-GO B: crescita monotona con dati irraggiungibili, riferimenti invalidati, o output divergente su programmi del corpus supportato.

## MACRO C — Emissione PE64 affidabile, senza limiti artificiali
Implementazione:
1. Rimuovere il limite di codice fisso da 32 KiB con sezioni e fixup scalabili, errori di overflow espliciti.
2. Costruire metadata unwind/pdata/xdata corretti per le funzioni non-leaf; revisione sistematica ABI Win64 (nonvolatile, shadow space, stack alignment, chiamate runtime).
3. Supportare base relocations e ASLR reale, NX e opzioni PE compatibili; verificare la struttura PE, non soltanto l'esecuzione nominale.
4. Gestire ricorsione/stack exhaustion, sezioni, import, error reporting, recovery del file target e riproducibilita' della generazione.
Gate C unico: PE parser indipendente + carico reale su Windows con funzioni annidate, eccezioni/debug stack unwind, ASLR/rebase e target oltre il vecchio limite; verifiche di processo e crash senza perdita dei sorgenti.
NO-GO C: metadata soltanto dichiarativi, stack non recuperabile, immagini non rilocabili, regressioni di correttezza.

## MACRO D — Ottimizzazione, release e decisione 1.0
Implementazione:
1. Solo dopo correttezza/memoria/PE, ottimizzare registro allocation, propagazione costanti, salti e chiamate, senza compromettere i safe-int/type checks.
2. Benchmark indipendenti e riproducibili con C idiomatico /O2 /MD, /MT ed eventualmente CRT-free, su output identici e impostazioni sicurezza comparabili. Misurare compilazione, startup, tempi CPU, memoria, EXE e dipendenze.
3. Pulizia del codice solo dopo stabilizzazione: ridurre opzioni storiche/esposizione duplicata, conservando GP36 congelato. Non perdere il motore grafico storico; definirne esplicitamente il supporto e la parita'.
4. Rilascio Windows chiaramente delimitato, rebuild deterministico, manifest/hash/packaging, manuale corrente e regressione generale su Linux per il percorso C11. ELF64 diretto e self-hosting: roadmap successiva, non fingere di averli completati.
Gate D unico: build da sorgenti puliti, suite consolidata e benchmark isolato, regressioni Windows e Linux per i backend supportati, controlli sulle mitigazioni PE, documentazione e manifest del pacchetto estratto.
GO 1.0 solo quando i 4 gate sono PASS e ogni limite fuori scope e' dichiarato; altrimenti HOLD con blocker preciso.

## Regola operativa: grandi passi, pochi gate
- Nessun altro checkpoint GPxx per una piccola ottimizzazione: usare Macro A/B/C/D e consegnare risultati funzionali.
- Niente microtest continui o video/screenshot: analisi e implementazione per milestone, poi una verifica integrata per macrofase. I controlli rapidi necessari alla compilazione durante lo sviluppo non vengono spacciati per nuovi gate.
- Fermare e correggere i veri blocker, non aggiungere funzionalita' su un IR incoerente.
- Conservare GP36 e gli archivi; nessuna pulizia distruttiva prima del gate di release.
- Tracciare per ogni milestone: revision/diff, file interessati, API pubbliche cambiate, workload, esito, metriche e limiti non verificati.

## Decisione al 17 novembre 2026
GO alla Macro A. NO-GO alla sequenza "aggiungere solo HeapFree, poi liste/mappe, poi ottimizzare il PE" senza unificazione semantica. NOD3 1.0 HOLD.

## Avanzamento Macro A — 2026-11-17 (implementazione effettiva)
- Sviluppo separato in `src/nod3c_unified_entry.c`, emettitore `src/nod3_ir36_c11_emit.h`,
  runtime `include/nod3_ir36_c11_runtime.h`: stessi IR tipizzati verso PE64 e C11.
- Nuovo export `--ir36-ir`, schema `N3TIR36-v1`, con firme, types, locals, ops, literal
  bytes esadecimali e immediate come stringhe.
- Un gate integrato PASS, eseguito sul Windows reale: 4 applicazioni (testo/ricorsione/file,
  stato, stdin, 64MiB), stesso stdout/exit/effetti; 4 EXE nativi byte-identici al vecchio GP36;
  una fixture comune passa anche `--general` + C11; originale compiler e ZIP non modificati.
- File temporanei del gate eliminati, build di sviluppo contiene solo EXE e ricevuta SHA-256.
- Prove documentate in `MACRO_A_IMPLEMENTATION.md` e
  `build_general/unified/MACRO_A_DUAL_BACKEND_GATE.json`.
- **Gate A complessivo ancora HOLD**: il parser del corpo General resta indipendente; tipi
  `num`, `nil`, `any`, collezioni e semantica I/O generale non sono coperti. Non dare
  per raggiunta la parita' totale o la release 1.0.
- **Prossimo grande passo**: unificazione del lowering dei corpi delle funzioni General
  sul medesimo IR semantico (tipi tagged, conversioni, errori e future radici GC) e porting
  delle feature General in un blocco organico, poi il gate A finale. Evitare piccoli GPxx.
