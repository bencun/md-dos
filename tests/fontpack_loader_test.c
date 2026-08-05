#include "fontpack.h"

#include <stdio.h>
#include <string.h>

static const char *expected_tags[] = {
    "BODYR15", "BODYB15", "BODYI15", "BODYX15", "CODE14",
    "H3B18", "H3X18", "H2B22", "H2X22", "H1B28", "H1X28"
};

static int fail(FontPack *pack, const char *message)
{
    fontpack_free(pack);
    fprintf(stderr, "fontpack_loader_test: %s\n", message);
    return 1;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "assets/MDFONT.DAT";
    FontPack pack;
    const FontFace *face;
    FontGlyph glyph;
    char error[80];
    unsigned i;

    fontpack_init(&pack);
    if (!fontpack_load(&pack, path, error, sizeof(error))) {
        return fail(&pack, error);
    }
    if (pack.face_count != sizeof(expected_tags) / sizeof(expected_tags[0])) {
        return fail(&pack, "unexpected face count");
    }
    for (i = 0; i < pack.face_count; ++i) {
        face = fontpack_find(&pack, expected_tags[i]);
        if (face == NULL || strcmp(face->tag, expected_tags[i]) != 0 ||
            face->block == NULL || face->block_size >= 65535U) {
            return fail(&pack, "required face is missing or invalid");
        }
    }

    face = fontpack_find(&pack, "BODYR15");
    if (face->pixel_size != 15 || face->ascent != 15 ||
        face->descent != 4 || face->line_advance != 19) {
        return fail(&pack, "BODYR15 metrics changed unexpectedly");
    }
    if (!fontpack_glyph(face, (unsigned char)'A', &glyph) ||
        glyph.bitmap == NULL || glyph.width == 0 || glyph.height == 0 ||
        glyph.advance == 0 || glyph.row_bytes == 0) {
        return fail(&pack, "BODYR15 A glyph is invalid");
    }
    if (!fontpack_glyph(face, (unsigned char)0xdb, &glyph) ||
        glyph.width == 0 || glyph.height == 0) {
        return fail(&pack, "BODYR15 CP437 block glyph is invalid");
    }

    fontpack_free(&pack);
    puts("fontpack_loader_test: OK (11 faces, direct glyph lookup)");
    return 0;
}
