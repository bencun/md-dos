/*
 * Build the MD-DOS preview font pack from TrueType fonts.
 *
 * This is a host-side tool. It is not compiled into the DOS application.
 * Glyphs are rasterized as hinted coverage, row-aligned at one or two bits
 * per pixel, and indexed by the byte value that MD-DOS uses for CP437 text.
 * Optional rasterizer modes and specimens support host-side bakeoffs; the
 * production pack uses four coverage levels in the version-2 format.
 */

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MODULE_H
#include FT_TRUETYPE_DRIVER_H

#define PACK_VERSION_MONO 1
#define PACK_VERSION_COVERAGE 2
#define FACE_VERSION_MONO 1
#define FACE_VERSION_COVERAGE 2
#define GLYPH_COUNT 256
#define GLYPH_RECORD_SIZE 8
#define GLOBAL_HEADER_SIZE 16
#define DIRECTORY_ENTRY_SIZE 16
#define FACE_HEADER_SIZE 16
#define MAX_FACES 32
#define SPECIMEN_WIDTH 640
#define SPECIMEN_HEIGHT 480

typedef struct GlyphBuild {
    uint16_t bitmap_offset;
    uint8_t width;
    uint8_t height;
    int8_t x_bearing;
    int8_t top_bearing;
    uint8_t advance;
    uint8_t row_bytes;
    uint32_t coverage_offset;
} GlyphBuild;

typedef struct FaceBuild {
    char tag[9];
    const char *path;
    unsigned pixel_size;
    unsigned ascent;
    unsigned descent;
    unsigned line_advance;
    unsigned bits_per_pixel;
    GlyphBuild glyphs[GLYPH_COUNT];
    unsigned char *bitmap;
    size_t bitmap_size;
    size_t bitmap_capacity;
    unsigned char *coverage;
    size_t coverage_size;
    size_t coverage_capacity;
    uint32_t file_offset;
    uint32_t file_size;
} FaceBuild;

typedef enum RasterMode {
    RASTER_NATIVE_MONO,
    RASTER_AUTO_MONO,
    RASTER_NORMAL_THRESHOLD,
    RASTER_LIGHT_THRESHOLD,
    RASTER_AUTO_LIGHT_THRESHOLD
} RasterMode;

typedef struct RasterOptions {
    RasterMode mode;
    unsigned threshold;
    unsigned pack_bpp;
} RasterOptions;

typedef struct Canvas {
    unsigned char pixels[SPECIMEN_HEIGHT][SPECIMEN_WIDTH / 8];
} Canvas;

/*
 * CP437 byte positions mapped to Unicode. Positions 01h-1Fh and 7Fh use
 * the IBM memory-mapped video glyph meanings rather than control codes.
 */
static const uint16_t cp437_to_unicode[GLYPH_COUNT] = {
    0x0000, 0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022,
    0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640, 0x266A, 0x266B, 0x263C,
    0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8,
    0x2191, 0x2193, 0x2192, 0x2190, 0x221F, 0x2194, 0x25B2, 0x25BC,
    0x0020, 0x0021, 0x0022, 0x0023, 0x0024, 0x0025, 0x0026, 0x0027,
    0x0028, 0x0029, 0x002A, 0x002B, 0x002C, 0x002D, 0x002E, 0x002F,
    0x0030, 0x0031, 0x0032, 0x0033, 0x0034, 0x0035, 0x0036, 0x0037,
    0x0038, 0x0039, 0x003A, 0x003B, 0x003C, 0x003D, 0x003E, 0x003F,
    0x0040, 0x0041, 0x0042, 0x0043, 0x0044, 0x0045, 0x0046, 0x0047,
    0x0048, 0x0049, 0x004A, 0x004B, 0x004C, 0x004D, 0x004E, 0x004F,
    0x0050, 0x0051, 0x0052, 0x0053, 0x0054, 0x0055, 0x0056, 0x0057,
    0x0058, 0x0059, 0x005A, 0x005B, 0x005C, 0x005D, 0x005E, 0x005F,
    0x0060, 0x0061, 0x0062, 0x0063, 0x0064, 0x0065, 0x0066, 0x0067,
    0x0068, 0x0069, 0x006A, 0x006B, 0x006C, 0x006D, 0x006E, 0x006F,
    0x0070, 0x0071, 0x0072, 0x0073, 0x0074, 0x0075, 0x0076, 0x0077,
    0x0078, 0x0079, 0x007A, 0x007B, 0x007C, 0x007D, 0x007E, 0x2302,
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7,
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9,
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA,
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F,
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B,
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4,
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248,
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0
};

static void usage(const char *program)
{
    fprintf(stderr,
            "Usage: %s --output FILE [--specimen FILE] "
            "[--bmp-specimen FILE] [--gray4-specimen FILE] "
            "[--gray256-specimen FILE] "
            "[--raster native-mono|auto-mono|normal-threshold|"
            "light-threshold|"
            "auto-light-threshold] [--threshold 1..254] "
            "[--pack-bpp 1|2] "
            "--face TAG,PIXELS,TTF [--face ...]\n",
            program);
}

static int checked_u8(long value, const char *what, const FaceBuild *face)
{
    if (value < 0 || value > 255) {
        fprintf(stderr, "%s: %s value %ld does not fit in a byte\n",
                face->tag, what, value);
        return 0;
    }
    return 1;
}

static int checked_i8(long value, const char *what, const FaceBuild *face)
{
    if (value < -128 || value > 127) {
        fprintf(stderr, "%s: %s value %ld does not fit in a signed byte\n",
                face->tag, what, value);
        return 0;
    }
    return 1;
}

static unsigned round_up_26_6(FT_Pos value)
{
    if (value <= 0) {
        return 0;
    }
    return (unsigned)((value + 63) >> 6);
}

static int reserve_bitmap(FaceBuild *face, size_t extra)
{
    size_t wanted = face->bitmap_size + extra;
    size_t capacity;
    unsigned char *grown;

    if (wanted <= face->bitmap_capacity) {
        return 1;
    }
    capacity = face->bitmap_capacity == 0 ? 4096 : face->bitmap_capacity;
    while (capacity < wanted) {
        if (capacity > SIZE_MAX / 2) {
            fprintf(stderr, "%s: bitmap allocation overflow\n", face->tag);
            return 0;
        }
        capacity *= 2;
    }
    grown = (unsigned char *)realloc(face->bitmap, capacity);
    if (grown == NULL) {
        fprintf(stderr, "%s: unable to allocate %lu bitmap bytes\n",
                face->tag, (unsigned long)capacity);
        return 0;
    }
    face->bitmap = grown;
    face->bitmap_capacity = capacity;
    return 1;
}

static int reserve_coverage(FaceBuild *face, size_t extra)
{
    size_t wanted = face->coverage_size + extra;
    size_t capacity;
    unsigned char *grown;

    if (wanted <= face->coverage_capacity) {
        return 1;
    }
    capacity = face->coverage_capacity == 0 ? 8192 :
               face->coverage_capacity;
    while (capacity < wanted) {
        if (capacity > SIZE_MAX / 2) {
            fprintf(stderr, "%s: coverage allocation overflow\n",
                    face->tag);
            return 0;
        }
        capacity *= 2;
    }
    grown = (unsigned char *)realloc(face->coverage, capacity);
    if (grown == NULL) {
        fprintf(stderr, "%s: unable to allocate %lu coverage bytes\n",
                face->tag, (unsigned long)capacity);
        return 0;
    }
    face->coverage = grown;
    face->coverage_capacity = capacity;
    return 1;
}

static const unsigned char *bitmap_row(const FT_Bitmap *bitmap,
                                       unsigned y)
{
    if (bitmap->pitch >= 0) {
        return bitmap->buffer + (size_t)y * (size_t)bitmap->pitch;
    }
    return bitmap->buffer +
           (size_t)(bitmap->rows - 1U - y) * (size_t)(-bitmap->pitch);
}

static unsigned bitmap_coverage(const FT_Bitmap *bitmap,
                                const unsigned char *row, unsigned x)
{
    if (bitmap->pixel_mode == FT_PIXEL_MODE_MONO) {
        return (row[x >> 3] & (unsigned char)(0x80U >> (x & 7))) != 0 ?
               255U : 0U;
    }
    if (bitmap->num_grays <= 1) {
        return 0;
    }
    return ((unsigned)row[x] * 255U +
            ((unsigned)bitmap->num_grays - 1U) / 2U) /
           ((unsigned)bitmap->num_grays - 1U);
}

static int append_glyph_bitmap(FaceBuild *face, const FT_Bitmap *bitmap,
                               GlyphBuild *glyph, unsigned threshold)
{
    unsigned row_bytes =
        (bitmap->width * face->bits_per_pixel + 7U) / 8U;
    size_t bytes = (size_t)row_bytes * bitmap->rows;
    size_t coverage_bytes = (size_t)bitmap->width * bitmap->rows;
    unsigned y;

    if (face->bitmap_size > UINT16_MAX ||
        bytes > UINT16_MAX - face->bitmap_size) {
        fprintf(stderr, "%s: face bitmap exceeds the 64 KB DOS limit\n",
                face->tag);
        return 0;
    }
    if (!reserve_bitmap(face, bytes) ||
        !reserve_coverage(face, coverage_bytes)) {
        return 0;
    }

    glyph->bitmap_offset = (uint16_t)face->bitmap_size;
    glyph->row_bytes = (uint8_t)row_bytes;
    glyph->coverage_offset = (uint32_t)face->coverage_size;
    for (y = 0; y < bitmap->rows; ++y) {
        const unsigned char *source = bitmap_row(bitmap, y);
        unsigned char *destination = face->bitmap + face->bitmap_size;
        unsigned char *coverage = face->coverage + face->coverage_size;
        unsigned x;

        memset(destination, 0, row_bytes);
        for (x = 0; x < bitmap->width; ++x) {
            unsigned value = bitmap_coverage(bitmap, source, x);
            coverage[x] = (unsigned char)value;
            if (face->bits_per_pixel == 1) {
                if (value >= threshold) {
                    destination[x >> 3] |=
                        (unsigned char)(0x80U >> (x & 7));
                }
            } else {
                unsigned level = (value * 3U + 127U) / 255U;
                destination[x >> 2] |=
                    (unsigned char)(level << (6U - (x & 3U) * 2U));
            }
        }
        face->bitmap_size += row_bytes;
        face->coverage_size += bitmap->width;
    }
    return 1;
}

static int rasterize_face(FT_Library library, FaceBuild *face,
                          const RasterOptions *options)
{
    FT_Face ft_face;
    FT_Error error;
    FT_Int32 load_flags;
    FT_Render_Mode render_mode;
    unsigned byte_value;

    face->bits_per_pixel = options->pack_bpp;

    if (options->mode == RASTER_NATIVE_MONO) {
        load_flags = FT_LOAD_TARGET_MONO;
        render_mode = FT_RENDER_MODE_MONO;
    } else if (options->mode == RASTER_AUTO_MONO) {
        load_flags = FT_LOAD_FORCE_AUTOHINT | FT_LOAD_TARGET_MONO;
        render_mode = FT_RENDER_MODE_MONO;
    } else if (options->mode == RASTER_NORMAL_THRESHOLD) {
        load_flags = FT_LOAD_TARGET_NORMAL;
        render_mode = FT_RENDER_MODE_NORMAL;
    } else if (options->mode == RASTER_LIGHT_THRESHOLD) {
        load_flags = FT_LOAD_TARGET_LIGHT;
        render_mode = FT_RENDER_MODE_NORMAL;
    } else {
        load_flags = FT_LOAD_FORCE_AUTOHINT | FT_LOAD_TARGET_LIGHT;
        render_mode = FT_RENDER_MODE_NORMAL;
    }

    error = FT_New_Face(library, face->path, 0, &ft_face);
    if (error != 0) {
        fprintf(stderr, "%s: cannot open %s (FreeType error %d)\n",
                face->tag, face->path, error);
        return 0;
    }
    error = FT_Set_Pixel_Sizes(ft_face, 0, face->pixel_size);
    if (error != 0) {
        fprintf(stderr, "%s: cannot select %u px (FreeType error %d)\n",
                face->tag, face->pixel_size, error);
        FT_Done_Face(ft_face);
        return 0;
    }

    face->ascent = round_up_26_6(ft_face->size->metrics.ascender);
    face->descent = round_up_26_6(-ft_face->size->metrics.descender);
    face->line_advance = round_up_26_6(ft_face->size->metrics.height);
    if (face->line_advance < face->ascent + face->descent) {
        face->line_advance = face->ascent + face->descent;
    }
    if (!checked_u8((long)face->pixel_size, "pixel size", face) ||
        !checked_u8((long)face->ascent, "ascent", face) ||
        !checked_u8((long)face->descent, "descent", face) ||
        !checked_u8((long)face->line_advance, "line advance", face)) {
        FT_Done_Face(ft_face);
        return 0;
    }

    memset(face->glyphs, 0, sizeof(face->glyphs));
    for (byte_value = 0; byte_value < GLYPH_COUNT; ++byte_value) {
        FT_GlyphSlot slot;
        GlyphBuild *glyph = &face->glyphs[byte_value];
        FT_UInt glyph_index;
        long advance;

        if (byte_value == 0) {
            continue;
        }
        glyph_index = FT_Get_Char_Index(ft_face,
                                       cp437_to_unicode[byte_value]);
        if (glyph_index == 0) {
            fprintf(stderr,
                    "%s: byte %02X maps to missing glyph U+%04X\n",
                    face->tag, byte_value,
                    cp437_to_unicode[byte_value]);
            FT_Done_Face(ft_face);
            return 0;
        }
        error = FT_Load_Glyph(ft_face, glyph_index, load_flags);
        if (error == 0) {
            error = FT_Render_Glyph(ft_face->glyph, render_mode);
        }
        if (error != 0) {
            fprintf(stderr,
                    "%s: cannot render byte %02X/U+%04X "
                    "(FreeType error %d)\n",
                    face->tag, byte_value,
                    cp437_to_unicode[byte_value], error);
            FT_Done_Face(ft_face);
            return 0;
        }

        slot = ft_face->glyph;
        if (slot->bitmap.pixel_mode != FT_PIXEL_MODE_MONO &&
            slot->bitmap.pixel_mode != FT_PIXEL_MODE_GRAY) {
            fprintf(stderr, "%s: FreeType returned unsupported pixel mode %u\n",
                    face->tag, (unsigned)slot->bitmap.pixel_mode);
            FT_Done_Face(ft_face);
            return 0;
        }
        if (options->mode != RASTER_NATIVE_MONO &&
            options->mode != RASTER_AUTO_MONO) {
            advance = (slot->advance.x + 32) >> 6;
        } else {
            advance = slot->advance.x >> 6;
        }
        if (!checked_u8((long)slot->bitmap.width, "glyph width", face) ||
            !checked_u8((long)slot->bitmap.rows, "glyph height", face) ||
            !checked_i8((long)slot->bitmap_left, "left bearing", face) ||
            !checked_i8((long)slot->bitmap_top, "top bearing", face) ||
            !checked_u8(advance, "glyph advance", face) ||
            !checked_u8((long)((slot->bitmap.width *
                                face->bits_per_pixel + 7U) / 8U),
                        "glyph row size", face)) {
            FT_Done_Face(ft_face);
            return 0;
        }

        glyph->width = (uint8_t)slot->bitmap.width;
        glyph->height = (uint8_t)slot->bitmap.rows;
        glyph->x_bearing = (int8_t)slot->bitmap_left;
        glyph->top_bearing = (int8_t)slot->bitmap_top;
        glyph->advance = (uint8_t)advance;
        if (!append_glyph_bitmap(face, &slot->bitmap, glyph,
                                 options->threshold)) {
            FT_Done_Face(ft_face);
            return 0;
        }
    }
    FT_Done_Face(ft_face);

    face->file_size = FACE_HEADER_SIZE +
                      GLYPH_COUNT * GLYPH_RECORD_SIZE +
                      (uint32_t)face->bitmap_size;
    if (face->file_size > UINT16_MAX) {
        fprintf(stderr, "%s: face block is %lu bytes; maximum is 65535\n",
                face->tag, (unsigned long)face->file_size);
        return 0;
    }
    fprintf(stdout,
            "%s: %u px, ascent %u, descent %u, line %u, "
            "%lu bitmap bytes, %lu total bytes\n",
            face->tag, face->pixel_size, face->ascent, face->descent,
            face->line_advance, (unsigned long)face->bitmap_size,
            (unsigned long)face->file_size);
    return 1;
}

static int write_bytes(FILE *output, const void *data, size_t size)
{
    return size == 0 || fwrite(data, 1, size, output) == size;
}

static int write_u8(FILE *output, unsigned value)
{
    unsigned char byte = (unsigned char)value;
    return write_bytes(output, &byte, 1);
}

static int write_i8(FILE *output, int value)
{
    unsigned char byte = (unsigned char)(int8_t)value;
    return write_bytes(output, &byte, 1);
}

static int write_u16le(FILE *output, uint16_t value)
{
    unsigned char bytes[2];
    bytes[0] = (unsigned char)(value & 0xFFU);
    bytes[1] = (unsigned char)(value >> 8);
    return write_bytes(output, bytes, sizeof(bytes));
}

static int write_u32le(FILE *output, uint32_t value)
{
    unsigned char bytes[4];
    bytes[0] = (unsigned char)(value & 0xFFU);
    bytes[1] = (unsigned char)((value >> 8) & 0xFFU);
    bytes[2] = (unsigned char)((value >> 16) & 0xFFU);
    bytes[3] = (unsigned char)((value >> 24) & 0xFFU);
    return write_bytes(output, bytes, sizeof(bytes));
}

static int write_face(FILE *output, const FaceBuild *face)
{
    unsigned i;
    unsigned face_version = face->bits_per_pixel == 2 ?
                            FACE_VERSION_COVERAGE : FACE_VERSION_MONO;

    if (!write_bytes(output, "FACE", 4) ||
        !write_u8(output, face_version) ||
        !write_u8(output, face->pixel_size) ||
        !write_u8(output, face->ascent) ||
        !write_u8(output, face->descent) ||
        !write_u8(output, face->line_advance) ||
        !write_u8(output, face->bits_per_pixel == 2 ? 2 : 0) ||
        !write_u16le(output, GLYPH_COUNT) ||
        !write_u16le(output, (uint16_t)face->bitmap_size) ||
        !write_u16le(output, GLYPH_RECORD_SIZE)) {
        return 0;
    }
    for (i = 0; i < GLYPH_COUNT; ++i) {
        const GlyphBuild *glyph = &face->glyphs[i];
        if (!write_u16le(output, glyph->bitmap_offset) ||
            !write_u8(output, glyph->width) ||
            !write_u8(output, glyph->height) ||
            !write_i8(output, glyph->x_bearing) ||
            !write_i8(output, glyph->top_bearing) ||
            !write_u8(output, glyph->advance) ||
            !write_u8(output, glyph->row_bytes)) {
            return 0;
        }
    }
    return write_bytes(output, face->bitmap, face->bitmap_size);
}

static int write_pack(const char *path, FaceBuild *faces,
                      unsigned face_count)
{
    FILE *output;
    char *temporary;
    uint32_t offset;
    uint32_t total_size;
    unsigned i;
    int ok = 1;
    unsigned pack_version;
    const char *magic;

    pack_version = faces[0].bits_per_pixel == 2 ?
                   PACK_VERSION_COVERAGE : PACK_VERSION_MONO;
    magic = pack_version == PACK_VERSION_COVERAGE ? "MDF2" : "MDF1";

    temporary = (char *)malloc(strlen(path) + 5);
    if (temporary == NULL) {
        fprintf(stderr, "Unable to allocate output filename\n");
        return 0;
    }
    strcpy(temporary, path);
    strcat(temporary, ".tmp");

    offset = GLOBAL_HEADER_SIZE + face_count * DIRECTORY_ENTRY_SIZE;
    for (i = 0; i < face_count; ++i) {
        faces[i].file_offset = offset;
        if (UINT32_MAX - offset < faces[i].file_size) {
            fprintf(stderr, "Font pack size overflow\n");
            free(temporary);
            return 0;
        }
        offset += faces[i].file_size;
    }
    total_size = offset;

    output = fopen(temporary, "wb");
    if (output == NULL) {
        fprintf(stderr, "Cannot create %s: %s\n", temporary,
                strerror(errno));
        free(temporary);
        return 0;
    }

    ok = write_bytes(output, magic, 4) &&
         write_u8(output, pack_version) &&
         write_u8(output, face_count) &&
         write_u16le(output, DIRECTORY_ENTRY_SIZE) &&
         write_u32le(output, total_size) &&
         write_u32le(output, 0);
    for (i = 0; ok && i < face_count; ++i) {
        char tag[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        memcpy(tag, faces[i].tag, strlen(faces[i].tag));
        ok = write_bytes(output, tag, sizeof(tag)) &&
             write_u32le(output, faces[i].file_offset) &&
             write_u32le(output, faces[i].file_size);
    }
    for (i = 0; ok && i < face_count; ++i) {
        ok = write_face(output, &faces[i]);
    }
    if (fclose(output) != 0) {
        ok = 0;
    }
    if (!ok) {
        fprintf(stderr, "Failed while writing %s\n", temporary);
        remove(temporary);
        free(temporary);
        return 0;
    }
    remove(path);
    if (rename(temporary, path) != 0) {
        fprintf(stderr, "Cannot rename %s to %s: %s\n", temporary,
                path, strerror(errno));
        remove(temporary);
        free(temporary);
        return 0;
    }
    fprintf(stdout, "%s: %lu bytes, %u faces\n", path,
            (unsigned long)total_size, face_count);
    free(temporary);
    return 1;
}

static void canvas_set(Canvas *canvas, int x, int y)
{
    if (x >= 0 && x < SPECIMEN_WIDTH &&
        y >= 0 && y < SPECIMEN_HEIGHT) {
        canvas->pixels[y][x >> 3] |= (unsigned char)(0x80U >> (x & 7));
    }
}

static int draw_text(Canvas *canvas, const FaceBuild *face, int x,
                     int baseline, const unsigned char *text)
{
    while (*text != '\0') {
        const GlyphBuild *glyph = &face->glyphs[*text++];
        const unsigned char *bitmap = face->bitmap + glyph->bitmap_offset;
        int left = x + glyph->x_bearing;
        int top = baseline - glyph->top_bearing;
        unsigned row;

        for (row = 0; row < glyph->height; ++row) {
            unsigned column;
            const unsigned char *source = bitmap + row * glyph->row_bytes;
            for (column = 0; column < glyph->width; ++column) {
                unsigned level;
                if (face->bits_per_pixel == 1) {
                    level = (source[column >> 3] &
                             (unsigned char)(0x80U >> (column & 7))) != 0 ?
                            3U : 0U;
                } else {
                    level = (source[column >> 2] >>
                             (6U - (column & 3U) * 2U)) & 3U;
                }
                if (level >= 2U) {
                    canvas_set(canvas, left + (int)column,
                               top + (int)row);
                }
            }
        }
        x += glyph->advance;
    }
    return x;
}

static const FaceBuild *find_face_prefix(const FaceBuild *faces,
                                         unsigned face_count,
                                         const char *prefix)
{
    unsigned i;
    size_t length = strlen(prefix);

    for (i = 0; i < face_count; ++i) {
        if (strncmp(faces[i].tag, prefix, length) == 0) {
            return &faces[i];
        }
    }
    return NULL;
}

static int write_specimen(const char *path, const FaceBuild *faces,
                          unsigned face_count)
{
    const FaceBuild *h1 = find_face_prefix(faces, face_count, "H1B");
    const FaceBuild *h2 = find_face_prefix(faces, face_count, "H2B");
    const FaceBuild *h3 = find_face_prefix(faces, face_count, "H3B");
    const FaceBuild *regular = find_face_prefix(faces, face_count, "BODYR");
    const FaceBuild *bold = find_face_prefix(faces, face_count, "BODYB");
    const FaceBuild *italic = find_face_prefix(faces, face_count, "BODYI");
    const FaceBuild *bold_italic =
        find_face_prefix(faces, face_count, "BODYX");
    const FaceBuild *code = find_face_prefix(faces, face_count, "CODE");
    static const unsigned char cp437_sample[] = {
        'C', 'P', '4', '3', '7', ':', ' ', 'C', 'a', 'f', 0x82, ',', ' ',
        0xE0, 0xE3, 0xEA, ',', ' ', 0xDA, 0xC4, 0xBF, ' ', 0x03, 0
    };
    Canvas canvas;
    FILE *output;
    int x;

    if (h1 == NULL || h2 == NULL || h3 == NULL || regular == NULL ||
        bold == NULL || italic == NULL || bold_italic == NULL ||
        code == NULL) {
        fprintf(stderr,
                "Specimen requires the standard MD-DOS face tags\n");
        return 0;
    }

    memset(&canvas, 0, sizeof(canvas));
    draw_text(&canvas, h1, 36, 52,
              (const unsigned char *)"MD-DOS Preview");
    draw_text(&canvas, h2, 36, 92,
              (const unsigned char *)"A Markdown typography specimen");
    draw_text(&canvas, h3, 36, 128,
              (const unsigned char *)"Crisp bitmap fonts for VGA");
    draw_text(&canvas, regular, 36, 164,
              (const unsigned char *)
              "Go is a proportional screen family with a generous x-height.");
    x = draw_text(&canvas, regular, 36, 194,
                  (const unsigned char *)"Regular text, ");
    x = draw_text(&canvas, bold, x, 194,
                  (const unsigned char *)"genuine bold, ");
    x = draw_text(&canvas, italic, x, 194,
                  (const unsigned char *)"italic, ");
    draw_text(&canvas, bold_italic, x, 194,
              (const unsigned char *)"and bold italic.");
    draw_text(&canvas, regular, 36, 224, cp437_sample);
    draw_text(&canvas, code, 48, 266,
              (const unsigned char *)"for (plane = 0; plane < 4; ++plane) {");
    draw_text(&canvas, code, 64, 288,
              (const unsigned char *)"vga_blit_glyph(face, glyph, x, y);");
    draw_text(&canvas, code, 48, 310,
              (const unsigned char *)"}");
    draw_text(&canvas, regular, 36, 356,
              (const unsigned char *)
              "Lists, blockquotes, links, rules, and code will use these faces.");
    draw_text(&canvas, italic, 36, 388,
              (const unsigned char *)
              "The final judgment belongs to a real CRT and a 16 MHz 386SX.");
    draw_text(&canvas, regular, 36, 420,
              (const unsigned char *)
              "Stems: minimum rhythm illogical 1Il| MWmw O0o 0123456789");
    draw_text(&canvas, bold, 36, 450,
              (const unsigned char *)
              "Bold: minimum rhythm illogical 1Il| MWmw O0o 0123456789");

    output = fopen(path, "wb");
    if (output == NULL) {
        fprintf(stderr, "Cannot create %s: %s\n", path, strerror(errno));
        return 0;
    }
    if (fprintf(output, "P4\n%d %d\n", SPECIMEN_WIDTH,
                SPECIMEN_HEIGHT) < 0 ||
        !write_bytes(output, canvas.pixels, sizeof(canvas.pixels))) {
        fclose(output);
        fprintf(stderr, "Failed while writing specimen %s\n", path);
        return 0;
    }
    if (fclose(output) != 0) {
        fprintf(stderr, "Failed while closing specimen %s\n", path);
        return 0;
    }
    fprintf(stdout, "%s: %dx%d monochrome specimen\n", path,
            SPECIMEN_WIDTH, SPECIMEN_HEIGHT);
    return 1;
}

static unsigned quantize_coverage(unsigned coverage, unsigned levels,
                                  unsigned threshold)
{
    unsigned level;

    if (levels <= 2) {
        return coverage >= threshold ? 255U : 0U;
    }
    if (levels >= 256) {
        return coverage;
    }
    level = (coverage * (levels - 1U) + 127U) / 255U;
    return (level * 255U + (levels - 1U) / 2U) / (levels - 1U);
}

static void gray_canvas_blend(unsigned char *pixels, int x, int y,
                              unsigned coverage)
{
    size_t offset;
    unsigned current;

    if (x < 0 || x >= SPECIMEN_WIDTH ||
        y < 0 || y >= SPECIMEN_HEIGHT || coverage == 0) {
        return;
    }
    offset = (size_t)y * SPECIMEN_WIDTH + (unsigned)x;
    current = pixels[offset];
    pixels[offset] = (unsigned char)((current * (255U - coverage) +
                                      127U) / 255U);
}

static int draw_gray_text(unsigned char *pixels, const FaceBuild *face,
                          int x, int baseline, const unsigned char *text,
                          unsigned levels, unsigned threshold)
{
    while (*text != '\0') {
        const GlyphBuild *glyph = &face->glyphs[*text++];
        const unsigned char *coverage =
            face->coverage + glyph->coverage_offset;
        int left = x + glyph->x_bearing;
        int top = baseline - glyph->top_bearing;
        unsigned row;

        for (row = 0; row < glyph->height; ++row) {
            unsigned column;
            const unsigned char *source = coverage + row * glyph->width;
            for (column = 0; column < glyph->width; ++column) {
                unsigned value = quantize_coverage(source[column], levels,
                                                   threshold);
                gray_canvas_blend(pixels, left + (int)column,
                                  top + (int)row, value);
            }
        }
        x += glyph->advance;
    }
    return x;
}

static int write_gray_bmp(const char *path, const unsigned char *pixels)
{
    const unsigned row_bytes = SPECIMEN_WIDTH * 3U;
    const unsigned stride = (row_bytes + 3U) & ~3U;
    const uint32_t pixel_bytes = (uint32_t)stride * SPECIMEN_HEIGHT;
    unsigned char *row;
    FILE *output;
    unsigned y;
    int ok;

    row = (unsigned char *)malloc(stride);
    if (row == NULL) {
        fprintf(stderr, "Unable to allocate BMP scanline\n");
        return 0;
    }
    output = fopen(path, "wb");
    if (output == NULL) {
        fprintf(stderr, "Cannot create %s: %s\n", path, strerror(errno));
        free(row);
        return 0;
    }

    ok = write_bytes(output, "BM", 2) &&
         write_u32le(output, 54U + pixel_bytes) &&
         write_u16le(output, 0) && write_u16le(output, 0) &&
         write_u32le(output, 54) &&
         write_u32le(output, 40) &&
         write_u32le(output, SPECIMEN_WIDTH) &&
         write_u32le(output, SPECIMEN_HEIGHT) &&
         write_u16le(output, 1) && write_u16le(output, 24) &&
         write_u32le(output, 0) && write_u32le(output, pixel_bytes) &&
         write_u32le(output, 2835) && write_u32le(output, 2835) &&
         write_u32le(output, 0) && write_u32le(output, 0);

    memset(row, 0, stride);
    for (y = 0; ok && y < SPECIMEN_HEIGHT; ++y) {
        const unsigned char *source =
            pixels + (size_t)(SPECIMEN_HEIGHT - 1U - y) * SPECIMEN_WIDTH;
        unsigned x;
        for (x = 0; x < SPECIMEN_WIDTH; ++x) {
            row[x * 3U] = source[x];
            row[x * 3U + 1U] = source[x];
            row[x * 3U + 2U] = source[x];
        }
        ok = write_bytes(output, row, stride);
    }
    if (fclose(output) != 0) {
        ok = 0;
    }
    free(row);
    if (!ok) {
        fprintf(stderr, "Failed while writing BMP specimen %s\n", path);
        return 0;
    }
    fprintf(stdout, "%s: %dx%d grayscale BMP specimen\n", path,
            SPECIMEN_WIDTH, SPECIMEN_HEIGHT);
    return 1;
}

static int write_coverage_specimen(const char *path,
                                   const FaceBuild *faces,
                                   unsigned face_count, unsigned levels,
                                   unsigned threshold)
{
    const FaceBuild *h1 = find_face_prefix(faces, face_count, "H1B");
    const FaceBuild *h2 = find_face_prefix(faces, face_count, "H2B");
    const FaceBuild *h3 = find_face_prefix(faces, face_count, "H3B");
    const FaceBuild *regular = find_face_prefix(faces, face_count, "BODYR");
    const FaceBuild *bold = find_face_prefix(faces, face_count, "BODYB");
    const FaceBuild *italic = find_face_prefix(faces, face_count, "BODYI");
    const FaceBuild *bold_italic =
        find_face_prefix(faces, face_count, "BODYX");
    const FaceBuild *code = find_face_prefix(faces, face_count, "CODE");
    static const unsigned char cp437_sample[] = {
        'C', 'P', '4', '3', '7', ':', ' ', 'C', 'a', 'f', 0x82, ',', ' ',
        0xE0, 0xE3, 0xEA, ',', ' ', 0xDA, 0xC4, 0xBF, ' ', 0x03, 0
    };
    unsigned char *pixels;
    int x;
    int ok;

    if (h1 == NULL || h2 == NULL || h3 == NULL || regular == NULL ||
        bold == NULL || italic == NULL || bold_italic == NULL ||
        code == NULL) {
        fprintf(stderr,
                "Coverage specimen requires the standard MD-DOS face tags\n");
        return 0;
    }
    pixels = (unsigned char *)malloc((size_t)SPECIMEN_WIDTH *
                                     SPECIMEN_HEIGHT);
    if (pixels == NULL) {
        fprintf(stderr, "Unable to allocate coverage specimen canvas\n");
        return 0;
    }
    memset(pixels, 255, (size_t)SPECIMEN_WIDTH * SPECIMEN_HEIGHT);

    draw_gray_text(pixels, h1, 36, 52,
                   (const unsigned char *)"MD-DOS Preview",
                   levels, threshold);
    draw_gray_text(pixels, h2, 36, 92,
                   (const unsigned char *)"A Markdown typography specimen",
                   levels, threshold);
    draw_gray_text(pixels, h3, 36, 128,
                   (const unsigned char *)"Crisp bitmap fonts for VGA",
                   levels, threshold);
    draw_gray_text(pixels, regular, 36, 164,
                   (const unsigned char *)
                   "Go is a proportional screen family with a generous x-height.",
                   levels, threshold);
    x = draw_gray_text(pixels, regular, 36, 194,
                       (const unsigned char *)"Regular text, ",
                       levels, threshold);
    x = draw_gray_text(pixels, bold, x, 194,
                       (const unsigned char *)"genuine bold, ",
                       levels, threshold);
    x = draw_gray_text(pixels, italic, x, 194,
                       (const unsigned char *)"italic, ",
                       levels, threshold);
    draw_gray_text(pixels, bold_italic, x, 194,
                   (const unsigned char *)"and bold italic.",
                   levels, threshold);
    draw_gray_text(pixels, regular, 36, 224, cp437_sample,
                   levels, threshold);
    draw_gray_text(pixels, code, 48, 266,
                   (const unsigned char *)
                   "for (plane = 0; plane < 4; ++plane) {",
                   levels, threshold);
    draw_gray_text(pixels, code, 64, 288,
                   (const unsigned char *)
                   "vga_blit_glyph(face, glyph, x, y);",
                   levels, threshold);
    draw_gray_text(pixels, code, 48, 310,
                   (const unsigned char *)"}", levels, threshold);
    draw_gray_text(pixels, regular, 36, 356,
                   (const unsigned char *)
                   "Lists, blockquotes, links, rules, and code will use these faces.",
                   levels, threshold);
    draw_gray_text(pixels, italic, 36, 388,
                   (const unsigned char *)
                   "The final judgment belongs to a real CRT and a 16 MHz 386SX.",
                   levels, threshold);
    draw_gray_text(pixels, regular, 36, 420,
                   (const unsigned char *)
                   "Stems: minimum rhythm illogical 1Il| MWmw O0o 0123456789",
                   levels, threshold);
    draw_gray_text(pixels, bold, 36, 450,
                   (const unsigned char *)
                   "Bold: minimum rhythm illogical 1Il| MWmw O0o 0123456789",
                   levels, threshold);

    ok = write_gray_bmp(path, pixels);
    free(pixels);
    return ok;
}

static int valid_tag(const char *tag)
{
    size_t length = strlen(tag);
    size_t i;

    if (length == 0 || length > 8) {
        return 0;
    }
    for (i = 0; i < length; ++i) {
        unsigned char ch = (unsigned char)tag[i];
        if (!((ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '_')) {
            return 0;
        }
    }
    return 1;
}

static int parse_face_argument(char *argument, FaceBuild *face)
{
    char *first_comma = strchr(argument, ',');
    char *second_comma;
    char *end;
    long pixels;

    if (first_comma == NULL) {
        return 0;
    }
    *first_comma = '\0';
    second_comma = strchr(first_comma + 1, ',');
    if (second_comma == NULL) {
        return 0;
    }
    *second_comma = '\0';
    if (!valid_tag(argument) || second_comma[1] == '\0') {
        return 0;
    }
    errno = 0;
    pixels = strtol(first_comma + 1, &end, 10);
    if (errno != 0 || *end != '\0' || pixels < 1 || pixels > 255) {
        return 0;
    }

    memset(face, 0, sizeof(*face));
    strcpy(face->tag, argument);
    face->pixel_size = (unsigned)pixels;
    face->path = second_comma + 1;
    return 1;
}

static int duplicate_tag(const FaceBuild *faces, unsigned count,
                         const char *tag)
{
    unsigned i;
    for (i = 0; i < count; ++i) {
        if (strcmp(faces[i].tag, tag) == 0) {
            return 1;
        }
    }
    return 0;
}

static int parse_raster_mode(const char *name, RasterMode *mode)
{
    if (strcmp(name, "native-mono") == 0) {
        *mode = RASTER_NATIVE_MONO;
    } else if (strcmp(name, "auto-mono") == 0) {
        *mode = RASTER_AUTO_MONO;
    } else if (strcmp(name, "normal-threshold") == 0) {
        *mode = RASTER_NORMAL_THRESHOLD;
    } else if (strcmp(name, "light-threshold") == 0) {
        *mode = RASTER_LIGHT_THRESHOLD;
    } else if (strcmp(name, "auto-light-threshold") == 0) {
        *mode = RASTER_AUTO_LIGHT_THRESHOLD;
    } else {
        return 0;
    }
    return 1;
}

static const char *raster_mode_name(RasterMode mode)
{
    if (mode == RASTER_NATIVE_MONO) {
        return "native-mono";
    }
    if (mode == RASTER_AUTO_MONO) {
        return "auto-mono";
    }
    if (mode == RASTER_NORMAL_THRESHOLD) {
        return "normal-threshold";
    }
    if (mode == RASTER_LIGHT_THRESHOLD) {
        return "light-threshold";
    }
    return "auto-light-threshold";
}

int main(int argc, char **argv)
{
    FaceBuild faces[MAX_FACES];
    unsigned face_count = 0;
    const char *output_path = NULL;
    const char *specimen_path = NULL;
    const char *bmp_specimen_path = NULL;
    const char *gray4_specimen_path = NULL;
    const char *gray256_specimen_path = NULL;
    RasterOptions raster_options;
    FT_Library library;
    FT_Error error;
    FT_UInt interpreter_version = TT_INTERPRETER_VERSION_35;
    unsigned i;
    int status = 1;

    memset(faces, 0, sizeof(faces));
    raster_options.mode = RASTER_NATIVE_MONO;
    raster_options.threshold = 128;
    raster_options.pack_bpp = 1;
    for (i = 1; i < (unsigned)argc; ++i) {
        if (strcmp(argv[i], "--output") == 0 && i + 1 < (unsigned)argc) {
            output_path = argv[++i];
        } else if (strcmp(argv[i], "--specimen") == 0 &&
                   i + 1 < (unsigned)argc) {
            specimen_path = argv[++i];
        } else if (strcmp(argv[i], "--bmp-specimen") == 0 &&
                   i + 1 < (unsigned)argc) {
            bmp_specimen_path = argv[++i];
        } else if (strcmp(argv[i], "--gray4-specimen") == 0 &&
                   i + 1 < (unsigned)argc) {
            gray4_specimen_path = argv[++i];
        } else if (strcmp(argv[i], "--gray256-specimen") == 0 &&
                   i + 1 < (unsigned)argc) {
            gray256_specimen_path = argv[++i];
        } else if (strcmp(argv[i], "--raster") == 0 &&
                   i + 1 < (unsigned)argc) {
            if (!parse_raster_mode(argv[++i], &raster_options.mode)) {
                fprintf(stderr, "Invalid --raster mode\n");
                usage(argv[0]);
                goto cleanup;
            }
        } else if (strcmp(argv[i], "--threshold") == 0 &&
                   i + 1 < (unsigned)argc) {
            char *end;
            long threshold;
            errno = 0;
            threshold = strtol(argv[++i], &end, 10);
            if (errno != 0 || *end != '\0' ||
                threshold < 1 || threshold > 254) {
                fprintf(stderr, "Invalid --threshold value\n");
                usage(argv[0]);
                goto cleanup;
            }
            raster_options.threshold = (unsigned)threshold;
        } else if (strcmp(argv[i], "--pack-bpp") == 0 &&
                   i + 1 < (unsigned)argc) {
            if (strcmp(argv[i + 1], "1") != 0 &&
                strcmp(argv[i + 1], "2") != 0) {
                fprintf(stderr, "Invalid --pack-bpp value\n");
                usage(argv[0]);
                goto cleanup;
            }
            raster_options.pack_bpp = (unsigned)(argv[++i][0] - '0');
        } else if (strcmp(argv[i], "--face") == 0 &&
                   i + 1 < (unsigned)argc) {
            if (face_count >= MAX_FACES ||
                !parse_face_argument(argv[++i], &faces[face_count])) {
                fprintf(stderr, "Invalid --face argument\n");
                usage(argv[0]);
                goto cleanup;
            }
            if (duplicate_tag(faces, face_count, faces[face_count].tag)) {
                fprintf(stderr, "Duplicate face tag: %s\n",
                        faces[face_count].tag);
                goto cleanup;
            }
            ++face_count;
        } else {
            usage(argv[0]);
            goto cleanup;
        }
    }
    if (output_path == NULL || face_count == 0) {
        usage(argv[0]);
        goto cleanup;
    }

    fprintf(stdout, "Rasterizer: %s, threshold %u, pack %u bpp\n",
            raster_mode_name(raster_options.mode),
            raster_options.threshold, raster_options.pack_bpp);

    error = FT_Init_FreeType(&library);
    if (error != 0) {
        fprintf(stderr, "FreeType initialization failed: %d\n", error);
        goto cleanup;
    }
    error = FT_Property_Set(library, "truetype", "interpreter-version",
                            &interpreter_version);
    if (error != 0) {
        fprintf(stderr,
                "warning: TrueType interpreter v35 unavailable; "
                "using the FreeType default\n");
    }

    for (i = 0; i < face_count; ++i) {
        if (!rasterize_face(library, &faces[i], &raster_options)) {
            FT_Done_FreeType(library);
            goto cleanup;
        }
    }
    FT_Done_FreeType(library);

    if (!write_pack(output_path, faces, face_count)) {
        goto cleanup;
    }
    if (specimen_path != NULL &&
        !write_specimen(specimen_path, faces, face_count)) {
        goto cleanup;
    }
    if (bmp_specimen_path != NULL &&
        !write_coverage_specimen(bmp_specimen_path, faces, face_count, 2,
                                 raster_options.threshold)) {
        goto cleanup;
    }
    if (gray4_specimen_path != NULL &&
        !write_coverage_specimen(gray4_specimen_path, faces, face_count, 4,
                                 raster_options.threshold)) {
        goto cleanup;
    }
    if (gray256_specimen_path != NULL &&
        !write_coverage_specimen(gray256_specimen_path, faces, face_count,
                                 256, raster_options.threshold)) {
        goto cleanup;
    }
    status = 0;

cleanup:
    for (i = 0; i < MAX_FACES; ++i) {
        free(faces[i].bitmap);
        free(faces[i].coverage);
    }
    return status;
}
