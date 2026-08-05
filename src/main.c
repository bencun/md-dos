#include "app.h"
#include "editor.h"
#include "screen.h"

#include <conio.h>

static AppState app;

int main(void)
{
    int viewport_changed;

    screen_set_mode_80x25();
    editor_init(&app);
    screen_redraw(&app);

    while (app.running) {
        editor_handle_key(&app, getch());
        if (!app.running) {
            break;
        }

        viewport_changed = screen_ensure_cursor_visible(&app);
        if (app.screen_dirty || viewport_changed) {
            screen_redraw(&app);
        } else {
            screen_place_cursor(&app);
        }
    }

    screen_set_mode_80x25();
    return 0;
}
