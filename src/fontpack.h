#ifndef FONTPACK_H
#define FONTPACK_H

#define FONT_PACK_MAX_FACES 16
#define FONT_PACK_TAG_CAP 9

typedef struct FontGlyph {
    const unsigned char *bitmap;
    unsigned char width;
    unsigned char height;
    signed char x_bearing;
    signed char top_bearing;
    unsigned char advance;
    unsigned char row_bytes;
    unsigned char bits_per_pixel;
} FontGlyph;

typedef struct FontFace {
    char tag[FONT_PACK_TAG_CAP];
    unsigned char pixel_size;
    unsigned char ascent;
    unsigned char descent;
    unsigned char line_advance;
    unsigned char bits_per_pixel;
    unsigned short bitmap_size;
    unsigned short bitmap_start;
    unsigned short block_size;
    unsigned char *block;
} FontFace;

typedef struct FontPack {
    unsigned face_count;
    FontFace faces[FONT_PACK_MAX_FACES];
} FontPack;

void fontpack_init(FontPack *pack);
int fontpack_load(FontPack *pack, const char *filename,
                  char *error, unsigned error_cap);
void fontpack_free(FontPack *pack);
const FontFace *fontpack_find(const FontPack *pack, const char *tag);
int fontpack_glyph(const FontFace *face, unsigned char byte_value,
                   FontGlyph *glyph);

#endif
