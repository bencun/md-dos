#!/usr/bin/env python3
"""Structural validation for the generated MD-DOS bitmap-font pack."""

from pathlib import Path
import struct
import sys


EXPECTED_FACES = {
    "BODYR16": 16,
    "BODYB16": 16,
    "BODYI16": 16,
    "BODYX16": 16,
    "CODE15": 15,
    "H3B19": 19,
    "H3X19": 19,
    "H2B24": 24,
    "H2X24": 24,
    "H1B30": 30,
    "H1X30": 30,
}


def fail(message: str) -> None:
    raise AssertionError(message)


def u16(data: bytes, offset: int) -> int:
    return struct.unpack_from("<H", data, offset)[0]


def u32(data: bytes, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def validate_face(
    data: bytes,
    tag: str,
    offset: int,
    length: int,
    pack_bpp: int,
    allow_size_variants: bool,
) -> None:
    if length >= 65536:
        fail(f"{tag}: face block crosses the DOS 64 KB limit")
    if data[offset : offset + 4] != b"FACE":
        fail(f"{tag}: bad face magic")

    version, pixel_size, ascent, descent, line_advance, pixel_format = struct.unpack_from(
        "<6B", data, offset + 4
    )
    glyph_count = u16(data, offset + 10)
    bitmap_size = u16(data, offset + 12)
    record_size = u16(data, offset + 14)

    if version != pack_bpp:
        fail(f"{tag}: unsupported face version {version}")
    if not allow_size_variants and pixel_size != EXPECTED_FACES[tag]:
        fail(f"{tag}: unexpected pixel size {pixel_size}")
    if not pixel_size:
        fail(f"{tag}: pixel size is zero")
    if not ascent or not descent or line_advance < ascent + descent:
        fail(f"{tag}: invalid vertical metrics")
    expected_pixel_format = 0 if pack_bpp == 1 else 2
    if (
        pixel_format != expected_pixel_format
        or glyph_count != 256
        or record_size != 8
    ):
        fail(f"{tag}: invalid face header")

    bitmap_start = offset + 16 + glyph_count * record_size
    if bitmap_start + bitmap_size != offset + length:
        fail(f"{tag}: face lengths do not agree")

    previous_bitmap_offset = 0
    visible_glyphs = 0
    coverage_levels = set()
    for byte_value in range(glyph_count):
        glyph_offset = offset + 16 + byte_value * record_size
        bitmap_offset, width, height, x_bearing, top_bearing, advance, stride = (
            struct.unpack_from("<HBBbbBB", data, glyph_offset)
        )
        if bitmap_offset < previous_bitmap_offset:
            fail(f"{tag}: glyph bitmap offsets are not monotonic")
        if width * pack_bpp > stride * 8:
            fail(f"{tag}: byte {byte_value:02X} has an undersized row")
        if bitmap_offset + height * stride > bitmap_size:
            fail(f"{tag}: byte {byte_value:02X} leaves the bitmap block")
        if byte_value and not advance:
            fail(f"{tag}: byte {byte_value:02X} has no advance")
        if width and height:
            visible_glyphs += 1
        if pack_bpp == 2:
            bitmap = offset + 16 + glyph_count * record_size + bitmap_offset
            for row in range(height):
                row_start = bitmap + row * stride
                for column in range(width):
                    packed = data[row_start + column // 4]
                    coverage_levels.add((packed >> (6 - (column % 4) * 2)) & 3)
        previous_bitmap_offset = bitmap_offset

        # Access these signed metrics so malformed record layouts cannot hide.
        _ = x_bearing, top_bearing

    if visible_glyphs < 240:
        fail(f"{tag}: only {visible_glyphs} glyphs have visible pixels")
    if pack_bpp == 2 and coverage_levels != {0, 1, 2, 3}:
        fail(f"{tag}: incomplete coverage levels {sorted(coverage_levels)}")


def main() -> None:
    args = sys.argv[1:]
    allow_size_variants = False
    if args and args[0] == "--allow-size-variants":
        allow_size_variants = True
        args.pop(0)
    if len(args) > 1:
        fail("usage: fontpack_test.py [--allow-size-variants] [FILE]")
    path = Path(args[0] if args else "assets/MDFONT.DAT")
    data = path.read_bytes()
    if len(data) < 16 or data[:4] not in (b"MDF1", b"MDF2"):
        fail("bad pack header")

    version, face_count, directory_size = struct.unpack_from("<BBH", data, 4)
    total_size = u32(data, 8)
    reserved = u32(data, 12)
    pack_bpp = 1 if data[:4] == b"MDF1" else 2
    if version != pack_bpp or directory_size != 16 or reserved != 0:
        fail("invalid pack metadata")
    if total_size != len(data):
        fail("recorded pack size does not match the file")
    if face_count != len(EXPECTED_FACES):
        fail(f"expected {len(EXPECTED_FACES)} faces, found {face_count}")

    seen = set()
    expected_offset = 16 + face_count * directory_size
    for index in range(face_count):
        entry = 16 + index * directory_size
        tag = data[entry : entry + 8].split(b"\0", 1)[0].decode("ascii")
        offset = u32(data, entry + 8)
        length = u32(data, entry + 12)
        if tag not in EXPECTED_FACES or tag in seen:
            fail(f"unexpected or duplicate face tag {tag!r}")
        if offset != expected_offset or offset + length > len(data):
            fail(f"{tag}: invalid directory extent")
        validate_face(data, tag, offset, length, pack_bpp, allow_size_variants)
        seen.add(tag)
        expected_offset = offset + length

    if seen != set(EXPECTED_FACES) or expected_offset != len(data):
        fail("face directory is incomplete")
    print(
        f"fontpack_test: OK ({len(data)} bytes, {face_count} faces, {pack_bpp} bpp)"
    )


if __name__ == "__main__":
    main()
