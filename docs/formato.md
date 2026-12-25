# Formato BTS1

Tutti i numeri sono `ULONG` big endian. I tempi sono tick EClock dall'inizio della ripresa.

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
