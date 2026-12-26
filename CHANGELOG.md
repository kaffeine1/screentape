# Modifiche

## 0.12 (26.12.2026), prima versione pubblica

- La ripresa si ferma con Amiga+R, con uno qualsiasi dei due tasti Amiga, invece di Ctrl Alt R. Se un
  programma usa quel tasto, "Tasto stop" ne offre altri tre. Vale anche per `HOTKEY`: `amiga s`.
- "Guarda": un lettore dentro ScreenTape mostra la ripresa con il suo audio, con pausa e cursore per
  andare in un punto qualsiasi. Si puo' usare anche mentre si fa il video.
- "Apri cartella" apre il cassetto con la ripresa e il video, in Directory Opus o nel Workbench.
- Icone nuove per il programma, il cassetto e la guida: piccole, piatte, sui toni del blu; il cassetto
  scelto si apre. Per i Workbench fino al 3.1 c'e' la versione a quattro colori.
- Nelle informazioni e nel readme ci sono gli indirizzi per sostenere il progetto.

## 0.11 (25.12.2026)

- `make aminet` prepara i due file per Aminet; l'archivio ora e' compresso (720 KB invece di 2,1 MB).

Lingue (0.11):

- La finestra parla la lingua scelta nelle preferenze Locale: italiano, tedesco, francese, spagnolo,
  portoghese, portoghese del Brasile, olandese, svedese, danese, norvegese, polacco e russo, oltre
  all'inglese. Sono cataloghi di locale.library nella cartella `Catalogs`, accanto al programma.
- Una lingua si aggiunge con un file in `catalogs/`; `make catalogs` controlla che sia completa.

Finestra rifatta (0.10):

- Tre parti dall'alto in basso: cosa registrare, come registrare, cosa succede adesso. Corretti il
  titolo dell'elenco tagliato dallo sfondo e le macchie grigie sulle scritte durante il lavoro.
- Nell'elenco le misure stanno in una colonna a destra. L'area c'e' solo dopo averla disegnata.
- Durante il lavoro la barra prende il posto di "Registra": la finestra non cambia piu' misura.
  Durante la ripresa mostra il tempo, e quanto manca se la durata e' fissa.
- Tutto si fa anche da tastiera: frecce, Invio, Invio per registrare; una lettera sottolineata per
  ogni scelta; Help apre la guida. Il doppio clic nell'elenco porta a "Registra".
- Messaggi piu' brevi, con lo stato in grassetto; aiuti sotto il puntatore.

Video MP4 sull'Amiga (0.9):

- Nuovo programma `screentape-mp4`: fa il video MP4 da una ripresa, senza un altro computer.
  Dalla Shell: `screentape-mp4 prova.dat`.
- `ScreenTape` lo avvia da solo alla fine della ripresa (casella "Video MP4"), con una barra che
  dice quanto manca. "Ferma" lo interrompe; la ripresa resta sempre. Il video di una ripresa gia'
  fatta si chiede dal menu Progetto.
- I programmi si compilano con `-fbbb=-`: un'ottimizzazione della toolchain sbagliava il codice.

Nuovo nome (0.8):

- btsrec diventa **ScreenTape**. La finestra e' `ScreenTape` (era `btsrecGUI`), il registratore
  `screentape-rec` (era `btsrec`), l'app per il Mac `ScreenTapeVideo.app`, il pacchetto Python
  `screentape`. Il formato dei file resta BTS2: le riprese gia' fatte si leggono come prima. Le
  scelte salvate da btsrecGUI non passano a ScreenTape. Piu' sotto restano i nomi di allora.

App per il Mac:

- `make app` crea `btsrecVideo.app`: si trascina la ripresa nella finestra e il video MP4 compare
  accanto. Senza Python ne' ffmpeg, in italiano e in inglese. Non sovrascrive mai un file.

Area con il mouse (0.7):

- In `btsrecGUI` il pulsante "Disegna un'area..." fa scegliere con il mouse la parte di schermo da
  registrare. Il registratore non cambia: riceve `LEFT TOP WIDTH HEIGHT`.

Finestra (0.6):

- Nuovo programma `btsrecGUI`, con MUI: si sceglie cosa registrare da un elenco, i nomi dei file
  sono proposti da soli, alla fine c'e' un riepilogo. In italiano e in inglese.
- btsrec non cambia: `btsrecGUI` lo avvia e lo ferma.

Struttura (fase 0):

- Struttura del progetto: `amiga/`, `host/`, `tests/`, `docs/`.
- `Makefile` al posto di `build.sh`; il programma compilato va in `build/`.
- `btsparse.py` e `btsvideo.py` diventano il pacchetto `btsrec` (`info` e `video`), con gli
  stessi risultati.
- Test automatici sul formato e sulla ripresa originale.

Registratore riscritto a moduli (fase 1), stesso formato e stesso uso:

- Piu' programmi che suonano insieme non corrompono piu' l'audio.
- Se un altro programma ha modificato `BeginIO`, btsrec salva il file ed esce, invece di
  restare bloccato per sempre.
- Prima di uscire aspetta che nessun task sia dentro la patch.
- Dopo CTRL-C si libera tutto: prima la `printf` finale poteva chiudere il programma lasciando
  occupati circa 45 MB di memoria e lo schermo Workbench.
- Argomenti controllati, errori di apertura e scrittura segnalati, audio perso contato.
- La finestra viene limitata alla parte visibile; uno schermo non RTG viene rifiutato.
- Un secondo btsrec avviato insieme al primo viene rifiutato.

Registrazione su disco (fase 2), con il nuovo formato `BTS2`:

- Audio e immagini si scrivono durante la ripresa: la durata non dipende piu' dalla memoria
  (circa 10 MB invece di 45).
- I tratti di riga cambiati vengono compressi quando conviene.
- Se la ripresa si interrompe, il file e' leggibile fin li'. Se il disco e' lento, blocchi e
  fotogrammi persi vengono contati e segnalati.
- I fotogrammi seguono una sveglia precisa invece di `Delay()`.
- `btsrec info` e `btsrec video` leggono sia `BTS1` sia `BTS2`, un'immagine alla volta.

Audio completo (fase 3):

- Blocchi a 8, 16 e 32 bit, mono e stereo, con volume e posizione.
- Piu' programmi insieme vengono uniti in una traccia stereo a 48 kHz.
- Le pause restano al loro posto. I blocchi legati (`ahir_Link`) formano un suono continuo, e
  la differenza tra l'orologio audio e quello delle immagini viene corretta.
- `btsrec video` monta tutta la ripresa o la parte tra `--start` e `--end`, con finestre di
  qualunque misura. Il nuovo comando `btsrec audio` scrive solo il WAV.
- `BTS2` registra anche l'indirizzo della richiesta e la porta di risposta.

Uso quotidiano (fase 4):

- `WINDOW` sceglie la finestra dal titolo, `LEFT TOP WIDTH HEIGHT` un'area, `PUBSCREEN` lo
  schermo. Senza niente si riprende tutto lo schermo: per la finestra di prima serve
  `WINDOW Say`.
- La finestra viene seguita quando si sposta; se si chiude, la ripresa finisce.
- btsrec e' una commodity: `ctrl alt r` (o `HOTKEY`) ferma la ripresa e, con `WAIT`, la avvia.
- `SECONDS` e `FPS` sono facoltativi.

Pacchetto (fase 5):

- `make dist` crea `btsrec-VERSIONE.lha` con programma, guida AmigaGuide in inglese, icone e strumenti
  Python. Lo stesso codice da' sempre lo stesso archivio.
- btsrec contiene la stringa per il comando `Version`.
- Licenza GNU GPL versione 3 o successive. L'archivio contiene il sorgente completo e il testo
  della licenza.

Correzioni dopo una revisione completa:

- Con fotogrammi lenti (schermo intero) e musica, le immagini non arrivavano su disco e molte si
  perdevano. Ora si scrive dal buffer piu' pieno.
- Scritture su disco di 64 KB al massimo: su un disco del Vampire quelle oltre 128 KB circa
  arrivavano rovinate, e con loro le immagini a schermo intero.
- A disco pieno il file finisce con l'ultimo dato giusto.
- btsrec lascia sempre un po' di CPU agli altri programmi, anche a priorita' alta.
- Un blocco audio grande, o un fotogramma con poca memoria, si perdeva anche a buffer vuoto.
- Se un programma toglieva la propria patch durante la ripresa, le successive erano mute.
- Codice 5, non 0, quando gli ultimi blocchi audio vanno persi.
- `video` e `audio` leggono la ripresa a pezzi: prima un'ora poteva chiedere decine di GB.
- Riprese interrotte: immagini al tempo giusto e ultimo suono intero.
- Audio al posto giusto anche se la ripresa comincia a meta' di una musica, se si e' perso un
  blocco o se un suono riprende dopo una breve pausa.
- Uno schermo a 256 colori viene rifiutato: dava immagini sbagliate senza avvisare.
- Colori giusti nel video (BT.709), video di riprese tutte nere, messaggi chiari per file
  danneggiati e argomenti sbagliati.
