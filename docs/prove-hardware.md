# Prove su Amiga veri

I programmi di prova si compilano con `make amiga-tests`:

- `ahistress ID SECONDS BYTES`: suona blocchi muti pieni del byte `ID`. Se ne avviano piu'
  d'uno durante una ripresa, poi `tests/amiga/check_stress.py RIPRESA ID...` controlla che
  nessun blocco sia mescolato.
- `overpatch SECONDS`: modifica `BeginIO` di ahi.device sopra btsrec e poi la rimette.

## Fase 1, 25.12.2026, Vampire (68080, OS 3.2, AHI 4.180, AmiKit, 1280x720)

| Prova | Risultato |
|---|---|
| Ripresa di 8 s con la voce di `Say` | 13 blocchi, 146 fotogrammi, MP4 montato correttamente |
| Tre `ahistress` insieme, 8 s | 527 blocchi, nessuno mescolato |
| CTRL-C con due programmi che suonano | File salvato, 243 blocchi integri |
| Argomenti mancanti o fuori limite, finestra assente | Messaggio e codice 10 o 20, nessun file |
| `overpatch` gia' presente prima della ripresa | Ripresa normale, patch tolta |
| `overpatch` avviato durante la ripresa | File salvato, codice 5, patch inattiva lasciata |
| Ripresa successiva con quella patch ancora presente | Audio registrato una volta sola |
| Ripresa dopo che `overpatch` e' uscito | Patch tolta, vettore originale verificato in memoria |
| 100 riprese di 1 s con due programmi che suonano | Nessun errore, ultima ripresa integra |

**Memoria.** Ogni ripresa lascia occupati circa 100-150 byte. Non sono di btsrec: 100 avvii di
`overpatch`, che usa solo `SetFunction()`, ne lasciano 11224, mentre 100 aperture di
ahi.device senza `SetFunction()` ne lasciano circa 1000. Su questo sistema `SetFunction()` e'
a sua volta modificata.

**Da ricordare.** Per lo stesso motivo il valore restituito da `SetFunction()` non e'
affidabile: `patch.c` legge sempre il vettore nella tabella dei salti.

**Non provato.** Il rifiuto di un secondo btsrec (il primo occupava gia' la memoria), macchine
68040/060, schermi a 15/16 bit.
