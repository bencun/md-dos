#include "editor.h"

#include "fileio.h"

#include <conio.h>
#include <dos.h>
#include <string.h>

#define SHIFT_MASK 0x03
#define GRAPHICS_ROWS_FOR_PAGE 40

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

static unsigned line_col(const AppState *app, unsigned pos)
{
    return pos - line_start_before(app, pos);
}

static int shift_is_down(void)
{
    union REGS regs;

    regs.h.ah = 0x02;
    int86(0x16, &regs, &regs);
    return (regs.h.al & SHIFT_MASK) != 0;
}

static int has_selection(const AppState *app)
{
    return app->selection_active && app->sel_anchor != app->cursor_pos;
}

static unsigned selection_start(const AppState *app)
{
    return app->sel_anchor < app->cursor_pos ? app->sel_anchor : app->cursor_pos;
}

static unsigned selection_end(const AppState *app)
{
    return app->sel_anchor > app->cursor_pos ? app->sel_anchor : app->cursor_pos;
}

static void mark_content_dirty(AppState *app, int full_redraw)
{
    if (!app->dirty) {
        app->status_dirty = 1;
    }
    app->dirty = 1;
    if (full_redraw) {
        app->screen_dirty = 1;
    } else {
        app->line_dirty = 1;
    }
}

static void mark_range_dirty(AppState *app, unsigned start, unsigned end)
{
    if (start > end) {
        unsigned tmp = start;
        start = end;
        end = tmp;
    }

    app->dirty_start = line_start_before(app, start);
    app->dirty_end = next_line_start(app, end);
    app->line_dirty = 1;
}

static void mark_selection_motion_dirty(AppState *app, unsigned old_pos)
{
    if (app->selection_active) {
        mark_range_dirty(app, old_pos, app->cursor_pos);
    }
}

static int is_inline_marker_char(char ch)
{
    return ch == '*' || ch == '`';
}

static void clear_selection(AppState *app)
{
    if (app->selection_active) {
        mark_range_dirty(app, app->sel_anchor, app->cursor_pos);
        app->selection_active = 0;
    }
}

static void update_selection_after_move(AppState *app, int selecting)
{
    if (selecting) {
        if (!app->selection_active) {
            app->sel_anchor = app->cursor_pos;
            app->selection_active = 1;
        }
    } else {
        clear_selection(app);
    }
}

static void delete_range(AppState *app, unsigned start, unsigned end, int full_redraw)
{
    if (start >= end || end > app->text_len) {
        return;
    }

    memmove(&app->text_buf[start],
            &app->text_buf[end],
            app->text_len - end);
    app->text_len -= end - start;
    app->cursor_pos = start;
    app->text_buf[app->text_len] = '\0';
    app->selection_active = 0;
    mark_content_dirty(app, full_redraw);
    if (!full_redraw) {
        mark_range_dirty(app, start, end);
    }
}

static void insert_bytes(AppState *app, unsigned pos, const char *text, unsigned len)
{
    if (len == 0 || app->text_len + len >= TEXT_CAP) {
        return;
    }

    memmove(&app->text_buf[pos + len],
            &app->text_buf[pos],
            app->text_len - pos);
    memcpy(&app->text_buf[pos], text, len);
    app->text_len += len;
    app->text_buf[app->text_len] = '\0';
}

static void delete_bytes(AppState *app, unsigned pos, unsigned len)
{
    if (len == 0 || pos + len > app->text_len) {
        return;
    }

    memmove(&app->text_buf[pos],
            &app->text_buf[pos + len],
            app->text_len - pos - len);
    app->text_len -= len;
    app->text_buf[app->text_len] = '\0';
}

static void insert_markup_pair(AppState *app, const char *left, const char *right);

static int bytes_equal(const char *a, const char *b, unsigned len)
{
    return memcmp(a, b, len) == 0;
}

static void toggle_inline_marker(AppState *app, const char *marker)
{
    unsigned marker_len = strlen(marker);
    unsigned start;
    unsigned end;

    if (!has_selection(app)) {
        insert_markup_pair(app, marker, marker);
        return;
    }

    start = selection_start(app);
    end = selection_end(app);

    if (start >= marker_len &&
        end + marker_len <= app->text_len &&
        bytes_equal(&app->text_buf[start - marker_len], marker, marker_len) &&
        bytes_equal(&app->text_buf[end], marker, marker_len)) {
        delete_bytes(app, end, marker_len);
        delete_bytes(app, start - marker_len, marker_len);
        app->sel_anchor = start - marker_len;
        app->cursor_pos = end - marker_len;
    } else {
        if (app->text_len + (marker_len * 2) >= TEXT_CAP) {
            return;
        }
        insert_bytes(app, end, marker, marker_len);
        insert_bytes(app, start, marker, marker_len);
        app->sel_anchor = start + marker_len;
        app->cursor_pos = end + marker_len;
    }

    app->selection_active = 1;
    mark_content_dirty(app, 0);
    mark_range_dirty(app, start >= marker_len ? start - marker_len : start,
                     end + marker_len);
}

static unsigned heading_marker_len(const AppState *app,
                                   unsigned pos,
                                   unsigned *level)
{
    unsigned count = 0;

    while (pos + count < app->text_len &&
           app->text_buf[pos + count] == '#' &&
           count < 6) {
        ++count;
    }

    if (count > 0 &&
        pos + count < app->text_len &&
        app->text_buf[pos + count] == ' ') {
        *level = count;
        return count + 1;
    }

    *level = 0;
    return 0;
}

static unsigned selected_line_range_start(const AppState *app)
{
    if (has_selection(app)) {
        return line_start_before(app, selection_start(app));
    }
    return line_start_before(app, app->cursor_pos);
}

static unsigned selected_line_range_end(const AppState *app)
{
    unsigned end;

    if (has_selection(app)) {
        end = selection_end(app);
        if (end > 0 && app->text_buf[end - 1] == '\n') {
            --end;
        }
        return next_line_start(app, end);
    }

    return next_line_start(app, app->cursor_pos);
}

static void toggle_heading(AppState *app, unsigned target_level)
{
    unsigned start = selected_line_range_start(app);
    unsigned end = selected_line_range_end(app);
    unsigned pos = start;
    unsigned level;
    unsigned marker_len;
    unsigned target_len;
    char marker[5];
    int remove_only = 0;

    marker_len = heading_marker_len(app, start, &level);
    if (marker_len != 0 && level == target_level) {
        remove_only = 1;
    }

    marker[0] = '#';
    marker[1] = '#';
    marker[2] = '#';
    marker[target_level] = ' ';
    marker[target_level + 1] = '\0';
    target_len = target_level + 1;

    while (pos < end && pos < app->text_len) {
        marker_len = heading_marker_len(app, pos, &level);
        if (marker_len != 0) {
            delete_bytes(app, pos, marker_len);
            end -= marker_len;
        }
        if (!remove_only) {
            if (app->text_len + target_len >= TEXT_CAP) {
                break;
            }
            insert_bytes(app, pos, marker, target_len);
            pos += target_len;
            end += target_len;
        }
        pos = next_line_start(app, pos);
    }

    app->cursor_pos = start;
    app->selection_active = 0;
    mark_content_dirty(app, 0);
    mark_range_dirty(app, start, end);
}

static int line_has_list_marker(const AppState *app, unsigned pos)
{
    return pos + 1 < app->text_len &&
           app->text_buf[pos] == '-' &&
           app->text_buf[pos + 1] == ' ';
}

static void toggle_list(AppState *app)
{
    unsigned start = selected_line_range_start(app);
    unsigned end = selected_line_range_end(app);
    unsigned pos = start;
    int remove_only = line_has_list_marker(app, start);

    while (pos < end && pos < app->text_len) {
        if (line_has_list_marker(app, pos)) {
            delete_bytes(app, pos, 2);
            end -= 2;
        } else if (!remove_only) {
            if (app->text_len + 2 >= TEXT_CAP) {
                break;
            }
            insert_bytes(app, pos, "- ", 2);
            pos += 2;
            end += 2;
        }
        pos = next_line_start(app, pos);
    }

    app->cursor_pos = start;
    app->selection_active = 0;
    mark_content_dirty(app, 0);
    mark_range_dirty(app, start, end);
}

static unsigned move_to_col(const AppState *app,
                            unsigned line_start,
                            unsigned wanted_col)
{
    unsigned pos = line_start;
    unsigned col = 0;

    while (pos < app->text_len &&
           app->text_buf[pos] != '\n' &&
           col < wanted_col) {
        ++pos;
        ++col;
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

static void insert_char(AppState *app, char ch, int full_redraw)
{
    unsigned dirty_at = app->cursor_pos;

    if (has_selection(app)) {
        dirty_at = selection_start(app);
        full_redraw = full_redraw ||
                      line_start_before(app, selection_start(app)) !=
                          line_start_before(app, selection_end(app));
        delete_range(app, selection_start(app), selection_end(app), full_redraw);
    }

    if (app->text_len >= TEXT_CAP - 1) {
        return;
    }

    memmove(&app->text_buf[app->cursor_pos + 1],
            &app->text_buf[app->cursor_pos],
            app->text_len - app->cursor_pos);
    app->text_buf[app->cursor_pos] = ch;
    ++app->text_len;
    ++app->cursor_pos;
    app->text_buf[app->text_len] = '\0';
    if (is_inline_marker_char(ch)) {
        full_redraw = 1;
    }
    mark_content_dirty(app, full_redraw);
    if (!full_redraw) {
        mark_range_dirty(app, dirty_at, app->cursor_pos);
    }
}

static void backspace_char(AppState *app)
{
    int full_redraw;

    if (has_selection(app)) {
        delete_range(app, selection_start(app),
                     selection_end(app),
                     line_start_before(app, selection_start(app)) !=
                         line_start_before(app, selection_end(app)));
        return;
    }

    if (app->cursor_pos == 0) {
        return;
    }

    full_redraw = app->text_buf[app->cursor_pos - 1] == '\n' ||
                  is_inline_marker_char(app->text_buf[app->cursor_pos - 1]);
    app->dirty_start = line_start_before(app, app->cursor_pos - 1);
    app->dirty_end = next_line_start(app, app->cursor_pos);
    memmove(&app->text_buf[app->cursor_pos - 1],
            &app->text_buf[app->cursor_pos],
            app->text_len - app->cursor_pos);
    --app->cursor_pos;
    --app->text_len;
    app->text_buf[app->text_len] = '\0';
    mark_content_dirty(app, full_redraw);
    if (!full_redraw) {
        app->line_dirty = 1;
    }
}

static void delete_char(AppState *app)
{
    int full_redraw;

    if (has_selection(app)) {
        delete_range(app, selection_start(app),
                     selection_end(app),
                     line_start_before(app, selection_start(app)) !=
                         line_start_before(app, selection_end(app)));
        return;
    }

    if (app->cursor_pos >= app->text_len) {
        return;
    }

    full_redraw = app->text_buf[app->cursor_pos] == '\n' ||
                  is_inline_marker_char(app->text_buf[app->cursor_pos]);
    app->dirty_start = line_start_before(app, app->cursor_pos);
    app->dirty_end = next_line_start(app, app->cursor_pos);
    memmove(&app->text_buf[app->cursor_pos],
            &app->text_buf[app->cursor_pos + 1],
            app->text_len - app->cursor_pos - 1);
    --app->text_len;
    app->text_buf[app->text_len] = '\0';
    mark_content_dirty(app, full_redraw);
    if (!full_redraw) {
        app->line_dirty = 1;
    }
}

static void insert_markup_pair(AppState *app, const char *left, const char *right)
{
    unsigned left_len = strlen(left);
    unsigned right_len = strlen(right);
    unsigned start = app->cursor_pos;

    if (app->text_len + left_len + right_len >= TEXT_CAP) {
        return;
    }

    insert_bytes(app, start, left, left_len);
    insert_bytes(app, start + left_len, right, right_len);
    app->cursor_pos = start + left_len;
    mark_content_dirty(app, 0);
    mark_range_dirty(app, start, start + left_len + right_len);
}

static void move_left(AppState *app, int selecting)
{
    unsigned old_pos = app->cursor_pos;

    update_selection_after_move(app, selecting);
    if (app->cursor_pos > 0) {
        --app->cursor_pos;
    }
    mark_selection_motion_dirty(app, old_pos);
}

static void move_right(AppState *app, int selecting)
{
    unsigned old_pos = app->cursor_pos;

    update_selection_after_move(app, selecting);
    if (app->cursor_pos < app->text_len) {
        ++app->cursor_pos;
    }
    mark_selection_motion_dirty(app, old_pos);
}

static void move_up(AppState *app, int selecting)
{
    unsigned old_pos = app->cursor_pos;
    unsigned col = line_col(app, app->cursor_pos);
    unsigned prev = previous_line_start(app, app->cursor_pos);

    update_selection_after_move(app, selecting);
    if (prev != line_start_before(app, app->cursor_pos)) {
        app->cursor_pos = move_to_col(app, prev, col);
    }
    mark_selection_motion_dirty(app, old_pos);
}

static void move_down(AppState *app, int selecting)
{
    unsigned old_pos = app->cursor_pos;
    unsigned col = line_col(app, app->cursor_pos);
    unsigned next = next_line_start(app, app->cursor_pos);

    update_selection_after_move(app, selecting);
    if (next != app->cursor_pos && next < app->text_len) {
        app->cursor_pos = move_to_col(app, next, col);
    }
    mark_selection_motion_dirty(app, old_pos);
}

static unsigned page_step(const AppState *app)
{
    unsigned rows;

    rows = app->graphics_mode ? GRAPHICS_ROWS_FOR_PAGE : SCREEN_ROWS;
    rows -= EDIT_TOP_ROW;
    rows = (rows * 4) / 5;
    if (rows < 1) {
        rows = 1;
    }

    return rows;
}

static void move_page_up(AppState *app, int selecting)
{
    unsigned col = line_col(app, app->cursor_pos);
    unsigned count = page_step(app);
    unsigned prev;

    update_selection_after_move(app, selecting);

    while (count > 0) {
        prev = previous_line_start(app, app->view_top);
        if (prev == app->view_top) {
            break;
        }
        app->view_top = prev;
        --count;
    }

    count = page_step(app);
    while (count > 0) {
        prev = previous_line_start(app, app->cursor_pos);
        if (prev == line_start_before(app, app->cursor_pos)) {
            break;
        }
        app->cursor_pos = move_to_col(app, prev, col);
        --count;
    }

    app->screen_dirty = 1;
}

static void move_page_down(AppState *app, int selecting)
{
    unsigned col = line_col(app, app->cursor_pos);
    unsigned count = page_step(app);
    unsigned next;

    update_selection_after_move(app, selecting);

    while (count > 0) {
        next = next_line_start(app, app->view_top);
        if (next == app->view_top || next >= app->text_len) {
            break;
        }
        app->view_top = next;
        --count;
    }

    count = page_step(app);
    while (count > 0) {
        next = next_line_start(app, app->cursor_pos);
        if (next == app->cursor_pos || next >= app->text_len) {
            break;
        }
        app->cursor_pos = move_to_col(app, next, col);
        --count;
    }

    app->screen_dirty = 1;
}

static void handle_extended_key(AppState *app, int key)
{
    int selecting = shift_is_down();
    unsigned old_pos;

    switch (key) {
    case 72:
        move_up(app, selecting);
        break;
    case 80:
        move_down(app, selecting);
        break;
    case 75:
        move_left(app, selecting);
        break;
    case 77:
        move_right(app, selecting);
        break;
    case 71:
        old_pos = app->cursor_pos;
        update_selection_after_move(app, selecting);
        app->cursor_pos = line_start_before(app, app->cursor_pos);
        mark_selection_motion_dirty(app, old_pos);
        break;
    case 79:
        old_pos = app->cursor_pos;
        update_selection_after_move(app, selecting);
        app->cursor_pos = next_line_start(app, app->cursor_pos);
        if (app->cursor_pos > 0 && app->text_buf[app->cursor_pos - 1] == '\n') {
            --app->cursor_pos;
        }
        mark_selection_motion_dirty(app, old_pos);
        break;
    case 73:
        move_page_up(app, selecting);
        break;
    case 81:
        move_page_down(app, selecting);
        break;
    case 83:
        delete_char(app);
        break;
    case 59:
        toggle_heading(app, 1);
        break;
    case 60:
        toggle_heading(app, 2);
        break;
    case 61:
        toggle_heading(app, 3);
        break;
    case 62:
        toggle_list(app);
        break;
    default:
        break;
    }
}

void editor_init(AppState *app)
{
    strcpy(app->filename, "TEST.MD");
    strcpy(app->message, "Ready");
    strcpy(app->text_buf,
           "# Welcome to MD-DOS\n\n"
           "Start typing Markdown here.\n\n"
           "Ctrl+L loads TEST.MD. Ctrl+S saves TEST.MD.\n");
    app->text_len = strlen(app->text_buf);
    app->cursor_pos = app->text_len;
    app->sel_anchor = app->cursor_pos;
    app->view_top = 0;
    app->dirty_start = 0;
    app->dirty_end = 0;
    app->running = 1;
    app->dirty = 0;
    app->screen_dirty = 1;
    app->line_dirty = 0;
    app->status_dirty = 0;
    app->selection_active = 0;
    app->graphics_mode = 0;
}

void editor_handle_key(AppState *app, int key)
{
    if (key == 0) {
        handle_extended_key(app, getch());
        return;
    }

    switch (key) {
    case 27:
        app->running = 0;
        break;
    case 8:
        backspace_char(app);
        break;
    case 13:
        insert_char(app, '\n', 1);
        break;
    case 2:
        toggle_inline_marker(app, "**");
        break;
    case 9:
        toggle_inline_marker(app, "*");
        break;
    case 12:
        file_load(app);
        break;
    case 19:
        file_save(app);
        break;
    default:
        if (key >= 32 && key <= 126) {
            insert_char(app, (char)key, 0);
        }
        break;
    }
}

void editor_handle_input(AppState *app, int ascii, int scan)
{
    if (ascii == 0) {
        handle_extended_key(app, scan);
        return;
    }

    if (ascii == 13 && scan == 0x32) {
        app->graphics_mode = !app->graphics_mode;
        app->screen_dirty = 1;
        return;
    }

    editor_handle_key(app, ascii);
}
