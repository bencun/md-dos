#include "preview.h"

#include "fontpack.h"
#include "vga12.h"

#include <dos.h>
#include <stdio.h>
#include <string.h>

#define PREVIEW_PAGE_COUNT 2
#define PREVIEW_PATH_CAP 128

#define COLOR_BLUE 1
#define COLOR_GREEN 2
#define COLOR_CYAN 3
#define COLOR_RED 4
#define COLOR_MAGENTA 5
#define COLOR_BROWN 6
#define COLOR_LIGHT_GRAY 7
#define COLOR_DARK_GRAY 8
#define COLOR_LIGHT_BLUE 9
#define COLOR_LIGHT_GREEN 10
#define COLOR_LIGHT_CYAN 11
#define COLOR_LIGHT_RED 12
#define COLOR_LIGHT_MAGENTA 13
#define COLOR_YELLOW 14
#define COLOR_WHITE 15

typedef struct PreviewFaces {
    const FontFace *body_regular;
    const FontFace *body_bold;
    const FontFace *body_italic;
    const FontFace *body_bold_italic;
    const FontFace *code;
    const FontFace *h3_bold;
    const FontFace *h3_bold_italic;
    const FontFace *h2_bold;
    const FontFace *h2_bold_italic;
    const FontFace *h1_bold;
    const FontFace *h1_bold_italic;
} PreviewFaces;

static char preview_font_path[PREVIEW_PATH_CAP] = "MDFONT.DAT";

static void copy_message(char *output, unsigned cap, const char *message)
{
    if (output == NULL || cap == 0) {
        return;
    }
    strncpy(output, message, cap - 1);
    output[cap - 1] = '\0';
}

void preview_set_program_path(const char *program_path)
{
    const char *scan;
    const char *filename = program_path;
    unsigned prefix;

    strcpy(preview_font_path, "MDFONT.DAT");
    if (program_path == NULL) {
        return;
    }
    for (scan = program_path; *scan != '\0'; ++scan) {
        if (*scan == '\\' || *scan == '/' || *scan == ':') {
            filename = scan + 1;
        }
    }
    prefix = (unsigned)(filename - program_path);
    if (prefix + strlen("MDFONT.DAT") >= sizeof(preview_font_path)) {
        return;
    }
    memcpy(preview_font_path, program_path, prefix);
    strcpy(preview_font_path + prefix, "MDFONT.DAT");
}

static int load_faces(const FontPack *pack, PreviewFaces *faces)
{
    faces->body_regular = fontpack_find(pack, "BODYR15");
    faces->body_bold = fontpack_find(pack, "BODYB15");
    faces->body_italic = fontpack_find(pack, "BODYI15");
    faces->body_bold_italic = fontpack_find(pack, "BODYX15");
    faces->code = fontpack_find(pack, "CODE14");
    faces->h3_bold = fontpack_find(pack, "H3B18");
    faces->h3_bold_italic = fontpack_find(pack, "H3X18");
    faces->h2_bold = fontpack_find(pack, "H2B22");
    faces->h2_bold_italic = fontpack_find(pack, "H2X22");
    faces->h1_bold = fontpack_find(pack, "H1B28");
    faces->h1_bold_italic = fontpack_find(pack, "H1X28");

    return faces->body_regular != NULL && faces->body_bold != NULL &&
           faces->body_italic != NULL && faces->body_bold_italic != NULL &&
           faces->code != NULL && faces->h3_bold != NULL &&
           faces->h3_bold_italic != NULL && faces->h2_bold != NULL &&
           faces->h2_bold_italic != NULL && faces->h1_bold != NULL &&
           faces->h1_bold_italic != NULL;
}

static int draw_bytes(const FontFace *face, int x, int baseline,
                      unsigned char color, const unsigned char *text,
                      unsigned length)
{
    unsigned i;
    FontGlyph glyph;

    for (i = 0; i < length; ++i) {
        if (fontpack_glyph(face, text[i], &glyph)) {
            vga12_blit_glyph(&glyph, x, baseline, color);
            x += glyph.advance;
        }
    }
    return x;
}

static int draw_text(const FontFace *face, int x, int baseline,
                     unsigned char color, const char *text)
{
    return draw_bytes(face, x, baseline, color,
                      (const unsigned char *)text, strlen(text));
}

static void draw_chrome(const PreviewFaces *faces, unsigned page)
{
    char page_label[24];

    vga12_fill_rect(0, 0, VGA12_WIDTH, 18, COLOR_DARK_GRAY);
    draw_text(faces->code, 14, 14, COLOR_WHITE,
              "MD-DOS READ-ONLY PREVIEW");
    sprintf(page_label, "PAGE %u/%u", page + 1, PREVIEW_PAGE_COUNT);
    draw_text(faces->code, 538, 14, COLOR_LIGHT_CYAN, page_label);
    vga12_hline(24, 434, 592, COLOR_DARK_GRAY);
    draw_text(faces->body_regular, 24, 461, COLOR_LIGHT_GRAY,
              "Left/Right or PgUp/PgDn changes page   F5/Esc returns");
}

static void draw_typography_page(const PreviewFaces *faces)
{
    int x;
    static const unsigned char cp437_sample[] = {
        'C', 'P', '4', '3', '7', ':', ' ',
        0x01, ' ', 0x03, ' ', 0x04, ' ', 0x05, ' ', 0x06, ' ',
        0xdb, ' ', 0xb1, ' ', 0xc4, 0xc4, 0xbf
    };

    draw_text(faces->h1_bold, 42, 58, COLOR_WHITE,
              "Markdown Preview");
    draw_text(faces->h1_bold_italic, 42, 94, COLOR_LIGHT_CYAN,
              "Bold italic heading");
    draw_text(faces->h2_bold, 42, 130, COLOR_YELLOW,
              "Heading 2 in Go Bold");
    draw_text(faces->h2_bold_italic, 42, 160, COLOR_LIGHT_MAGENTA,
              "Heading 2 bold italic");
    draw_text(faces->h3_bold, 42, 190, COLOR_LIGHT_GREEN,
              "Heading 3 renders crisply at 18 pixels");
    draw_text(faces->h3_bold_italic, 42, 217, COLOR_LIGHT_CYAN,
              "The same heading can carry emphasis");

    x = draw_text(faces->body_regular, 42, 251, COLOR_LIGHT_GRAY,
                  "Body text supports ");
    x = draw_text(faces->body_bold, x, 251, COLOR_WHITE, "bold");
    x = draw_text(faces->body_regular, x, 251, COLOR_LIGHT_GRAY, ", ");
    x = draw_text(faces->body_italic, x, 251, COLOR_LIGHT_CYAN, "italic");
    x = draw_text(faces->body_regular, x, 251, COLOR_LIGHT_GRAY, ", and ");
    draw_text(faces->body_bold_italic, x, 251, COLOR_YELLOW,
              "bold italic.");
    draw_text(faces->body_regular, 42, 276, COLOR_LIGHT_GRAY,
              "Proportional metrics, hinted bitmaps, direct VGA output.");

    vga12_fill_rect(42, 294, 556, 48, COLOR_DARK_GRAY);
    draw_text(faces->code, 58, 324, COLOR_LIGHT_GREEN,
              "vga12_blit_glyph(face, glyph, x, baseline, color);");
    draw_bytes(faces->body_regular, 42, 380, COLOR_WHITE,
               cp437_sample, sizeof(cp437_sample));
    draw_text(faces->body_italic, 42, 410, COLOR_LIGHT_CYAN,
              "Font loading and planar blitting are live; layout is next.");
}

static void draw_cp437_page(const PreviewFaces *faces)
{
    unsigned char glyphs[16];
    char label[8];
    unsigned row;
    unsigned column;
    unsigned first;
    int baseline;

    draw_text(faces->h2_bold_italic, 42, 56, COLOR_WHITE,
              "Complete CP437 coverage");
    draw_text(faces->body_regular, 42, 80, COLOR_LIGHT_GRAY,
              "IBM screen symbols, printable ASCII, and OEM characters");

    baseline = 108;
    for (row = 0; row < 16; ++row) {
        if (row == 0) {
            first = 1;
        } else if (row == 1) {
            first = 17;
        } else {
            first = 0x20 + (row - 2) * 16;
        }
        for (column = 0; column < 16; ++column) {
            if (row == 1 && column == 15) {
                glyphs[column] = 0x7f;
            } else {
                glyphs[column] = (unsigned char)(first + column);
            }
        }
        sprintf(label, "%02X:", first);
        draw_text(faces->code, 54, baseline, COLOR_LIGHT_CYAN, label);
        draw_bytes(faces->code, 104, baseline, COLOR_WHITE,
                   glyphs, sizeof(glyphs));
        baseline += faces->code->line_advance;
    }

    draw_text(faces->body_italic, 42, 407, COLOR_YELLOW,
              "Each DOS byte indexes one glyph record directly.");
}

static void draw_page(const PreviewFaces *faces, unsigned page)
{
    vga12_clear(COLOR_BLUE);
    draw_chrome(faces, page);
    if (page == 0) {
        draw_typography_page(faces);
    } else {
        draw_cp437_page(faces);
    }
}

static void read_key(int *ascii, int *scan)
{
    union REGS regs;

    regs.h.ah = 0x00;
    int86(0x16, &regs, &regs);
    *ascii = regs.h.al;
    *scan = regs.h.ah;
}

int preview_run(char *message, unsigned message_cap)
{
    FontPack pack;
    PreviewFaces faces;
    char error[48];
    unsigned page = 0;
    int ascii;
    int scan;
    int redraw = 1;
    int running = 1;
    int loaded;

    fontpack_init(&pack);
    loaded = fontpack_load(&pack, preview_font_path, error, sizeof(error));
    if (!loaded && strcmp(preview_font_path, "MDFONT.DAT") != 0) {
        loaded = fontpack_load(&pack, "MDFONT.DAT", error, sizeof(error));
    }
    if (!loaded) {
        copy_message(message, message_cap, error);
        return 0;
    }
    if (!load_faces(&pack, &faces)) {
        copy_message(message, message_cap, "Font pack is missing a face");
        fontpack_free(&pack);
        return 0;
    }
    if (!vga12_enter()) {
        vga12_leave();
        copy_message(message, message_cap, "VGA mode 12h unavailable");
        fontpack_free(&pack);
        return 0;
    }

    while (running) {
        if (redraw) {
            draw_page(&faces, page);
            redraw = 0;
        }
        read_key(&ascii, &scan);
        if (ascii == 27 || (ascii == 0 && scan == 63)) {
            running = 0;
        } else if (ascii == 0 &&
                   (scan == 73 || scan == 75 || scan == 71)) {
            if (page > 0) {
                --page;
                redraw = 1;
            }
        } else if (ascii == 0 &&
                   (scan == 81 || scan == 77 || scan == 79)) {
            if (page + 1 < PREVIEW_PAGE_COUNT) {
                ++page;
                redraw = 1;
            }
        }
    }

    vga12_leave();
    fontpack_free(&pack);
    copy_message(message, message_cap, "Preview closed");
    return 1;
}
