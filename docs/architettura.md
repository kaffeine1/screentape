# Architettura del registratore

| File | Compito |
|---|---|
| `amiga/src/main.c` | Argomenti, ciclo di ripresa, salvataggio, ordine di chiusura |
| `amiga/src/audio.c` | Copia dei `CMD_WRITE` di ahi.device |
| `amiga/src/patch.c`, `stub.s` | Patch di `BeginIO()` e sua rimozione |
| `amiga/src/video.c`, `cgx.s` | Ricerca e lettura della finestra |
| `amiga/src/clock.c` | EClock comune ad audio e video |
| `common/bts1.c` | Scrittura del formato, senza dipendenze Amiga |

## La patch

`BeginIO()` viene eseguita nei task dei programmi che suonano. Un task puo' essere fermato in
qualunque istruzione, quindi non si puo' mai sapere se e' sicuro liberare il codice della
patch. Le regole sono queste:

1. **Lo stub non si libera mai.** Sta in un blocco suo (circa 130 byte), trovato tramite il
   semaforo pubblico `btsrec.beginio.1`. Le riprese successive usano sempre lo stesso blocco.
2. **Lo stub conta chi c'e' dentro.** Alza `users` *prima* di leggere `hook`. Quindi quando
   `hook` e' 0 e `users` e' 0 nessuno e' nel codice del programma e nessuno puo' entrarci:
   solo allora il programma puo' uscire.
3. **Si toglie la patch solo se il vettore e' ancora nostro.** Controllo e `SetFunction()`
   stanno sotto lo stesso `Forbid()`. Se un altro programma ha patchato dopo, lo stub resta e
   passa le chiamate all'originale; la ripresa successiva lo riattiva.
4. **Finche' lo stub e' nel device, il device non puo' essere scaricato**: patch.c tiene alto
   `lib_OpenCnt`.
5. Il semaforo e' occupato durante la ripresa, quindi due btsrec non si sovrappongono.

## L'audio

Lo spazio nel buffer si prenota sotto `Disable()`, insieme alla lettura dell'orologio: i
blocchi non si sovrappongono e sono in ordine di tempo. La copia, lunga, avviene fuori.

## Ordine di chiusura

Disattivare l'hook, aspettare `users` = 0 (al massimo 5 s), salvare, aspettare ancora se
serve, togliere la patch, liberare i buffer. Il file si salva prima di tutto il resto, cosi'
un programma bloccato non fa perdere la ripresa.

I messaggi usano solo dos.library: le funzioni stdio di libnix controllano CTRL-C e possono
terminare il programma senza pulizia.

## Cosa provano i test

- `test_writer.py`: `bts1.c` ricostruisce la ripresa originale (esclusi i byte di
  allineamento, che il prototipo lasciava casuali).
- `test_m68k.py`: `patch.c`, `stub.s` e `audio.c` veri su un 68040 emulato, con una
  exec.library imitata e un solo task.
- `video.c`, `main.c`, AHI vero e task concorrenti si provano su un Amiga:
  [prove-hardware.md](prove-hardware.md).
