#include "app.h"
#include "editor.h"
#include "fileio.h"
#include "screen.h"

#include <conio.h>

static AppState app;

int main(void)
{
    int viewport_changed;

    screen_set_mode_80x25();
    editor_init(&app);
    file_load(&app);
    screen_redraw(&app);

    while (app.running) {
        editor_handle_key(&app, getch());
        if (!app.running) {
            break;
        }

        viewport_changed = screen_ensure_cursor_visible(&app);
        if (app.screen_dirty || viewport_changed) {
            screen_redraw(&app);
        } else if (app.line_dirty) {
            screen_redraw_cursor_line(&app);
            if (app.status_dirty) {
                screen_redraw_status(&app);
            }
        } else if (app.status_dirty) {
            screen_redraw_status(&app);
        } else {
            screen_place_cursor(&app);
        }
    }

    screen_set_mode_80x25();
    return 0;
}
