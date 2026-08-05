#include "screen.h"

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

typedef struct MarkdownState {
    int in_code;
    int in_bold;
    int in_italic;
} MarkdownState;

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

static void fill_row(int row, int attr)
{
    int col;

    for (col = 0; col < SCREEN_COLS; ++col) {
        write_char_attr(row, col + 1, ' ', attr);
    }
}

static void draw_padded(int row, int col, const char *text, int width, int attr)
{
    int i;
    int ended = 0;

    for (i = 0; i < width; ++i) {
        if (!ended && text[i] != '\0') {
            write_char_attr(row, col + i, text[i], attr);
        } else {
            ended = 1;
            write_char_attr(row, col + i, ' ', attr);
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

    while (pos < app->cursor_pos && row < STATUS_ROW) {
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

    sprintf(status,
            " %.12s%c | Ctrl+L Load | Ctrl+S Save | Esc Exit | %.20s ",
            app->filename, app->dirty ? '*' : ' ', app->message);
    fill_row(STATUS_ROW, 0x70);
    draw_padded(STATUS_ROW, 1, status, SCREEN_COLS, 0x70);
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
        write_char_attr(row, col + 1, line[col], attr);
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

    compute_inline_state_at(app, app->view_top, &state);
    for (row = EDIT_TOP_ROW; row < STATUS_ROW; ++row) {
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
}

int screen_ensure_cursor_visible(AppState *app)
{
    int row;
    unsigned old_view_top = app->view_top;

    while (app->cursor_pos < app->view_top) {
        app->view_top = previous_line_start(app, app->view_top);
    }

    row = cursor_row_from_view(app);
    while (row >= STATUS_ROW) {
        app->view_top = next_line_start(app, app->view_top);
        row = cursor_row_from_view(app);
    }

    return app->view_top != old_view_top;
}

void screen_place_cursor(const AppState *app)
{
    int row = cursor_row_from_view(app);
    int col = (int)line_col(app, app->cursor_pos) + 1;

    if (row < EDIT_TOP_ROW) {
        row = EDIT_TOP_ROW;
    }
    if (row >= STATUS_ROW) {
        row = STATUS_ROW - 1;
    }
    if (col < 1) {
        col = 1;
    }
    if (col > SCREEN_COLS) {
        col = SCREEN_COLS;
    }

    set_cursor_pos(row, col);
}

void screen_redraw(AppState *app)
{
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

    screen_ensure_cursor_visible(app);
    row = cursor_row_from_view(app);

    if (row >= EDIT_TOP_ROW && row < STATUS_ROW) {
        draw_editor_line_at_row(app, row);
    } else {
        draw_editor(app);
    }

    screen_place_cursor(app);
    app->line_dirty = 0;
}

void screen_redraw_status(AppState *app)
{
    draw_status(app);
    screen_place_cursor(app);
    app->status_dirty = 0;
}
