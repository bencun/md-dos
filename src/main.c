#include "app.h"
#include "editor.h"
#include "fileio.h"
#include "preview.h"
#include "screen.h"

#include <conio.h>
#include <dos.h>
#include <stdlib.h>
#include <string.h>

static AppState app;
static int document_active;

static void cleanup_document(void)
{
    if (document_active) {
        doc_close(&app.doc);
        document_active = 0;
    }
}

static void read_key(int *ascii, int *scan)
{
    union REGS regs;

    regs.h.ah = 0x00;
    int86(0x16, &regs, &regs);
    *ascii = regs.h.al;
    *scan = regs.h.ah;
}

static void discard_pending_keys(void)
{
    int key;

    while (kbhit()) {
        key = getch();
        if (key == 0 || key == 0xe0) {
            getch();
        }
    }
}

int main(int argc, char **argv)
{
    int viewport_changed;
    int ascii;
    int scan;

    screen_set_mode_80x25();
    preview_set_program_path(argc > 0 ? argv[0] : NULL);
    editor_init(&app);
    document_active = 1;
    atexit(cleanup_document);
    if (argc > 1) {
        strncpy(app.filename, argv[1], FILENAME_CAP - 1);
        app.filename[FILENAME_CAP - 1] = '\0';
        file_load(&app);
    }
    screen_redraw(&app);

    while (app.running) {
        read_key(&ascii, &scan);
        editor_handle_input(&app, ascii, scan);
        if (!app.running) {
            break;
        }

        viewport_changed = screen_ensure_cursor_visible(&app);
        if (app.screen_dirty || viewport_changed) {
            screen_redraw(&app);
        } else if (app.line_dirty) {
            screen_redraw_dirty_range(&app);
            if (app.status_dirty) {
                screen_redraw_status(&app);
            }
        } else if (app.status_dirty) {
            screen_redraw_status(&app);
        } else {
            screen_place_cursor(&app);
        }

        discard_pending_keys();
    }

    cleanup_document();
    screen_set_mode_80x25();
    return 0;
}
