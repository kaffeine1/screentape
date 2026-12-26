# Architecture of the recorder

| File | Task |
|---|---|
| `amiga/src/main.c` | Arguments, recording loop, saving, order of closing |
| `amiga/src/audio.c` | Copy of the `CMD_WRITE` requests of ahi.device |
| `amiga/src/patch.c`, `stub.s` | Patch of `BeginIO()` and its removal |
| `amiga/src/video.c`, `cgx.s` | Finding and reading a window, area or screen |
| `amiga/src/hotkey.c` | Commodity: hotkey and Exchange |
| `amiga/src/clock.c` | EClock shared by audio and video, wake-up for the frames |
| `amiga/src/writer.c` | Writing to disk during the recording |
| `common/ring.c` | Ring buffer between recording and disk |
| `common/bts2.c` | Writing the format, with no Amiga dependencies |

## The patch

`BeginIO()` runs in the tasks of the programs that play sound. A task can be stopped at any
instruction, so it is never possible to know if it is safe to free the code of the patch. These
are the rules:

1. **The stub is never freed.** It is in a block of its own (about 130 bytes), found through the
   public semaphore `screentape.beginio.1`. Later recordings use the same block, if the patch
   could be removed.
2. **The stub counts who is inside.** It raises `users` *before* it reads `hook`. So when `hook`
   is 0 and `users` is 0, nobody is in the code of the program and nobody can enter it: only then
   can the program exit.
3. **The patch is removed only if the vector is still ours.** The check and `SetFunction()` are
   under the same `Forbid()`. If another program has patched later, the stub stays and passes the
   calls to the original. The next recording puts a new one on top: it is not possible to know if
   the old one is still called, and if it were not, the recording would be silent.
4. **As long as the stub is in the device, the device cannot be unloaded**: patch.c keeps
   `lib_OpenCnt` raised.
5. The semaphore is held during the recording, so two screentape-rec never overlap.

## The buffers

There are two ring buffers, 1 MB for audio and 8 MB for video (or at least three whole frames;
less if there is not enough memory). The content is already in the format of the file, so it is
written to disk without copies.

- Space is reserved under `Disable()`, for audio together with reading the clock: the blocks do
  not overlap and are in time order. The copy, which is long, is done outside.
- A reserved chunk has type 0. When all the data is there the type is written, and only then can
  the disk take it.
- An empty buffer starts again from the beginning: this way a chunk fits even if it is larger than
  half of it.
- If the buffer is full, the block or the frame is lost and is counted. A lost frame leaves no
  errors: its changes end up in the next one.

## The disk

`writer.c` sends `ACTION_WRITE` packets directly to the filesystem and does not wait for the
reply. A packet is never larger than 64 KB, because some disks corrupt larger writes
(`docs/hardware-tests.md`); up to 16 wait in a queue at the filesystem. If one fails, the file is
cut where the good data ends.
Each time it writes from the buffer that is fuller in proportion: if audio always went first, the
pictures would never reach the disk when the frames are slower than the frame rate.
When a frame is slower than the frame rate, screentape-rec still sleeps for a quarter of the time
it took, otherwise at high priority it would stop the programs being recorded.

The main loop sleeps until the wake-up for the next frame, the end of a write or CTRL-C. One
process is enough, so there is no second task to stop at the end. The frames follow the wake-up of
timer.device and not `Delay()`, which has a step of 20 ms.

## Order of closing

Switch off the hook, wait for `users` = 0 (5 s at most), write what is left and `DONE`, wait again
if needed, remove the patch, free the buffers. The file is closed before everything else, so the
recording is not lost because of a program that hangs.

The messages use only dos.library: the stdio functions of libnix check CTRL-C and can end the
program without cleaning up.

## What the tests check

- `test_writer.py`: the original recording, passed through `ring.c` and `bts2.c`, stays the same;
  files cut in the middle; random frames; four threads on a small buffer.
- `test_capture.py`: the real recording loop and the real `writer.c`, with simulated clock and
  disk.
- `test_m68k.py`: the real `patch.c`, `stub.s`, `audio.c` and `ring.c` on an emulated 68040, with
  an imitated exec.library and a single task.
- `video.c`, `main.c`, the real AHI and concurrent tasks are tested on an Amiga:
  [hardware-tests.md](hardware-tests.md).

## The window

| File | Task |
|---|---|
| `amiga/gui/control.c` | What the window does: events, recording, video, messages. The same for all systems |
| `amiga/gui/view.h`, `pview.h` | What it asks of the code that draws the main window and the player window |
| `amiga/gui/mui/view.c`, `pview.c` | The two windows with MUI: AmigaOS 3, later MorphOS and AROS |
| `amiga/os4/view.c`, `pview.c` | The two windows with ReAction: AmigaOS 4 |
| `amiga/gui/engine.c` | Starts screentape-rec or screentape-mp4 in a process of its own, stops it, collects the result |
| `amiga/gui/windows.c` | List of the windows of the public screen |
| `amiga/gui/area.c` | The rectangle drawn with the mouse |
| `amiga/gui/player.c` | The player: drawing, sound with ahi.device, time |
| `amiga/gui/open.c` | Opens the drawer in Directory Opus or on the Workbench |
| `amiga/gui/logic.c` | Names, areas, arguments, reading the result: no Amiga parts, tested on the Mac |
| `amiga/gui/text.c` | The texts: English in the program, or from the catalog |
| `catalogs/ScreenTape.cd`, `*.ct` | All the English texts, and one translation per language |

- **One common part and one view per system.** `control.c` and `player.c` know neither MUI nor
  ReAction: they call the functions of `view.h` and `pview.h`, and the Makefile chooses who
  implements them. Look, keys, menus, help and saved settings are up to the view; what they mean is
  not. The texts are passed with the codes of the catalog (`\33b`, `\33n`), which both MUI and
  ReAction understand.
- **With ReAction** a string gadget takes the cursor only if the window is active: after a requester
  the view waits for `WMHI_ACTIVE`. The rows of the list are changed with the `LBM_...` methods,
  without detaching the list, or it would look empty for a moment every time a title changes. The
  settings are in `ENVARC:ScreenTape.prefs`, the second start goes through application.library. The
  picture of the player is drawn only in the main loop: the hooks can run in another task and only
  send a signal.
- **On AmigaOS 4 a gadget must not change while a guide opens.** amigaguide.datatype holds the
  gadget lock of Intuition and then waits for its state lock; a program that changes a gadget at that
  moment takes them in the opposite order, and the whole system stops, mouse included. Seen on the
  Sam460 (Kickstart 54.57) with the owners of the locks read on the machine. It is a fault of the
  system and any program can meet it. For the changes that ScreenTape makes only because time passes,
  `view_calm()` waits until no window has opened, closed or changed title for 0.8 s, 5 s at most. This
  makes it unlikely, not impossible.
- **Questions with ReAction** have a window of their own: requester.class cannot make Return give the
  safe answer. The drawer is a string gadget and a button that opens the ASL requester, because
  getfile.gadget takes a drawer typed without a `/` at the end for a file.
- **The recorder stays a separate program.** `ScreenTape` loads it and runs it with `RunCommand()`
  in a process that it creates itself: this way it knows the process to send CTRL-C to and gets the
  return code. The process ends under `Forbid()`, after it has sent the message: its code cannot be
  removed before.
- **The summary comes from the `DONE` chunk** of the file, not from what screentape-rec prints. Of
  the messages, the warnings and the errors are translated; a test checks that none is missing.
- **The progress of the video** goes through a public port, `SCREENTAPE.PROGRESS`, which holds two
  numbers (`amiga/include/progress.h`). screentape-mp4 writes them under `Forbid()` only if the port
  is for it; the window reads them once a second. On its own, in the Shell, it does not find the
  port and prints.
- **The languages are locale.library catalogs.** From `ScreenTape.cd`, `dist/mkcat.py` makes the
  English texts for the C code (`build/gui/texts.h`), and from each `.ct` a
  `Catalogs/<language>/ScreenTape.catalog`, after checking lengths, placeholders, sequences,
  characters and key letters. The number of a text is its place in the `.cd`: this is why a catalog
  is valid only for the version of ScreenTape it was made with, otherwise the window stays in
  English. The program looks for the file by name in the `Catalogs` drawer next to itself:
  locale.library 47.31 should do it by itself, but it decides from the flags that `Lock()` leaves in
  the processor, and on the Vampire it does not find it.
- **MUI registers a commodity with the title of the program.** It cannot be `screentape-rec`, or the
  recorder would say that it is already running.
- **The area is drawn on a copy of the screen**, in a borderless window as large as the screen.
  Drawing directly on the screen would mean locking the layers, and so the other programs, until the
  user has finished. The rectangle has a dark line and a light one: with inverted drawing
  (`COMPLEMENT`) it would disappear on medium grey. ScreenTape keeps responding while the user draws,
  so a second start, Exchange or `QUIT` from ARexx work.
- The titles reach `WINDOW` as an AmigaDOS pattern with the special characters escaped. The pattern
  is limited to 120 characters: beyond that, the rest of the title can be anything. The numbers in
  the title match any number, because music players and disks change them all the time; the chosen
  window is brought to the front, and screentape-rec takes the first one.
- **The player reads the recording, not the MP4.** Decoding H.264 is too much for a 68k, while the
  recording already contains the pixels to draw. It uses the same files as the MP4 video to read and
  mix (`recording.c`, `segments.c`, `mix.c`) and `mp4/play.c`, tested on the computer by
  `test_play.py`.
- **The time of the player follows the sound.** Two linked requests to ahi.device hold half a second
  each; when one ends, it is known where the sound is and the clock is corrected. Late pictures are
  applied but not drawn. Without AHI there is still the clock.
- **With `GetAttr()` the variable is always a `ULONG`.** It writes 4 bytes: with a `BOOL` it
  corrupts the two next to it.
- **In `MUIM_AskMinMax` the pointer to the sizes is read after the call to the superclass.** With
  MUI 5 it is NULL before: reading it earlier means writing to address zero, and the Amiga restarts.
- **`lister new` of Directory Opus wants the name without quotes**, even with spaces.
- **The stop keys** go through a single CxObject for each Amiga key: `amiga r` becomes
  `lcommand r` and `rcommand r`. The description is made lower case, because for commodities.library
  an upper case R means Shift+R, and Caps Lock is ignored.

## The MP4 video

| File | Task |
|---|---|
| `mp4/main.c` | Arguments and CTRL-C on the Amiga |
| `mp4/io_amiga.c` | Files and memory on the Amiga, also for the player |
| `mp4/io_host.c` | The same functions on the computer, for the tests |
| `mp4/recording.c` | Reads BTS1 and BTS2 in pieces; every number in the file is checked before it is used |
| `mp4/segments.c`, `mix.c` | Mixes the audio, like `host/screentape/mix.py`, one piece at a time |
| `mp4/h264.c`, `aac.c` | They use minih264 and vo-aacenc ([mp4/README.md](../mp4/README.md)) |
| `mp4/container.c` | Writes the MP4 file |
| `mp4/movie.c` | Puts it all together and estimates the time left |

- **It is a separate program and starts when the recording is closed.** If something goes wrong, the
  recording is already safe. It runs at priority -1, so the Amiga can be used.
- **The code of the tests is that of the Amiga.** On the computer it is compiled with memory access
  checks; `test_mp4.py` also compares the file made by the 68k program in vamos, which must be
  identical byte for byte.
- **Only what changes is compressed.** The recording says which runs of each row have changed, so
  it is known which macroblocks (16x16 pixels) to touch; the others are skipped without looking at
  them. A complete picture, which the video can jump to, comes every 30 seconds, because for the
  whole screen it takes seconds. Long silence is compressed only once.
- Times are in 90000ths of a second and the pictures last as long as needed: none are invented.
- The index goes at the end of the file, which is written in pieces of 64 KB at most, like the
  recordings.
- The tables of minih264 need a large stack: `__stkinit` of libnix switches to one of 200000 bytes.

## The compiler

GCC 6.5.0b of the toolchain adds optimizations of its own for the 68k, controlled with `-fbbb=`. With
`-O2 -mtune=68040` and with `-O3` one of these lost the value returned by `copy_pixels()` in
`recording.c`: the video came out wrong only on the Amiga. `-fbbb=-` turns them all off, and on the
Vampire no difference in speed can be measured. It applies to all the programs, even if no error was
seen in the others. `-m68080` is also to be avoided: with it the Vampire restarted.

## The Mac app

| File | Task |
|---|---|
| `mac/Recording.swift` | Reads BTS1 and BTS2; every number in the file is checked before it is used |
| `mac/Mix.swift` | Mixes the audio, like `host/screentape/mix.py` |
| `mac/Video.swift` | Writes the MP4 with AVFoundation and puts it next to the recording |
| `mac/App.swift`, `Texts.swift` | The window, the texts in Italian and in English |
| `mac/main.swift` | Start; with `--pcm`, `--rgb`, `--video`, `--beside` it works without a window, for the tests |

- **The Python tools remain the reference.** `test_mac.py` compares the pictures, which must be
  identical, and the audio, which can differ by 1 in 32768 at most.
- The video is prepared in a temporary folder on the same disk and moved at the end: a half-finished
  file never appears next to the recording. Before starting, it tries to write there, so a protected
  folder is found out at once.
- When quitting during the work, the app waits (5 s at most) for the temporary file to be deleted.
- Without Xcode the SwiftUI macros are not there: no `@State`, the state is in `Jobs`.
