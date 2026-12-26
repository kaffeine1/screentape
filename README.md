# ScreenTape

[Italiano](README.it.md)

ScreenTape records a window, an area or a whole screen of an Amiga, together with the sound that
programs send to AHI, while the Amiga keeps working. Then it makes an MP4 video of it (H.264 and AAC)
that plays on any computer or phone. All of this happens on the Amiga: no PC, no video grabber.

![The window of ScreenTape, in Italian](docs/img/screentape.png)

The window speaks English, Danish, Dutch, French, German, Italian, Norwegian, Polish, Portuguese,
Brazilian Portuguese, Russian, Spanish and Swedish. The translations have not been checked by native
speakers: corrections are welcome, the texts are in [catalogs](catalogs).

## Download

The archive is on the [releases page](https://github.com/kaffeine1/screentape/releases). Unpack it and copy
the drawer `ScreenTape` to your hard disk.

There is one archive for AmigaOS 3, `ScreenTape.lha`, and one for AmigaOS 4, `ScreenTape-OS4.lha`.

On AmigaOS 3 you need:

- AmigaOS 3 and a 68020 or better
- a graphics card screen with more than 256 colours, with cybergraphics.library 40 (Picasso96 has it too)
- ahi.device 4
- MUI 3.8 or later for the window; the Shell programs work without it
- about 10 MB of free fast memory, more for a very large picture
- a fast processor to make the video: on a 68020 or 68030 it takes many times the length of the recording,
  and it is better to make it on a Mac or PC

On AmigaOS 4 you need:

- AmigaOS 4.1 Final Edition; I have not tried earlier versions
- a screen with more than 256 colours
- for the sound, an output chosen in the AHI preferences
- about 10 MB of free memory for a window, about 30 MB for a whole screen of 1920x1080

The window is made with MUI on AmigaOS 3 and with ReAction on AmigaOS 4.

I tested it on two Amigas only: a Vampire V1200 (68080) with AmigaOS 3.2, MUI 5 and AHI 4.18, and a Sam460 with
AmigaOS 4.1 Final Edition Update 3 and AHI 6.6. If you try it on another one, please [open an
issue](https://github.com/kaffeine1/screentape/issues) with the machine, the system version and what you did.

## How to use it

1. Double click `ScreenTape` and choose a window or the screen in the list, or draw an area with the mouse.
2. Press Record. ScreenTape hides, so that it is not in the picture.
3. Amiga R stops the recording, with either Amiga key. If a program needs that key, choose another one in
   the window. The MP4 video is made at once, beside the recording.
4. Play shows the recording with its sound, Open drawer opens the place where it was saved.

From the Shell:

    screentape-rec Work:test.dat                            the whole screen, until you stop it
    screentape-rec Work:test.dat 20 25 WINDOW "Say#?"       20 seconds of a window, 25 frames a second
    screentape-rec Work:test.dat LEFT 0 TOP 0 WIDTH 640 HEIGHT 400
    screentape-mp4 Work:test.dat                            makes Work:test.mp4

`ScreenTape.guide`, in the archive, explains all the arguments.

## How it works

- **Sound:** a patch on `BeginIO()` of ahi.device copies what programs play with `CMD_WRITE`, with its type,
  frequency and volume. At the end the patch is removed, after waiting until no program is using it.
- **Pictures:** `ReadPixelArray()` of cybergraphics.library, or of graphics.library on AmigaOS 4, reads that part
  of the screen; only the parts of the lines that changed are saved.
- **Time:** sound and pictures share one clock, so they stay together.
- **Disk:** everything is written while the recording runs. If something crashes, what was recorded up to that
  point can still be used.

## Limits

- No AGA or ECS screens, no screens with 256 colours or less, public screens only.
- It records what is visible in that part of the screen, other windows in front too.
- The mouse pointer is normally not in the picture: most graphics cards show it apart from the screen.
- A whole screen is a lot to read: about 4 frames a second at 1280x720 on my Vampire. A window of 400x300 reaches 20.
  On the Sam460 it is about 3 at 1920x1080, and 20 up to 640x400.
- Programs that play through audio.device, or through the low level functions of ahi.device, are recorded without
  their sound.
- At most one hour, and 2 GB for the video.

## Building it

    make          the three programs, in build/ (m68k-amigaos-gcc; make GCC=... for another path)
    make test     the tests that need no Amiga compiler
    make check    everything, with the patch on an emulated 68040 too (needs qemu)
    make dist     the archive, with guide, icons, catalogs and source
    make os4      the three programs for AmigaOS 4, in build/os4/ (ppc-amigaos-gcc, or a container with Docker)
    make aminet-os4   the archive for AmigaOS 4
    make app      an app for macOS 13 or later that makes the video from a recording dropped on it

`host/screentape` has command line tools in Python for the same job on a PC or Mac (they need numpy and ffmpeg). The
comments in the source, the notes in [docs](docs) and the changelog are in English.

## Support my work

If ScreenTape is useful to you, you can support my work on [Patreon](https://www.patreon.com/c/kaffeine1), with
[GitHub Sponsors](https://github.com/sponsors/kaffeine1) or, once, on [Ko-fi](https://ko-fi.com/kaffeine1).
Contributions are voluntary: no subscription is required to use this software.

## Licence

Copyright (C) 2026 Michele Dipace. ScreenTape is free software: [GNU General Public License](COPYING), version 3 or
later, without any warranty.

`screentape-mp4` contains minih264 by lieff (CC0) and vo-aacenc, Copyright 2003-2010 VisualOn (Apache License 2.0):
see [mp4/README.md](mp4/README.md). On AmigaOS 3 the window uses MUI, MagicUserInterface, written by Stefan Stuntz,
which is not included.
