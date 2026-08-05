#include "editor.h"

#include "fileio.h"
#include "help.h"
#include "screen.h"

#include <conio.h>
#include <dos.h>
#include <string.h>

#define SHIFT_MASK 0x03
#define CTRL_MASK 0x04
#define GRAPHICS_ROWS_FOR_PAGE 40

static DocPos doc_length(AppState *app)
{
    return doc_len(&app->doc);
}

static DocPos line_start_before(AppState *app, DocPos pos)
{
    return doc_line_start_before(&app->doc, pos);
}

static DocPos next_line_start(AppState *app, DocPos pos)
{
    return doc_next_line(&app->doc, pos);
}

static DocPos line_col(AppState *app, DocPos pos)
{
    if (pos == app->cursor_pos) {
        return pos - app->cursor_line_start;
    }
    return pos - line_start_before(app, pos);
}

static void set_cursor_line(AppState *app, DocPos start, DocPos next)
{
    app->cursor_line_start = start;
    app->cursor_line_next = next;
}

static void find_cursor_line(AppState *app)
{
    DocPos start = line_start_before(app, app->cursor_pos);

    set_cursor_line(app, start, next_line_start(app, start));
}

static unsigned keyboard_flags(void)
{
    union REGS regs;

    regs.h.ah = 0x02;
    int86(0x16, &regs, &regs);
    return regs.h.al;
}

static int has_selection(const AppState *app)
{
    return app->selection_active && app->sel_anchor != app->cursor_pos;
}

static DocPos selection_start(const AppState *app)
{
    return app->sel_anchor < app->cursor_pos ? app->sel_anchor : app->cursor_pos;
}

static DocPos selection_end(const AppState *app)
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

static void mark_range_dirty(AppState *app, DocPos start, DocPos end)
{
    if (start > end) {
        DocPos tmp = start;
        start = end;
        end = tmp;
    }

    app->dirty_start = line_start_before(app, start);
    app->dirty_end = next_line_start(app, end);
    app->line_dirty = 1;
}

static void mark_selection_motion_dirty(AppState *app,
                                        DocPos old_line_start,
                                        DocPos old_line_next)
{
    if (app->selection_active) {
        app->dirty_start = old_line_start;
        app->dirty_end = old_line_next;
        if (app->cursor_line_start < app->dirty_start) {
            app->dirty_start = app->cursor_line_start;
        }
        if (app->cursor_line_next > app->dirty_end) {
            app->dirty_end = app->cursor_line_next;
        }
        app->line_dirty = 1;
    }
}

static int edit_changes_markdown_state(char ch, DocPos column)
{
    if (ch == '*' || ch == '`' || ch == '\\') {
        return 1;
    }
    if (column >= 16) {
        return 0;
    }
    return ch == '#' || ch == '>' || ch == '-' || ch == '+' ||
           ch == '~' || ch == '.' || ch == ')' || ch == ' ' ||
           ch == '\t' || (ch >= '0' && ch <= '9');
}

static int byte_at(AppState *app, DocPos pos, char *ch)
{
    return doc_get_byte(&app->doc, pos, ch);
}

static int is_word_byte(char ch)
{
    unsigned char value = (unsigned char)ch;

    return (value >= 'A' && value <= 'Z') ||
           (value >= 'a' && value <= 'z') ||
           (value >= '0' && value <= '9') ||
           value == '_' || value >= 0x80;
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

static void delete_range(AppState *app, DocPos start, DocPos end, int full_redraw)
{
    if (start >= end || end > doc_length(app)) {
        return;
    }

    if (!doc_delete(&app->doc, start, end - start)) {
        strcpy(app->message, "Delete failed");
        app->status_dirty = 1;
        return;
    }
    app->cursor_pos = start;
    find_cursor_line(app);
    app->selection_active = 0;
    mark_content_dirty(app, full_redraw);
    if (!full_redraw) {
        mark_range_dirty(app, start, end);
    }
}

static int insert_bytes(AppState *app, DocPos pos, const char *text, unsigned len)
{
    if (len == 0) {
        return 1;
    }
    if (!doc_insert(&app->doc, pos, text, len)) {
        strcpy(app->message, "Insert failed");
        app->status_dirty = 1;
        return 0;
    }
    return 1;
}

static int delete_bytes(AppState *app, DocPos pos, unsigned len)
{
    if (len == 0) {
        return 1;
    }
    if (!doc_delete(&app->doc, pos, len)) {
        strcpy(app->message, "Delete failed");
        app->status_dirty = 1;
        return 0;
    }
    return 1;
}

static void insert_markup_pair(AppState *app, const char *left, const char *right);

static int bytes_equal(AppState *app, DocPos pos, const char *text, unsigned len)
{
    return doc_bytes_equal(&app->doc, pos, text, len);
}

static void toggle_inline_marker(AppState *app, const char *marker)
{
    unsigned marker_len = strlen(marker);
    DocPos start;
    DocPos end;

    if (!has_selection(app)) {
        insert_markup_pair(app, marker, marker);
        return;
    }

    start = selection_start(app);
    end = selection_end(app);

    if (start >= marker_len &&
        end + marker_len <= doc_length(app) &&
        bytes_equal(app, start - marker_len, marker, marker_len) &&
        bytes_equal(app, end, marker, marker_len)) {
        if (!delete_bytes(app, end, marker_len)) {
            return;
        }
        if (!delete_bytes(app, start - marker_len, marker_len)) {
            return;
        }
        app->sel_anchor = start - marker_len;
        app->cursor_pos = end - marker_len;
    } else {
        if (!insert_bytes(app, end, marker, marker_len)) {
            return;
        }
        if (!insert_bytes(app, start, marker, marker_len)) {
            return;
        }
        app->sel_anchor = start + marker_len;
        app->cursor_pos = end + marker_len;
    }

    app->selection_active = 1;
    find_cursor_line(app);
    mark_content_dirty(app, 1);
    mark_range_dirty(app, start >= marker_len ? start - marker_len : start,
                     end + marker_len);
}

static unsigned heading_marker_len(AppState *app, DocPos pos, unsigned *level)
{
    unsigned count = 0;
    char ch;

    while (pos + count < doc_length(app) &&
           byte_at(app, pos + count, &ch) &&
           ch == '#' &&
           count < 6) {
        ++count;
    }

    if (count > 0 &&
        pos + count < doc_length(app) &&
        byte_at(app, pos + count, &ch) &&
        ch == ' ') {
        *level = count;
        return count + 1;
    }

    *level = 0;
    return 0;
}

static DocPos selected_line_range_start(AppState *app)
{
    if (has_selection(app)) {
        return line_start_before(app, selection_start(app));
    }
    return line_start_before(app, app->cursor_pos);
}

static DocPos selected_line_range_end(AppState *app)
{
    DocPos end;
    char ch;

    if (has_selection(app)) {
        end = selection_end(app);
        if (end > 0 && byte_at(app, end - 1, &ch) && ch == '\n') {
            --end;
        }
        return next_line_start(app, end);
    }

    return next_line_start(app, app->cursor_pos);
}

static int line_is_empty(AppState *app, DocPos pos)
{
    char ch;

    return pos >= doc_length(app) ||
           (byte_at(app, pos, &ch) && ch == '\n');
}

static void toggle_heading(AppState *app, unsigned target_level)
{
    DocPos start = selected_line_range_start(app);
    DocPos end = selected_line_range_end(app);
    DocPos pos = start;
    unsigned level;
    unsigned marker_len;
    unsigned target_len;
    char marker[5];
    int remove_only = 0;
    int empty_current = !has_selection(app) && line_is_empty(app, start);
    int process_terminal_empty = empty_current && start == doc_length(app);
    int inserted_on_empty = 0;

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

    while ((pos < end && pos < doc_length(app)) || process_terminal_empty) {
        process_terminal_empty = 0;
        marker_len = heading_marker_len(app, pos, &level);
        if (marker_len != 0) {
            if (!delete_bytes(app, pos, marker_len)) {
                break;
            }
            end -= marker_len;
        }
        if (!remove_only) {
            if (!insert_bytes(app, pos, marker, target_len)) {
                break;
            }
            if (empty_current && pos == start) {
                inserted_on_empty = 1;
            }
            pos += target_len;
            end += target_len;
        }
        pos = next_line_start(app, pos);
    }

    app->cursor_pos = inserted_on_empty ? start + target_len : start;
    find_cursor_line(app);
    app->selection_active = 0;
    mark_content_dirty(app, 1);
    mark_range_dirty(app, start, end);
}

static int line_has_list_marker(AppState *app, DocPos pos)
{
    char a;
    char b;

    return pos + 1 < doc_length(app) &&
           byte_at(app, pos, &a) &&
           byte_at(app, pos + 1, &b) &&
           a == '-' &&
           b == ' ';
}

static void toggle_list(AppState *app)
{
    DocPos start = selected_line_range_start(app);
    DocPos end = selected_line_range_end(app);
    DocPos pos = start;
    int remove_only = line_has_list_marker(app, start);
    int empty_current = !has_selection(app) && line_is_empty(app, start);
    int process_terminal_empty = empty_current && start == doc_length(app);
    int inserted_on_empty = 0;

    while ((pos < end && pos < doc_length(app)) || process_terminal_empty) {
        process_terminal_empty = 0;
        if (line_has_list_marker(app, pos)) {
            if (!delete_bytes(app, pos, 2)) {
                break;
            }
            end -= 2;
        } else if (!remove_only) {
            if (!insert_bytes(app, pos, "- ", 2)) {
                break;
            }
            if (empty_current && pos == start) {
                inserted_on_empty = 1;
            }
            pos += 2;
            end += 2;
        }
        pos = next_line_start(app, pos);
    }

    app->cursor_pos = inserted_on_empty ? start + 2 : start;
    find_cursor_line(app);
    app->selection_active = 0;
    mark_content_dirty(app, 1);
    mark_range_dirty(app, start, end);
}

static DocPos move_to_col(AppState *app, DocPos line_start, DocPos wanted_col)
{
    return doc_move_to_col(&app->doc, line_start, wanted_col);
}

static DocPos previous_line_start(AppState *app, DocPos pos)
{
    return doc_prev_line(&app->doc, pos);
}

static void insert_char(AppState *app, char ch, int full_redraw)
{
    DocPos dirty_at = app->cursor_pos;

    if (has_selection(app)) {
        dirty_at = selection_start(app);
        full_redraw = full_redraw ||
                      line_start_before(app, selection_start(app)) !=
                          line_start_before(app, selection_end(app));
        delete_range(app, selection_start(app), selection_end(app), full_redraw);
    }

    if (!insert_bytes(app, app->cursor_pos, &ch, 1)) {
        return;
    }
    ++app->cursor_pos;
    if (ch == '\n') {
        set_cursor_line(app, app->cursor_pos,
                        next_line_start(app, app->cursor_pos));
    } else {
        app->cursor_line_next += 1;
    }
    if (app->highlighting_enabled && edit_changes_markdown_state(
            ch, app->cursor_pos - 1 - app->cursor_line_start)) {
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
    char ch;

    if (has_selection(app)) {
        delete_range(app, selection_start(app),
                     selection_end(app), 1);
        return;
    }

    if (app->cursor_pos == 0) {
        return;
    }

    byte_at(app, app->cursor_pos - 1, &ch);
    full_redraw = ch == '\n' ||
        (app->highlighting_enabled && edit_changes_markdown_state(
            ch, app->cursor_pos - 1 -
                    line_start_before(app, app->cursor_pos - 1)));
    app->dirty_start = line_start_before(app, app->cursor_pos - 1);
    app->dirty_end = next_line_start(app, app->cursor_pos);
    if (!doc_delete(&app->doc, app->cursor_pos - 1, 1)) {
        strcpy(app->message, "Delete failed");
        app->status_dirty = 1;
        return;
    }
    --app->cursor_pos;
    if (ch == '\n') {
        find_cursor_line(app);
    } else {
        --app->cursor_line_next;
    }
    mark_content_dirty(app, full_redraw);
    if (!full_redraw) {
        app->line_dirty = 1;
    }
}

static void delete_char(AppState *app)
{
    int full_redraw;
    char ch;

    if (has_selection(app)) {
        delete_range(app, selection_start(app),
                     selection_end(app), 1);
        return;
    }

    if (app->cursor_pos >= doc_length(app)) {
        return;
    }

    byte_at(app, app->cursor_pos, &ch);
    full_redraw = ch == '\n' ||
        (app->highlighting_enabled && edit_changes_markdown_state(
            ch, app->cursor_pos - line_start_before(app, app->cursor_pos)));
    app->dirty_start = line_start_before(app, app->cursor_pos);
    app->dirty_end = next_line_start(app, app->cursor_pos);
    if (!doc_delete(&app->doc, app->cursor_pos, 1)) {
        strcpy(app->message, "Delete failed");
        app->status_dirty = 1;
        return;
    }
    if (ch == '\n') {
        find_cursor_line(app);
    } else {
        --app->cursor_line_next;
    }
    mark_content_dirty(app, full_redraw);
    if (!full_redraw) {
        app->line_dirty = 1;
    }
}

static void insert_markup_pair(AppState *app, const char *left, const char *right)
{
    unsigned left_len = strlen(left);
    unsigned right_len = strlen(right);
    DocPos start = app->cursor_pos;

    if (!insert_bytes(app, start, left, left_len)) {
        return;
    }
    if (!insert_bytes(app, start + left_len, right, right_len)) {
        return;
    }
    app->cursor_pos = start + left_len;
    app->cursor_line_next += left_len + right_len;
    mark_content_dirty(app, 0);
    mark_range_dirty(app, start, start + left_len + right_len);
}

static void move_left(AppState *app, int selecting)
{
    DocPos old_line_start = app->cursor_line_start;
    DocPos old_line_next = app->cursor_line_next;

    update_selection_after_move(app, selecting);
    if (app->cursor_pos > 0) {
        if (app->cursor_pos == app->cursor_line_start) {
            set_cursor_line(app,
                            previous_line_start(app, app->cursor_line_start),
                            app->cursor_line_start);
        }
        --app->cursor_pos;
    }
    mark_selection_motion_dirty(app, old_line_start, old_line_next);
}

static void move_right(AppState *app, int selecting)
{
    DocPos old_line_start = app->cursor_line_start;
    DocPos old_line_next = app->cursor_line_next;
    char ch;

    update_selection_after_move(app, selecting);
    if (app->cursor_pos < doc_length(app)) {
        if (app->cursor_pos + 1 == app->cursor_line_next &&
            byte_at(app, app->cursor_pos, &ch) && ch == '\n') {
            set_cursor_line(app, app->cursor_line_next,
                            next_line_start(app, app->cursor_line_next));
        }
        ++app->cursor_pos;
    }
    mark_selection_motion_dirty(app, old_line_start, old_line_next);
}

static void move_word_left(AppState *app, int selecting)
{
    DocPos old_line_start = app->cursor_line_start;
    DocPos old_line_next = app->cursor_line_next;
    DocPos pos = app->cursor_pos;
    char ch;

    update_selection_after_move(app, selecting);
    while (pos > 0 && byte_at(app, pos - 1, &ch) && !is_word_byte(ch)) {
        --pos;
    }
    while (pos > 0 && byte_at(app, pos - 1, &ch) && is_word_byte(ch)) {
        --pos;
    }
    app->cursor_pos = pos;
    if (pos < old_line_start) {
        find_cursor_line(app);
    }
    mark_selection_motion_dirty(app, old_line_start, old_line_next);
}

static void move_word_right(AppState *app, int selecting)
{
    DocPos old_line_start = app->cursor_line_start;
    DocPos old_line_next = app->cursor_line_next;
    DocPos length = doc_length(app);
    DocPos pos = app->cursor_pos;
    char ch;

    update_selection_after_move(app, selecting);
    while (pos < length && byte_at(app, pos, &ch) && is_word_byte(ch)) {
        ++pos;
    }
    while (pos < length && byte_at(app, pos, &ch) && !is_word_byte(ch)) {
        ++pos;
    }
    app->cursor_pos = pos;
    if (pos > old_line_next ||
        (pos == old_line_next && old_line_next < length)) {
        find_cursor_line(app);
    }
    mark_selection_motion_dirty(app, old_line_start, old_line_next);
}

static void move_up(AppState *app, int selecting)
{
    DocPos old_line_start = app->cursor_line_start;
    DocPos old_line_next = app->cursor_line_next;
    DocPos col = app->cursor_pos - app->cursor_line_start;
    DocPos prev = previous_line_start(app, app->cursor_line_start);
    DocPos new_pos;

    update_selection_after_move(app, selecting);
    if (app->wrapping_enabled && !app->graphics_mode) {
        col = screen_visual_cursor_column(app);
        if (screen_move_visual_row(app, -1, col, &new_pos)) {
            app->cursor_pos = new_pos;
            find_cursor_line(app);
        }
        mark_selection_motion_dirty(app, old_line_start, old_line_next);
        return;
    }
    if (prev != app->cursor_line_start) {
        app->cursor_pos = move_to_col(app, prev, col);
        set_cursor_line(app, prev, old_line_start);
    }
    mark_selection_motion_dirty(app, old_line_start, old_line_next);
}

static void move_down(AppState *app, int selecting)
{
    DocPos old_line_start = app->cursor_line_start;
    DocPos old_line_next = app->cursor_line_next;
    DocPos col = app->cursor_pos - app->cursor_line_start;
    DocPos next = app->cursor_line_next;
    DocPos new_pos;

    update_selection_after_move(app, selecting);
    if (app->wrapping_enabled && !app->graphics_mode) {
        col = screen_visual_cursor_column(app);
        if (screen_move_visual_row(app, 1, col, &new_pos)) {
            app->cursor_pos = new_pos;
            find_cursor_line(app);
        }
        mark_selection_motion_dirty(app, old_line_start, old_line_next);
        return;
    }
    if (next != app->cursor_pos && next < doc_length(app)) {
        app->cursor_pos = move_to_col(app, next, col);
        set_cursor_line(app, next, next_line_start(app, next));
    }
    mark_selection_motion_dirty(app, old_line_start, old_line_next);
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
    DocPos col = app->cursor_pos - app->cursor_line_start;
    unsigned count = page_step(app);
    DocPos prev;
    DocPos new_pos;
    unsigned moved = 0;

    update_selection_after_move(app, selecting);

    if (app->wrapping_enabled && !app->graphics_mode) {
        col = screen_visual_cursor_column(app);
        while (count > 0 &&
               screen_move_visual_row(app, -1, col, &new_pos)) {
            app->cursor_pos = new_pos;
            find_cursor_line(app);
            --count;
            ++moved;
        }
        screen_shift_view_rows(app, -1, moved);
        app->screen_dirty = 1;
        return;
    }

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
        prev = previous_line_start(app, app->cursor_line_start);
        if (prev == app->cursor_line_start) {
            break;
        }
        app->cursor_pos = move_to_col(app, prev, col);
        set_cursor_line(app, prev, app->cursor_line_start);
        --count;
    }

    app->screen_dirty = 1;
}

static void move_page_down(AppState *app, int selecting)
{
    DocPos col = app->cursor_pos - app->cursor_line_start;
    unsigned count = page_step(app);
    DocPos next;
    DocPos new_pos;
    unsigned moved = 0;

    update_selection_after_move(app, selecting);

    if (app->wrapping_enabled && !app->graphics_mode) {
        col = screen_visual_cursor_column(app);
        while (count > 0 &&
               screen_move_visual_row(app, 1, col, &new_pos)) {
            app->cursor_pos = new_pos;
            find_cursor_line(app);
            --count;
            ++moved;
        }
        screen_shift_view_rows(app, 1, moved);
        app->screen_dirty = 1;
        return;
    }

    while (count > 0) {
        next = next_line_start(app, app->view_top);
        if (next == app->view_top || next >= doc_length(app)) {
            break;
        }
        app->view_top = next;
        --count;
    }

    count = page_step(app);
    while (count > 0) {
        next = app->cursor_line_next;
        if (next == app->cursor_pos || next >= doc_length(app)) {
            break;
        }
        app->cursor_pos = move_to_col(app, next, col);
        set_cursor_line(app, next, next_line_start(app, next));
        --count;
    }

    app->screen_dirty = 1;
}

static void handle_extended_key(AppState *app, int key)
{
    unsigned flags = keyboard_flags();
    int selecting = (flags & SHIFT_MASK) != 0;
    int control = (flags & CTRL_MASK) != 0;
    char ch;

    switch (key) {
    case 72:
        move_up(app, selecting);
        break;
    case 80:
        move_down(app, selecting);
        break;
    case 75:
        if (control) {
            move_word_left(app, selecting);
        } else {
            move_left(app, selecting);
        }
        break;
    case 77:
        if (control) {
            move_word_right(app, selecting);
        } else {
            move_right(app, selecting);
        }
        break;
    case 0x73:
        move_word_left(app, selecting);
        break;
    case 0x74:
        move_word_right(app, selecting);
        break;
    case 71:
        update_selection_after_move(app, selecting);
        app->cursor_pos = app->cursor_line_start;
        mark_selection_motion_dirty(app, app->cursor_line_start,
                                    app->cursor_line_next);
        break;
    case 79:
        update_selection_after_move(app, selecting);
        app->cursor_pos = app->cursor_line_next;
        if (app->cursor_pos > 0 &&
            byte_at(app, app->cursor_pos - 1, &ch) &&
            ch == '\n') {
            --app->cursor_pos;
        }
        mark_selection_motion_dirty(app, app->cursor_line_start,
                                    app->cursor_line_next);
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
    doc_init(&app->doc);
    doc_new(&app->doc);
    app->filename[0] = '\0';
    strcpy(app->message, "Ready");
    app->cursor_pos = 0;
    find_cursor_line(app);
    app->sel_anchor = app->cursor_pos;
    app->view_top = 0;
    app->view_segment = 0;
    app->line_scroll = 0;
    app->scroll_line_start = 0;
    app->dirty_start = 0;
    app->dirty_end = 0;
    app->running = 1;
    app->dirty = 0;
    app->screen_dirty = 1;
    app->line_dirty = 0;
    app->status_dirty = 0;
    app->selection_active = 0;
    app->highlighting_enabled = 1;
    app->wrapping_enabled = 0;
    app->dark_theme = 0;
    app->graphics_mode = 0;
}

static void toggle_highlighting(AppState *app)
{
    app->highlighting_enabled = !app->highlighting_enabled;
    strcpy(app->message, app->highlighting_enabled ?
           "Highlight on" : "Highlight off");
    app->screen_dirty = 1;
}

static void toggle_theme(AppState *app)
{
    app->dark_theme = !app->dark_theme;
    strcpy(app->message, app->dark_theme ? "Dark theme" : "Light theme");
    app->screen_dirty = 1;
}

static void toggle_wrapping(AppState *app)
{
    app->wrapping_enabled = !app->wrapping_enabled;
    app->view_segment = app->view_top;
    app->line_scroll = 0;
    app->scroll_line_start = app->cursor_line_start;
    strcpy(app->message, app->wrapping_enabled ?
           "Word wrap on" : "Word wrap off");
    app->screen_dirty = 1;
}

static void show_help(AppState *app)
{
    help_dialog_run();
    app->screen_dirty = 1;
}

void editor_handle_key(AppState *app, int key)
{
    if (key == 0) {
        handle_extended_key(app, getch());
        return;
    }

    switch (key) {
    case 27:
        if (file_request_exit(app)) {
            app->running = 0;
        }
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
        file_open_dialog(app);
        break;
    case 19:
        file_save_dialog(app);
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
        toggle_highlighting(app);
        return;
    }
    if (ascii == 20 && scan == 0x14) {
        toggle_theme(app);
        return;
    }
    if (ascii == 23 && scan == 0x11) {
        toggle_wrapping(app);
        return;
    }
    if (ascii == 8 && scan == 0x23) {
        show_help(app);
        return;
    }

    editor_handle_key(app, ascii);
}
