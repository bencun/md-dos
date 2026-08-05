#include "fileio.h"

#include "dialog.h"
#include "filedlg.h"
#include "screen.h"

#include <stdio.h>
#include <string.h>

static char selected_path[FILENAME_CAP];

static void set_loaded_state(AppState *app, const char *filename)
{
    strncpy(app->filename, filename, FILENAME_CAP - 1);
    app->filename[FILENAME_CAP - 1] = '\0';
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

static int load_path(AppState *app, const char *filename)
{
    if (!doc_load(&app->doc, filename)) {
        return 0;
    }
    set_loaded_state(app, filename);
    return 1;
}

static void prepare_dialog_screen(AppState *app)
{
    if (app->graphics_mode) {
        app->graphics_mode = 0;
        screen_set_mode_80x25();
        screen_redraw(app);
    }
}

void file_load(AppState *app)
{
    if (!load_path(app, app->filename)) {
        strcpy(app->message, "Load failed");
        app->screen_dirty = 1;
        app->status_dirty = 0;
    }
}

void file_open_dialog(AppState *app)
{
    prepare_dialog_screen(app);
    if (!file_dialog_run(FILE_DIALOG_OPEN, app->filename,
                         selected_path, sizeof(selected_path))) {
        app->screen_dirty = 1;
        return;
    }

    if (app->dirty &&
        !dialog_confirm("Unsaved Changes",
                        "Discard changes and open the selected file?",
                        " Discard", " Cancel")) {
        app->screen_dirty = 1;
        return;
    }

    if (!load_path(app, selected_path)) {
        dialog_alert("Open Error", "The selected file could not be loaded.");
        strcpy(app->message, "Open failed");
        app->screen_dirty = 1;
    }
}

void file_save_dialog(AppState *app)
{
    prepare_dialog_screen(app);
    if (!file_dialog_run(FILE_DIALOG_SAVE, app->filename,
                         selected_path, sizeof(selected_path))) {
        app->screen_dirty = 1;
        return;
    }

    if (doc_save(&app->doc, selected_path)) {
        strncpy(app->filename, selected_path, FILENAME_CAP - 1);
        app->filename[FILENAME_CAP - 1] = '\0';
        app->dirty = 0;
        sprintf(app->message, "Saved %uK free", doc_free_kb());
    } else {
        dialog_alert("Save Error", "The file could not be saved.");
        strcpy(app->message, "Save failed");
    }
    app->screen_dirty = 1;
    app->status_dirty = 0;
}
