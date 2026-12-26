# Tests on real Amigas

Up to 0.7 the program was called btsrec (`btsrec`, `btsrecGUI`): the tests of that time use those
names.

The test programs are compiled with `make amiga-tests`:

- `ahistress ID SECONDS BYTES`: plays silent blocks filled with the byte `ID`. Start several of them
  during a recording, then `tests/amiga/check_stress.py RECORDING ID...` checks that no block is
  mixed up.
- `movewin SECONDS ROWS`: window "Say" with a moving bar, `ROWS` lines high.
- `colscreen DEPTH SECONDS`: public screen with eight bars of known colours;
  `tests/amiga/check_colours.py` compares them with the recording.
- `walkwin`: window "Walk" that moves, shrinks and closes.
- `synctest COUNT`: flashes and beeps at the same moment; `tests/amiga/check_sync.py VIDEO.mp4`
  measures the distance between them in the finished video.
- `overpatch SECONDS`: changes `BeginIO` of ahi.device on top of btsrec and then puts it back.

## Phase 1, 25.12.2026, Vampire (68080, OS 3.2, AHI 4.180, AmiKit, 1280x720)

| Test | Result |
|---|---|
| Recording of 8 s with the voice of `Say` | 13 blocks, 146 frames, MP4 made correctly |
| Three `ahistress` together, 8 s | 527 blocks, none mixed up |
| CTRL-C with two programs playing | File saved, 243 intact blocks |
| Arguments missing or out of range, no such window | Message and code 10 or 20, no file |
| `overpatch` already there before the recording | Normal recording, patch removed |
| `overpatch` started during the recording | File saved, code 5, inactive patch left |
| Next recording with that patch still there | Sound recorded only once |
| Recording after `overpatch` has exited | Patch removed, original vector verified in memory |
| 100 recordings of 1 s with two programs playing | No error, last recording intact |

**Memory.** Every recording leaves about 100-150 bytes in use. They do not belong to btsrec: 100 starts
of `overpatch`, which uses only `SetFunction()`, leave 11224 bytes, while 100 openings of
ahi.device without `SetFunction()` leave about 1000. On this system `SetFunction()` is itself
patched.

**To remember.** For the same reason the value returned by `SetFunction()` is not
reliable: `patch.c` always reads the vector from the jump table.

## Phase 2, 25.12.2026, same Vampire

| Test | Result |
|---|---|
| 8 s at 20 frames/s in `RAM:` | Exactly 160 frames |
| Second btsrec during the recording | Refused, no file |
| Window of 392x309 that changes completely, on `Storage:`, without compression | 73 frames in 20 s, 171 lost and reported (the disk manages about 650 KB/s), no audio block lost |
| The same, with compression | 401 frames in 20 s, none lost |
| 10 minutes on `Storage:` with three programs playing | 41513 blocks, all intact, 11694 frames, none lost, file of 22 MB |

In the 10 minutes about 300 frames out of 12000 are missing: btsrec was running at priority -5 and once
it stood still for 2.4 s. The frame rate depends on the priority of the Shell it is started from.

## Phase 3, 25.12.2026, same Vampire

| Test | Result |
|---|---|
| `synctest 12` recorded at 25 frames/s, video at 50 | Picture between -9 and +18 ms relative to the sound |
| The same, video at 25 | Between -29 and +7 ms |
| Two `ahistress` and the voice of `Say` together | Three separate streams, 584 blocks, none lost |

With blocks of only 68 ms AHI accepted one every 140 ms: the pauses that `info` shows are
real. The delay between AHI and the loudspeaker has not been measured.

**Not tested.** 68040/060 machines, 32 bit sound from a real program.

## Phase 4, 25.12.2026, same Vampire

| Test | Result |
|---|---|
| `WINDOW w#?k` on `walkwin` | Followed while it moves; when it shrinks, the rest is black; when it closes the file is complete, code 0 |
| Area of 100x50 | 60 frames in 3 s |
| Whole screen 1280x720 | 25 frames in 5 s, up to 251 ms each |
| Wrong title, screen, area or key | Message and code 20, no file |
| `WINDOW` together with an area | Message and code 10 |
| Second btsrec | Refused, code 20 |
| `WAIT` and `ctrl alt r` twice | It starts and stops; 15 intact audio blocks |
| 20 recordings of one second | No library left open, less than 2 KB of memory less |

The first version left `dos.library` open once for each recording: `CxBase` is the variable that
libnix uses to close the libraries, and btsrec set it to zero.

**Not tested.** Remove, Disable and Enable from Exchange, windows partly outside the screen.

## Package 0.5, 25.12.2026, same Vampire

LhA 2.15 checks and extracts it; `Version` recognizes program and guide; the extracted program
records; MultiView opens the guide; icon.library reads the two icons.

**Not tested.** Opening the drawer from Workbench (here there is Directory Opus), the other pages
of the guide on the screen, a machine not used for development.

## After the review, 25.12.2026, same Vampire

| Test | Result |
|---|---|
| Whole screen, 32 s, two `ahistress` and `movewin`, on `Storage:` | 120 frames, 871 intact blocks, but the first frame damaged on the disk: see below |
| `overpatch` started before and ended during the recording | Warning and code 5; the next recording records the sound (30 blocks) |
| `PUBSCREEN colscreen` at 15 and 16 bits | Colours right within the precision of the screen (7 out of 255) |
| `PUBSCREEN colscreen` at 8 bits | Wrong picture, code 0: now it is refused |
| Whole screen with `ChangeTaskPri 1` | The other programs almost at a standstill: 3 audio blocks a second, against about 15 at priority 0. The advice is good only for windows |

### Large writes on `Storage:`

The first whole frame (177 KB) arrived damaged: from byte 1024 of the file on there was the data that
belonged 130560 bytes (255 sectors) further on. It is not the fault of btsrec, a normal `Write()` does
it too (`tests/amiga/bigwrite.c`, 200000 bytes, read again and compared):

| Where | Pieces | Result |
|---|---|---|
| `RAM:` | 200000 | right |
| `Storage:` | 65536 | right |
| `Storage:` | 126976 | right |
| `Storage:` | 200000 | 143872 bytes wrong, from byte 1024 |

The cause is the `MaxTransfer` of that partition, too high for `2nd.scsi.device`
(remedy: `MaxTransfer` at `0x1FE00`). btsrec now writes in pieces of 64 KB
at most. With the corrected version, again on `Storage:`:

| Test | Result |
|---|---|
| Whole screen, 30 s, two `ahistress` and `movewin` | 114 frames, no damaged picture, 821 intact blocks, none lost |
| `synctest`, 25 fps | Picture from +3 to +40 ms relative to the sound (one frame lasts 40 ms) |
| Drawer that does not exist | Message and code 20 |
| Memory and libraries after all the tests | `ahi.device` stays open once: this is intended, for the patch left by `overpatch` |

## The window (`btsrecGUI`), 25.12.2026, same Vampire, MUI 5 (muimaster 21.227), in Italian

| Test | Result |
|---|---|
| Window `Say`, synthetic voice, stop with `ctrl alt r` | 9.9 s, 174 frames, 15 audio blocks, none lost; btsrecGUI is not seen in the pictures |
| Stop with the Stop button, after a second start of btsrecGUI | Complete file, right summary |
| Length 10 seconds; the whole screen | It stops by itself; about 5 pictures a second, and the summary says so |
| Title that changes every second | The choice stays, the recording starts |
| Title ``a #? (b) 'c' 50% ~[x]`` | Found the right window, file `a-b-c-50-x-01.dat` |
| Window closed during the recording | Complete file, the summary says why it ended |
| Disk full (`RAD:`) | "Saved, but it ended early", the proposed name moves on to the next one |
| Name already used, also after a change of drawer | It asks if the name was typed by hand, otherwise it takes the first free one |
| btsrec missing; another btsrec running | Clear message |
| Quit during the recording | It asks; with `QUIT` from ARexx while the window is hidden it stops, saves and exits |
| Drawer requester open | No recording and no quitting until it is closed |
| Start with `WBRun`, settings found again, menu | They work; with these MUI preferences the menu opens with the right button on the window |
| Package 0.6 extracted with LhA, start with `WBRun`, one recording | Works, with nothing installed |
| Memory, four openings in a row | About 1.5 KB each time, like another MUI program |

**Not tested.** MUI 3.8, the English texts on the screen, a small screen, an Amiga with the default
stack of 4 KB (the change of stack has been checked only in the compiled code).

## Area with the mouse (0.7), 25.12.2026, same Vampire, in Italian

| Test | Result |
|---|---|
| Area of 220x250 drawn from the bottom right to the top left | 7.5 s, 150 frames, none lost; the video matches that place of the screen, with no offset |
| Area of 182x12, only the title of a window | Recorded, correct video |
| The whole screen from one corner to the other | Area of 1280x720, borders included |
| Click without dragging | Chooses nothing, you can try again |
| Esc, right button | It goes back, choice and summary stay |
| Drawing again | The previous rectangle is shown |
| Another window opens and closes over the drawing | The drawing repairs itself |
| Another window becomes active while dragging | The drag is cancelled, you can start again |
| Second start of btsrecGUI while drawing | The drawing closes, the window comes back |
| `QUIT` from ARexx while drawing | It exits, the screen stays clean |
| Recording of a window | As before |
| Memory, four drawings in a row | About 1.7 KB each time, like hiding and showing the window without drawing (2 KB) |
| Package 0.7 extracted with LhA, start with `WBRun`, area drawn and recorded | Works |

**Not tested.** A screen larger than the monitor, a change of resolution with an area already
drawn (the check of the area has been tested only on the Mac), the English texts on the screen.

## The MP4 video on the Amiga (0.9), 25.12.2026, same Vampire, in Italian

| Test | Result |
|---|---|
| Original recording (20 s, 394x296, 44100 Hz mono) | 8-9 s; file identical byte for byte to the one made on the Mac |
| Window `Say`, 11 s, with the automatic video | File identical to the one from the Mac; picture from -15 to +12 ms relative to the sound |
| Window `Say`, 531 s, 10615 frames, closed during the recording | Nothing lost; video in 4 minutes and 20; from -25 to +25 ms on 462 beeps, without drift; 11 MB |
| The whole screen at 1280x720, 131 s, 544 frames | Video in 109 s (188 s before the last optimizations) |
| Quality compared with the recording (PSNR) | 37 dB the window, 39 dB the whole screen |
| Stop halfway through the video | "Video stopped", no half-finished file, the recording stays |
| Closing the window during the video | It asks; Cancel goes on, "Stop and quit" ends the video and deletes the half-finished file |
| Video of a recording made earlier, from the menu and with Amiga M | Works |
| Disk full (`RAD:`) | "Disk full", no half-finished file |
| Recording that does not exist, from the Shell | "Object not found", code 10 |
| Window without sound | Video without an audio track |
| Package 0.9 extracted with LhA, start with `WBRun`, recording and video | Works |

In the video of 531 s the pictures are identical to those made on the Mac and in vamos. In the sound 24
AAC blocks out of about 22900 are different, by 13 out of 32768 at most: it cannot be heard. The cause
has not been looked for; it is probably a different rounding of the FPU of the 68080.

**Not tested.** A real 68020-68060, an Amiga without FPU, MUI 3.8, a recording of one hour, memory that
runs out during the video (the audio case is fixed and checked by reading the code, not provoked).

## The redesigned window (0.10), 25.12.2026, same Vampire (MUI 5)

| Test | Result |
|---|---|
| Sizes in Italian | 326x451 when it opens, 326x387 at its smallest: it fits on a 640x480 screen |
| With the keyboard only: cursor down, Return, Return | Chooses the window and records it |
| Second start during the recording | The window comes back with the time in the bar; Return stops |
| Length 10 seconds | The bar fills up, "0:05 / 0:10", then the video starts by itself |
| All the states, from the choice to the finished video | No element moves or changes its size |
| Area drawn after the D key | The row appears in the list, already chosen; "Record" is active |
| The chosen window closes | It says so, "Record" is disabled |
| Name with `/` and `:` | Refused, the cursor goes back to the name |
| Very long title | Cut, the size on the right stays |
| Double click in the list | Moves to "Record", starts nothing |
| Help, help bubbles under the pointer, English version | They work, the English texts fit |
| Stop during the video | "Video stopped", the recording stays |
| Package 0.10 extracted with LhA, start with `WBRun`, recording and video | Works |

**Not tested.** MUI 3.8, other MUI themes (with visible group frames), fonts of 8
pixels, a real 640x480 screen.

## The languages (0.11), 25.12.2026, same Vampire (locale.library 47.31)

| Test | Result |
|---|---|
| Italian from the Locale preferences, from the package extracted with LhA and started with `WBRun` | Works |
| Window in German, French, Spanish, Portuguese, Brazilian Portuguese, Dutch, Swedish, Danish, Norwegian | From 298 to 339 pixels wide, no text cut |
| In German: area drawn, recording, video | Texts and keys right |
| Polish and Russian | The codes are right; the letters are not, because a font with those letters is missing there |
| Catalog changed when the program has already been used | The old one stays in memory until `Avail FLUSH`; a different version is read again instead |

The languages other than Italian were seen with a test version that takes the language from a
variable: the Locale preferences of that Amiga were not touched.

During these tests the Amiga froze twice, without a guru, while a remote control tool was taking a
picture of a window. The cause is not known; all the starts and recordings after that went
well.

**Not tested.** A check by a native speaker; Polish and Russian with their fonts and their keyboard.

## Package for Aminet (0.11, 25.12.2026)

`build/aminet/ScreenTape.lha`, compressed with `dist/lh5.py`, opened with the LhA of the Vampire: the
files in the extracted drawer are all identical to the original ones. From there: start as from the
Workbench, window in Italian, guide, recording of 4 s of the clock (88 pictures, none lost) and MP4 video.
Without sound: the sound had been tested with the previous package of 0.11.

## Player, drawer, stop key and icons (0.12), 26.12.2026, same Vampire (MUI 5, AHI 4.180, Directory Opus 5)

| Test | Result |
|---|---|
| `synctest` recorded at 25 fps, watched in the player, and the window of the player recorded at 50 fps | Picture from +10 to +49 ms relative to the sound (in the recording it started from, from -14 to +17) |
| Pause, stop, space, slider forward and back, Esc | They work, the picture is always the one of that moment |
| End of the recording, then play again | It stops at the total time and starts again from the beginning |
| The whole screen at 1280x720, while its MP4 is being made | Shown at half the size, the video is completed |
| Iconify and quit during playback | The player comes back, paused; it exits cleanly |
| An .mp4 without its recording | Clear message |
| "Open drawer" with Directory Opus | The right drawer opens, also with spaces in the name |
| Recording from the window, stopped with Amiga+R | Complete file, the video starts by itself |
| With `HOTKEY`: left and right Amiga with R, Esc, F10 | They stop the recording |
| "Stop key" set to Amiga S | The right one stops; the left one does not, because AmiKit takes it before every commodity and opens a Shell |
| Memory and libraries after playing a whole recording | 4.5 KB less, no library left open |
| New icon on the desktop of Opus | In colour, with soft edges |

Before this point the machine restarted by itself several times: two errors of the player, described in
`architecture.md` (`GetAttr()` and `MUIM_AskMinMax`), now fixed.

**Not tested.** "Open drawer" with the real Workbench, the player without AHI or with a slow disk, the
icons with four colours on a Workbench 3.1, MUI 3.8, Caps Lock with the stop key.

## AmigaOS 4, 26.12.2026, Sam460 (460EX, Kickstart 54.57, AHI 6.6, Radeon, 1920x1080 at 32 bits with the effects)

Native programs, compiled with `make os4 os4-tests`. The new tests are in `tests/os4`.

| Test | Result |
|---|---|
| `probe`: DoIO, SendIO and BeginIO from PPC and from 68k | Each one seen exactly once, original method put back |
| Three PPC `ahistress` and three 68k ones together, 8 s, 640x400 | 278 blocks, all six IDs, none mixed up or lost, 160 frames out of 160 |
| CTRL-C while three programs are playing | File saved, no process left |
| `overpatch` before and during the recording | Good recordings; an inactive stub stays, as on OS 3 |
| 100 recordings of 1 s with two programs playing (`runseg`) | No error |
| Free memory after another 75 recordings, at rest | It does not go down. Right afterwards it may seem to: the system gives it back at its own pace |
| `disktest`: 20 MB in `RAM:`, 100 MB on `Work:` | Read back the same; the recorder waits 0.8 and 28 ms at most |
| `disktest` 100 times with `runseg`, which unloads the code at once | No error |
| `screentest`: window with 50% transparency | The screen that is read contains the result of the effects; the pointer is not there |
| Window that moves, shrinks and closes | Followed, the rest black, complete file |
| Whole screen 1920x1080 | 16 frames in 6 s, up to 346 ms each |
| `synctest 12`, 25 frames/s | Picture between -3 and +40 ms relative to the sound: one frame at most |
| `screentape-mp4` on the test recording | Identical byte for byte to the one made on the Mac |
| Time of `screentape-mp4`, a window of 390x316, 16.4 s, 287 pictures that change, from `RAM:` | 1.5 s, the mean of eight times |

**Reading the screen.** 33 MB/s, 254 ms for 1920x1080. A blit to normal memory is no
faster, but a copy inside the card takes 1.3 ms: the picture is read from that copy, so a frame is all
from the same instant.

That one long read kept every other program waiting. Now it is done in strips of 30000 pixels, about
4 ms each. `lagtest`, a program that sleeps 20 ms, computes 1 ms and draws, during a recording of the
whole screen (all at priority 0; Amigent's jobs run at -5, so `ChangeTaskPri 0` first):

| | Sleep, mean and worst | Drawing, mean and worst |
|---|---|---|
| No recording | 20.1 and 24.0 ms | 0.1 and 0.2 ms |
| One read | 37.5 and 279.0 ms | 8.8 and 259.7 ms |
| Strips | 20.9 and 25.1 ms | 1.5 and 7.7 ms |

The recording is as fast as before (18 frames in 7 s) and the pictures are the same. A lower
priority changed nothing.

**Not tested.** Disk full, recorder that crashes during the recording, 15 and 16 bits, other cards.

### The ReAction window, same day, same Sam460, in Italian

| Test | Result |
|---|---|
| Guide opened and closed 22 times from the window with other windows changing, 7 times from the player while playing | No hang. Before `view_calm()` the whole system stopped at the second or third time |
| Guide missing | Help shows nothing, not even a message; the window goes on |
| Drawer typed by hand, drawer from the requester | Both kept; a missing drawer is created |
| Question "Replace?" | Return and Esc keep the file, S replaces it |
| Second start during a recording | The window comes back with Stop and the time |
| Quit during a recording | It asks; Return goes on, F stops and quits: complete file, 314 frames, none lost |
| Player with sound, 13 s | 270 pictures |
| Iconify and double click on the icon with the player open | Both come back, the player in front |
| Underlined letters, Tab, cursor keys, choosers | They work |
| German | All the texts fit |
| Russian | The system refuses the catalog, because the Sam uses western characters: the window takes the next language |
| Start with `WBRun` | It works; about 28 KB of memory less afterwards, measured once |
| Icon in AmiDock | The 36x36 one of AmigaOS 3 was small and too low; with the 64x64 one it is as large and as high as the others |
| ScreenTape put in AmiDock by the user, then a recording | AmiDock adds an icon for each program that runs, also then: there were two. Now there is one, and a click on it brings the window back with Stop |
| Icon put in AmiDock, or taken away, while ScreenTape runs | Right from the next time the window hides |
| Icon of ScreenTape left out on the Workbench | No second one beside it while the window is hidden |
| Use by hand: a song in AmigaAMP recorded with its sound | Good sound and picture |

**Not tested.** Double click on the icon of the program in a Workbench drawer, Russian and Polish with
their own characters, a small screen, other themes, AmiDock not running (then the hidden window has an icon on the Workbench).

## The MUI window after the split, 26.12.2026, Vampire (MUI 5, 21.227), in Italian

| Test | Result |
|---|---|
| `screentape-rec` and `screentape-mp4` | Identical byte for byte to 0.12 |
| Recording of a window with Return and Amiga+R, video | 85 pictures, none lost, MP4 made |
| Area drawn with the mouse, second start and Quit during the recording, Return on the question | The recording goes on: 308 pictures, none lost |
| Question "Replace?", player, guide, iconify and second start | As in 0.12 |
| Memory for each start and end | 6 to 9 KB less, the same with the published 0.12; the MUI preferences alone lose 12 KB: it is not ScreenTape |
