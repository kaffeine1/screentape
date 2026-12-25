# btsrec

Registra insieme una finestra e l'audio che un programma manda ad AHI, direttamente
sull'Amiga. Nato il 25.12.2026 per il video di auguri con BackToSay sul Vampire.

## Come funziona

- **Audio:** `SetFunction()` su `BeginIO` di ahi.device (LVO -30). Copia in fast RAM i
  buffer dei `CMD_WRITE`, con tipo, frequenza e volume, poi chiama la funzione originale.
- **Video:** legge la finestra con `ReadPixelArray()` di cybergraphics.library e salva solo
  i tratti di riga cambiati dal fotogramma prima.
- **Tempi:** audio e fotogrammi usano lo stesso orologio (`ReadEClock()`).
- **Disco:** audio e immagini si scrivono mentre la ripresa e' in corso, quindi la durata non
  dipende dalla memoria. Se la ripresa si interrompe, il file resta leggibile fin li'.
- Alla fine toglie la patch e aspetta che nessun programma la stia usando. I dettagli sono in
  [docs/architettura.md](docs/architettura.md).

## Uso

Sul Mac, compilare (crea `build/btsrec`):

    make

Sull'Amiga, registrare. La finestra "Say" deve essere gia' aperta:

    btsrec FILE/A,SECONDS/A/N,FPS/A/N
    Run RAM:btsrec RAM:prova.dat 20 20

`SECONDS` va da 1 a 3600, `FPS` da 1 a 50. CTRL-C ferma prima e salva quello che c'e'.
Codici d'uscita: 0 tutto bene, 5 file salvato ma con un avviso (audio o fotogrammi persi
perche' il disco e' lento, oppure patch lasciata in memoria), 10 argomenti sbagliati, 20 errore.

Sul Mac, vedere cosa contiene la ripresa e montare il video (servono numpy e ffmpeg):

    export PYTHONPATH=host
    python3 -m btsrec info prova.dat
    python3 -m btsrec video prova.dat prova.mp4
    python3 -m btsrec video --start 2 --end 9.5 prova.dat prova.mp4
    python3 -m btsrec audio prova.dat prova.wav

L'audio di tutti i programmi viene unito in una traccia stereo, con le pause al loro posto.

## Sviluppo

    make test     test degli strumenti sul Mac, senza toolchain Amiga
    make check    build e tutti i test, anche la patch su un 68040 emulato (serve qemu)
    make GCC=...  usa un'altra toolchain m68k-amigaos

- `amiga/src/`: il registratore
- `common/`: la scrittura del formato, uguale su Amiga e nei test
- `host/btsrec/`: gli strumenti per il Mac
- `tests/`: i test; `tests/samples/natale.dat` e' la ripresa originale
- `docs/`: [formato del file](docs/formato.md), [analisi e piano](docs/analisi.md)

## Limiti

- Provato solo sul Vampire (68080, OS 3.2, AHI 4.18, schermo RTG):
  [docs/prove-hardware.md](docs/prove-hardware.md).
- Cerca solo una finestra intitolata "Say" sullo schermo Workbench, e non la segue se si sposta.
- Cattura quello che c'e' in quel rettangolo dello schermo, anche finestre sopra.
- Serve cybergraphics.library: niente schermi AGA/ECS.
- Vede solo chi usa ahi.device con `CMD_WRITE`: non chi usa l'interfaccia a basso livello
  di AHI ne' audio.device.
- Memoria: circa 10 MB di fast RAM, di piu' per finestre molto grandi. Al massimo un'ora.
- Il suono viene collocato quando il programma lo invia ad AHI: il ritardo proprio di AHI e
  della scheda non si misura. Un suono interrotto a meta' si riconosce solo se il programma
  riusa la stessa richiesta.
- Se un altro programma modifica `BeginIO` durante la ripresa, il file si salva lo stesso, ma
  la patch resta in memoria inattiva fino al riavvio (o alla ripresa successiva).
