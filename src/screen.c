#include "screen.h"

#include <conio.h>
#include <dos.h>
#include <stdio.h>

#define ATTR_EDIT 0x17
#define ATTR_MARKUP 0x18
#define ATTR_HEADING1 0x1f
#define ATTR_HEADING2 0x1e
#define ATTR_HEADING3 0x1b
#define ATTR_BOLD 0x1f
#define ATTR_ITALIC 0x1b
#define ATTR_CODE 0x1a
#define ATTR_LIST_MARKER 0x1e
#define ATTR_QUOTE_MARKER 0x18
#define ATTR_QUOTE_TEXT 0x19
#define ATTR_RULE 0x18
#define ATTR_SELECTION 0x71
#define GRAPHICS_COLS 80
#define GRAPHICS_ROWS 40
#define GLYPH_W 8
#define GLYPH_H 12
#define VGA_BYTES_PER_ROW 80
#define VGA_PLANE_BYTES 38400
#define GSTYLE_BOLD 1
#define GSTYLE_ITALIC 2

typedef struct MarkdownState {
    int in_code;
    int in_bold;
    int in_italic;
} MarkdownState;

typedef struct LineRenderInfo {
    unsigned len;
    unsigned content_start;
    int heading_level;
    int list_line;
    int quote_line;
    int rule_line;
} LineRenderInfo;

typedef struct ScreenLineCache {
    DocPos start;
    DocPos next;
    MarkdownState state;
    int row;
    int height;
} ScreenLineCache;

static int graphics_active = 0;
static int last_cursor_row = -1;
static int last_cursor_col = -1;
static unsigned char far *font8x8 = 0;
static ScreenLineCache view_cache[GRAPHICS_ROWS];
static int view_cache_count = 0;
static int view_cache_valid = 0;
static int view_cache_graphics = 0;
static DocPos view_cache_top = 0;
static DocPos view_cache_doc_len = 0;
static unsigned long view_cache_revision = 0;
static char inline_scan[512];
static DocPos visibility_ring[GRAPHICS_ROWS];
static unsigned short text_row_cells[SCREEN_COLS];

static int find_cached_line(DocPos start)
{
    int i;

    for (i = 0; i < view_cache_count; ++i) {
        if (view_cache[i].start == start) {
            return i;
        }
    }
    return -1;
}

static int adjust_cache_for_simple_edit(const AppState *app)
{
    long delta;
    int edit_line;
    int i;

    if (!view_cache_valid || view_cache_graphics || app->graphics_mode ||
        view_cache_top != app->view_top || !app->line_dirty ||
        app->screen_dirty || app->doc.revision != view_cache_revision + 1) {
        return 0;
    }

    delta = (long)doc_len(&app->doc) - (long)view_cache_doc_len;
    if (delta != 1 && delta != -1) {
        return 0;
    }

    edit_line = find_cached_line(app->dirty_start);
    if (edit_line < 0) {
        for (i = 0; i < view_cache_count; ++i) {
            if (app->dirty_start >= view_cache[i].start &&
                app->dirty_start < view_cache[i].next) {
                edit_line = i;
                break;
            }
        }
    }
    if (edit_line < 0) {
        return 0;
    }

    view_cache[edit_line].next =
        (DocPos)((long)view_cache[edit_line].next + delta);
    for (i = edit_line + 1; i < view_cache_count; ++i) {
        view_cache[i].start =
            (DocPos)((long)view_cache[i].start + delta);
        view_cache[i].next =
            (DocPos)((long)view_cache[i].next + delta);
    }
    view_cache_revision = app->doc.revision;
    view_cache_doc_len = doc_len(&app->doc);
    return 1;
}

static int screen_rows_for_app(const AppState *app)
{
    return app->graphics_mode ? GRAPHICS_ROWS : SCREEN_ROWS;
}

static int status_row_for_app(const AppState *app)
{
    return screen_rows_for_app(app);
}

static void load_rom_font(void)
{
    union REGPACK regs;

    if (font8x8 != 0) {
        return;
    }

    regs.w.ax = 0x1130;
    regs.h.bh = 0x03;
    intr(0x10, &regs);
    font8x8 = (unsigned char far *)MK_FP(regs.w.es, regs.w.bp);
}

static void set_write_plane(int plane)
{
    outp(0x3c4, 0x02);
    outp(0x3c5, 1 << plane);
}

static void restore_write_planes(void)
{
    outp(0x3c4, 0x02);
    outp(0x3c5, 0x0f);
}

static void clear_graphics_screen(void)
{
    unsigned char far *video = (unsigned char far *)MK_FP(0xA000, 0x0000);
    unsigned offset;
    int plane;

    for (plane = 0; plane < 4; ++plane) {
        set_write_plane(plane);
        for (offset = 0; offset < VGA_PLANE_BYTES; ++offset) {
            video[offset] = 0x00;
        }
    }
    restore_write_planes();
}

static void set_mode_12h(void)
{
    union REGS regs;

    regs.h.ah = 0x00;
    regs.h.al = 0x12;
    int86(0x10, &regs, &regs);
    graphics_active = 1;
    last_cursor_row = -1;
    last_cursor_col = -1;
    load_rom_font();
    clear_graphics_screen();
}

static void apply_display_mode(const AppState *app)
{
    if (app->graphics_mode && !graphics_active) {
        set_mode_12h();
    } else if (!app->graphics_mode && graphics_active) {
        screen_set_mode_80x25();
    }
}

static void set_cursor_pos(int row, int col)
{
    union REGS regs;

    regs.h.ah = 0x02;
    regs.h.bh = 0x00;
    regs.h.dh = (unsigned char)(row - 1);
    regs.h.dl = (unsigned char)(col - 1);
    int86(0x10, &regs, &regs);
}

static void write_char_attr(int row, int col, char ch, int attr)
{
    unsigned offset;
    unsigned char far *video = (unsigned char far *)MK_FP(0xB800, 0x0000);

    if (row < 1 || row > SCREEN_ROWS || col < 1 || col > SCREEN_COLS) {
        return;
    }

    offset = (unsigned)(((row - 1) * SCREEN_COLS + (col - 1)) * 2);
    video[offset] = (unsigned char)ch;
    video[offset + 1] = (unsigned char)attr;
}

static void blit_text_row(int row, const unsigned short *cells)
{
    unsigned short far *video =
        (unsigned short far *)MK_FP(0xB800, (row - 1) * SCREEN_COLS * 2);
    unsigned col;

    for (col = 0; col < SCREEN_COLS; ++col) {
        video[col] = cells[col];
    }
}

static int graphics_attr(int attr)
{
    switch (attr) {
    case 0x17:
        return 0x1f;
    case 0x18:
        return 0x17;
    case 0x1f:
        return 0x1e;
    case 0x1e:
        return 0x1b;
    case 0x1b:
        return 0x1d;
    case 0x1a:
        return 0x1a;
    case 0x19:
        return 0x17;
    case 0x71:
        return 0x70;
    default:
        return attr;
    }
}

static unsigned expand_glyph_bits(unsigned char bits)
{
    unsigned out = 0;
    int bit;

    for (bit = 0; bit < 8; ++bit) {
        if (bits & (0x80 >> bit)) {
            out |= (unsigned)(0xc000 >> (bit * 2));
        }
    }

    return out;
}

static void write_graphics_styled_char_attr(int row,
                                            int col,
                                            char ch,
                                            int attr,
                                            int style,
                                            int scale_x,
                                            int scale_y)
{
    unsigned char far *video = (unsigned char far *)MK_FP(0xA000, 0x0000);
    unsigned char glyph_bits;
    unsigned char out_bits;
    unsigned glyph_mask;
    unsigned out_word;
    unsigned char fg;
    unsigned char bg;
    unsigned offset;
    int x;
    int y;
    int plane;
    int out_y;
    int font_y;
    int total_h;
    int italic_shift;

    if (font8x8 == 0) {
        load_rom_font();
    }
    if (font8x8 == 0) {
        return;
    }

    if (row < 1 || row > GRAPHICS_ROWS || col < 1 || col > GRAPHICS_COLS) {
        return;
    }
    if (scale_x < 1) {
        scale_x = 1;
    }
    if (scale_y < 1) {
        scale_y = 1;
    }
    if (scale_x > 2) {
        scale_x = 2;
    }
    if (scale_y > 2) {
        scale_y = 2;
    }
    if (col + scale_x - 1 > GRAPHICS_COLS) {
        return;
    }

    attr = graphics_attr(attr);
    fg = (unsigned char)(attr & 0x0f);
    bg = (unsigned char)((attr >> 4) & 0x0f);

    x = (col - 1) * GLYPH_W;
    y = (row - 1) * GLYPH_H;
    total_h = GLYPH_H * scale_y;
    if (y + total_h > 480) {
        total_h = 480 - y;
    }

    for (plane = 0; plane < 4; ++plane) {
        set_write_plane(plane);
        for (out_y = 0; out_y < total_h; ++out_y) {
            font_y = (out_y * 8) / total_h;
            glyph_bits = font8x8[((unsigned char)ch * 8) + font_y];
            if (style & GSTYLE_ITALIC) {
                italic_shift = (total_h - 1 - out_y) / 8;
                glyph_bits = (unsigned char)(glyph_bits >> italic_shift);
            }
            if (style & GSTYLE_BOLD) {
                glyph_bits = (unsigned char)(glyph_bits | (glyph_bits >> 1));
            }

            offset = (unsigned)((y + out_y) * VGA_BYTES_PER_ROW + (x / 8));
            if (scale_x == 1) {
                out_bits = (bg & (1 << plane)) ? 0xff : 0x00;
                if (fg & (1 << plane)) {
                    out_bits |= glyph_bits;
                } else {
                    out_bits &= (unsigned char)~glyph_bits;
                }
                video[offset] = out_bits;
            } else {
                glyph_mask = expand_glyph_bits(glyph_bits);
                out_word = (bg & (1 << plane)) ? 0xffff : 0x0000;
                if (fg & (1 << plane)) {
                    out_word |= glyph_mask;
                } else {
                    out_word &= (unsigned)~glyph_mask;
                }
                video[offset] = (unsigned char)(out_word >> 8);
                video[offset + 1] = (unsigned char)(out_word & 0xff);
            }
        }
    }
    restore_write_planes();
}

static void write_graphics_char_attr(int row, int col, char ch, int attr)
{
    write_graphics_styled_char_attr(row, col, ch, attr, 0, 1, 1);
}

static void write_cell_attr(int row, int col, char ch, int attr)
{
    if (graphics_active) {
        write_graphics_char_attr(row, col, ch, attr);
    } else {
        write_char_attr(row, col, ch, attr);
    }
}

static void fill_row(int row, int attr)
{
    int col;
    int cols = graphics_active ? GRAPHICS_COLS : SCREEN_COLS;

    for (col = 0; col < cols; ++col) {
        write_cell_attr(row, col + 1, ' ', attr);
    }
}

static void draw_padded(int row, int col, const char *text, int width, int attr)
{
    int i;
    int ended = 0;

    for (i = 0; i < width; ++i) {
        if (!ended && text[i] != '\0') {
            write_cell_attr(row, col + i, text[i], attr);
        } else {
            ended = 1;
            write_cell_attr(row, col + i, ' ', attr);
        }
    }
}

static DocPos line_start_before(const AppState *app, DocPos pos)
{
    return doc_line_start_before((Document *)&app->doc, pos);
}

static DocPos next_line_start(const AppState *app, DocPos pos)
{
    return doc_next_line((Document *)&app->doc, pos);
}

static int pos_is_selected(const AppState *app, DocPos pos)
{
    DocPos start;
    DocPos end;

    if (!app->selection_active || app->sel_anchor == app->cursor_pos) {
        return 0;
    }

    if (app->sel_anchor < app->cursor_pos) {
        start = app->sel_anchor;
        end = app->cursor_pos;
    } else {
        start = app->cursor_pos;
        end = app->sel_anchor;
    }

    return pos >= start && pos < end;
}

static void set_attr_range(unsigned char *attrs,
                           unsigned start,
                           unsigned end,
                           unsigned char attr)
{
    unsigned i;

    if (start > SCREEN_COLS) {
        return;
    }
    if (end > SCREEN_COLS) {
        end = SCREEN_COLS;
    }

    for (i = start; i < end; ++i) {
        attrs[i] = attr;
    }
}

static int line_starts_with(const char *line, unsigned len, const char *prefix)
{
    unsigned i = 0;

    while (prefix[i] != '\0') {
        if (i >= len || line[i] != prefix[i]) {
            return 0;
        }
        ++i;
    }

    return 1;
}

static int is_rule_line(const char *line, unsigned len)
{
    unsigned i;
    unsigned marks = 0;

    for (i = 0; i < len; ++i) {
        if (line[i] == '-') {
            ++marks;
        } else if (line[i] != ' ') {
            return 0;
        }
    }

    return marks >= 3;
}

static void analyze_line(const char *line, unsigned len, LineRenderInfo *info)
{
    unsigned hashes = 0;

    info->len = len;
    info->content_start = 0;
    info->heading_level = 0;
    info->list_line = 0;
    info->quote_line = 0;
    info->rule_line = 0;

    if (len == 0) {
        return;
    }

    if (is_rule_line(line, len)) {
        info->rule_line = 1;
        return;
    }

    while (hashes < len && hashes < 6 && line[hashes] == '#') {
        ++hashes;
    }
    if (hashes > 0 && hashes < len && line[hashes] == ' ') {
        info->heading_level = (int)hashes;
        info->content_start = hashes + 1;
        return;
    }

    if (line_starts_with(line, len, "- ")) {
        info->list_line = 1;
        info->content_start = 2;
        return;
    }

    if (line_starts_with(line, len, "> ")) {
        info->quote_line = 1;
        info->content_start = 2;
    }
}

static int graphics_line_height_for_info(const LineRenderInfo *info)
{
    if (info->heading_level == 1 || info->heading_level == 2) {
        return 2;
    }

    return 1;
}

static DocPos read_line(const AppState *app,
                        DocPos pos,
                        char *line,
                        unsigned *len)
{
    return doc_read_line((Document *)&app->doc, pos, line, SCREEN_COLS, len);
}

static unsigned read_line_prefix(const AppState *app,
                                 DocPos pos,
                                 char *line)
{
    unsigned len;
    unsigned i;

    len = doc_read((Document *)&app->doc, pos, line, SCREEN_COLS);
    for (i = 0; i < len; ++i) {
        if (line[i] == '\n') {
            return i;
        }
    }
    return len;
}

static int graphics_line_height_at(const AppState *app, DocPos pos)
{
    char line[SCREEN_COLS];
    unsigned len;
    LineRenderInfo info;

    read_line(app, pos, line, &len);
    analyze_line(line, len, &info);
    return graphics_line_height_for_info(&info);
}

static void scan_inline_byte(MarkdownState *state, char ch, char next)
{
    if (ch == '`') {
        state->in_code = !state->in_code;
        return;
    }

    if (!state->in_code && ch == '*' && next == '*') {
        state->in_bold = !state->in_bold;
        return;
    }

    if (!state->in_code && ch == '*') {
        state->in_italic = !state->in_italic;
    }
}

static void compute_inline_state_at(const AppState *app,
                                    DocPos target_pos,
                                    MarkdownState *state)
{
    DocPos pos;
    unsigned count;
    unsigned i;
    char ch;
    char next;

    state->in_code = 0;
    state->in_bold = 0;
    state->in_italic = 0;

    if (target_pos > DOC_PAGE_SIZE) {
        pos = target_pos - DOC_PAGE_SIZE;
        pos = line_start_before(app, pos);
    } else {
        pos = 0;
    }

    while (pos < target_pos && pos < doc_len(&app->doc)) {
        count = (unsigned)(target_pos - pos);
        if (count > sizeof(inline_scan)) {
            count = sizeof(inline_scan);
        }
        count = doc_read((Document *)&app->doc, pos, inline_scan, count);
        if (count == 0) {
            break;
        }
        if (count > 1 && pos + count < target_pos &&
            inline_scan[count - 1] == '*') {
            --count;
        }
        i = 0;
        while (i < count) {
            ch = inline_scan[i];
            if (ch == '\n') {
                ++i;
                continue;
            }
            next = '\0';
            if (i + 1 < count) {
                next = inline_scan[i + 1];
            } else if (pos + i + 1 < target_pos) {
                doc_get_byte((Document *)&app->doc, pos + i + 1, &next);
            }
            if (!state->in_code && ch == '*' && next == '*') {
                state->in_bold = !state->in_bold;
                i += 2;
                continue;
            }
            scan_inline_byte(state, ch, next);
            ++i;
        }
        pos += count;
    }
}

static void apply_inline_styles(const char *line,
                                unsigned len,
                                unsigned char *attrs,
                                MarkdownState *state)
{
    unsigned i = 0;

    while (i < len) {
        if (line[i] == '`') {
            attrs[i] = ATTR_MARKUP;
            state->in_code = !state->in_code;
            ++i;
            continue;
        }

        if (!state->in_code &&
            i + 1 < len &&
            line[i] == '*' &&
            line[i + 1] == '*') {
            attrs[i] = ATTR_MARKUP;
            attrs[i + 1] = ATTR_MARKUP;
            state->in_bold = !state->in_bold;
            i += 2;
            continue;
        }

        if (!state->in_code && line[i] == '*') {
            attrs[i] = ATTR_MARKUP;
            state->in_italic = !state->in_italic;
            ++i;
            continue;
        }

        if (state->in_code) {
            attrs[i] = ATTR_CODE;
        } else if (state->in_bold) {
            attrs[i] = ATTR_BOLD;
        } else if (state->in_italic) {
            attrs[i] = ATTR_ITALIC;
        }

        ++i;
    }
}

static void compute_markdown_attrs(const char *line,
                                   unsigned len,
                                   unsigned char *attrs,
                                   MarkdownState *state)
{
    unsigned i;
    unsigned hashes = 0;

    for (i = 0; i < SCREEN_COLS; ++i) {
        attrs[i] = ATTR_EDIT;
    }

    if (len == 0) {
        return;
    }

    if (is_rule_line(line, len)) {
        set_attr_range(attrs, 0, len, ATTR_RULE);
        return;
    }

    while (hashes < len && hashes < 6 && line[hashes] == '#') {
        ++hashes;
    }
    if (hashes > 0 && hashes < len && line[hashes] == ' ') {
        set_attr_range(attrs, 0, hashes + 1, ATTR_MARKUP);
        if (hashes == 1) {
            set_attr_range(attrs, hashes + 1, len, ATTR_HEADING1);
        } else if (hashes == 2) {
            set_attr_range(attrs, hashes + 1, len, ATTR_HEADING2);
        } else {
            set_attr_range(attrs, hashes + 1, len, ATTR_HEADING3);
        }
        apply_inline_styles(line, len, attrs, state);
        return;
    }

    if (line_starts_with(line, len, "- ")) {
        set_attr_range(attrs, 0, 2, ATTR_LIST_MARKER);
        apply_inline_styles(line, len, attrs, state);
        return;
    }

    if (line_starts_with(line, len, "> ")) {
        set_attr_range(attrs, 0, 2, ATTR_QUOTE_MARKER);
        set_attr_range(attrs, 2, len, ATTR_QUOTE_TEXT);
        apply_inline_styles(line, len, attrs, state);
        return;
    }

    apply_inline_styles(line, len, attrs, state);
}

static int cursor_row_from_view(const AppState *app)
{
    DocPos pos = app->view_top;
    int row = EDIT_TOP_ROW;
    int status_row = status_row_for_app(app);
    int i;

    if (view_cache_valid && view_cache_top == app->view_top &&
        view_cache_revision == app->doc.revision &&
        view_cache_graphics == app->graphics_mode) {
        for (i = 0; i < view_cache_count; ++i) {
            if (view_cache[i].start == app->cursor_line_start) {
                return view_cache[i].row;
            }
        }
    }

    if (app->graphics_mode) {
        DocPos next_pos;

        while (pos < app->cursor_line_start && row < status_row) {
            next_pos = next_line_start(app, pos);
            if (app->cursor_line_start < next_pos || next_pos == pos) {
                break;
            }
            row += graphics_line_height_at(app, pos);
            pos = next_pos;
        }
        return row;
    }

    while (pos < app->cursor_line_start && row < status_row) {
        DocPos next_pos = next_line_start(app, pos);
        if (app->cursor_line_start < next_pos || next_pos == pos) {
            break;
        }
        pos = next_pos;
        ++row;
    }

    return row;
}

static void draw_toolbar(void)
{
    fill_row(TOOLBAR_ROW, 0x70);
    draw_padded(TOOLBAR_ROW, 1,
                " F1 H1 | F2 H2 | F3 H3 | F4 List | Ctrl+B Bold | Ctrl+I Italic ",
                SCREEN_COLS, 0x70);
}

static const char *display_filename(const char *path)
{
    const char *name = path;

    if (path[0] == '\0') {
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

static void draw_status(const AppState *app)
{
    char status[SCREEN_COLS + 1];
    int status_row = status_row_for_app(app);

    sprintf(status,
            " %.10s%c | Ctrl+L Load | Ctrl+S Save | Esc Exit | %.16s ",
            display_filename(app->filename),
            app->dirty ? '*' : ' ', app->message);
    fill_row(status_row, 0x70);
    draw_padded(status_row, 1, status, SCREEN_COLS, 0x70);
}

static DocPos draw_text_line(const AppState *app,
                             DocPos pos,
                             DocPos next_pos,
                             int row,
                             MarkdownState *state)
{
    char line[SCREEN_COLS];
    unsigned char attrs[SCREEN_COLS];
    DocPos line_start = pos;
    unsigned len = 0;
    unsigned col;
    int attr;
    DocPos sel_start = 0;
    DocPos sel_end = 0;
    int has_selection = 0;

    len = read_line_prefix(app, pos, line);

    compute_markdown_attrs(line, len, attrs, state);

    if (app->selection_active && app->sel_anchor != app->cursor_pos) {
        if (app->sel_anchor < app->cursor_pos) {
            sel_start = app->sel_anchor;
            sel_end = app->cursor_pos;
        } else {
            sel_start = app->cursor_pos;
            sel_end = app->sel_anchor;
        }
        has_selection = 1;
    }

    for (col = 0; col < SCREEN_COLS; ++col) {
        text_row_cells[col] = (unsigned short)(' ' | (ATTR_EDIT << 8));
    }

    for (col = 0; col < len; ++col) {
        attr = has_selection && line_start + col >= sel_start &&
               line_start + col < sel_end ? ATTR_SELECTION : attrs[col];
        text_row_cells[col] =
            (unsigned short)((unsigned char)line[col] | (attr << 8));
    }
    blit_text_row(row, text_row_cells);

    return next_pos;
}

static DocPos draw_graphics_text_line(const AppState *app,
                                      DocPos pos,
                                      int row,
                                      MarkdownState *state)
{
    char line[SCREEN_COLS];
    LineRenderInfo info;
    DocPos line_start = pos;
    unsigned len;
    unsigned i;
    DocPos next_pos;
    int height;
    int draw_col;
    int attr;
    int style;
    int scale_x;
    int scale_y;

    next_pos = read_line(app, pos, line, &len);
    analyze_line(line, len, &info);
    height = graphics_line_height_for_info(&info);

    for (i = 0; i < (unsigned)height; ++i) {
        if (row + (int)i < status_row_for_app(app)) {
            fill_row(row + (int)i, ATTR_EDIT);
        }
    }

    if (info.rule_line) {
        for (draw_col = 1; draw_col <= GRAPHICS_COLS; ++draw_col) {
            write_graphics_styled_char_attr(row,
                                            draw_col,
                                            '-',
                                            ATTR_RULE,
                                            GSTYLE_BOLD,
                                            1,
                                            1);
        }
        return next_pos;
    }

    draw_col = 1;
    if (info.list_line) {
        write_graphics_styled_char_attr(row,
                                        draw_col,
                                        7,
                                        ATTR_LIST_MARKER,
                                        GSTYLE_BOLD,
                                        1,
                                        1);
        draw_col = 3;
    } else if (info.quote_line) {
        write_graphics_styled_char_attr(row,
                                        draw_col,
                                        '|',
                                        ATTR_QUOTE_MARKER,
                                        GSTYLE_BOLD,
                                        1,
                                        1);
        draw_col = 3;
    }

    i = info.content_start;
    while (i < len && draw_col <= GRAPHICS_COLS) {
        if (line[i] == '`') {
            state->in_code = !state->in_code;
            ++i;
            continue;
        }

        if (!state->in_code &&
            i + 1 < len &&
            line[i] == '*' &&
            line[i + 1] == '*') {
            state->in_bold = !state->in_bold;
            i += 2;
            continue;
        }

        if (!state->in_code && line[i] == '*') {
            state->in_italic = !state->in_italic;
            ++i;
            continue;
        }

        attr = ATTR_EDIT;
        style = 0;
        scale_x = 1;
        scale_y = 1;

        if (info.heading_level == 1) {
            attr = ATTR_HEADING1;
            style |= GSTYLE_BOLD;
            scale_x = 2;
            scale_y = 2;
        } else if (info.heading_level == 2) {
            attr = ATTR_HEADING2;
            style |= GSTYLE_BOLD;
            scale_y = 2;
        } else if (info.heading_level >= 3) {
            attr = ATTR_HEADING3;
            style |= GSTYLE_BOLD;
        } else if (info.quote_line) {
            attr = ATTR_QUOTE_TEXT;
        }

        if (state->in_code) {
            attr = ATTR_CODE;
        } else {
            if (state->in_bold) {
                style |= GSTYLE_BOLD;
                if (info.heading_level == 0) {
                    attr = ATTR_BOLD;
                }
            }
            if (state->in_italic) {
                style |= GSTYLE_ITALIC;
                if (info.heading_level == 0 && !state->in_bold) {
                    attr = ATTR_ITALIC;
                }
            }
        }

        if (pos_is_selected(app, line_start + i)) {
            attr = ATTR_SELECTION;
            style = 0;
        }

        if (draw_col + scale_x - 1 <= GRAPHICS_COLS) {
            write_graphics_styled_char_attr(row,
                                            draw_col,
                                            line[i],
                                            attr,
                                            style,
                                            scale_x,
                                            scale_y);
        }
        draw_col += scale_x;
        ++i;
    }

    return next_pos;
}

static void draw_editor(const AppState *app)
{
    DocPos pos = app->view_top;
    DocPos next_pos;
    MarkdownState state;
    int row;
    int height;
    int cache_index = 0;
    int state_found = 0;
    int status_row = status_row_for_app(app);

    state.in_code = 0;
    state.in_bold = 0;
    state.in_italic = 0;
    if (view_cache_valid &&
        view_cache_revision == app->doc.revision &&
        view_cache_graphics == app->graphics_mode) {
        for (cache_index = 0; cache_index < view_cache_count; ++cache_index) {
            if (view_cache[cache_index].start == app->view_top) {
                state = view_cache[cache_index].state;
                state_found = 1;
                break;
            }
        }
    }
    if (!state_found) {
        compute_inline_state_at(app, app->view_top, &state);
    }

    view_cache_valid = 0;
    cache_index = 0;
    row = EDIT_TOP_ROW;
    while (row < status_row && cache_index < GRAPHICS_ROWS) {
        view_cache[cache_index].start = pos;
        view_cache[cache_index].state = state;
        view_cache[cache_index].row = row;
        if (graphics_active) {
            height = graphics_line_height_at(app, pos);
            next_pos = draw_graphics_text_line(app, pos, row, &state);
            pos = next_pos;
            row += height;
        } else {
            next_pos = next_line_start(app, pos);
            pos = draw_text_line(app, pos, next_pos, row, &state);
            ++row;
            height = 1;
        }
        view_cache[cache_index].next = pos;
        view_cache[cache_index].height = height;
        ++cache_index;
    }
    view_cache_count = cache_index;
    view_cache_top = app->view_top;
    view_cache_doc_len = doc_len(&app->doc);
    view_cache_revision = app->doc.revision;
    view_cache_graphics = app->graphics_mode;
    view_cache_valid = 1;
}

static void advance_state_over_line(const AppState *app,
                                    DocPos pos,
                                    MarkdownState *state)
{
    char line[SCREEN_COLS];
    unsigned char attrs[SCREEN_COLS];
    unsigned len;

    read_line(app, pos, line, &len);
    compute_markdown_attrs(line, len, attrs, state);
}

static void draw_graphics_line_covering_row(const AppState *app, int row)
{
    DocPos pos = app->view_top;
    MarkdownState state;
    int scan_row = EDIT_TOP_ROW;
    int height;
    int status_row = status_row_for_app(app);

    compute_inline_state_at(app, app->view_top, &state);

    while (scan_row < status_row) {
        height = graphics_line_height_at(app, pos);
        if (row >= scan_row && row < scan_row + height) {
            draw_graphics_text_line(app, pos, scan_row, &state);
            return;
        }

        advance_state_over_line(app, pos, &state);
        pos = next_line_start(app, pos);
        scan_row += height;
    }
}

static void draw_editor_line_at_row(const AppState *app, int row)
{
    DocPos pos = app->view_top;
    int scan_row = EDIT_TOP_ROW;
    MarkdownState state;

    if (graphics_active) {
        draw_graphics_line_covering_row(app, row);
        return;
    }

    compute_inline_state_at(app, app->view_top, &state);

    while (scan_row < row && pos < doc_len(&app->doc)) {
        advance_state_over_line(app, pos, &state);
        pos = next_line_start(app, pos);
        ++scan_row;
    }

    draw_text_line(app, pos, next_line_start(app, pos), row, &state);
}

static int ranges_intersect(DocPos a_start,
                            DocPos a_end,
                            DocPos b_start,
                            DocPos b_end)
{
    if (a_end < a_start) {
        a_end = a_start;
    }
    if (b_end < b_start) {
        b_end = b_start;
    }

    return a_start < b_end && b_start < a_end;
}

static void draw_text_dirty_range(const AppState *app)
{
    MarkdownState state;
    int i;

    if (view_cache_revision != app->doc.revision) {
        adjust_cache_for_simple_edit(app);
    }
    if (!view_cache_valid || view_cache_top != app->view_top ||
        view_cache_revision != app->doc.revision || view_cache_graphics) {
        draw_editor(app);
        return;
    }

    for (i = 0; i < view_cache_count; ++i) {
        if (ranges_intersect(view_cache[i].start, view_cache[i].next,
                             app->dirty_start, app->dirty_end)) {
            state = view_cache[i].state;
            draw_text_line(app, view_cache[i].start, view_cache[i].next,
                           view_cache[i].row, &state);
        }
    }
}

static void draw_graphics_dirty_range(const AppState *app)
{
    DocPos pos = app->view_top;
    DocPos line_start;
    DocPos line_end;
    MarkdownState state;
    int row = EDIT_TOP_ROW;
    int height;
    int status_row = status_row_for_app(app);

    compute_inline_state_at(app, app->view_top, &state);

    while (row < status_row) {
        line_start = pos;
        line_end = next_line_start(app, pos);
        height = graphics_line_height_at(app, pos);

        if (ranges_intersect(line_start, line_end, app->dirty_start, app->dirty_end)) {
            draw_graphics_text_line(app, pos, row, &state);
        } else {
            advance_state_over_line(app, pos, &state);
        }

        pos = line_end;
        row += height;
    }
}

static int graphics_cursor_col_from_line(const AppState *app)
{
    char line[SCREEN_COLS];
    LineRenderInfo info;
    MarkdownState state;
    DocPos line_start;
    unsigned len;
    DocPos target;
    unsigned i;
    int draw_col;
    int scale_x;

    line_start = line_start_before(app, app->cursor_pos);
    read_line(app, line_start, line, &len);
    analyze_line(line, len, &info);
    compute_inline_state_at(app, line_start, &state);

    target = app->cursor_pos - line_start;
    if (target > len) {
        target = len;
    }

    draw_col = 1;
    if (info.list_line || info.quote_line) {
        draw_col = 3;
    }

    if (target <= info.content_start) {
        return draw_col;
    }

    i = info.content_start;
    while (i < target && draw_col <= GRAPHICS_COLS) {
        if (line[i] == '`') {
            state.in_code = !state.in_code;
            ++i;
            continue;
        }

        if (!state.in_code &&
            i + 1 < len &&
            line[i] == '*' &&
            line[i + 1] == '*') {
            state.in_bold = !state.in_bold;
            i += 2;
            continue;
        }

        if (!state.in_code && line[i] == '*') {
            state.in_italic = !state.in_italic;
            ++i;
            continue;
        }

        scale_x = info.heading_level == 1 ? 2 : 1;
        draw_col += scale_x;
        ++i;
    }

    if (draw_col > GRAPHICS_COLS) {
        draw_col = GRAPHICS_COLS;
    }

    return draw_col;
}

static int graphics_cursor_char_visible(const AppState *app)
{
    char line[SCREEN_COLS];
    LineRenderInfo info;
    DocPos line_start;
    unsigned len;
    DocPos target;

    line_start = line_start_before(app, app->cursor_pos);
    read_line(app, line_start, line, &len);
    analyze_line(line, len, &info);
    target = app->cursor_pos - line_start;

    if (target >= len || target < info.content_start) {
        return 0;
    }
    if (line[target] == '`' || line[target] == '*') {
        return 0;
    }

    return 1;
}

void screen_set_mode_80x25(void)
{
    union REGS regs;

    regs.h.ah = 0x00;
    regs.h.al = 0x03;
    int86(0x10, &regs, &regs);
    graphics_active = 0;
    last_cursor_row = -1;
    last_cursor_col = -1;
}

int screen_ensure_cursor_visible(AppState *app)
{
    DocPos pos;
    DocPos next;
    unsigned line_index;
    unsigned rows;
    int i;
    int top_index;
    int cursor_index;
    int status_row = status_row_for_app(app);
    DocPos old_view_top = app->view_top;

    if (app->cursor_line_start < app->view_top) {
        app->view_top = app->cursor_line_start;
        return app->view_top != old_view_top;
    }

    if (view_cache_revision != app->doc.revision) {
        adjust_cache_for_simple_edit(app);
    }

    if (view_cache_valid &&
        view_cache_revision == app->doc.revision &&
        view_cache_graphics == app->graphics_mode &&
        !app->graphics_mode) {
        top_index = find_cached_line(app->view_top);
        cursor_index = find_cached_line(app->cursor_line_start);
        rows = (unsigned)(status_row - EDIT_TOP_ROW);
        if (top_index >= 0 && cursor_index >= top_index &&
            (unsigned)(cursor_index - top_index) < rows) {
            return 0;
        }
        if (top_index >= 0 && view_cache_count > 0 &&
            app->cursor_line_start == view_cache[view_cache_count - 1].next &&
            (unsigned)(view_cache_count - top_index) < rows) {
            return 0;
        }
    }

    if (view_cache_valid && view_cache_top == app->view_top &&
        view_cache_revision == app->doc.revision &&
        view_cache_graphics == app->graphics_mode) {
        for (i = 0; i < view_cache_count; ++i) {
            if (view_cache[i].start == app->cursor_line_start) {
                return 0;
            }
        }
        if (!app->graphics_mode && view_cache_count > 1 &&
            app->cursor_line_start == view_cache[view_cache_count - 1].next) {
            app->view_top = view_cache[1].start;
            return 1;
        }
    }

    if (app->graphics_mode) {
        while (cursor_row_from_view(app) >= status_row) {
            app->view_top = next_line_start(app, app->view_top);
        }
        return app->view_top != old_view_top;
    }

    rows = (unsigned)(status_row - EDIT_TOP_ROW);
    pos = app->view_top;
    line_index = 0;
    while (pos < app->cursor_line_start) {
        visibility_ring[line_index % rows] = pos;
        next = next_line_start(app, pos);
        if (next == pos) {
            break;
        }
        pos = next;
        ++line_index;
    }
    if (line_index >= rows) {
        app->view_top =
            visibility_ring[(line_index - rows + 1) % rows];
    }

    return app->view_top != old_view_top;
}

void screen_place_cursor(const AppState *app)
{
    int row = cursor_row_from_view(app);
    int col = (int)(app->cursor_pos - app->cursor_line_start) + 1;
    char cursor_ch = ' ';
    char ch;
    int old_row;
    int status_row = status_row_for_app(app);

    if (row < EDIT_TOP_ROW) {
        row = EDIT_TOP_ROW;
    }
    if (row >= status_row) {
        row = status_row - 1;
    }
    if (col < 1) {
        col = 1;
    }
    if (col > SCREEN_COLS) {
        col = SCREEN_COLS;
    }

    if (!graphics_active) {
        set_cursor_pos(row, col);
        return;
    }

    col = graphics_cursor_col_from_line(app);

    old_row = last_cursor_row;
    if (last_cursor_row >= EDIT_TOP_ROW && last_cursor_row < status_row) {
        draw_editor_line_at_row(app, last_cursor_row);
    }

    if (old_row != row && row >= EDIT_TOP_ROW && row < status_row) {
        draw_editor_line_at_row(app, row);
    }

    if (graphics_cursor_char_visible(app) &&
        app->cursor_pos < doc_len(&app->doc) &&
        doc_get_byte((Document *)&app->doc, app->cursor_pos, &ch) &&
        ch != '\n') {
        cursor_ch = ch;
    }

    write_graphics_char_attr(row, col, cursor_ch, ATTR_SELECTION);
    last_cursor_row = row;
    last_cursor_col = col;
}

void screen_redraw(AppState *app)
{
    apply_display_mode(app);
    screen_ensure_cursor_visible(app);
    draw_toolbar();
    draw_editor(app);
    draw_status(app);
    screen_place_cursor(app);
    app->screen_dirty = 0;
    app->line_dirty = 0;
    app->status_dirty = 0;
    app->dirty_start = 0;
    app->dirty_end = 0;
}

void screen_redraw_cursor_line(AppState *app)
{
    int row;
    int status_row;

    apply_display_mode(app);
    screen_ensure_cursor_visible(app);
    row = cursor_row_from_view(app);
    status_row = status_row_for_app(app);

    if (row >= EDIT_TOP_ROW && row < status_row) {
        draw_editor_line_at_row(app, row);
    } else {
        draw_editor(app);
    }

    screen_place_cursor(app);
    app->line_dirty = 0;
    app->dirty_start = 0;
    app->dirty_end = 0;
}

void screen_redraw_dirty_range(AppState *app)
{
    apply_display_mode(app);
    screen_ensure_cursor_visible(app);

    if (app->dirty_start <= app->dirty_end) {
        if (graphics_active) {
            draw_graphics_dirty_range(app);
        } else {
            draw_text_dirty_range(app);
        }
    } else {
        draw_editor(app);
    }

    screen_place_cursor(app);
    app->line_dirty = 0;
    app->dirty_start = 0;
    app->dirty_end = 0;
}

void screen_redraw_status(AppState *app)
{
    apply_display_mode(app);
    draw_status(app);
    screen_place_cursor(app);
    app->status_dirty = 0;
}
