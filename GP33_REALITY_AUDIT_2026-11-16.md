# NOD3 — Audit indipendente GP33 (16 novembre 2026)

Ambiente: Windows 11 dell'utente, D:\PROJECTS\NOD3_GP22_WIN.
Tipo di lavoro: audit di sorgenti ed eseguibili esistenti; NON modifica la semantica del compilatore. Nuovi controlli svolti tramite script Node headless che compilano ed eseguono programmi reali.

## Verdetto sintetico

**GO per il prototipo di compilatore nativo diretto Windows x64 su un sottoinsieme numerico tipizzato.**
**NO-GO rispetto all'obiettivo completo di linguaggio general-purpose nativo autonomo che superi i compilatori esistenti.**
**HOLD produzione/1.0.**

GP33 e' una tecnologia reale: usa parser General e IR N3TIR-body-v2 con liveness GP32; l'emettitore PE64 diretto mantiene un valore temporaneo in RAX e fonde alcuni confronti/salti. Produce EXE veri senza invocare MSVC per il *programma target*. GP33 stesso e' stato costruito usando MSVC, quindi il sistema non e' self-hosted.

La funzione General piu' completa genera C11 ed ha ancora bisogno di compilatore esterno. Le due app General usate nel nuovo audit vengono respinte da --ir33-native ma compilate/eseguite correttamente da --general + MSVC.

## Inventario ispezionato

- Compiler GP33: 411.648 byte, in build_general\gp33_ir\nod3c_gp33.exe.
- Sorgenti src/: 12 file, 254.089 byte, circa 5.622 righe contando anche righe vuote.
- Include/: 3 file, 52.388 byte (circa 1.169 righe).
- Il checkout al checkpoint aveva 74 file e 1.178.599 byte; l'audit ha aggiunto script e ricevute, quindi non trattare questi numeri come inventario post-audit.
- ZIP GP33 congelato: 330.737 byte, 59 file, SHA256 e47d4b53705c4a80dffb549be279b87df97ab20b7484b645cc1195411a47a218.
- Manifest storici 918 file verificati dal precedente gate; non e' stata rieseguita una nuova scansione completa dei 918 file in questo audit.
- Non e' visibile una cartella .git nel progetto ne' alla radice di D:\PROJECTS; backup ZIP e manifest NON equivalgono a controllo versione evolutivo.

## Gate precedenti verificati per codice e ricevute

- 62 programmi nativi correct stdout/exit rispetto a GP32, 14 invalidi respinti.
- 480 confronti signed con oracle BigInt, GP33 PE, GP32 PE e C11 concordi.
- 17 programmi su cui GP33 in modalita' GP32 genera IR/C11/PE identici byte-per-byte.
- Ricostruzione da ZIP con MSVC /Brepro, compilatore byte-identico. Le tre suite dallo ZIP erano state realmente eseguite.
- Nessun fuzzing prolungato, nessun benchmark su CPU isolata o prova su Linux del codice corrente, nessuna qualifica generale ABI/unwind.

## NUOVO benchmark indipendente: stesso algoritmo e stesso output

Tutti i risultati sono stati verificati. Mediana 13 processi Windows alternati, millisecondi (startup incluso).

| Variante | loop 12 milioni | branch 6 milioni |
| --- | ---: | ---: |
| NOD3 GP33 PE64 | 87.441 | 76.043 |
| C11 generato dall'IR NOD3, MSVC /O2 /MT | 69.773 | 65.128 |
| C idiomatico indipendente, MSVC /O2 /MT | 71.105 | 51.704 |
| C idiomatico indipendente, MSVC /O2 /MD | 71.548 | 53.487 |

**Correzione metodologica cruciale:** nei vecchi benchmark "C11 /O2" indicava C11 *generato da NOD3*, non C idiomatico scritto indipendentemente. Non rappresentava quindi un riferimento generale per "il miglior C".
Nei due input specifici, C indipendente con /MT e' circa 1.23x e 1.47x piu' veloce di GP33, confrontando mediana su mediana.
Il benchmark usa calcoli che restano entro il range sicuro; non certifica uguaglianza di tutti gli errori fuori da questo dominio.

## Dimensioni e altro confronto C (stesso output)

- GP33 EXE PE: 2.048 B.
- C /MD con runtime dinamico: 9.728 B, dipendenze esterne.
- C /MT con runtime statico: 140.288 B.
- C scritto indipendentemente, senza CRT, con WriteFile/ExitProcess Windows e /NODEFAULTLIB /GS-: 2.560 B.
- Nel benchmark separato di 13 run della variante senza CRT, GP33 91.249 / 81.784 ms e C lean 77.350 / 56.569 ms (loop/branch). Sono misure di una seconda sessione.
- GP33 ha vantaggio di 512 B su questo specifico PE C minimale; la differenza e' un settore di allineamento file e NON prova di record generale. Il C minimale disabilita /GS e non garantisce proprieta' di sicurezza comparabili. Non e' una prova di equivalenza ABI/relocation/sicurezza.

## Audit PE header e writer

GP33: Windows x64 PE32+, NX_COMPAT impostato, DYNAMIC_BASE non impostato, directory delle relocazioni base vuota, base immagine fissa 0x140000000. La sezione codice e' limitata da N_CODE=32768 byte e la sezione dati N_DATA=4096. Il writer importa da KERNEL32.dll soltanto GetStdHandle, WriteFile ed ExitProcess; NON espone normali API nativi per file/input/rete/GUI/allocazione a runtime. Il flusso Win64 delle funzioni non ha ancora un metadata unwind di produzione.

N.B. sul C senza CRT il flag DYNAMIC_BASE appare attivo ma la directory delle relocazioni risulta vuota: non dedurre da quel flag da solo che ASLR funzioni.

## NUOVE prove General end-to-end

Sorgenti originali examples/general/mod_main.n3 e recursive_and_collection.n3:
- --general emette C e MSVC produce due EXE da 203.264 e 205.824 B.
- I due EXE sono stati realmente eseguiti e producono rispettivamente "red 3 distinct 3" e "fib7=13 / counts 3 5".
- --ir33-native rifiuta correttamente entrambi: non puo' trasformare le stesse applicazioni General in PE64 diretto.
- Il corpus 49/49 GP21/LINUX riportato in documentazione e' STORICO, non una qualifica multipiattaforma ripetuta su questi esatti sorgenti GP33.

## Lacune concrete

1. **Prodotto e rappresentazione:** due percorsi incompatibili in copertura: il General C11 e il PE statico int/bool. Un’app CLI realistica con stringhe, file o strutture dinamiche non usa ancora il nuovo nativo.
2. **Prestazioni:** GP33 spesso migliora GP32, ma non batte il C indipendente sui due carichi lunghi. C ottimizzato ha vantaggio anche sul codice generato da NOD3 in alcuni esempi, ma non in tutti.
3. **Dimensione:** il vantaggio sul target e' reale ma il writer sacrifica metadata PE e opzioni runtime. L'EXE piu' piccolo non e' automaticamente il migliore.
4. **Sicurezza:** niente reloc/ASLR, metadata Win64 unwind, guard profondita' ricorsione, qualifica fuzz e nessuna release di produzione.
5. **Portabilita':** solo Windows AMD64 per il backend nativo diretto, nessuna certificazione attuale ELF64.
6. **Debito tecnico:** GP30 legacy e GP31 e GP32 vengono inclusi insieme; metodi diversi e duplicazioni, non SSA/regalloc globale. README principale aggiornato, ma GENERAL_LANGUAGE.md e GENERAL_RELEASE_SCOPE.md conservano checkpoint GP01/GP21 e affermazioni ormai datate. tests/GP32_FINAL_ACCEPTANCE.test.cjs permane nella cartella attiva, ma cerca build_general/gp32_ir che e' stata archiviata.
7. **Rilascio:** repository Git locale non visibile; nessuna CI attuale individuata; test e ricevute si concentrano sul subset nativo anziche' una matrice multipiattaforma del General.

## Percorso raccomandato (ordine di valore)

**Gate A — Dichiarare il target reale.** Se l'obiettivo principale e' il PE compatto, puntare a compilare applicazioni reali con I/O, stringhe e memoria, non solo numeri stampati. Per ogni caso dichiarare il contratto esatto, API OS necessarie e limiti sicurezza.

**Gate B — Baseline indipendenti.** Fissare una suite riproducibile con C scritto indipendentemente (/O2 /MT, /MD e CRT-free), incluse memoria, tempo totale, CPU time, byte EXE, codice .text, import/dipendenze e flags ASLR/NX. Non chiamare "C" soltanto il C generato da NOD3.

**Gate C — Codegen serio.** Solo dopo baseline: introduzione registri virtuali multi-valore, liveness e allocazione registri fisici, constant folding e ottimizzazioni dei cicli senza perdere safe-int semantics. Tenere GP33 congelato come oracle. Evitare altri prefissi GP34/35 per micro-passaggi.

**Gate D — Produzione.** PE relocation/ASLR/unwind, protezione stack, no fixed 32-KiB cap, test fuzz e compatibilita' reali, build Linux se richiesta, semplificazione pipeline, controllo versione e release docs coerenti.

**Decisione attuale:** GP33 GO come proof-of-concept compatto e corretto sul subset; NO-GO sul battere C e sul Native General; HOLD per prodotto/release 1.0. Non raccomandata ulteriore pulizia distruttiva o promozione di release sulla base dei benchmark precedenti.
