# btsrec

Registra insieme una finestra e l'audio che un programma manda ad AHI, direttamente
sull'Amiga. Nato il 25.12.2026 per il video di auguri con BackToSay sul Vampire.

## Come funziona

- **Audio:** `SetFunction()` su `BeginIO` di ahi.device (LVO -30). Copia in fast RAM i
  buffer dei `CMD_WRITE`, con tipo, frequenza e volume, poi chiama la funzione originale.
- **Video:** legge la finestra con `ReadPixelArray()` di cybergraphics.library e salva solo
  le righe cambiate dal fotogramma prima.
- **Tempi:** audio e fotogrammi usano lo stesso orologio (`ReadEClock()`).
- Alla fine rimette la funzione originale e scrive tutto in un file solo.

## Uso

Sul Mac, compilare (crea `build/btsrec`):

    make

Sull'Amiga, registrare (file, secondi, fotogrammi/s). La finestra "Say" deve essere gia'
aperta:

    Run RAM:btsrec RAM:prova.dat 20 20

Sul Mac, vedere cosa contiene la ripresa e montare il video (serve ffmpeg):

    export PYTHONPATH=host
    python3 -m btsrec info prova.dat
    python3 -m btsrec video prova.dat prova.mp4

## Sviluppo

    make test     test degli strumenti sul Mac, senza toolchain Amiga
    make check    build e test insieme
    make GCC=...  usa un'altra toolchain m68k-amigaos

- `amiga/src/`: il registratore
- `host/btsrec/`: gli strumenti per il Mac
- `tests/`: i test; `tests/samples/natale.dat` e' la ripresa originale
- `docs/`: [formato del file](docs/formato.md), [analisi e piano](docs/analisi.md)

## Limiti

- Provato una volta sola, sul Vampire (68080, OS 3.2, AHI 4.18, schermo a 24 bit).
- Cerca solo una finestra intitolata "Say" sullo schermo Workbench, e non la segue se si sposta.
- Cattura quello che c'e' in quel rettangolo dello schermo, anche finestre sopra.
- Serve cybergraphics.library: niente schermi AGA/ECS.
- Vede solo chi usa ahi.device con `CMD_WRITE`: non chi usa l'interfaccia a basso livello
  di AHI ne' audio.device. Se piu' programmi suonano insieme, i blocchi si mescolano.
- Memoria: 4 MB per l'audio e 40 MB per il video, fissi, in fast RAM.
- `btsrec video` accetta solo audio a 16 bit mono e mette i blocchi uno dietro l'altro:
  le pause tra due frasi si perdono.
- Se un altro programma modifica `BeginIO` durante la ripresa, btsrec resta in memoria e non
  salva il file.
