# Changes

## 0.12 for AmigaOS 4 (26.12.2026), first version for this system

- Native PowerPC programs, with the same functions as the version for AmigaOS 3. Recordings and
  videos have the same format.
- The window and the player are made with ReAction and look like the rest of the system.
- The sound of 68k programs is recorded together with that of native ones.
- The picture has the effects of the screen, such as transparency.
- The icon of the program has the size of the others in AmiDock. While the window is hidden, it is the
  only one there, also if you have put it in AmiDock yourself.
- During a recording the other programs go on without jerks, also with the whole screen.

## 0.12 (26.12.2026), first public version

- "About..." shows my logo.
- Amiga+R stops the recording, with either of the two Amiga keys, instead of Ctrl Alt R. If a program
  uses that key, "Stop key" offers three others. The same goes for `HOTKEY`: `amiga s`.
- "Play": a player inside ScreenTape shows the recording with its sound, with pause and a slider to go
  to any point. It can also be used while the video is being made.
- "Open drawer" opens the drawer with the recording and the video, in Directory Opus or on the
  Workbench.
- New icons for the program, the drawer and the guide: small, flat, in shades of blue; the drawer opens
  when it is selected. For Workbench versions up to 3.1 there is a version with four colours.
- The About window and the readme have the addresses to support the project.
- The archives are much smaller: the source is no longer inside, the guide and the readme say where to
  download it.

## 0.11 (25.12.2026)

- `make aminet` prepares the two files for Aminet; the archive is now compressed (720 KB instead of
  2.1 MB).

Languages (0.11):

- The window speaks the language chosen in the Locale preferences: Italian, German, French, Spanish,
  Portuguese, Brazilian Portuguese, Dutch, Swedish, Danish, Norwegian, Polish and Russian, besides
  English. They are catalogs of locale.library in the drawer `Catalogs`, beside the program.
- A language is added with one file in `catalogs/`; `make catalogs` checks that it is complete.

Redesigned window (0.10):

- Three parts from top to bottom: what to record, how to record, what is happening now. Fixed the title
  of the list, which was cut by the background, and the grey spots on the texts while it was working.
- In the list the sizes are in a column on the right. The area is there only after it has been drawn.
- While it is working the bar takes the place of "Record": the window no longer changes its size.
  During the recording it shows the time, and how much is left if the length is fixed.
- Everything can be done from the keyboard too: cursor keys, Return, Return to record; an underlined
  letter for every choice; Help opens the guide. A double click in the list moves to "Record".
- Shorter messages, with the status in bold; help bubbles under the pointer.

MP4 video on the Amiga (0.9):

- New program `screentape-mp4`: it makes the MP4 video from a recording, without another computer.
  From the Shell: `screentape-mp4 prova.dat`.
- `ScreenTape` starts it by itself at the end of the recording (check box "MP4 video"), with a bar that
  tells how much is left. "Stop" ends it; the recording always stays. To make the video of an earlier
  recording, use the Project menu.
- The programs are compiled with `-fbbb=-`: an optimization of the toolchain generated wrong code.

New name (0.8):

- btsrec becomes **ScreenTape**. The window is `ScreenTape` (it was `btsrecGUI`), the recorder
  `screentape-rec` (it was `btsrec`), the app for the Mac `ScreenTapeVideo.app`, the Python package
  `screentape`. The file format is still BTS2: recordings made earlier can be read as before. The
  choices saved by btsrecGUI are not carried over to ScreenTape. The entries below keep the old names.

App for the Mac:

- `make app` makes `btsrecVideo.app`: drop the recording on its window and the MP4 video appears
  beside it. Without Python or ffmpeg, in Italian and in English. It never overwrites a file.

Area with the mouse (0.7):

- In `btsrecGUI` the button "Draw an area..." lets you choose with the mouse the part of the screen to
  record. The recorder does not change: it gets `LEFT TOP WIDTH HEIGHT`.

Window (0.6):

- New program `btsrecGUI`, with MUI: you choose what to record from a list, the file names are
  proposed for you, at the end there is a summary. In Italian and in English.
- btsrec does not change: `btsrecGUI` starts and stops it.

Structure (phase 0):

- Structure of the project: `amiga/`, `host/`, `tests/`, `docs/`.
- `Makefile` instead of `build.sh`; the compiled program goes to `build/`.
- `btsparse.py` and `btsvideo.py` become the package `btsrec` (`info` and `video`), with the
  same results.
- Automatic tests of the format and of the original recording.

Recorder rewritten in modules (phase 1), same format and same use:

- Several programs that play together no longer corrupt the sound.
- If another program has changed `BeginIO`, btsrec saves the file and exits, instead of
  hanging forever.
- Before it exits it waits until no task is inside the patch.
- After CTRL-C everything is freed: before, the final `printf` could end the program and leave
  about 45 MB of memory and the Workbench screen in use.
- Arguments checked, errors when opening and writing reported, lost sound counted.
- The window is limited to the visible part; a screen that is not RTG is refused.
- A second btsrec started together with the first one is refused.

Recording to disk (phase 2), with the new format `BTS2`:

- Sound and pictures are written during the recording: the length no longer depends on the memory
  (about 10 MB instead of 45).
- The runs of a row that changed are compressed when it is worth it.
- If the recording is cut off, the file can be read up to that point. If the disk is slow, lost blocks
  and frames are counted and reported.
- The frames follow a precise timer instead of `Delay()`.
- `btsrec info` and `btsrec video` read both `BTS1` and `BTS2`, one picture at a time.

Complete sound (phase 3):

- Blocks of 8, 16 and 32 bits, mono and stereo, with volume and position.
- Several programs together are mixed into one stereo track at 48 kHz.
- Pauses stay in their place. Linked blocks (`ahir_Link`) make one continuous sound, and
  the difference between the audio clock and the clock of the pictures is corrected.
- `btsrec video` makes a video of the whole recording or of the part between `--start` and `--end`,
  with windows of any size. The new command `btsrec audio` writes only the WAV.
- `BTS2` also records the address of the request and the reply port.

Everyday use (phase 4):

- `WINDOW` chooses the window by its title, `LEFT TOP WIDTH HEIGHT` an area, `PUBSCREEN` the
  screen. Without any of them the whole screen is recorded: for the same window as before you
  need `WINDOW Say`.
- The window is followed when it moves; if it closes, the recording ends.
- btsrec is a commodity: `ctrl alt r` (or `HOTKEY`) stops the recording and, with `WAIT`, starts it.
- `SECONDS` and `FPS` are optional.

Package (phase 5):

- `make dist` makes `btsrec-VERSION.lha` with program, AmigaGuide guide in English, icons and Python
  tools. The same code always gives the same archive.
- btsrec contains the string for the `Version` command.
- Licence GNU GPL version 3 or later. The archive contains the complete source and the text of the
  licence.

Fixes after a complete review:

- With slow frames (whole screen) and music, the pictures did not get to the disk and many were
  lost. Now the fullest buffer is written first.
- Writes to disk of 64 KB at most: on one disk of the Vampire those over about 128 KB arrived
  damaged, and with them the pictures of the whole screen.
- When the disk is full the file ends with the last good data.
- btsrec always leaves some CPU to the other programs, even at high priority.
- A large audio block, or a frame when memory was short, was lost even with an empty buffer.
- If a program removed its own patch during the recording, the next recordings were silent.
- Return code 5, not 0, when the last audio blocks are lost.
- `video` and `audio` read the recording in pieces: before, one hour could take tens of GB.
- Recordings that were cut off: pictures at the right time and the last sound complete.
- Sound in the right place even if the recording starts in the middle of a piece of music, if a
  block was lost or if a sound goes on after a short pause.
- A screen with 256 colours is refused: it gave wrong pictures without a warning.
- Right colours in the video (BT.709), video of recordings that are all black, clear messages for
  damaged files and wrong arguments.
