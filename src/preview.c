#include "preview.h"

#include "fontpack.h"
#include "prevlay.h"
#include "vga12.h"

#include <dos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PREVIEW_PATH_CAP 128
#define PREVIEW_HISTORY_CAP 64

#define COLOR_BLUE 1
#define COLOR_LIGHT_GRAY 7
#define COLOR_DARK_GRAY 8
#define COLOR_LIGHT_CYAN 11
#define COLOR_LIGHT_RED 12
#define COLOR_WHITE 15

typedef struct PreviewTheme {
    const char *name;
    int antialias;
    unsigned char palette[16 * 3];
} PreviewTheme;

typedef struct PreviewHistoryEntry {
    unsigned long page_number;
    PreviewCheckpoint checkpoint;
    int valid;
} PreviewHistoryEntry;

static const char *face_tags[PREVIEW_FONT_COUNT] = {
    "BODYR16", "BODYB16", "BODYI16", "BODYX16", "CODE15",
    "H3B19", "H3X19", "H2B24", "H2X24", "H1B30", "H1X30"
};

static const PreviewTheme preview_themes[] = {
    {
        "Retro",
        0,
        {
             0,  0,  0,   0,  0, 42,   0, 42,  0,   0, 42, 42,
            42,  0,  0,  42,  0, 42,  42, 21,  0,  42, 42, 42,
            21, 21, 21,  21, 21, 63,  21, 63, 21,  21, 63, 63,
            63, 21, 21,  63, 21, 63,  63, 63, 21,  63, 63, 63
        }
    },
    {
        "Light",
        1,
        {
             0,  0,  0,  58, 58, 56,  18, 24, 20,  25, 26, 26,
            32, 12, 12,  25, 16, 25,  30, 25, 18,   9, 10, 11,
            44, 44, 43,  28, 31, 35,   8, 23, 18,  10, 20, 30,
            38, 12, 12,  27, 18, 28,  30, 24, 11,   2,  3,  4
        }
    },
    {
        "Dark",
        1,
        {
             0,  0,  0,   4,  5,  7,  20, 22, 22,  23, 28, 30,
            34, 17, 17,  30, 23, 31,  34, 31, 24,  51, 51, 49,
            12, 13, 15,  32, 36, 35,  39, 52, 45,  40, 48, 58,
            56, 30, 30,  48, 40, 50,  55, 51, 39,  63, 63, 61
        }
    }
};

#define PREVIEW_THEME_COUNT \
    (sizeof(preview_themes) / sizeof(preview_themes[0]))

static char preview_font_path[PREVIEW_PATH_CAP] = "MDFONT.DAT";
static unsigned preview_theme_index = 0;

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
    unsigned i;

    for (i = 0; i < PREVIEW_FONT_COUNT; ++i) {
        faces->face[i] = fontpack_find(pack, face_tags[i]);
    }
    return preview_faces_complete(faces);
}

static unsigned char nearest_palette_color(const PreviewTheme *theme,
                                           unsigned red, unsigned green,
                                           unsigned blue)
{
    unsigned char best = 0;
    unsigned best_distance = 65535U;
    unsigned i;

    for (i = 0; i < 16; ++i) {
        int dr = (int)theme->palette[i * 3] - (int)red;
        int dg = (int)theme->palette[i * 3 + 1] - (int)green;
        int db = (int)theme->palette[i * 3 + 2] - (int)blue;
        unsigned distance = (unsigned)(dr * dr + dg * dg + db * db);

        if (distance < best_distance) {
            best = (unsigned char)i;
            best_distance = distance;
        }
    }
    return best;
}

static void build_text_ramp(const PreviewTheme *theme,
                            unsigned char foreground,
                            unsigned char background,
                            unsigned char ramp[4])
{
    unsigned level;

    foreground &= 0x0f;
    background &= 0x0f;
    ramp[0] = background;
    ramp[3] = foreground;
    if (!theme->antialias) {
        ramp[1] = background;
        ramp[2] = foreground;
        return;
    }
    for (level = 1; level < 3; ++level) {
        unsigned red =
            ((unsigned)theme->palette[background * 3] * (3U - level) +
             (unsigned)theme->palette[foreground * 3] * level + 1U) / 3U;
        unsigned green =
            ((unsigned)theme->palette[background * 3 + 1] *
                 (3U - level) +
             (unsigned)theme->palette[foreground * 3 + 1] * level + 1U) /
            3U;
        unsigned blue =
            ((unsigned)theme->palette[background * 3 + 2] *
                 (3U - level) +
             (unsigned)theme->palette[foreground * 3 + 2] * level + 1U) /
            3U;

        ramp[level] = nearest_palette_color(theme, red, green, blue);
    }
}

static int draw_bytes(const FontFace *face, int x, int baseline,
                      unsigned char color, unsigned char background,
                      const PreviewTheme *theme,
                      const unsigned char *text, unsigned length)
{
    unsigned i;
    FontGlyph glyph;
    unsigned char ramp[4];

    build_text_ramp(theme, color, background, ramp);

    for (i = 0; i < length; ++i) {
        if (fontpack_glyph(face, text[i], &glyph)) {
            vga12_blit_glyph(&glyph, x, baseline, ramp);
            x += glyph.advance;
        }
    }
    return x;
}

static int draw_text(const FontFace *face, int x, int baseline,
                     unsigned char color, unsigned char background,
                     const PreviewTheme *theme, const char *text)
{
    return draw_bytes(face, x, baseline, color, background, theme,
                      (const unsigned char *)text, strlen(text));
}

static const char *display_filename(const char *path)
{
    const char *name = path;

    if (path == NULL || path[0] == '\0') {
        return "UNTITLED";
    }
    while (*path != '\0') {
        if (*path == '\\' || *path == '/' || *path == ':') {
            name = path + 1;
        }
        ++path;
    }
    return name;
}

static void draw_chrome(const PreviewFaces *faces, const char *filename,
                        const PreviewTheme *theme,
                        unsigned long page_number, int at_end, int warning)
{
    char page_label[24];
    char name[25];

    strncpy(name, display_filename(filename), sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';
    vga12_fill_rect(0, 0, VGA12_WIDTH, 18, COLOR_DARK_GRAY);
    draw_text(faces->face[PREVIEW_FONT_CODE], 14, 14, COLOR_WHITE,
              COLOR_DARK_GRAY, theme,
              "MD-DOS PREVIEW");
    draw_text(faces->face[PREVIEW_FONT_CODE], 150, 14, COLOR_LIGHT_CYAN,
              COLOR_DARK_GRAY, theme,
              name);
    draw_text(faces->face[PREVIEW_FONT_CODE], 420, 14, COLOR_LIGHT_CYAN,
              COLOR_DARK_GRAY, theme,
              theme->name);
    if (at_end) {
        sprintf(page_label, "PAGE %lu END", page_number);
    } else {
        sprintf(page_label, "PAGE %lu", page_number);
    }
    draw_text(faces->face[PREVIEW_FONT_CODE], 520, 14, COLOR_WHITE,
              COLOR_DARK_GRAY, theme,
              page_label);
    vga12_hline(24, 434, 592, COLOR_DARK_GRAY);
    if (warning) {
        draw_text(faces->face[PREVIEW_FONT_BODY_REGULAR], 24, 461,
                  COLOR_LIGHT_RED, COLOR_BLUE, theme,
                  "Preview stopped at an unreadable or overfull page");
    } else {
        draw_text(faces->face[PREVIEW_FONT_BODY_REGULAR], 24, 461,
                  COLOR_LIGHT_GRAY, COLOR_BLUE, theme,
                  "PgUp/PgDn pages   Home first   F5 theme   Esc returns");
    }
}

static void render_page(const PreviewFaces *faces, const PreviewPage *page,
                        const char *filename, const PreviewTheme *theme,
                        unsigned long page_number)
{
    unsigned i;
    const PreviewCommand *command;

    vga12_clear(COLOR_BLUE);
    draw_chrome(faces, filename, theme, page_number, page->at_end,
                page->truncated);
    for (i = 0; i < page->command_count; ++i) {
        command = &page->commands[i];
        if (command->type == PREVIEW_COMMAND_RECT) {
            vga12_fill_rect(command->x, command->y,
                            command->width, command->height,
                            command->color);
        } else if (command->type == PREVIEW_COMMAND_HLINE) {
            vga12_hline(command->x, command->y,
                        command->width, command->color);
        } else if (command->type == PREVIEW_COMMAND_TEXT &&
                   command->font_role < PREVIEW_FONT_COUNT) {
            draw_bytes(faces->face[command->font_role],
                       command->x, command->y, command->color,
                       command->background, theme,
                       page->text + command->text_offset,
                       command->text_length);
        }
    }
}

static unsigned document_read(void *context, unsigned long pos,
                              char *data, unsigned len)
{
    return doc_read((Document *)context, (DocPos)pos, data, len);
}

static void history_reset(PreviewHistoryEntry *history)
{
    unsigned i;

    for (i = 0; i < PREVIEW_HISTORY_CAP; ++i) {
        history[i].valid = 0;
    }
}

static void history_store(PreviewHistoryEntry *history,
                          unsigned long page_number,
                          const PreviewCheckpoint *checkpoint)
{
    unsigned slot = (unsigned)(page_number % PREVIEW_HISTORY_CAP);

    history[slot].page_number = page_number;
    history[slot].checkpoint = *checkpoint;
    history[slot].valid = 1;
}

static int history_find(const PreviewHistoryEntry *history,
                        unsigned long page_number,
                        PreviewCheckpoint *checkpoint)
{
    unsigned slot = (unsigned)(page_number % PREVIEW_HISTORY_CAP);

    if (!history[slot].valid ||
        history[slot].page_number != page_number) {
        return 0;
    }
    *checkpoint = history[slot].checkpoint;
    return 1;
}

static int checkpoint_for_page(const PreviewSource *source,
                               const PreviewFaces *faces,
                               PreviewPage *page,
                               PreviewHistoryEntry *history,
                               unsigned long wanted,
                               PreviewCheckpoint *checkpoint)
{
    PreviewCheckpoint scan;
    PreviewCheckpoint following;
    unsigned long page_number = 1;

    if (history_find(history, wanted, checkpoint)) {
        return 1;
    }
    preview_checkpoint_reset(&scan);
    while (page_number < wanted) {
        if (!preview_layout_page(source, faces, &scan,
                                 page, &following) ||
            page->at_end ||
            (following.source_pos == scan.source_pos &&
             following.skip_rows == scan.skip_rows)) {
            return 0;
        }
        scan = following;
        ++page_number;
        history_store(history, page_number, &scan);
    }
    *checkpoint = scan;
    return 1;
}

static void read_key(int *ascii, int *scan)
{
    union REGS regs;

    regs.h.ah = 0x00;
    int86(0x16, &regs, &regs);
    *ascii = regs.h.al;
    *scan = regs.h.ah;
}

int preview_run(Document *document, const char *filename,
                char *message, unsigned message_cap)
{
    FontPack pack;
    PreviewFaces faces;
    PreviewSource source;
    PreviewCheckpoint current;
    PreviewCheckpoint following;
    PreviewPage *page = NULL;
    PreviewHistoryEntry *history = NULL;
    char error[48];
    unsigned long page_number = 1;
    unsigned long target;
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
    page = (PreviewPage *)malloc(sizeof(*page));
    history = (PreviewHistoryEntry *)malloc(
        PREVIEW_HISTORY_CAP * sizeof(*history));
    if (page == NULL || history == NULL) {
        free(page);
        free(history);
        copy_message(message, message_cap, "Not enough memory for Preview");
        fontpack_free(&pack);
        return 0;
    }

    source.context = document;
    source.read = document_read;
    source.length = doc_len(document);
    preview_checkpoint_reset(&current);
    history_reset(history);
    history_store(history, page_number, &current);
    if (!preview_layout_page(&source, &faces, &current,
                             page, &following)) {
        copy_message(message, message_cap, "Preview layout failed");
        free(page);
        free(history);
        fontpack_free(&pack);
        return 0;
    }
    if (!vga12_enter()) {
        vga12_leave();
        copy_message(message, message_cap, "VGA mode 12h unavailable");
        free(page);
        free(history);
        fontpack_free(&pack);
        return 0;
    }

    while (running) {
        if (redraw) {
            if (!preview_layout_page(&source, &faces, &current,
                                     page, &following)) {
                page->truncated = 1;
            }
            vga12_set_palette(preview_themes[preview_theme_index].palette);
            render_page(&faces, page, filename,
                        &preview_themes[preview_theme_index], page_number);
            redraw = 0;
        }
        read_key(&ascii, &scan);
        if (ascii == 27) {
            running = 0;
        } else if (ascii == 0 && scan == 63) {
            preview_theme_index =
                (preview_theme_index + 1) % PREVIEW_THEME_COUNT;
            redraw = 1;
        } else if (ascii == 0 &&
                   (scan == 73 || scan == 75)) {
            if (page_number > 1) {
                target = page_number - 1;
                if (checkpoint_for_page(&source, &faces, page, history,
                                        target, &current)) {
                    page_number = target;
                    redraw = 1;
                }
            }
        } else if (ascii == 0 &&
                   (scan == 81 || scan == 77)) {
            if (!page->at_end && !page->truncated) {
                current = following;
                ++page_number;
                history_store(history, page_number, &current);
                redraw = 1;
            }
        } else if (ascii == 0 && scan == 71) {
            preview_checkpoint_reset(&current);
            page_number = 1;
            history_store(history, page_number, &current);
            redraw = 1;
        }
    }

    vga12_leave();
    free(page);
    free(history);
    fontpack_free(&pack);
    copy_message(message, message_cap, "Preview closed");
    return 1;
}
