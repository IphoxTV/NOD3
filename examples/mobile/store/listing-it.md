# Scheda Play Store — bozza IT (Blocco E, non pubblicata)

Limiti Play: titolo max 30 caratteri, descrizione breve max 80,
descrizione completa max 4000. Verificati da
`tests/android_blocco_e_integration.py`.

## Titolo (max 30)
NOD3 Sensor

## Descrizione breve (max 80)
Sensore simulato NOD3 nativo: soglia, allarmi, audio e accelerometro.

## Descrizione completa (max 4000)
NOD3 Sensor è l'app dimostrativa del linguaggio NOD3 su Android:
un unico programma NOD3 compilato in codice nativo, senza
Java/Kotlin e senza runtime da installare.

Un sensore simulato deterministico produce 200.000 campioni;
l'app mostra media, picco, allarmi e otto barre per bucket.
Trascina per cambiare la soglia di allarme, tieni premuto per
ascoltare un tono la cui altezza segue la percentuale di
allarmi, fai doppio tap per una singola sonda di rete esplicita.
L'accelerometro del dispositivo, quando presente, viene mostrato
in tempo reale; il contatore delle esecuzioni resta nello storage
privato dell'app e un report può essere esportato con il tasto E.

Nessun account, nessuna pubblicità, nessuna raccolta dati: la
rete viene usata solo su gesto esplicito dell'utente. Codice e
documentazione nel repository NOD3 (docs/mobile.md).

## Categoria / tag (proposta)
Strumenti / Sviluppo. Nessuna pubblicità. Nessun acquisto in-app.
