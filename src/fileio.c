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
    app->view_segment = 0;
    app->line_scroll = 0;
    app->scroll_line_start = 0;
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
    int choice;

    prepare_dialog_screen(app);
    if (app->dirty) {
        choice = dialog_choose_three("Unsaved Changes",
                                     "Save changes before loading another file?",
                                     "  Save", "  Load", " Cancel");
        if (choice == 1) {
            if (!file_save_dialog(app)) {
                return;
            }
        } else if (choice != 2) {
            app->screen_dirty = 1;
            return;
        }
    }

    if (!file_dialog_run(FILE_DIALOG_OPEN, app->filename,
                         selected_path, sizeof(selected_path))) {
        app->screen_dirty = 1;
        return;
    }

    if (!load_path(app, selected_path)) {
        dialog_alert("Open Error", "The selected file could not be loaded.");
        strcpy(app->message, "Open failed");
        app->screen_dirty = 1;
    }
}

int file_save_dialog(AppState *app)
{
    prepare_dialog_screen(app);
    if (!file_dialog_run(FILE_DIALOG_SAVE, app->filename,
                         selected_path, sizeof(selected_path))) {
        app->screen_dirty = 1;
        return 0;
    }

    if (doc_save(&app->doc, selected_path)) {
        strncpy(app->filename, selected_path, FILENAME_CAP - 1);
        app->filename[FILENAME_CAP - 1] = '\0';
        app->dirty = 0;
        sprintf(app->message, "Saved %uK free", doc_free_kb());
    } else {
        dialog_alert("Save Error", "The file could not be saved.");
        strcpy(app->message, "Save failed");
        app->screen_dirty = 1;
        app->status_dirty = 0;
        return 0;
    }
    app->screen_dirty = 1;
    app->status_dirty = 0;
    return 1;
}

int file_request_exit(AppState *app)
{
    int choice;

    if (!app->dirty) {
        return 1;
    }

    prepare_dialog_screen(app);
    choice = dialog_choose_three("Unsaved Changes",
                                 "Save changes before exiting?",
                                 "  Save", "  Exit", " Cancel");
    if (choice == 1) {
        return file_save_dialog(app);
    }

    app->screen_dirty = 1;
    return choice == 2;
}
