#include "editor.h"

#include "fileio.h"

#include <conio.h>
#include <string.h>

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

static void backspace_char(AppState *app)
{
    if (app->cursor_pos == 0) {
        return;
    }

    memmove(&app->text_buf[app->cursor_pos - 1],
            &app->text_buf[app->cursor_pos],
            app->text_len - app->cursor_pos);
    --app->cursor_pos;
    --app->text_len;
    app->text_buf[app->text_len] = '\0';
    if (!app->dirty) {
        app->status_dirty = 1;
    }
    app->dirty = 1;
    app->line_dirty = 1;
}

static void delete_char(AppState *app)
{
    if (app->cursor_pos >= app->text_len) {
        return;
    }

    memmove(&app->text_buf[app->cursor_pos],
            &app->text_buf[app->cursor_pos + 1],
            app->text_len - app->cursor_pos - 1);
    --app->text_len;
    app->text_buf[app->text_len] = '\0';
    if (!app->dirty) {
        app->status_dirty = 1;
    }
    app->dirty = 1;
    app->line_dirty = 1;
}

static void insert_markup_pair(AppState *app, const char *left, const char *right)
{
    const char *p;
    unsigned start = app->cursor_pos;

    for (p = left; *p != '\0'; ++p) {
        insert_char(app, *p, 0);
    }
    for (p = right; *p != '\0'; ++p) {
        insert_char(app, *p, 0);
    }

    app->cursor_pos = start + strlen(left);
}

static void insert_line_prefix(AppState *app, const char *prefix)
{
    const char *p;

    app->cursor_pos = line_start_before(app, app->cursor_pos);
    for (p = prefix; *p != '\0'; ++p) {
        insert_char(app, *p, 1);
    }
}

static void move_left(AppState *app)
{
    if (app->cursor_pos > 0) {
        --app->cursor_pos;
    }
}

static void move_right(AppState *app)
{
    if (app->cursor_pos < app->text_len) {
        ++app->cursor_pos;
    }
}

static void move_up(AppState *app)
{
    unsigned col = line_col(app, app->cursor_pos);
    unsigned prev = previous_line_start(app, app->cursor_pos);

    if (prev != line_start_before(app, app->cursor_pos)) {
        app->cursor_pos = move_to_col(app, prev, col);
    }
}

static void move_down(AppState *app)
{
    unsigned col = line_col(app, app->cursor_pos);
    unsigned next = next_line_start(app, app->cursor_pos);

    if (next != app->cursor_pos && next < app->text_len) {
        app->cursor_pos = move_to_col(app, next, col);
    }
}

static void handle_extended_key(AppState *app, int key)
{
    switch (key) {
    case 72:
        move_up(app);
        break;
    case 80:
        move_down(app);
        break;
    case 75:
        move_left(app);
        break;
    case 77:
        move_right(app);
        break;
    case 71:
        app->cursor_pos = line_start_before(app, app->cursor_pos);
        break;
    case 79:
        app->cursor_pos = next_line_start(app, app->cursor_pos);
        if (app->cursor_pos > 0 && app->text_buf[app->cursor_pos - 1] == '\n') {
            --app->cursor_pos;
        }
        break;
    case 83:
        delete_char(app);
        break;
    case 59:
        file_load(app);
        break;
    case 60:
        file_save(app);
        break;
    case 61:
        insert_line_prefix(app, "# ");
        break;
    case 62:
        insert_line_prefix(app, "## ");
        break;
    case 63:
        insert_line_prefix(app, "### ");
        break;
    case 64:
        insert_line_prefix(app, "- ");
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
           "F1 loads TEST.MD. F2 saves TEST.MD.\n");
    app->text_len = strlen(app->text_buf);
    app->cursor_pos = app->text_len;
    app->view_top = 0;
    app->running = 1;
    app->dirty = 0;
    app->screen_dirty = 1;
    app->line_dirty = 0;
    app->status_dirty = 0;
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
        insert_markup_pair(app, "**", "**");
        break;
    case 9:
        insert_markup_pair(app, "*", "*");
        break;
    case 12:
        insert_line_prefix(app, "- ");
        break;
    default:
        if (key >= 32 && key <= 126) {
            insert_char(app, (char)key, 0);
        }
        break;
    }
}
