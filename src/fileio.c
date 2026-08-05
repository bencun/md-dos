#include "fileio.h"

#include <stdio.h>
#include <string.h>

void file_load(AppState *app)
{
    if (!doc_load(&app->doc, app->filename)) {
        strcpy(app->message, "Load failed");
        app->screen_dirty = 1;
        app->status_dirty = 0;
        return;
    }

    app->cursor_pos = 0;
    app->cursor_line_start = 0;
    app->cursor_line_next = doc_next_line(&app->doc, 0);
    app->sel_anchor = 0;
    app->view_top = 0;
    app->dirty_start = 0;
    app->dirty_end = 0;
    app->dirty = 0;
    app->selection_active = 0;
    app->status_dirty = 0;

    sprintf(app->message, "Loaded %luK", (doc_len(&app->doc) + 1023UL) / 1024UL);
    app->screen_dirty = 1;
    app->status_dirty = 0;
}

void file_save(AppState *app)
{
    if (doc_save(&app->doc, app->filename)) {
        app->dirty = 0;
        sprintf(app->message, "Saved %uK free", doc_free_kb());
    } else {
        strcpy(app->message, "Save failed");
    }
    app->screen_dirty = 1;
    app->status_dirty = 0;
}
