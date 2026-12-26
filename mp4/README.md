# screentape-mp4

Makes an MP4 video (H.264 and AAC) from a recording, on the Amiga itself. How it works is in
[docs/architecture.md](../docs/architecture.md).

The files in this drawer belong to ScreenTape (GPL 3 or later). The two drawers inside it do not:

| Drawer | What it is | Where from | Licence |
|---|---|---|---|
| `minih264/` | H.264 encoder by lieff | https://github.com/lieff/minih264, `minih264e.h` of commit 5d2b0058143ae225a7eb9664bba1f7324ab4a098 | CC0 1.0 (`minih264/LICENSE`) |
| `vo-aacenc/` | AAC encoder by VisualOn, from Android | https://github.com/mstorsjo/vo-aacenc, commit a277487e051e92e99a532294eed3c673f4d879f2 | Apache 2.0 (`vo-aacenc/COPYING`, `vo-aacenc/NOTICE`) |

Both licences allow using them in a GPL 3 program.

## Changes

`vo-aacenc/`: none. Only the files that are needed are here. The memory is allocated by `aac.c`,
because the function of the library reports success even when memory has run out, and then address 0
is written to.

`minih264/minih264e.h`, only the plain C code (the ARM and Intel parts are intact and turned off):

- Fixes for big-endian processors: `*(uint8_t*)&str` in the deblocking filter, `LE32()` in the 4x4
  prediction, `MV_NA` and `point()` for the motion vectors. Without them the video is corrupted on 68k.
- `touched` and `still` in `H264E_io_yuv_t`: the caller says which macroblocks have changed, and the
  others are skipped without looking at them. The video stays correct: it is just much faster.
- `MINIH264_ONLY_C`: the C code is used on the computer too, so the tests check the code of the
  Amiga.
