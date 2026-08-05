#include "screen.h"

#include <dos.h>
#include <stdio.h>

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
    fill_row(TOOLBAR_ROW, 0x1f);
    draw_padded(TOOLBAR_ROW, 1,
                " F1 Load  F2 Save | F3 H1  F4 H2  F5 H3 | Ctrl+B B  Ctrl+I I | F6 List ",
                SCREEN_COLS, 0x1f);
}

static void draw_status(const AppState *app)
{
    char status[SCREEN_COLS + 1];

    sprintf(status,
            " Esc Quit | Ctrl+B Bold  Ctrl+I Italic  Ctrl+L List | %s %c | %s ",
            app->filename, app->dirty ? '*' : ' ', app->message);
    fill_row(STATUS_ROW, 0x70);
    draw_padded(STATUS_ROW, 1, status, SCREEN_COLS, 0x70);
}

static void draw_editor(const AppState *app)
{
    unsigned pos = app->view_top;
    int row;
    int col;

    for (row = EDIT_TOP_ROW; row < STATUS_ROW; ++row) {
        fill_row(row, 0x17);

        col = 0;
        while (pos < app->text_len &&
               app->text_buf[pos] != '\n' &&
               col < SCREEN_COLS) {
            write_char_attr(row, col + 1, app->text_buf[pos],
                            pos_is_selected(app, pos) ? 0x71 : 0x17);
            ++pos;
            ++col;
        }

        while (pos < app->text_len && app->text_buf[pos] != '\n') {
            ++pos;
        }

        if (pos < app->text_len && app->text_buf[pos] == '\n') {
            ++pos;
        }
    }
}

static void draw_editor_line_at_row(const AppState *app, int row)
{
    unsigned pos = app->view_top;
    int scan_row = EDIT_TOP_ROW;
    int col;

    while (scan_row < row && pos < app->text_len) {
        while (pos < app->text_len && app->text_buf[pos] != '\n') {
            ++pos;
        }
        if (pos < app->text_len && app->text_buf[pos] == '\n') {
            ++pos;
        }
        ++scan_row;
    }

    fill_row(row, 0x17);

    col = 0;
    while (pos < app->text_len &&
           app->text_buf[pos] != '\n' &&
           col < SCREEN_COLS) {
        write_char_attr(row, col + 1, app->text_buf[pos],
                        pos_is_selected(app, pos) ? 0x71 : 0x17);
        ++pos;
        ++col;
    }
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
