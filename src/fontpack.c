#include "fontpack.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PACK_HEADER_SIZE 16
#define PACK_DIRECTORY_SIZE 16
#define FACE_HEADER_SIZE 16
#define FACE_GLYPH_COUNT 256
#define FACE_GLYPH_RECORD_SIZE 8

typedef struct FaceDirectory {
    char tag[FONT_PACK_TAG_CAP];
    unsigned long offset;
    unsigned long length;
} FaceDirectory;

static unsigned read_u16(const unsigned char *data)
{
    return (unsigned)data[0] | ((unsigned)data[1] << 8);
}

static unsigned long read_u32(const unsigned char *data)
{
    return (unsigned long)data[0] |
           ((unsigned long)data[1] << 8) |
           ((unsigned long)data[2] << 16) |
           ((unsigned long)data[3] << 24);
}

static void set_error(char *error, unsigned cap, const char *message)
{
    if (error == NULL || cap == 0) {
        return;
    }
    strncpy(error, message, cap - 1);
    error[cap - 1] = '\0';
}

void fontpack_init(FontPack *pack)
{
    unsigned i;

    pack->face_count = 0;
    for (i = 0; i < FONT_PACK_MAX_FACES; ++i) {
        pack->faces[i].tag[0] = '\0';
        pack->faces[i].block = NULL;
        pack->faces[i].block_size = 0;
        pack->faces[i].bitmap_size = 0;
        pack->faces[i].bitmap_start = 0;
        pack->faces[i].bits_per_pixel = 0;
    }
}

void fontpack_free(FontPack *pack)
{
    unsigned i;

    for (i = 0; i < FONT_PACK_MAX_FACES; ++i) {
        free(pack->faces[i].block);
        pack->faces[i].block = NULL;
        pack->faces[i].block_size = 0;
    }
    pack->face_count = 0;
}

static int read_exact(FILE *input, unsigned char *data, unsigned length)
{
    return fread(data, 1, length, input) == length;
}

static int tag_is_valid(const char *tag)
{
    unsigned i;

    if (tag[0] == '\0') {
        return 0;
    }
    for (i = 0; tag[i] != '\0'; ++i) {
        if (!((tag[i] >= 'A' && tag[i] <= 'Z') ||
              (tag[i] >= '0' && tag[i] <= '9'))) {
            return 0;
        }
    }
    return 1;
}

static int validate_face(FontFace *face)
{
    unsigned char *block = face->block;
    unsigned glyph_count;
    unsigned record_size;
    unsigned bitmap_size;
    unsigned bitmap_start;
    unsigned byte_value;
    unsigned bits_per_pixel;

    if (face->block_size < FACE_HEADER_SIZE ||
        memcmp(block, "FACE", 4) != 0) {
        return 0;
    }
    if (block[4] == 1 && block[9] == 0) {
        bits_per_pixel = 1;
    } else if (block[4] == 2 && block[9] == 2) {
        bits_per_pixel = 2;
    } else {
        return 0;
    }

    glyph_count = read_u16(block + 10);
    bitmap_size = read_u16(block + 12);
    record_size = read_u16(block + 14);
    bitmap_start = FACE_HEADER_SIZE + glyph_count * record_size;
    if (glyph_count != FACE_GLYPH_COUNT ||
        record_size != FACE_GLYPH_RECORD_SIZE ||
        bitmap_start > face->block_size ||
        bitmap_size != face->block_size - bitmap_start ||
        block[5] == 0 || block[6] == 0 || block[7] == 0 ||
        block[8] < (unsigned)(block[6] + block[7])) {
        return 0;
    }

    for (byte_value = 0; byte_value < FACE_GLYPH_COUNT; ++byte_value) {
        unsigned char *record =
            block + FACE_HEADER_SIZE + byte_value * record_size;
        unsigned glyph_offset = read_u16(record);
        unsigned width = record[2];
        unsigned height = record[3];
        unsigned advance = record[6];
        unsigned row_bytes = record[7];
        unsigned long glyph_end =
            (unsigned long)glyph_offset +
            (unsigned long)height * (unsigned long)row_bytes;

        if (width * bits_per_pixel > row_bytes * 8U ||
            glyph_end > bitmap_size ||
            (byte_value != 0 && advance == 0)) {
            return 0;
        }
    }

    face->pixel_size = block[5];
    face->ascent = block[6];
    face->descent = block[7];
    face->line_advance = block[8];
    face->bits_per_pixel = (unsigned char)bits_per_pixel;
    face->bitmap_size = (unsigned short)bitmap_size;
    face->bitmap_start = (unsigned short)bitmap_start;
    return 1;
}

int fontpack_load(FontPack *pack, const char *filename,
                  char *error, unsigned error_cap)
{
    unsigned char header[PACK_HEADER_SIZE];
    unsigned char entry[PACK_DIRECTORY_SIZE];
    FaceDirectory directory[FONT_PACK_MAX_FACES];
    FILE *input = NULL;
    long actual_size;
    unsigned face_count;
    unsigned directory_size;
    unsigned long recorded_size;
    unsigned long expected_offset;
    unsigned pack_version;
    unsigned i;
    unsigned j;
    int ok = 0;

    fontpack_free(pack);
    set_error(error, error_cap, "Invalid font pack");
    input = fopen(filename, "rb");
    if (input == NULL) {
        set_error(error, error_cap, "MDFONT.DAT not found");
        return 0;
    }

    if (fseek(input, 0L, SEEK_END) != 0 ||
        (actual_size = ftell(input)) < PACK_HEADER_SIZE ||
        fseek(input, 0L, SEEK_SET) != 0 ||
        !read_exact(input, header, sizeof(header))) {
        set_error(error, error_cap, "Cannot read MDFONT.DAT");
        goto done;
    }

    face_count = header[5];
    directory_size = read_u16(header + 6);
    recorded_size = read_u32(header + 8);
    if (memcmp(header, "MDF1", 4) == 0 && header[4] == 1) {
        pack_version = 1;
    } else if (memcmp(header, "MDF2", 4) == 0 && header[4] == 2) {
        pack_version = 2;
    } else {
        goto done;
    }
    if (face_count == 0 || face_count > FONT_PACK_MAX_FACES ||
        directory_size != PACK_DIRECTORY_SIZE ||
        recorded_size != (unsigned long)actual_size ||
        read_u32(header + 12) != 0) {
        goto done;
    }

    expected_offset = PACK_HEADER_SIZE +
                      (unsigned long)face_count * PACK_DIRECTORY_SIZE;
    for (i = 0; i < face_count; ++i) {
        if (!read_exact(input, entry, sizeof(entry))) {
            set_error(error, error_cap, "Cannot read font directory");
            goto done;
        }
        memcpy(directory[i].tag, entry, 8);
        directory[i].tag[8] = '\0';
        directory[i].offset = read_u32(entry + 8);
        directory[i].length = read_u32(entry + 12);
        if (!tag_is_valid(directory[i].tag) ||
            directory[i].offset != expected_offset ||
            directory[i].length < FACE_HEADER_SIZE ||
            directory[i].length > 65535UL ||
            directory[i].length > recorded_size ||
            directory[i].offset > recorded_size - directory[i].length) {
            goto done;
        }
        for (j = 0; j < i; ++j) {
            if (strcmp(directory[i].tag, directory[j].tag) == 0) {
                goto done;
            }
        }
        expected_offset += directory[i].length;
    }
    if (expected_offset != recorded_size) {
        goto done;
    }

    for (i = 0; i < face_count; ++i) {
        FontFace *face = &pack->faces[i];

        face->block_size = (unsigned short)directory[i].length;
        face->block = (unsigned char *)malloc(face->block_size);
        if (face->block == NULL) {
            set_error(error, error_cap, "Not enough memory for fonts");
            goto done;
        }
        if (fseek(input, (long)directory[i].offset, SEEK_SET) != 0 ||
            !read_exact(input, face->block, face->block_size)) {
            set_error(error, error_cap, "Cannot read font face");
            goto done;
        }
        strcpy(face->tag, directory[i].tag);
        if (!validate_face(face) ||
            (pack_version == 1 && face->bits_per_pixel != 1) ||
            (pack_version == 2 && face->bits_per_pixel != 2)) {
            goto done;
        }
        pack->face_count = i + 1;
    }

    ok = 1;
    set_error(error, error_cap, "");

done:
    fclose(input);
    if (!ok) {
        fontpack_free(pack);
    }
    return ok;
}

const FontFace *fontpack_find(const FontPack *pack, const char *tag)
{
    unsigned i;

    for (i = 0; i < pack->face_count; ++i) {
        if (strcmp(pack->faces[i].tag, tag) == 0) {
            return &pack->faces[i];
        }
    }
    return NULL;
}

int fontpack_glyph(const FontFace *face, unsigned char byte_value,
                   FontGlyph *glyph)
{
    const unsigned char *record;
    unsigned bitmap_offset;

    if (face == NULL || face->block == NULL || glyph == NULL) {
        return 0;
    }
    record = face->block + FACE_HEADER_SIZE +
             (unsigned)byte_value * FACE_GLYPH_RECORD_SIZE;
    bitmap_offset = read_u16(record);
    glyph->bitmap = face->block + face->bitmap_start + bitmap_offset;
    glyph->width = record[2];
    glyph->height = record[3];
    glyph->x_bearing = (signed char)record[4];
    glyph->top_bearing = (signed char)record[5];
    glyph->advance = record[6];
    glyph->row_bytes = record[7];
    glyph->bits_per_pixel = face->bits_per_pixel;
    return 1;
}
