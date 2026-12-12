# Audit maturità NOD3 — parte A: gestionale magazzino/ordini

Programma vero multi-modulo scritto da utente esterno (solo
`LLM_SPEC.md` + `BUILDING.md` + `std/README.md` + `docs/idee.md`),
con gemello Python a comportamento identico. Attriti e numeri in
[ATTRITI-A.md](ATTRITI-A.md); misure grezze in `risultati/misure.json`,
trascrizione degli scenari in `risultati/scenari.txt`.

## Struttura

- `gestionale.n3` — CLI (14 comandi), capability `bench/maturita`
- `moduli/util.n3` — result-map, soldi/percentuali, tabelle, merge sort
- `moduli/modelli.n3` — record, schemi JSON, validazione, conversioni
- `moduli/io_dati.n3` — import CSV/JSON, stato JSON atomico, export CSV
- `moduli/logica.n3` — prezzi/IVA/sconto, credito, evasione, riordino, ABC
- `moduli/report.n3` — report/elenco/fattura/stats/movimenti testuali
- `moduli/autotest.n3` — 72 asserzioni con `std/test`
- `python/` — gemello Python, stessi moduli e stesso output
- `dati/` — campione (24 prodotti/8 clienti/10 ordini), dataset invalidi,
  dataset medio (1.500/150/800) e grande (5.000/500/3.000) generati da
  `genera_grande.py` (seed fisso)
- `misura.py` — harness: build, 40 scenari su entrambe le
  implementazioni, confronto stdout/exit/file per sha256, tempi, conteggi
- `probe_scala.n3` — misura isolata `parse_json`/`parse_csv`

## Esecuzione (dalla radice del repo)

Le capability sono relative alla cwd: lanciare sempre dalla radice.

```sh
python3 tools/nod3.py build bench/maturita/gestionale.n3
./build_general/gestionale aiuto
./build_general/gestionale autotest
./build_general/gestionale importa \
  --prodotti bench/maturita/dati/prodotti.csv \
  --clienti bench/maturita/dati/clienti.json \
  --ordini bench/maturita/dati/ordini.json \
  --stato bench/maturita/lavoro/stato.json
./build_general/gestionale report --stato bench/maturita/lavoro/stato.json
./build_general/gestionale fattura --stato bench/maturita/lavoro/stato.json --ordine O3
./build_general/gestionale evadi --stato bench/maturita/lavoro/stato.json --ordine O3 --simula
```

Gemello Python (stessi argomenti e output):

```sh
python3 bench/maturita/python/gestionale.py aiuto
```

Misura completa (build + 40 scenari + confronto; ~2 minuti, dominati
dal parsing JSON dello stato medio in NOD3):

```sh
python3 bench/maturita/misura.py
```

## Risultato in breve

40/40 scenari con stdout ed exit identici, file prodotti identici per
sha256. NOD3: 2.163 righe (+9,8% vs Python; +17,4% righe di codice,
+20,2% token stimati). A dati piccoli l'exe NOD3 è 5–7× più veloce di
Python per invocazione; a dati medi/grandi il `parse_json` della std
(quadratico) lo rende 60–530× più lento. Dettagli e attriti ordinati
per gravità in [ATTRITI-A.md](ATTRITI-A.md).
