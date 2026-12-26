# Prove su Amiga veri

Fino alla 0.7 il programma si chiamava btsrec (`btsrec`, `btsrecGUI`): le prove di allora usano quei
nomi.

I programmi di prova si compilano con `make amiga-tests`:

- `ahistress ID SECONDS BYTES`: suona blocchi muti pieni del byte `ID`. Se ne avviano piu'
  d'uno durante una ripresa, poi `tests/amiga/check_stress.py RIPRESA ID...` controlla che
  nessun blocco sia mescolato.
- `movewin SECONDS ROWS`: finestra "Say" con una barra in movimento, alta `ROWS` righe.
- `colscreen DEPTH SECONDS`: schermo pubblico con otto barre di colori noti;
  `tests/amiga/check_colours.py` li confronta con la ripresa.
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

**Non provato.** Macchine 68040/060, audio a 32 bit da un programma vero.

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

**Non provato.** Remove, Disable ed Enable da Exchange, finestre in parte fuori dallo schermo.

## Pacchetto 0.5, 25.12.2026, stesso Vampire

LhA 2.15 lo controlla e lo estrae; `Version` riconosce programma e guida; il programma estratto
registra; MultiView apre la guida; icon.library legge le due icone.

**Non provato.** L'apertura della cartella da Workbench (qui c'e' Directory Opus), le altre pagine
della guida a video, una macchina non di sviluppo.

## Dopo la revisione, 25.12.2026, stesso Vampire

| Prova | Risultato |
|---|---|
| Schermo intero, 32 s, due `ahistress` e `movewin`, su `Storage:` | 120 fotogrammi, 871 blocchi integri, ma il primo fotogramma rovinato sul disco: vedi sotto |
| `overpatch` avviato prima e finito durante la ripresa | Avviso e codice 5; la ripresa dopo registra l'audio (30 blocchi) |
| `PUBSCREEN colscreen` a 15 e 16 bit | Colori giusti entro la precisione dello schermo (7 su 255) |
| `PUBSCREEN colscreen` a 8 bit | Immagine sbagliata, codice 0: ora viene rifiutato |
| Schermo intero con `ChangeTaskPri 1` | Gli altri programmi quasi fermi: 3 blocchi audio al secondo, contro circa 15 a priorita' 0. Il consiglio vale solo per le finestre |

### Scritture grandi su `Storage:`

Il primo fotogramma intero (177 KB) arrivava rovinato: dal byte 1024 del file c'erano i dati che
dovevano stare 130560 byte (255 settori) piu' avanti. btsrec non c'entra, lo fa anche una `Write()`
normale (`tests/amiga/bigwrite.c`, 200000 byte, rilettura e confronto):

| Dove | Pezzi | Risultato |
|---|---|---|
| `RAM:` | 200000 | giusto |
| `Storage:` | 65536 | giusto |
| `Storage:` | 126976 | giusto |
| `Storage:` | 200000 | 143872 byte sbagliati, dal byte 1024 |

La causa e' il `MaxTransfer` di quella partizione, troppo alto per `2nd.scsi.device`
(rimedio: `MaxTransfer` a `0x1FE00`). btsrec ora scrive a pezzi di 64 KB
al massimo. Con la versione corretta, sempre su `Storage:`:

| Prova | Risultato |
|---|---|
| Schermo intero, 30 s, due `ahistress` e `movewin` | 114 fotogrammi, nessuna immagine rovinata, 821 blocchi integri, nessuno perso |
| `synctest`, 25 fps | Immagine rispetto al suono da +3 a +40 ms (un fotogramma dura 40 ms) |
| Cartella che non esiste | Messaggio e codice 20 |
| Memoria e librerie dopo tutte le prove | `ahi.device` resta aperto una volta: e' voluto, per la patch lasciata da `overpatch` |

## La finestra (`btsrecGUI`), 25.12.2026, stesso Vampire, MUI 5 (muimaster 21.227), in italiano

| Prova | Risultato |
|---|---|
| Finestra `Say`, voce sintetica, stop con `ctrl alt r` | 9,9 s, 174 fotogrammi, 15 blocchi audio, nessuno perso; btsrecGUI non si vede nelle immagini |
| Stop con il pulsante Ferma, dopo un secondo avvio di btsrecGUI | File completo, riepilogo giusto |
| Durata 10 secondi; tutto lo schermo | Si ferma da sola; circa 5 immagini al secondo, e il riepilogo lo dice |
| Titolo che cambia ogni secondo | La scelta resta, la ripresa parte |
| Titolo ``a #? (b) 'c' 50% ~[x]`` | Trovata la finestra giusta, file `a-b-c-50-x-01.dat` |
| Finestra chiusa durante la ripresa | File completo, il riepilogo dice perche' e' finita |
| Disco pieno (`RAD:`) | "Ripresa salvata, ma finita prima", il nome proposto passa al successivo |
| Nome gia' usato, anche dopo un cambio di cartella | Chiede se il nome e' scritto a mano, altrimenti prende il primo libero |
| btsrec mancante; un altro btsrec in funzione | Messaggio chiaro |
| Uscita durante la ripresa | Chiede; con `QUIT` da ARexx a finestra nascosta ferma, salva ed esce |
| Selettore della cartella aperto | Non si registra e non si esce finche' non si chiude |
| Avvio con `WBRun`, impostazioni ritrovate, menu | Funzionano; con queste preferenze MUI il menu si apre con il tasto destro sulla finestra |
| Pacchetto 0.6 estratto con LhA, avvio con `WBRun`, una ripresa | Funziona, senza niente di installato |
| Memoria, quattro aperture di fila | Circa 1,5 KB ogni volta, come un altro programma MUI |

**Non provato.** MUI 3.8, i testi inglesi a video, uno schermo piccolo, un Amiga con la pila predefinita di 4 KB
(il cambio di pila e' controllato solo nel codice compilato).

## Area con il mouse (0.7), 25.12.2026, stesso Vampire, in italiano

| Prova | Risultato |
|---|---|
| Area 220x250 disegnata da in basso a destra verso in alto a sinistra | 7,5 s, 150 fotogrammi, nessuno perso; il video coincide con quel punto dello schermo, senza scarto |
| Area 182x12, solo il titolo di una finestra | Registrata, video corretto |
| Tutto lo schermo da un angolo all'altro | Area 1280x720, compresi i bordi |
| Clic senza trascinare | Non sceglie niente, si puo' riprovare |
| Esc, tasto destro | Si torna indietro, scelta e riepilogo restano |
| Disegnare di nuovo | Si vede il riquadro di prima |
| Un'altra finestra si apre e si chiude sopra il disegno | Il disegno si completa da solo |
| Un'altra finestra diventa attiva durante il trascinamento | Il trascinamento si annulla, si puo' ricominciare |
| Secondo avvio di btsrecGUI durante il disegno | Il disegno si chiude, torna la finestra |
| `QUIT` da ARexx durante il disegno | Esce, lo schermo resta pulito |
| Ripresa di una finestra | Come prima |
| Memoria, quattro disegni di fila | Circa 1,7 KB ogni volta, come nascondere e mostrare la finestra senza disegnare (2 KB) |
| Pacchetto 0.7 estratto con LhA, avvio con `WBRun`, area disegnata e registrata | Funziona |

**Non provato.** Uno schermo piu' grande del monitor, il cambio di risoluzione con un'area gia'
disegnata (il controllo dell'area e' provato solo sul Mac), i testi inglesi a video.

## Il video MP4 sull'Amiga (0.9), 25.12.2026, stesso Vampire, in italiano

| Prova | Risultato |
|---|---|
| Ripresa originale (20 s, 394x296, 44100 Hz mono) | 8-9 s; file identico byte per byte a quello fatto sul Mac |
| Finestra `Say`, 11 s, con il video automatico | File identico a quello del Mac; immagine rispetto al suono da -15 a +12 ms |
| Finestra `Say`, 531 s, 10615 fotogrammi, chiusa durante la ripresa | Niente perso; video in 4 minuti e 20; da -25 a +25 ms su 462 bip, senza deriva; 11 MB |
| Tutto lo schermo a 1280x720, 131 s, 544 fotogrammi | Video in 109 s (188 s prima delle ultime ottimizzazioni) |
| Qualita' rispetto alla ripresa (PSNR) | 37 dB la finestra, 39 dB lo schermo intero |
| Ferma a meta' video | "Video interrotto", nessun file a meta', la ripresa resta |
| Chiudere la finestra durante il video | Chiede; Annulla continua, "Ferma ed esci" interrompe e cancella il video a meta' |
| Video di una ripresa gia' fatta, dal menu e con Amiga M | Funziona |
| Disco pieno (`RAD:`) | "Disco pieno", nessun file a meta' |
| Ripresa che non esiste, dalla Shell | "Oggetto non trovato", codice 10 |
| Finestra senza suono | Video senza traccia audio |
| Pacchetto 0.9 estratto con LhA, avvio con `WBRun`, ripresa e video | Funziona |

Nel video di 531 s le immagini sono identiche a quelle fatte sul Mac e in vamos. Nell'audio cambiano 24
blocchi AAC su circa 22900, al massimo di 13 su 32768: non si sente. La causa non e' stata cercata; e'
probabile un arrotondamento diverso della FPU del 68080.

**Non provato.** Un 68020-68060 vero, un Amiga senza FPU, MUI 3.8, una ripresa di un'ora, la memoria che
finisce durante il video (il caso dell'audio e' corretto e letto nel codice, non provocato).

## La finestra rifatta (0.10), 25.12.2026, stesso Vampire (MUI 5)

| Prova | Risultato |
|---|---|
| Misure in italiano | 326x451 all'apertura, 326x387 al minimo: sta in uno schermo 640x480 |
| Solo con la tastiera: freccia giu', Invio, Invio | Sceglie la finestra e la registra |
| Secondo avvio durante la ripresa | La finestra torna con il tempo nella barra; Invio ferma |
| Durata 10 secondi | La barra si riempie, "0:05 / 0:10", poi il video parte da solo |
| Tutti gli stati, dalla scelta al video pronto | Nessun elemento si sposta o cambia misura |
| Area disegnata dopo il tasto D | La riga compare nell'elenco, gia' scelta; "Registra" e' attivo |
| La finestra scelta si chiude | Lo dice, "Registra" si spegne |
| Nome con `/` e `:` | Rifiutato, il cursore torna nel nome |
| Titolo lunghissimo | Tagliato, la misura a destra resta |
| Doppio clic nell'elenco | Porta a "Registra", non fa partire niente |
| Help, aiuti sotto il puntatore, versione inglese | Funzionano, i testi inglesi ci stanno |
| Ferma durante il video | "Video interrotto", la ripresa resta |
| Pacchetto 0.10 estratto con LhA, avvio con `WBRun`, ripresa e video | Funziona |

**Non provato.** MUI 3.8, altri temi di MUI (con le cornici dei gruppi visibili), caratteri da 8
pixel, uno schermo 640x480 vero.

## Le lingue (0.11), 25.12.2026, stesso Vampire (locale.library 47.31)

| Prova | Risultato |
|---|---|
| Italiano dalle preferenze Locale, dal pacchetto estratto con LhA e avviato con `WBRun` | Funziona |
| Finestra in tedesco, francese, spagnolo, portoghese, portoghese del Brasile, olandese, svedese, danese, norvegese | Larga da 298 a 339 pixel, nessun testo tagliato |
| In tedesco: area disegnata, ripresa, video | Testi e tasti giusti |
| Polacco e russo | I codici sono giusti; le lettere no, perche' li' manca un font con quelle lettere |
| Catalogo cambiato con il programma gia' usato | Resta il vecchio in memoria fino a `Avail FLUSH`; una versione diversa invece viene riletta |

Le lingue diverse dall'italiano si sono viste con una versione di prova che prende la lingua da una
variabile: le preferenze Locale di quell'Amiga non sono state toccate.

Durante queste prove l'Amiga si e' bloccata due volte, senza guru, mentre uno strumento di controllo
remoto fotografava una finestra. La causa non e' nota; tutti gli avvii e le riprese successivi sono
andati bene.

**Non provato.** La lettura di un madrelingua; polacco e russo con i loro font e la loro tastiera.

## Pacchetto per Aminet (0.11, 25.12.2026)

`build/aminet/ScreenTape.lha`, compresso con `dist/lh5.py`, aperto con il LhA del Vampire: i file
nella cartella estratta sono tutti identici a quelli di partenza. Da li': avvio come dal Workbench,
finestra in italiano, guida, ripresa di 4 s dell'orologio (88 immagini, nessuna persa) e video MP4.
Senza suono: l'audio era stato provato con il pacchetto precedente della 0.11.

## Lettore, cartella, tasto stop e icone (0.12), 26.12.2026, stesso Vampire (MUI 5, AHI 4.180, Directory Opus 5)

| Prova | Risultato |
|---|---|
| `synctest` ripreso a 25 fps, guardato nel lettore, e la finestra del lettore ripresa a 50 fps | Immagine rispetto al suono da +10 a +49 ms (nella ripresa di partenza da -14 a +17) |
| Pausa, stop, spazio, cursore avanti e indietro, Esc | Funzionano, l'immagine e' sempre quella del momento |
| Fine della ripresa, poi ancora play | Si ferma sul tempo totale e riparte da capo |
| Tutto lo schermo a 1280x720, mentre si fa il suo MP4 | Mostrato a meta' misura, il video si completa |
| Iconify e uscita durante la riproduzione | Il lettore torna, in pausa; l'uscita e' pulita |
| Un .mp4 senza la sua ripresa | Messaggio chiaro |
| "Apri cartella" con Directory Opus | Si apre la cartella giusta, anche con spazi nel nome |
| Ripresa dalla finestra fermata con Amiga+R | File completo, il video parte da solo |
| Con `HOTKEY`: Amiga sinistro e destro con R, Esc, F10 | Fermano la ripresa |
| "Tasto stop" su Amiga S | Il destro ferma; il sinistro no, perche' AmiKit lo prende prima di ogni commodity e apre una Shell |
| Memoria e librerie dopo una riproduzione intera | 4,5 KB in meno, nessuna libreria rimasta aperta |
| Icona nuova sulla scrivania di Opus | A colori, con i bordi sfumati |

Prima di arrivarci la macchina e' ripartita da sola piu' volte: due errori del lettore, scritti in
`architettura.md` (`GetAttr()` e `MUIM_AskMinMax`), corretti.

**Non provato.** "Apri cartella" con il Workbench vero, il lettore senza AHI o con un disco lento, le
icone a quattro colori su un Workbench 3.1, MUI 3.8, il Caps Lock con il tasto stop.

## AmigaOS 4, 26.12.2026, Sam460 (460EX, Kickstart 54.57, AHI 6.6, Radeon, 1920x1080 a 32 bit con gli effetti)

Programmi nativi, compilati con `make os4 os4-tests`. Le prove nuove stanno in `tests/os4`.

| Prova | Risultato |
|---|---|
| `probe`: DoIO, SendIO e BeginIO da PPC e da 68k | Ognuna vista una volta sola, metodo originale rimesso |
| Tre `ahistress` PPC e tre 68k insieme, 8 s, 640x400 | 278 blocchi, tutti e sei gli ID, nessuno mescolato o perso, 160 fotogrammi su 160 |
| CTRL-C mentre tre programmi suonano | File salvato, nessun processo rimasto |
| `overpatch` prima e durante la ripresa | Riprese buone; resta un passaggio inattivo, come su OS 3 |
| 100 riprese di 1 s con due programmi che suonano (`runseg`) | Nessun errore |
| Memoria libera dopo altre 75 riprese, a riposo | Non cala. Subito dopo puo' sembrare di si': il sistema la restituisce con calma |
| `disktest`: 20 MB in `RAM:`, 100 MB su `Work:` | Riletti uguali; il registratore aspetta al massimo 0,8 e 28 ms |
| `disktest` 100 volte con `runseg`, che scarica subito il codice | Nessun errore |
| `screentest`: finestra trasparente al 50% | Lo schermo letto contiene il risultato degli effetti; il puntatore non c'e' |
| Finestra che si sposta, rimpicciolisce e si chiude | Seguita, il resto nero, file completo |
| Schermo intero 1920x1080 | 16 fotogrammi in 6 s, fino a 346 ms l'uno |
| `synctest 12`, 25 fotogrammi/s | Immagine tra -3 e +40 ms rispetto al suono: al massimo un fotogramma |
| `screentape-mp4` sulla ripresa di prova | Identico byte per byte a quello fatto sul Mac |

**Lettura dello schermo.** 33 MB/s, 254 ms per 1920x1080. Una blit verso la memoria normale non e' piu'
veloce, ma una copia dentro la scheda dura 1,3 ms: si legge da quella, cosi' un fotogramma e' tutto dello
stesso istante.

**Non provato.** Disco pieno, registratore che va in crash durante la ripresa, 15 e 16 bit, altre schede.
