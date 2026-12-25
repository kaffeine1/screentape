# Modifiche

## Non rilasciato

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
