# Format of the recordings

All numbers are big endian. Times are `ULONG` in EClock ticks from the start of the recording.
The reader is `host/screentape/parse.py`, which opens both versions.

# BTS2

Written from phase 2 on, while the recording is in progress.

## Header (32 bytes)

| Offset | Field |
|---|---|
| 0 | `'BTS2'` |
| 4 | version: 2 |
| 8 | width in pixels |
| 12 | height in pixels |
| 16 | EClock ticks per second |
| 20 | 12 zero bytes |

The chunks follow: `ULONG type, ULONG length`, then the data aligned to 8. The length does not
include the alignment bytes, whose content does not matter. An unknown type is skipped.

The audio chunks are in time order among themselves, and so are the video ones; but audio and
video are not in order with each other, because they go through two different buffers.

## `AUDI`

`time, AHI type, Hz, volume (16.16), position (16.16, 0x8000 = centre), link,
request, port`, then the samples.

- The time is when the block was sent to AHI, not when it plays.
- `link` is `ahir_Link`: the address of the request after which this one must play, or 0.
- `request` is the address of this request. When it appears again, the previous block with the
  same address has already ended: it is used to rebuild the real times.
- `port` is the reply port and tells the programs apart.

## `VIDE`

`time, number of rows`, then for each row four `UWORD` `y, x, pixels, packed` and the data
aligned to 4. If `packed` is 0 the data is the RGB pixels, 3 bytes each. Otherwise it is
`packed` bytes, to be read like this: a byte `c`, then `c + 1` different pixels if `c` < 128,
or one pixel to repeat `c - 126` times. For each row there is only the run from the first to the
last changed pixel. Everything else is the same as in the frame before; before the first one the
picture is black. Frames without changes are not written.

## `DONE`

`duration, frames recorded, frames lost, audio blocks, audio blocks lost, 0`. It is the
last chunk. If it is missing, the recording was interrupted: everything before it is valid.

# BTS1

The format of the prototype, which wrote everything at the end. All fields are `ULONG`.

## Header (24 bytes)

| Offset | Field |
|---|---|
| 0 | `'BTS1'` (0x42545331) |
| 4 | width in pixels |
| 8 | height in pixels |
| 12 | EClock ticks per second |
| 16 | bytes of the audio section |
| 20 | bytes of the video section |

The audio section follows, then the video one.

## Audio block

`time, AHI type, Hz, volume (16.16), length in bytes, link`, then the data aligned to 4.

- The time is when the block was sent to AHI, not when it plays.
- `link` is the original `ahir_Link` pointer: it only matters if it is zero or not.
- The length does not include the alignment bytes.

## Frame

`time, number of changed rows`, then for each row: `index of the row` and the RGB pixels
(3 bytes each), aligned to 4. Missing rows are the same as in the frame before; before the
first frame the picture is black.
