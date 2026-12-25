/* btsrec - Copyright (C) 2026 Michele Dipace
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* All texts of the GUI, in the order of enum Text. This file is UTF-8; the Makefile has
 * it compiled to ISO 8859-1, which is what the Amiga shows. */
#include "logic.h"

int language = ENGLISH;

static const char *const texts[TEXTS][LANGUAGES] = {
    [T_WHAT]           = { "What to record", "Cosa registrare" },
    [T_SCREEN]         = { "The whole screen", "Tutto lo schermo" },
    [T_DRAWER]         = { "Save in", "Salva in" },
    [T_CHOOSE_DRAWER]  = { "Where to save the recordings", "Dove salvare le riprese" },
    [T_NAME]           = { "Name", "Nome" },
    [T_QUALITY]        = { "Motion", "Movimento" },
    [T_LENGTH]         = { "Length", "Durata" },
    [T_LIGHT]          = { "Light (10 frames a second)", "Leggero (10 immagini al secondo)" },
    [T_SMOOTH]         = { "Smooth (20 frames a second)", "Fluido (20 immagini al secondo)" },
    [T_BEST]           = { "Best (25 frames a second)", "Massimo (25 immagini al secondo)" },
    [T_UNTIL_STOP]     = { "Until I stop it (1 hour at most)", "Finché non fermo (massimo 1 ora)" },
    [T_10_SEC]         = { "10 seconds", "10 secondi" },
    [T_30_SEC]         = { "30 seconds", "30 secondi" },
    [T_1_MIN]          = { "1 minute", "1 minuto" },
    [T_5_MIN]          = { "5 minutes", "5 minuti" },
    [T_30_MIN]         = { "30 minutes", "30 minuti" },
    [T_RECORD]         = { "_Record", "_Registra" },
    [T_STOP]           = { "_Stop", "_Ferma" },
    [T_CHOOSE]         = { "Choose a window in the list,\nor the whole screen.",
                           "Scegli una finestra nell'elenco,\no tutto lo schermo." },
    [T_READY]          = { "Ready. This window hides while recording.\nCtrl Alt R stops it. If you forget the key,\nstart btsrecGUI again.",
                           "Pronto. Durante la ripresa mi nascondo:\nper fermare premi Ctrl Alt R. Se scordi il tasto,\navvia di nuovo btsrecGUI." },
    [T_RECORDING]      = { "\33bRecording\33n  %ld:%02ld\nCtrl Alt R stops it.",
                           "\33bSto registrando\33n  %ld:%02ld\nCtrl Alt R per fermare." },
    [T_STOPPING]       = { "Finishing the file...\n", "Finisco di scrivere il file...\n" },
    [T_SAVED]          = { "\33bSaved: %s\33n\n", "\33bRipresa salvata: %s\33n\n" },
    [T_FACTS]          = { "%ld s, %ld frames, ", "%ld s, %ld immagini, " },
    [T_WITH_SOUND]     = { "with sound. ", "con l'audio. " },
    [T_NO_SOUND]       = { "no sound. ", "nessun suono. " },
    [T_NOTHING_LOST]   = { "Nothing was lost.", "Non si è perso niente." },
    [T_LOST]           = { "Lost: %ld frames and %ld pieces of sound. The disk is too slow, try a smaller window or less motion.",
                           "Perse %ld immagini e %ld parti di audio. Il disco è troppo lento: prova una finestra più piccola o meno movimento." },
    [T_SLOW]           = { "Only about %ld frames a second: a smaller window gives a smoother video.",
                           "Solo circa %ld immagini al secondo: con una finestra più piccola il video è più fluido." },
    [T_FAILED]         = { "The recording did not work.", "La ripresa non è riuscita." },
    [T_CUT_SHORT]      = { "\33bSaved, but it ended early: %s\33n", "\33bRipresa salvata, ma finita prima: %s\33n" },
    [T_CLOSE_REQUESTER] = { "Close the window for the drawer first.", "Prima chiudi la finestra per scegliere la cartella." },
    [T_NO_ENGINE]      = { "The program btsrec is missing.\nIt must be in the same drawer as btsrecGUI, or in C:.",
                           "Manca il programma btsrec.\nDeve stare nella stessa cartella di btsrecGUI, o in C:." },
    [T_NO_DRAWER]      = { "This drawer does not exist and cannot be made:\n%s",
                           "Questa cartella non esiste e non si può creare:\n%s" },
    [T_NO_NAME]        = { "This name cannot be used:\n%s", "Questo nome non si può usare:\n%s" },
    [T_WINDOW_GONE]    = { "That window is not there any more.", "Quella finestra non c'è più." },
    [T_NO_START]       = { "Not enough memory to start.", "Non c'è abbastanza memoria per cominciare." },
    [T_EXISTS]         = { "%s\nexists already. Replace it?", "%s\nesiste già. Lo sostituisco?" },
    [T_EXISTS_BUTTONS] = { "_Replace|*_Cancel", "_Sostituisci|*_Annulla" },
    [T_QUIT_NOW]       = { "A recording is running.\nStop it and quit?",
                           "Una ripresa è in corso.\nLa fermo ed esco?" },
    [T_QUIT_BUTTONS]   = { "_Stop and quit|*_Cancel", "_Ferma ed esci|*_Annulla" },
    [T_MENU_PROJECT]   = { "Project", "Progetto" },
    [T_MENU_ABOUT]     = { "About...", "Informazioni..." },
    [T_MENU_ABOUT_MUI] = { "About MUI...", "Informazioni su MUI..." },
    [T_MENU_QUIT]      = { "Quit", "Esci" },
    [T_MENU_SETTINGS]  = { "Settings", "Impostazioni" },
    [T_MENU_MUI]       = { "MUI...", "MUI..." },
    [T_ABOUT]          = { "\33bbtsrec %s\33n\n\nRecords a window or the screen,\nand the sound sent to AHI.\n\n(C) 2026 Michele Dipace\nFree software, GNU GPL 3 or later,\nwithout any warranty.",
                           "\33bbtsrec %s\33n\n\nRegistra una finestra o lo schermo,\ne l'audio mandato ad AHI.\n\n(C) 2026 Michele Dipace\nSoftware libero, GNU GPL 3 o successiva,\nsenza alcuna garanzia." },
    [T_DESCRIPTION]    = { "Records a window and AHI sound", "Registra una finestra e l'audio di AHI" },
    [T_SCREEN_NAME]    = { "Screen", "Schermo" },
    [T_NO_MUI]         = { "btsrecGUI needs MUI 3.8 or later.\nbtsrec itself works without it, from the Shell.",
                           "btsrecGUI ha bisogno di MUI 3.8 o successivo.\nbtsrec funziona anche senza, dalla Shell." },
};

const char *text(enum Text id)
{
    return texts[id][language];
}
