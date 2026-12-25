# screentape-mp4

Fa un video MP4 (H.264 e AAC) da una ripresa, sull'Amiga stesso. Come funziona e' in
[docs/architettura.md](../docs/architettura.md).

I file in questa cartella sono di ScreenTape (GPL 3 o successiva). Le due sottocartelle no:

| Cartella | Cos'e' | Da dove | Licenza |
|---|---|---|---|
| `minih264/` | Codificatore H.264 di lieff | https://github.com/lieff/minih264, `minih264e.h` del commit 5d2b0058143ae225a7eb9664bba1f7324ab4a098 | CC0 1.0 (`minih264/LICENSE`) |
| `vo-aacenc/` | Codificatore AAC di VisualOn, da Android | https://github.com/mstorsjo/vo-aacenc, commit a277487e051e92e99a532294eed3c673f4d879f2 | Apache 2.0 (`vo-aacenc/COPYING`, `vo-aacenc/NOTICE`) |

Tutte e due le licenze permettono di usarli in un programma GPL 3.

## Modifiche

`vo-aacenc/`: nessuna. Ci sono solo i file che servono. La memoria la chiede `aac.c`, perche' la
funzione della libreria dice che va tutto bene anche quando la memoria e' finita, e poi si scrive
all'indirizzo 0.

`minih264/minih264e.h`, solo il codice in C semplice (le parti ARM e Intel sono intatte e spente):

- Correzioni per i processori big-endian: `*(uint8_t*)&str` nel filtro dei bordi, `LE32()` nella
  previsione 4x4, `MV_NA` e `point()` per i vettori di movimento. Senza, su 68k il video e' rovinato.
- `touched` e `still` in `H264E_io_yuv_t`: chi chiama dice quali macroblocchi sono cambiati, e gli
  altri si saltano senza guardarli. Il video resta giusto: e' solo molto piu' veloce.
- `MINIH264_ONLY_C`: anche sul computer si usa il codice in C, cosi' i test provano quello
  dell'Amiga.
