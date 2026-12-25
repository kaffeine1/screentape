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
   semaforo pubblico `btsrec.beginio.1`. Le riprese successive usano lo stesso blocco, se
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
5. Il semaforo e' occupato durante la ripresa, quindi due btsrec non si sovrappongono.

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
Quando un fotogramma e' piu' lento della cadenza btsrec dorme comunque un quarto del tempo che ha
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
