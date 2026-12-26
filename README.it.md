# ScreenTape

[English](README.md)

Registra insieme una finestra (o un'area, o tutto lo schermo) e l'audio che i programmi mandano
ad AHI, direttamente sull'Amiga, e ne fa un video MP4. Nato il 25.12.2026 per il video di auguri con BackToSay sul Vampire.

## Come funziona

- **Audio:** `SetFunction()` su `BeginIO` di ahi.device (LVO -30). Copia in fast RAM i
  buffer dei `CMD_WRITE`, con tipo, frequenza e volume, poi chiama la funzione originale.
- **Video:** legge quella parte di schermo con `ReadPixelArray()` di cybergraphics.library e salva solo
  i tratti di riga cambiati dal fotogramma prima.
- **Tempi:** audio e fotogrammi usano lo stesso orologio (`ReadEClock()`).
- **Disco:** audio e immagini si scrivono mentre la ripresa e' in corso, quindi la durata non
  dipende dalla memoria. Se la ripresa si interrompe, il file resta leggibile fin li'.
- **MP4:** a ripresa finita e salvata, `screentape-mp4` unisce l'audio dei programmi e comprime
  tutto in H.264 e AAC.
- Alla fine della ripresa toglie la patch e aspetta che nessun programma la stia usando. I dettagli sono in
  [docs/architecture.md](docs/architecture.md).

## Uso

Sul Mac, compilare (crea `screentape-rec`, `screentape-mp4` e `ScreenTape` in `build/`):

    make

Sull'Amiga, con la finestra (su AmigaOS 3 serve MUI 3.8 o successivo): doppio clic su `ScreenTape`, scegliere
una finestra dell'elenco o tutto lo schermo, oppure disegnare un'area con il mouse, e premere
Registra. Da tastiera: frecce, Invio, Invio. ScreenTape si nasconde; Amiga+R, con uno dei due
tasti Amiga, ferma la ripresa e lo fa tornare con il riepilogo. Se R serve a un programma si sceglie
un altro tasto nella finestra. Se si dimentica il tasto basta avviarlo di nuovo: torna con il
pulsante Ferma.

Poi ScreenTape fa da solo il video MP4, accanto alla ripresa. La ripresa `.dat` resta finche' non la si
cancella: se il video viene interrotto si rifa' dal menu Progetto. Chi preferisce farlo sul Mac
spegne la casella "Video MP4". I programmi `screentape-rec` e `screentape-mp4` devono stare nella
stessa cartella di ScreenTape, o in `C:`.

"Guarda" mostra la ripresa in una finestra, con il suo audio: legge il file `.dat`, non l'MP4, perche'
decodificare H.264 e' troppo per un 68k. "Apri cartella" apre il posto dove sono ripresa e video.

Dalla Shell:

    screentape-rec FILE/A,SECONDS/N,FPS/N,WINDOW/K,PUBSCREEN/K,LEFT/K/N,TOP/K/N,
                   WIDTH/K/N,HEIGHT/K/N,HOTKEY/K,WAIT/S

    screentape-rec Work:prova.dat                            tutto lo schermo, fino allo stop
    screentape-rec Work:prova.dat WINDOW Say                 una finestra
    screentape-rec Work:prova.dat 20 25 WINDOW "Say#?"       20 s a 25 fotogrammi/s
    screentape-rec Work:prova.dat LEFT 0 TOP 0 WIDTH 640 HEIGHT 400
    Run >NIL: screentape-rec Work:prova.dat WINDOW Say WAIT  parte quando si preme Amiga+R

| Argomento | Significato | Se manca |
|---|---|---|
| `SECONDS` | Durata, da 1 a 3600 | Un'ora |
| `FPS` | Fotogrammi al secondo, da 1 a 50 | 20 |
| `WINDOW` | Titolo nella barra della finestra, tutto intero o con i caratteri jolly di AmigaDOS (`"#?parte#?"`). Se ce n'e' piu' d'una, quella davanti | Tutto lo schermo |
| `PUBSCREEN` | Nome dello schermo pubblico | Quello predefinito |
| `LEFT` `TOP` `WIDTH` `HEIGHT` | Area dello schermo | Fino al bordo |
| `HOTKEY` | Tasto che ferma la ripresa; `amiga` vale per tutti e due i tasti Amiga | `amiga r` |
| `WAIT` | Aspetta il tasto anche per cominciare | Comincia subito |

La finestra viene seguita quando si sposta. L'immagine ha la misura che la finestra aveva
all'inizio. Se la finestra si chiude la ripresa finisce e il file e' completo.

Si ferma con il tasto, con CTRL-C o da Exchange (Remove). La priorita' e' quella della Shell: se
il sistema e' carico, `ChangeTaskPri 1` prima di screentape-rec rende piu' regolari i fotogrammi di una
finestra. Non per lo schermo intero: gli altri programmi resterebbero quasi fermi.

Codici d'uscita di screentape-rec: 0 tutto bene; 5 file salvato ma con un avviso (audio o fotogrammi persi, oppure
patch lasciata in memoria), o `WAIT` finito senza ripresa e quindi senza file; 10 argomenti
mancanti, fuori misura o incompatibili; 20 errore, anche per una finestra, uno schermo, un'area o
un tasto che non esistono.

Il video, sempre sull'Amiga:

    screentape-mp4 FROM/A,TO

    screentape-mp4 Work:prova.dat                            crea Work:prova.mp4
    screentape-mp4 Work:prova.dat Work:video/auguri.mp4

CTRL-C lo interrompe e cancella il file a meta'. Un file con lo stesso nome viene sostituito. Codici
d'uscita: 0 tutto bene, 5 interrotto, 10 errore. Sul Vampire una finestra di 400x300 richiede da meta'
a tre quarti della durata della ripresa; lo schermo intero a 1280x720 poco meno della durata.

Oppure sul Mac, molto piu' in fretta: si trascina la ripresa nella finestra di `ScreenTapeVideo.app` e il file MP4
compare accanto al file `.dat`. Non serve altro. L'app (macOS 13 o successivo, Apple Silicon e
Intel) si crea con `make app` in `build/`; servono gli strumenti da riga di comando di Apple e Python 3 con numpy. E'
firmata solo per il Mac che la compila: su un altro, la prima volta, macOS la blocca e va
autorizzata in Impostazioni di Sistema, Privacy e sicurezza.

Oppure dalla riga di comando, anche per vedere cosa contiene la ripresa, tagliarla o avere solo
l'audio (servono numpy e ffmpeg):

    export PYTHONPATH=host
    python3 -m screentape info prova.dat
    python3 -m screentape video prova.dat prova.mp4
    python3 -m screentape video --start 2 --end 9.5 prova.dat prova.mp4
    python3 -m screentape audio prova.dat prova.wav

L'audio di tutti i programmi viene unito in una traccia stereo, con le pause al loro posto.

## Sviluppo

    make test     test degli strumenti sul Mac, senza toolchain Amiga
    make check    build e tutti i test, anche la patch su un 68040 emulato (serve qemu)
    make dist     archivio build/ScreenTape-VERSIONE.lha con guida e icone
    make aminet   build/aminet/: i due file da caricare su Aminet
    make os4      i tre programmi per AmigaOS 4, in build/os4/ (ppc-amigaos-gcc, oppure Docker)
    make aminet-os4   build/aminet-os4/: i due file della versione per AmigaOS 4
    make app      build/ScreenTapeVideo.app, l'app per il Mac
    make GCC=...  usa un'altra toolchain m68k-amigaos

- `amiga/src/`: il registratore
- `amiga/gui/`: la parte comune della finestra, che avvia il registratore; l'aspetto MUI e' in
  `amiga/gui/mui/`, quello ReAction per AmigaOS 4 in `amiga/os4/`
- `mp4/`: il video MP4 sull'Amiga; contiene due librerie di altri, vedi [mp4/README.md](mp4/README.md)
- `catalogs/`: i testi della finestra nelle varie lingue. Per aggiungerne una si copia un `.ct`, si
  traduce e si lancia `make catalogs`, che dice cosa non va. Sull'Amiga, dopo aver cambiato un
  catalogo, `Avail FLUSH` fa rileggere il file
- `common/`: la scrittura del formato, uguale su Amiga e nei test
- `dist/`: guida AmigaGuide, icone e archivio
- `mac/`: l'app per il Mac, in Swift
- `host/screentape/`: gli strumenti da riga di comando, in Python
- `tests/`: i test; quelli che usano la ripresa originale `tests/samples/natale.dat`, che non e'
  pubblica, si saltano da soli
- `docs/`: [formato del file](docs/format.md), [come e' fatto](docs/architecture.md)

## Limiti

- Provato solo sul Vampire (68080, OS 3.2, AHI 4.18, schermo RTG):
  [docs/hardware-tests.md](docs/hardware-tests.md).
- Cattura quello che c'e' in quel rettangolo dello schermo, anche finestre sopra.
- Serve cybergraphics.library: niente schermi AGA/ECS, ne' a 256 colori o meno. Solo schermi
  pubblici.
- Il puntatore del mouse di solito non si vede nel video: quasi tutte le schede grafiche lo mostrano
  a parte, fuori dallo schermo letto.
- Tutto lo schermo e' molto da leggere: sul Vampire a 1280x720 circa 4 fotogrammi al secondo.
  Una finestra di 400x300 ne regge piu' di 20.
- Vede solo chi usa ahi.device con `CMD_WRITE`: non chi usa l'interfaccia a basso livello
  di AHI ne' audio.device.
- Un blocco audio di oltre 1 MB, inviato tutto insieme, non ci sta e si perde.
- Memoria: circa 10 MB di fast RAM, di piu' per finestre molto grandi. Al massimo un'ora.
- Il video MP4 non supera 2 GB. Senza un processore veloce ci vuole molto: su un 68020 o 68030 e'
  meglio farlo sul Mac.
- Il suono viene collocato quando il programma lo invia ad AHI: il ritardo proprio di AHI e
  della scheda non si misura. Un suono interrotto a meta' si riconosce solo se il programma
  riusa la stessa richiesta.
- Se un altro programma modifica `BeginIO` durante la ripresa, il file si salva lo stesso, ma
  la patch resta in memoria inattiva fino al riavvio (circa 150 byte).

## Sostenere il progetto

Se ScreenTape ti e' utile puoi sostenere il mio lavoro su [Patreon](https://www.patreon.com/c/kaffeine1), con
[GitHub Sponsors](https://github.com/sponsors/kaffeine1) o, anche una volta sola, su
[Ko-fi](https://ko-fi.com/kaffeine1). E' una scelta libera: il programma non chiede niente.

## Licenza

Copyright (C) 2026 Michele Dipace. ScreenTape e' software libero, sotto la GNU General Public License
versione 3 o, a scelta, una successiva: vedi [COPYING](COPYING). Non c'e' alcuna garanzia.

`screentape-mp4` contiene anche minih264 (CC0) e vo-aacenc (Copyright 2003-2010 VisualOn, Apache License
2.0): vedi [mp4/README.md](mp4/README.md).

Chi distribuisce ScreenTape, anche modificato, deve dare anche il sorgente con la stessa licenza.
Gli archivi di `make dist` non lo contengono: la guida e il readme dicono dove scaricarlo, alla tag della
versione. Le riprese e i video che fai con ScreenTape sono tuoi: la licenza riguarda solo il programma.
