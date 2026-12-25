# Formato delle riprese

Tutti i numeri sono big endian. I tempi sono `ULONG` in tick EClock dall'inizio della ripresa.
Il lettore e' `host/screentape/parse.py`, che apre entrambe le versioni.

# BTS2

Scritto dalla fase 2 in poi, mentre la ripresa e' in corso.

## Intestazione (32 byte)

| Offset | Campo |
|---|---|
| 0 | `'BTS2'` |
| 4 | versione: 2 |
| 8 | larghezza in pixel |
| 12 | altezza in pixel |
| 16 | tick EClock al secondo |
| 20 | 12 byte a zero |

Seguono i chunk: `ULONG tipo, ULONG lunghezza`, poi i dati allineati a 8. La lunghezza non
comprende i byte di allineamento, il cui contenuto non conta. Un tipo sconosciuto si salta.

I chunk audio sono in ordine di tempo tra loro, e cosi' quelli video; audio e video tra loro
no, perche' passano da due buffer diversi.

## `AUDI`

`tempo, tipo AHI, Hz, volume (16.16), posizione (16.16, 0x8000 = centro), link,
richiesta, porta`, poi i campioni.

- Il tempo e' quello in cui il blocco e' stato inviato ad AHI, non quello in cui suona.
- `link` e' `ahir_Link`: l'indirizzo della richiesta dopo la quale questa deve suonare, o 0.
- `richiesta` e' l'indirizzo di questa richiesta. Quando ricompare, il blocco precedente con lo
  stesso indirizzo e' gia' finito: serve a ricostruire i tempi veri.
- `porta` e' la porta di risposta e distingue i programmi.

## `VIDE`

`tempo, numero di righe`, poi per ogni riga quattro `UWORD` `y, x, pixel, compressi` e i dati
allineati a 4. Se `compressi` e' 0 i dati sono i pixel RGB, 3 byte ciascuno. Altrimenti sono
`compressi` byte, da leggere cosi': un byte `c`, poi `c + 1` pixel diversi se `c` < 128,
oppure un pixel da ripetere `c - 126` volte. Per ogni riga c'e' solo il tratto dal primo all'ultimo pixel
cambiato. Tutto il resto e' uguale al fotogramma prima; prima del primo l'immagine e' nera. I
fotogrammi senza modifiche non vengono scritti.

## `DONE`

`durata, fotogrammi ripresi, fotogrammi persi, blocchi audio, blocchi audio persi, 0`. E'
l'ultimo chunk. Se manca, la ripresa si e' interrotta: tutto quello che c'e' prima e' valido.

# BTS1

Il formato del prototipo, che scriveva tutto alla fine. Tutti i campi sono `ULONG`.

## Intestazione (24 byte)

| Offset | Campo |
|---|---|
| 0 | `'BTS1'` (0x42545331) |
| 4 | larghezza in pixel |
| 8 | altezza in pixel |
| 12 | tick EClock al secondo |
| 16 | byte della sezione audio |
| 20 | byte della sezione video |

Segue la sezione audio, poi quella video.

## Blocco audio

`tempo, tipo AHI, Hz, volume (16.16), lunghezza in byte, link`, poi i dati allineati a 4.

- Il tempo e' quello in cui il blocco e' stato inviato ad AHI, non quello in cui suona.
- `link` e' il puntatore `ahir_Link` originale: conta solo se e' zero o no.
- La lunghezza non comprende i byte di allineamento.

## Fotogramma

`tempo, numero di righe cambiate`, poi per ogni riga: `indice della riga` e i pixel RGB
(3 byte ciascuno), allineati a 4. Le righe assenti sono uguali al fotogramma prima; prima
del primo fotogramma l'immagine e' nera.
