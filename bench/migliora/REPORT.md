# Fronte D — prestazioni reali + sicurezza ostili + strumenti

Audit fresco su head d97985d. Perimetro rispettato: nuovi file solo
in `bench/migliora/`, cure in `std/idiom.n3`, `std/text.n3`,
`std/path.n3`, `std/fs.n3` (std non-pack) e `tools/`. Nessun
tocco a src native, spec, README.

Strumenti dell'audit (in questa cartella):

- `bench_std.n3` + `run_bench.py` — workload da programmi veri
  (log tokenisation, raggruppamento vendite, report, glob su
  directory da 4000 file), CPU-time mediano di 3 run (il wall
  clock della VM condivisa è rumore).
- `hostile_probes.py` — 14 probe ostili capability/pack/std/tools;
  prima delle cure: 9 VULN, dopo: 14 OK.
- `differential.n3` — semantica prima/dopo: output "before" è
  prefisso byte-identico dell'output "after" (le righe in più
  erano crash/hang prima). Glob inoltre fuzzato contro la vecchia
  implementazione rinominata: 30000 casi, 0 mismatch.
- `test_migliora.py` — gate: probe tutte OK + righe differenziali.

## Prestazioni (CPU mediano, ms)

| workload | prima | dopo | note |
|---|---:|---:|---|
| words 20k righe log (~2 MB) | **crash** list too large | 188 | `chars()` materializzava 1 stringa/byte: oltre il cap 1M `words()` moriva anche con poche parole. Scan diretto con slice per parola. |
| ints 20k righe | 193 | 212* | *rumore VM; una variante senza `contains()` misurava peggio (265) ed è stata scartata, codice originale ripristinato. |
| group 120k righe | 514 | 435 | `group_count`/`group_sum`/`sum_by` senza lista-colonna intermedia, update mappa diretto. |
| count 120k | 170 | 130 | `count_by` update diretto invece di `inc_key`/`get_or`. |
| sort_desc 60k | 1044 | 210 | Niente closure comparatore a ogni confronto: merge stabile crescente + gruppi a chiave uguale emessi al contrario (stabilità identica). |
| report 20k righe | 173 | 122 | `str(cell)` una volta per cella (era fino a 3) + `pad_right` via `repeat_str`. |
| stats 100k x20 | 40 | 13 | Un passaggio invece di quattro (sum+mean+min+max), stesso ordine di accumulo. |
| fs_glob+fs_walk 4000 file | 666 | 30 | Insertion sort O(n²) sostituito da `sort_str` (merge). A 8000 file il prima non finiva in 60 s di wall. |
| globmatch 200k | 2362 | 880 | Matcher iterativo (sotto), costanti `_pc` hoisted in locali. |
| nod3pkg install 25 MB | 240 | 182 | `verified_files()` girava due volte (stage + lockfile): riusato il manifest staged. Era anche un bug di integrità: il lock registrava gli hash della sorgente *dopo* lo swap, non dell'albero installato. |

Checksum di ogni workload identici prima/dopo.

## Sicurezza ostile — trovato e curato

1. **nod3proof certificava un effetto non dichiarato** (il più
   serio). Il compilatore risolve `import sort;` in
   `<prog>/std/sort.n3` prima che in `$NOD3_HOME/std`; la proof
   (emitter e verifier) guardava solo lo std vero. Un progetto con
   `std/sort.n3` locale che chiama `try_read_text` otteneva
   `OK effects=0 capabilities=(none)` mentre il compilatore
   compilava lo shadow. Risoluzione allineata al compilatore in
   entrambe le sezioni (anche quoted: niente fallback ROOT/basename
   che il compilatore non ha). Stesso allineamento in
   `nod3lint.resolve_import` (lì l'impatto era solo findings
   sbagliati su import shadowati).
2. **nod3pkg: symlink subdir** — files espliciti `link/secret.n3`
   con `link` symlink impacchettavano file fuori dal pacchetto
   (controllato solo il componente finale). Ora ogni componente.
3. **nod3pkg install**: `vendor/` o `.nod3/packages/` symlink
   redirigevano l'install fuori dal progetto; `nod3.lock.json`
   symlink veniva sovrascritto attraverso il link. Rifiutati,
   come già il dest per-pacchetto. Lockfile ostile
   (`installed_in: "/etc"`, nomi `../../x`) validato in
   `_load_lock` e non più riportato avanti nell'install.
4. **nod3pkg gen**: `intent`/`doc` con newline iniettavano codice
   top-level nel modulo generato (oltre il rifiuto
   import/capabilities nei body): appiattiti a commento su una
   riga. `--force` su `main.n3` symlink sovrascriveva il target:
   rifiutato. `expect: Infinity/NaN` rifiutato.
5. **nod3pkg robustezza definita**: versione con 5000 cifre =
   traceback `ValueError` (limite conversione int) → rifiuto
   definito (componenti ≤18 cifre); JSON annidato profondo
   (manifest/lock/index/schema) → rifiuto, non `RecursionError`;
   catena dipendenze lunga → DFS iterativo; `pack -o` sopra un
   file del pacchetto o symlink → rifiuto; pool `--from` con
   entry symlink → rifiuto; registry: nome archivio con `/`
   rifiutato, profondità grafo cappata; publish/keygen attraverso
   symlink rifiutati (keygen O_EXCL, anche symlink penzolante).
6. **std glob esponenziale**: `glob_match("*a*a*a*a*a*a*a*b",
   48×"a")` non finiva (backtracking ricorsivo su ogni split di
   ogni star). Matcher iterativo star-backtracking
   O(len(p)·len(n)) worst case, semantica classi/`[` letterale
   invariata (fuzz 30k vs vecchia implementazione).
7. **std pad vuoto**: `pad_left("x",10,"")` loop di push fino a
   crash "list too large". Ora valore definito: ritorna `s`.
   Overshoot multi-byte invariato.
8. **std fs_walk**: budget 1M entry visitate (`walk_too_large`) +
   profondità 128 (`walk_too_deep`) come errori definiti. Su
   POSIX un ciclo di symlink finiva già in `open_failed` (ELOOP)
   dopo secondi di esplorazione a branching; il budget limita il
   lavoro in ogni caso e copre cicli junction-style senza ELOOP.
   `try_stat` non distingue symlink da directory: visited-set non
   esprimibile in std (residuo, sotto).
9. **tools temp prevedibili**: lint/lsp/dbg/repl scrivevano temp
   `.nod3*-<pid>.n3` accanto al sorgente: un symlink piantato a
   quel nome redirigeva la scrittura su un file vittima. Helper
   `create_temp_sibling` O_EXCL + nome casuale in
   `nod3tools_common`, usato dai quattro.
10. **nod3_agent**: replay di snapshot ostile con
    `initial: {"../victim.txt": ...}` scriveva byte scelti fuori
    dalla temp dir → rifiuto `unsafe_snapshot_path` prima di
    scrivere. `tree_state` non segue più symlink (contenuti fuori
    workdir non finiscono nello snapshot). Quote da snapshot/CLI
    validate e cappate (wall negativo crashava, wall enorme
    rimuoveva il timeout).

Probe già OK prima (nessuna cura, verificato): alias di builtin
effetto (proof rifiuta, il linguaggio non li rende first-class),
zip-slip/extra/duplicati in nod3pkg, hash tamper, cicli e
conflitti di dipendenza.

## Gate rilevanti eseguiti

- `tests/package_integration.py` 39/39 PASS
- `tests/leve_proof_integration.py` 62 PASS, 0 FAIL
- `tests/superare_tooling_integration.py` 35/35 PASS
- `tests/agent_integration.py` 12/12 PASS
- parity case `std_fs_glob` (con fixture), `std_path`,
  `std_list_map_filter`, `std_sort`: output atteso
- `std_demo.n3` run completo rc=0; `nod3lint` sui 4 std toccati:
  0 findings (std non è fmt-canonico di suo, prima come dopo)

## Residuo dichiarato

- `fs_walk` segue i symlink per costruzione: senza un lstat/
  identità inode dal native, un ciclo costa fino al budget
  (errore definito, non hang) e un symlink a una directory
  sorella duplica i file elencati. Cura vera = builtin native
  (fuori perimetro).
- TOCTOU residuo ovunque si controlli `is_symlink` prima di
  scrivere (pkg install/gen/publish): chi può scambiare il file
  tra check e scrittura ha già scrittura nella directory; i
  rifiuti chiudono il caso piantato-a-riposo, che era quello
  dimostrato.
- `nod3pkg gen`: il body è codice dell'autore dello schema e i
  test lo eseguono in verifica — per design; l'injection chiusa
  è quella via campi-prosa (intent/doc).
- `words()` resta O(n) slice per byte: un builtin di split su
  whitespace lo renderebbe C-speed, ma è superficie linguaggio
  nuova (fuori perimetro).
- Misure CPU su VM condivisa: ±20% tra run; gli ordini di
  grandezza (glob, sort_desc, stats, words-crash) sono stabili,
  i miglioramenti piccoli (group/count/report) sono direzionali.
