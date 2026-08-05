#include "fileio.h"

#include <stdio.h>
#include <string.h>

void file_load(AppState *app)
{
    FILE *fp;
    size_t n;

    fp = fopen(app->filename, "rb");
    if (fp == NULL) {
        strcpy(app->message, "Load failed");
        app->screen_dirty = 1;
        app->status_dirty = 0;
        return;
    }

    n = fread(app->text_buf, 1, TEXT_CAP - 1, fp);
    fclose(fp);

    app->text_len = (unsigned)n;
    app->text_buf[app->text_len] = '\0';
    app->cursor_pos = 0;
    app->sel_anchor = 0;
    app->view_top = 0;
    app->dirty = 0;
    app->selection_active = 0;
    app->status_dirty = 0;

    if (n >= TEXT_CAP - 1) {
        strcpy(app->message, "Loaded truncated");
    } else {
        strcpy(app->message, "Loaded");
    }
    app->screen_dirty = 1;
    app->status_dirty = 0;
}

void file_save(AppState *app)
{
    FILE *fp;
    size_t n;

    fp = fopen(app->filename, "wb");
    if (fp == NULL) {
        strcpy(app->message, "Save failed");
        app->screen_dirty = 1;
        app->status_dirty = 0;
        return;
    }

    n = fwrite(app->text_buf, 1, app->text_len, fp);
    fclose(fp);

    if (n == app->text_len) {
        app->dirty = 0;
        strcpy(app->message, "Saved");
    } else {
        strcpy(app->message, "Save incomplete");
    }
    app->screen_dirty = 1;
    app->status_dirty = 0;
}
