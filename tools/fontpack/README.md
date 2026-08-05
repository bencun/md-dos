# MD-DOS Font Pack Generator

`fontpack` rasterizes the pinned Go 2.010 TrueType family into the
`assets/MDFONT.DAT` resource used by the mode-12h Markdown Preview. FreeType is
a host build dependency only; the DOS executable reads the generated
monochrome bitmaps through `src/fontpack.c` and does not parse TrueType fonts.

On macOS with Homebrew:

```sh
brew install freetype pkg-config
./tools/fontpack/build-fonts.sh
python3 tests/fontpack_test.py assets/MDFONT.DAT
```

The generated specimen is `build/fontpack/font-specimen.pbm`. It is a raw
640x480 monochrome image, so it represents exact Preview pixels without image
scaling or antialiasing.

## Rasterization

- Exact pixel sizes are selected with `FT_Set_Pixel_Sizes`.
- FreeType's TrueType interpreter version 35 is requested for monochrome
  rendering, with a warning and fallback if that interpreter is unavailable.
- `FT_LOAD_TARGET_MONO` and `FT_RENDER_MODE_MONO` produce one-bit glyphs.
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
| 0 | 4 | `MDF1` magic |
| 4 | 1 | Pack version (`1`) |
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
| 4 | 1 | Face version (`1`) |
| 5 | 1 | Requested pixel size |
| 6 | 1 | Ascent above the baseline |
| 7 | 1 | Descent below the baseline |
| 8 | 1 | Recommended line advance |
| 9 | 1 | Reserved, zero |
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

Faces are deliberately independent and smaller than 64 KB. The 16-bit DOS
loader seeks to and allocates them separately even though the complete pack is
larger than one segment. `tests/fontpack_loader_test.c` exercises the same
loader as a portable C89 host test.
