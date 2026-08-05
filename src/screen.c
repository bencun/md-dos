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

typedef struct MarkdownState {
    int in_code;
    int in_bold;
    int in_italic;
} MarkdownState;

static int graphics_active = 0;
static int last_cursor_row = -1;
static int last_cursor_col = -1;
static unsigned char far *font8x8 = 0;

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

static int graphics_attr(int attr)
{
    switch (attr) {
    case 0x17:
        return 0x70;
    case 0x18:
        return 0x78;
    case 0x1f:
        return 0x71;
    case 0x1e:
        return 0x74;
    case 0x1b:
        return 0x75;
    case 0x1a:
        return 0x72;
    case 0x19:
        return 0x78;
    case 0x71:
        return 0x1f;
    default:
        return attr;
    }
}

static void write_graphics_char_attr(int row, int col, char ch, int attr)
{
    unsigned char far *video = (unsigned char far *)MK_FP(0xA000, 0x0000);
    unsigned char glyph_bits;
    unsigned char out_bits;
    unsigned char fg;
    unsigned char bg;
    unsigned offset;
    int x;
    int y;
    int plane;
    int src_y;

    if (font8x8 == 0) {
        load_rom_font();
    }
    if (font8x8 == 0) {
        return;
    }

    if (row < 1 || row > GRAPHICS_ROWS || col < 1 || col > GRAPHICS_COLS) {
        return;
    }

    attr = graphics_attr(attr);
    fg = (unsigned char)(attr & 0x0f);
    bg = (unsigned char)((attr >> 4) & 0x0f);

    x = (col - 1) * GLYPH_W;
    y = (row - 1) * GLYPH_H;

    for (plane = 0; plane < 4; ++plane) {
        set_write_plane(plane);
        for (src_y = 0; src_y < GLYPH_H; ++src_y) {
            glyph_bits = font8x8[((unsigned char)ch * 8) + ((src_y * 8) / GLYPH_H)];
            out_bits = (bg & (1 << plane)) ? 0xff : 0x00;
            if (fg & (1 << plane)) {
                out_bits |= glyph_bits;
            } else {
                out_bits &= (unsigned char)~glyph_bits;
            }
            offset = (unsigned)((y + src_y) * VGA_BYTES_PER_ROW + (x / 8));
            video[offset] = out_bits;
        }
    }
    restore_write_planes();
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

static unsigned line_start_before(const AppState *app, unsigned pos)
{
    while (pos > 0 && app->text_buf[pos - 1] != '\n') {
        --pos;
    }
    return pos;
}

static unsigned next_line_start(const AppState *app, unsigned pos)
{
    while (pos < app->text_len && app->text_buf[pos] != '\n') {
        ++pos;
    }
    if (pos < app->text_len && app->text_buf[pos] == '\n') {
        ++pos;
    }
    return pos;
}

static unsigned previous_line_start(const AppState *app, unsigned pos)
{
    unsigned start = line_start_before(app, pos);

    if (start == 0) {
        return 0;
    }

    return line_start_before(app, start - 1);
}

static unsigned line_col(const AppState *app, unsigned pos)
{
    return pos - line_start_before(app, pos);
}

static int pos_is_selected(const AppState *app, unsigned pos)
{
    unsigned start;
    unsigned end;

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
                                    unsigned target_pos,
                                    MarkdownState *state)
{
    unsigned pos = 0;

    state->in_code = 0;
    state->in_bold = 0;
    state->in_italic = 0;

    while (pos < target_pos && pos < app->text_len) {
        if (app->text_buf[pos] == '\n') {
            ++pos;
            continue;
        }

        if (!state->in_code &&
            pos + 1 < target_pos &&
            app->text_buf[pos] == '*' &&
            app->text_buf[pos + 1] == '*') {
            state->in_bold = !state->in_bold;
            pos += 2;
            continue;
        }

        scan_inline_byte(state,
                         app->text_buf[pos],
                         pos + 1 < target_pos ? app->text_buf[pos + 1] : '\0');
        ++pos;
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
    unsigned pos = app->view_top;
    int row = EDIT_TOP_ROW;
    int status_row = status_row_for_app(app);

    while (pos < app->cursor_pos && row < status_row) {
        if (app->text_buf[pos] == '\n') {
            ++row;
        }
        ++pos;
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

static void draw_status(const AppState *app)
{
    char status[SCREEN_COLS + 1];
    int status_row = status_row_for_app(app);

    sprintf(status,
            " %.10s%c | Ctrl+L Load | Ctrl+S Save | Ctrl+M Mode | Esc Exit | %.10s ",
            app->filename, app->dirty ? '*' : ' ', app->message);
    fill_row(status_row, 0x70);
    draw_padded(status_row, 1, status, SCREEN_COLS, 0x70);
}

static unsigned draw_text_line(const AppState *app,
                               unsigned pos,
                               int row,
                               MarkdownState *state)
{
    char line[SCREEN_COLS];
    unsigned char attrs[SCREEN_COLS];
    unsigned line_start = pos;
    unsigned len = 0;
    unsigned col;
    int attr;

    while (pos < app->text_len &&
           app->text_buf[pos] != '\n' &&
           len < SCREEN_COLS) {
        line[len] = app->text_buf[pos];
        ++pos;
        ++len;
    }

    compute_markdown_attrs(line, len, attrs, state);
    fill_row(row, ATTR_EDIT);

    for (col = 0; col < len; ++col) {
        attr = pos_is_selected(app, line_start + col) ? ATTR_SELECTION : attrs[col];
        write_cell_attr(row, col + 1, line[col], attr);
    }

    while (pos < app->text_len && app->text_buf[pos] != '\n') {
        ++pos;
    }

    if (pos < app->text_len && app->text_buf[pos] == '\n') {
        ++pos;
    }

    return pos;
}

static void draw_editor(const AppState *app)
{
    unsigned pos = app->view_top;
    MarkdownState state;
    int row;
    int status_row = status_row_for_app(app);

    compute_inline_state_at(app, app->view_top, &state);
    for (row = EDIT_TOP_ROW; row < status_row; ++row) {
        pos = draw_text_line(app, pos, row, &state);
    }
}

static void draw_editor_line_at_row(const AppState *app, int row)
{
    unsigned pos = app->view_top;
    int scan_row = EDIT_TOP_ROW;
    MarkdownState state;

    compute_inline_state_at(app, app->view_top, &state);

    while (scan_row < row && pos < app->text_len) {
        while (pos < app->text_len && app->text_buf[pos] != '\n') {
            if (!state.in_code &&
                pos + 1 < app->text_len &&
                app->text_buf[pos] == '*' &&
                app->text_buf[pos + 1] == '*') {
                state.in_bold = !state.in_bold;
                pos += 2;
                continue;
            }
            scan_inline_byte(&state,
                             app->text_buf[pos],
                             pos + 1 < app->text_len ? app->text_buf[pos + 1] : '\0');
            ++pos;
        }
        if (pos < app->text_len && app->text_buf[pos] == '\n') {
            ++pos;
        }
        ++scan_row;
    }

    draw_text_line(app, pos, row, &state);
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
    int row;
    int status_row = status_row_for_app(app);
    unsigned old_view_top = app->view_top;

    while (app->cursor_pos < app->view_top) {
        app->view_top = previous_line_start(app, app->view_top);
    }

    row = cursor_row_from_view(app);
    while (row >= status_row) {
        app->view_top = next_line_start(app, app->view_top);
        row = cursor_row_from_view(app);
    }

    return app->view_top != old_view_top;
}

void screen_place_cursor(const AppState *app)
{
    int row = cursor_row_from_view(app);
    int col = (int)line_col(app, app->cursor_pos) + 1;
    char cursor_ch = ' ';
    unsigned line_start;
    unsigned pos;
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

    old_row = last_cursor_row;
    if (last_cursor_row >= EDIT_TOP_ROW && last_cursor_row < status_row) {
        draw_editor_line_at_row(app, last_cursor_row);
    }

    if (old_row != row && row >= EDIT_TOP_ROW && row < status_row) {
        draw_editor_line_at_row(app, row);
    }

    line_start = line_start_before(app, app->cursor_pos);
    pos = line_start + (unsigned)(col - 1);
    if (pos < app->text_len && app->text_buf[pos] != '\n') {
        cursor_ch = app->text_buf[pos];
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
}

void screen_redraw_status(AppState *app)
{
    apply_display_mode(app);
    draw_status(app);
    screen_place_cursor(app);
    app->status_dirty = 0;
}
