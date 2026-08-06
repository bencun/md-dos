# MD-DOS Font Pack Generator

`fontpack` rasterizes the pinned Go 2.010 TrueType family into the
`assets/MDFONT.DAT` resource used by the mode-12h Markdown Preview. FreeType is
a host build dependency only; the DOS executable reads the generated
four-level coverage bitmaps through `src/fontpack.c` and does not parse
TrueType fonts.

On macOS with Homebrew:

```sh
brew install freetype pkg-config
./tools/fontpack/build-fonts.sh
python3 tests/fontpack_test.py assets/MDFONT.DAT
```

The build emits monochrome, four-level, and full-grayscale 640x480 specimens
under `build/fontpack/`. The production `font-specimen-gray4.bmp` represents
the coverage stored in the DOS pack without image scaling.

## Rasterizer bakeoff

Run the repeatable comparison suite with:

```sh
./tools/fontpack/build-specimens.sh
```

It creates numbered variants below `build/fontpack/bakeoff/`. Every variant
contains:

- `mono.bmp`, a 640x480 black-and-white rendering of the exact packed bits;
- `MDFONT.DAT`, a version-1 pack that can be loaded by the existing DOS app.

The suite compares the former native monochrome hinter, FreeType's
monochrome auto-hinter, native normal grayscale outlines, auto-hinted light
outlines, coverage thresholds 96/128/160, and body sizes 15/16/17 px. Selected
grayscale variants also contain `gray4.bmp`. The 16 px candidate contains
`gray256.bmp`, showing the full grayscale quality ceiling.
On macOS, the script also creates equivalent PNG copies for convenient
side-by-side viewing.

Inspect BMP files at 100% zoom with image smoothing disabled. To exercise a
one-bit candidate in DOSBox-X, build the application first, then copy that
candidate over both generated mount copies (do not replace the tracked asset):

```sh
cp build/fontpack/bakeoff/07-auto-light-threshold128-16/MDFONT.DAT \
    mount/c/MDFONT.DAT
cp build/fontpack/bakeoff/07-auto-light-threshold128-16/MDFONT.DAT \
    mount/c/build/MDFONT.DAT
```

The next normal build restores the production pack from `assets/MDFONT.DAT`.
Candidate packs can be structurally validated without enforcing production
pixel sizes using:

```sh
python3 tests/fontpack_test.py --allow-size-variants \
    build/fontpack/bakeoff/07-auto-light-threshold128-16/MDFONT.DAT
```

## Rasterization

- Production uses FreeType's light auto-hinter at exact pixel sizes and renders
  normal 8-bit coverage before quantizing it to four levels.
- Four coverage levels are packed at two bits per pixel, four pixels per byte.
- FreeType's TrueType interpreter version 35 remains available to the
  monochrome bakeoff modes, with a fallback if it is unavailable.
- Bakeoff-only modes can compare native/automatic monochrome hinting and
  thresholded normal or light coverage in backward-compatible one-bit packs.
- Glyph rows are byte-aligned for a scanline-oriented VGA blitter.
- Each of the 256 byte values has a direct glyph-table slot.
- CP437 bytes are converted to Unicode before the glyph is selected. Bytes
  `01h` through `1Fh` and `7Fh` use their IBM video-glyph meanings.
- Generation fails if a mapped glyph is absent or a face block exceeds 65535
  bytes.

## Binary format

All multibyte integers are explicitly little-endian.

The 16-byte pack header is:

| Offset | Size | Meaning |
| ---: | ---: | --- |
| 0 | 4 | `MDF2` magic |
| 4 | 1 | Pack version (`2`) |
| 5 | 1 | Face count |
| 6 | 2 | Directory-entry size (`16`) |
| 8 | 4 | Total file size |
| 12 | 4 | Reserved, zero |

Each 16-byte directory entry contains an eight-byte, zero-padded face tag,
followed by the 32-bit file offset and 32-bit length of its face block.

Each face block begins with:

| Offset | Size | Meaning |
| ---: | ---: | --- |
| 0 | 4 | `FACE` magic |
| 4 | 1 | Face version (`2`) |
| 5 | 1 | Requested pixel size |
| 6 | 1 | Ascent above the baseline |
| 7 | 1 | Descent below the baseline |
| 8 | 1 | Recommended line advance |
| 9 | 1 | Bits per pixel (`2`) |
| 10 | 2 | Glyph count (`256`) |
| 12 | 2 | Bitmap-data length |
| 14 | 2 | Glyph-record size (`8`) |

The header is followed by 256 glyph records and the face's bitmap data. Each
glyph record contains:

| Offset | Size | Meaning |
| ---: | ---: | --- |
| 0 | 2 | Offset in the face bitmap data |
| 2 | 1 | Bitmap width |
| 3 | 1 | Bitmap height |
| 4 | 1 | Signed left bearing |
| 5 | 1 | Signed top bearing |
| 6 | 1 | Horizontal advance |
| 7 | 1 | Bytes per bitmap row |

Each two-bit pixel is a coverage level from `0` (transparent background) to
`3` (solid foreground). The leftmost pixel occupies bits 7-6, followed by
bits 5-4, 3-2, and 1-0. Rows are byte-aligned. The DOS loader also accepts the
older `MDF1`/face-version-1 one-bit format so generated bakeoff packs remain
directly testable.

Faces are deliberately independent and smaller than 64 KB. The 16-bit DOS
loader seeks to and allocates them separately even though the complete pack is
larger than one segment. `tests/fontpack_loader_test.c` exercises the same
loader as a portable C89 host test.
