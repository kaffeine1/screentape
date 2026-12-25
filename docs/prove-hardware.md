# Prove su Amiga veri

I programmi di prova si compilano con `make amiga-tests`:

- `ahistress ID SECONDS BYTES`: suona blocchi muti pieni del byte `ID`. Se ne avviano piu'
  d'uno durante una ripresa, poi `tests/amiga/check_stress.py RIPRESA ID...` controlla che
  nessun blocco sia mescolato.
- `movewin SECONDS ROWS`: finestra "Say" con una barra in movimento, alta `ROWS` righe.
- `walkwin`: finestra "Walk" che si sposta, rimpicciolisce e si chiude.
- `synctest COUNT`: lampi e bip simultanei; `tests/amiga/check_sync.py VIDEO.mp4` ne misura la
  distanza nel video montato.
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

## Fase 2, 25.12.2026, stesso Vampire

| Prova | Risultato |
|---|---|
| 8 s a 20 fotogrammi/s in `RAM:` | 160 fotogrammi esatti |
| Secondo btsrec durante la ripresa | Rifiutato, nessun file |
| Finestra 392x309 che cambia tutta, su `Storage:`, senza compressione | 73 fotogrammi in 20 s, 171 persi e segnalati (il disco regge circa 650 KB/s), nessun blocco audio perso |
| La stessa, con la compressione | 401 fotogrammi in 20 s, nessuno perso |
| 10 minuti su `Storage:` con tre programmi che suonano | 41513 blocchi tutti integri, 11694 fotogrammi, nessuno perso, file di 22 MB |

Nei 10 minuti mancano circa 300 fotogrammi su 12000: btsrec girava a priorita' -5 e una volta e'
rimasto fermo 2,4 s. La cadenza dipende dalla priorita' della Shell da cui parte.

## Fase 3, 25.12.2026, stesso Vampire

| Prova | Risultato |
|---|---|
| `synctest 12` ripreso a 25 fotogrammi/s, video a 50 | Immagine tra -9 e +18 ms rispetto al suono |
| Lo stesso, video a 25 | Tra -29 e +7 ms |
| Due `ahistress` e la voce di `Say` insieme | Tre flussi distinti, 584 blocchi, nessuno perso |

Con blocchi di soli 68 ms AHI ne accettava uno ogni 140 ms: le pause che si vedono in `info` sono
vere. Il ritardo tra AHI e l'altoparlante non e' misurato.

**Non provato.** Macchine 68040/060, schermi a 15/16 bit, audio a 32 bit da un programma vero.

## Fase 4, 25.12.2026, stesso Vampire

| Prova | Risultato |
|---|---|
| `WINDOW w#?k` su `walkwin` | Seguita mentre si sposta; rimpicciolita, il resto e' nero; alla chiusura il file e' completo, codice 0 |
| Area di 100x50 | 60 fotogrammi in 3 s |
| Schermo intero 1280x720 | 25 fotogrammi in 5 s, fino a 251 ms l'uno |
| Titolo, schermo, area o tasto sbagliati | Messaggio e codice 20, nessun file |
| `WINDOW` insieme a un'area | Messaggio e codice 10 |
| Secondo btsrec | Rifiutato, codice 20 |
| `WAIT` e `ctrl alt r` due volte | Parte e si ferma; 15 blocchi audio integri |
| 20 riprese di un secondo | Nessuna libreria lasciata aperta, meno di 2 KB in meno |

La prima versione lasciava `dos.library` aperta una volta per ripresa: `CxBase` e' la variabile che
libnix usa per chiudere le librerie, e btsrec la azzerava.

**Non provato.** Remove, Disable ed Enable da Exchange, `PUBSCREEN` con uno schermo diverso dal
Workbench, finestre in parte fuori dallo schermo.

## Pacchetto 0.5, 25.12.2026, stesso Vampire

LhA 2.15 lo controlla e lo estrae; `Version` riconosce programma e guida; il programma estratto
registra; MultiView apre la guida; icon.library legge le due icone.

**Non provato.** L'apertura della cartella da Workbench (qui c'e' Directory Opus), le altre pagine
della guida a video, una macchina non di sviluppo.
