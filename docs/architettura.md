# Architettura del registratore

| File | Compito |
|---|---|
| `amiga/src/main.c` | Argomenti, ciclo di ripresa, salvataggio, ordine di chiusura |
| `amiga/src/audio.c` | Copia dei `CMD_WRITE` di ahi.device |
| `amiga/src/patch.c`, `stub.s` | Patch di `BeginIO()` e sua rimozione |
| `amiga/src/video.c`, `cgx.s` | Ricerca e lettura di finestra, area o schermo |
| `amiga/src/hotkey.c` | Commodity: tasto rapido ed Exchange |
| `amiga/src/clock.c` | EClock comune ad audio e video, sveglia per i fotogrammi |
| `amiga/src/writer.c` | Scrittura su disco durante la ripresa |
| `common/ring.c` | Buffer circolare tra ripresa e disco |
| `common/bts2.c` | Scrittura del formato, senza dipendenze Amiga |

## La patch

`BeginIO()` viene eseguita nei task dei programmi che suonano. Un task puo' essere fermato in
qualunque istruzione, quindi non si puo' mai sapere se e' sicuro liberare il codice della
patch. Le regole sono queste:

1. **Lo stub non si libera mai.** Sta in un blocco suo (circa 130 byte), trovato tramite il
   semaforo pubblico `screentape.beginio.1`. Le riprese successive usano lo stesso blocco, se
   la patch si e' potuta togliere.
2. **Lo stub conta chi c'e' dentro.** Alza `users` *prima* di leggere `hook`. Quindi quando
   `hook` e' 0 e `users` e' 0 nessuno e' nel codice del programma e nessuno puo' entrarci:
   solo allora il programma puo' uscire.
3. **Si toglie la patch solo se il vettore e' ancora nostro.** Controllo e `SetFunction()`
   stanno sotto lo stesso `Forbid()`. Se un altro programma ha patchato dopo, lo stub resta e
   passa le chiamate all'originale. La ripresa successiva ne mette uno nuovo sopra: non si puo'
   sapere se il vecchio viene ancora chiamato, e se non lo fosse la ripresa sarebbe muta.
4. **Finche' lo stub e' nel device, il device non puo' essere scaricato**: patch.c tiene alto
   `lib_OpenCnt`.
5. Il semaforo e' occupato durante la ripresa, quindi due screentape-rec non si sovrappongono.

## I buffer

Ci sono due buffer circolari, 1 MB per l'audio e 8 MB per il video (o almeno tre fotogrammi
interi; meno se la memoria non basta). Il contenuto e' gia' nel formato del file, cosi' si
scrive su disco senza copie.

- Lo spazio si prenota sotto `Disable()`, per l'audio insieme alla lettura dell'orologio: i
  blocchi non si sovrappongono e sono in ordine di tempo. La copia, lunga, avviene fuori.
- Un chunk prenotato ha tipo 0. Quando i dati ci sono tutti si scrive il tipo, e solo allora il
  disco puo' prenderlo.
- Un buffer vuoto ricomincia dall'inizio: cosi' un chunk ci sta anche se e' piu' grande di meta'.
- Se il buffer e' pieno il blocco o il fotogramma si perde e viene contato. Un fotogramma perso
  non lascia errori: le sue modifiche finiscono nel successivo.

## Il disco

`writer.c` manda pacchetti `ACTION_WRITE` direttamente al filesystem e non aspetta la
risposta. Un pacchetto non supera 64 KB, perche'
certi dischi rovinano le scritture piu' grandi (`docs/prove-hardware.md`); fino a 16 aspettano in
fila al filesystem. Se uno fallisce, il file viene tagliato dove finiscono i dati giusti.
A ogni giro scrive dal buffer piu' pieno in proporzione: con l'audio sempre per primo,
quando i fotogrammi sono piu' lenti della cadenza le immagini non arriverebbero mai su disco.
Quando un fotogramma e' piu' lento della cadenza screentape-rec dorme comunque un quarto del tempo che ha
impiegato, o a priorita' alta fermerebbe i programmi da riprendere.

Il ciclo principale dorme finche' non arriva la sveglia del prossimo fotogramma, la
fine di una scrittura o CTRL-C. Basta un solo processo, quindi non c'e' un secondo task da
fermare alla fine. I fotogrammi seguono la sveglia di timer.device e non `Delay()`, che ha un
passo di 20 ms.

## Ordine di chiusura

Disattivare l'hook, aspettare `users` = 0 (al massimo 5 s), scrivere quello che resta e `DONE`,
aspettare ancora se serve, togliere la patch, liberare i buffer. Il file si chiude prima di
tutto il resto, cosi' un programma bloccato non fa perdere la ripresa.

I messaggi usano solo dos.library: le funzioni stdio di libnix controllano CTRL-C e possono
terminare il programma senza pulizia.

## Cosa provano i test

- `test_writer.py`: la ripresa originale, passata per `ring.c` e `bts2.c`, resta uguale; file
  tagliati a meta'; fotogrammi casuali; quattro thread su un buffer piccolo.
- `test_capture.py`: il ciclo di ripresa e `writer.c` veri, con orologio e disco simulati.
- `test_m68k.py`: `patch.c`, `stub.s`, `audio.c` e `ring.c` veri su un 68040 emulato, con una
  exec.library imitata e un solo task.
- `video.c`, `main.c`, AHI vero e task concorrenti si provano su un Amiga:
  [prove-hardware.md](prove-hardware.md).

## La finestra

| File | Compito |
|---|---|
| `amiga/gui/control.c` | Cosa fa la finestra: eventi, ripresa, video, messaggi. Uguale per tutti i sistemi |
| `amiga/gui/view.h`, `pview.h` | Quello che chiede a chi disegna la finestra principale e quella del lettore |
| `amiga/gui/mui/view.c`, `pview.c` | Le due finestre con MUI: AmigaOS 3, poi MorphOS e AROS |
| `amiga/os4/view.c`, `pview.c` | Le due finestre con ReAction: AmigaOS 4 |
| `amiga/gui/engine.c` | Avvia screentape-rec o screentape-mp4 in un processo proprio, lo ferma, raccoglie il risultato |
| `amiga/gui/windows.c` | Elenco delle finestre dello schermo pubblico |
| `amiga/gui/area.c` | Il riquadro disegnato con il mouse |
| `amiga/gui/player.c` | Il lettore: disegno, suono con ahi.device, tempo |
| `amiga/gui/open.c` | Apre il cassetto in Directory Opus o nel Workbench |
| `amiga/gui/logic.c` | Nomi, aree, argomenti, lettura del risultato: senza parti Amiga, provato sul Mac |
| `amiga/gui/text.c` | I testi: inglesi nel programma, o dal catalogo |
| `catalogs/ScreenTape.cd`, `*.ct` | Tutti i testi inglesi, e una traduzione per lingua |

- **Una parte comune e una vista per sistema.** `control.c` e `player.c` non conoscono ne' MUI ne'
  ReAction: chiamano le funzioni di `view.h` e `pview.h`, e il Makefile sceglie chi le realizza. Aspetto,
  tasti, menu, aiuto e impostazioni salvate sono affare della vista; cosa significano no. I testi passano
  con i segni del catalogo (`\33b`, `\33n`), che capiscono sia MUI sia ReAction.
- **Con ReAction** una stringa prende il cursore solo se la finestra e' attiva: dopo un requester la vista
  aspetta `WMHI_ACTIVE`. Le righe dell'elenco si cambiano con i metodi `LBM_...`, senza staccarlo, o
  a ogni titolo che cambia apparirebbe vuoto per un attimo. Le impostazioni stanno in
  `ENVARC:ScreenTape.prefs`, il secondo avvio passa da application.library. L'immagine del lettore si
  disegna solo nel ciclo principale: gli hook possono girare in un altro task e mandano solo un segnale.
- **Il registratore resta un programma a parte.** `ScreenTape` lo carica e lo esegue con
  `RunCommand()` in un processo creato da lui: cosi' conosce il processo a cui mandare CTRL-C e
  riceve il codice d'uscita. Il processo finisce sotto `Forbid()`, dopo aver mandato il messaggio:
  il suo codice non puo' essere tolto prima.
- **Il riepilogo viene dal chunk `DONE`** del file, non da quello che screentape-rec stampa. Dei messaggi
  si traducono gli avvisi e gli errori; un test controlla che non ne manchi nessuno.
- **L'avanzamento del video** passa da una porta pubblica, `SCREENTAPE.PROGRESS`, che contiene due
  numeri (`amiga/include/progress.h`). screentape-mp4 li scrive sotto `Forbid()` solo se la porta e' per
  lui; la finestra li legge una volta al secondo. Da solo, nella Shell, non trova la porta e stampa.
- **Le lingue sono cataloghi di locale.library.** `dist/mkcat.py` fa da `ScreenTape.cd` i testi inglesi
  per il C (`build/gui/texts.h`) e da ogni `.ct` un `Catalogs/<lingua>/ScreenTape.catalog`, dopo aver
  controllato lunghezze, segnaposto, sequenze, caratteri e lettere dei tasti. Il numero di un testo e'
  il suo posto nel `.cd`: per questo un catalogo vale solo per la versione di ScreenTape con cui e'
  nato, altrimenti la finestra resta in inglese. Il programma cerca per nome il file nella cartella
  `Catalogs` accanto a se': locale.library 47.31 dovrebbe farlo da sola, ma decide dai flag che
  `Lock()` lascia nel processore, e sul Vampire non la trova.
- **MUI registra una commodity con il titolo del programma.** Non puo' essere `screentape-rec`, o il
  registratore direbbe di essere gia' in funzione.
- **L'area si disegna su una copia dello schermo**, in una finestra senza bordi grande come lo
  schermo. Disegnare direttamente sullo schermo vorrebbe dire bloccare i layer, e quindi gli altri
  programmi, finche' l'utente non ha finito. Il riquadro ha una linea scura e una chiara: con il
  disegno invertito (`COMPLEMENT`) sparirebbe sul grigio medio. ScreenTape continua a rispondere
  mentre si disegna, quindi un secondo avvio, Exchange o `QUIT` da ARexx funzionano.
- I titoli arrivano a `WINDOW` come schema AmigaDOS con i caratteri speciali protetti. Lo schema
  e' limitato a 120 caratteri: oltre, il resto del titolo puo' essere qualunque cosa. I numeri del
  titolo valgono per qualunque numero, perche' lettori musicali e dischi li cambiano di continuo;
  la finestra scelta viene portata davanti, e screentape-rec prende la prima.
- **Il lettore legge la ripresa, non l'MP4.** Decodificare H.264 e' troppo per un 68k, mentre la ripresa
  contiene gia' i punti da disegnare. Usa gli stessi file del video MP4 per leggere e mescolare
  (`recording.c`, `segments.c`, `mix.c`) e `mp4/play.c`, provato sul computer da `test_play.py`.
- **Il tempo del lettore segue il suono.** Due richieste ad ahi.device, collegate, contengono mezzo
  secondo ciascuna; quando una finisce si sa a che punto e' il suono e l'orologio si corregge. Le
  immagini in ritardo si applicano ma non si disegnano. Senza AHI resta l'orologio.
- **Con `GetAttr()` la variabile e' sempre un `ULONG`.** Scrive 4 byte: con un `BOOL` ne rovina due vicini.
- **In `MUIM_AskMinMax` il puntatore alle misure si legge dopo la chiamata alla classe superiore.** Con
  MUI 5 prima e' NULL: leggerlo prima vuol dire scrivere all'indirizzo zero, e l'Amiga riparte.
- **`lister new` di Directory Opus vuole il nome senza virgolette**, anche con gli spazi.
- **I tasti per fermare** passano da un solo CxObject per ogni tasto Amiga: `amiga r` diventa
  `lcommand r` e `rcommand r`. La descrizione si mette in minuscolo, perche' per commodities.library
  una R maiuscola vuol dire Shift+R, e il Caps Lock si ignora.

## Il video MP4

| File | Compito |
|---|---|
| `mp4/main.c` | Argomenti e CTRL-C sull'Amiga |
| `mp4/io_amiga.c` | File e memoria sull'Amiga, anche per il lettore |
| `mp4/io_host.c` | Le stesse funzioni sul computer, per i test |
| `mp4/recording.c` | Legge BTS1 e BTS2 a pezzi; ogni numero del file viene controllato prima di usarlo |
| `mp4/segments.c`, `mix.c` | Unisce l'audio, come `host/screentape/mix.py`, un pezzo alla volta |
| `mp4/h264.c`, `aac.c` | Usano minih264 e vo-aacenc ([mp4/README.md](../mp4/README.md)) |
| `mp4/container.c` | Scrive il file MP4 |
| `mp4/movie.c` | Mette insieme il tutto e stima quanto manca |

- **E' un programma a parte e parte a ripresa chiusa.** Se qualcosa va storto la ripresa e' gia' salva.
  Gira a priorita' -1, cosi' l'Amiga si puo' usare.
- **Il codice dei test e' quello dell'Amiga.** Sul computer si compila con i controlli degli accessi alla
  memoria; `test_mp4.py` confronta anche il file fatto dal programma 68k in vamos, che deve essere
  identico byte per byte.
- **Si comprime solo quello che cambia.** La ripresa dice quali tratti di riga sono cambiati, quindi si
  sa quali macroblocchi (16x16 punti) toccare; gli altri si saltano senza guardarli. Un'immagine completa,
  da cui si puo' saltare nel video, c'e' ogni 30 secondi, perche' a schermo intero richiede secondi.
  Il silenzio lungo si comprime una volta sola.
- I tempi sono in 90000esimi di secondo e le immagini durano quanto serve: non se ne inventano.
- L'indice va alla fine del file, che si scrive a pezzi di 64 KB al massimo come le riprese.
- Le tabelle di minih264 vogliono una pila grande: `__stkinit` di libnix passa a una di 200000 byte.

## Il compilatore

GCC 6.5.0b della toolchain aggiunge ottimizzazioni sue per il 68k, che si comandano con `-fbbb=`. Con
`-O2 -mtune=68040` e con `-O3` una di queste ha perso il valore restituito da `copy_pixels()` in
`recording.c`: il video usciva sbagliato solo sull'Amiga. `-fbbb=-` le spegne tutte, e sul Vampire
non si misura differenza di velocita'. Vale per tutti i programmi, anche se negli altri non si e' visto
nessun errore. Anche `-m68080` e' da evitare: con quello il Vampire si e' riavviato.

## L'app per il Mac

| File | Compito |
|---|---|
| `mac/Recording.swift` | Legge BTS1 e BTS2; ogni numero del file viene controllato prima di usarlo |
| `mac/Mix.swift` | Unisce l'audio, come `host/screentape/mix.py` |
| `mac/Video.swift` | Scrive l'MP4 con AVFoundation e lo mette accanto alla ripresa |
| `mac/App.swift`, `Texts.swift` | La finestra, i testi in italiano e in inglese |
| `mac/main.swift` | Avvio; con `--pcm`, `--rgb`, `--video`, `--beside` lavora senza finestra, per i test |

- **Gli strumenti in Python restano il riferimento.** `test_mac.py` confronta le immagini, che
  devono essere identiche, e l'audio, che puo' differire al massimo di 1 su 32768.
- Il video si prepara in una cartella temporanea dello stesso disco e si sposta alla fine: accanto
  alla ripresa non compare mai un file a meta'. Prima di cominciare si prova a scrivere li', cosi'
  una cartella protetta si scopre subito.
- Uscendo durante il lavoro l'app aspetta (al massimo 5 s) che il file temporaneo sia cancellato.
- Senza Xcode le macro di SwiftUI non ci sono: niente `@State`, lo stato sta in `Jobs`.
