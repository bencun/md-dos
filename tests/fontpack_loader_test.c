#include "fontpack.h"

#include <stdio.h>
#include <string.h>

static const char *expected_tags[] = {
    "BODYR16", "BODYB16", "BODYI16", "BODYX16", "CODE15",
    "H3B19", "H3X19", "H2B24", "H2X24", "H1B30", "H1X30"
};

static int fail(FontPack *pack, const char *message)
{
    fontpack_free(pack);
    fprintf(stderr, "fontpack_loader_test: %s\n", message);
    return 1;
}

int main(int argc, char **argv)
{
    int allow_variant = argc == 3 &&
                        strcmp(argv[1], "--allow-size-variants") == 0;
    const char *path = allow_variant ? argv[2] :
                       (argc > 1 ? argv[1] : "assets/MDFONT.DAT");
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

    face = fontpack_find(&pack, "BODYR16");
    if ((!allow_variant &&
         (face->pixel_size != 16 || face->ascent != 16 ||
          face->descent != 4 || face->line_advance != 20 ||
          face->bits_per_pixel != 2)) ||
        (allow_variant &&
         (face->pixel_size == 0 || face->ascent == 0 ||
          face->descent == 0 || face->line_advance == 0 ||
          (face->bits_per_pixel != 1 && face->bits_per_pixel != 2)))) {
        return fail(&pack, "BODYR16 metrics changed unexpectedly");
    }
    if (!fontpack_glyph(face, (unsigned char)'A', &glyph) ||
        glyph.bitmap == NULL || glyph.width == 0 || glyph.height == 0 ||
        glyph.advance == 0 || glyph.row_bytes == 0 ||
        glyph.bits_per_pixel != face->bits_per_pixel) {
        return fail(&pack, "BODYR16 A glyph is invalid");
    }
    if (!fontpack_glyph(face, (unsigned char)0xdb, &glyph) ||
        glyph.width == 0 || glyph.height == 0) {
        return fail(&pack, "BODYR16 CP437 block glyph is invalid");
    }

    fontpack_free(&pack);
    puts("fontpack_loader_test: OK (11 faces, direct glyph lookup)");
    return 0;
}
