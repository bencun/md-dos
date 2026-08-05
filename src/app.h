#ifndef APP_H
#define APP_H

#include "document.h"

#define SCREEN_COLS 80
#define SCREEN_ROWS 25
#define TOOLBAR_ROW 1
#define EDIT_TOP_ROW 2
#define STATUS_ROW 25
#define FILENAME_CAP 128
#define MESSAGE_CAP 48

typedef struct AppState {
    Document doc;
    char filename[FILENAME_CAP];
    char message[MESSAGE_CAP];
    DocPos cursor_pos;
    DocPos cursor_line_start;
    DocPos cursor_line_next;
    DocPos sel_anchor;
    DocPos view_top;
    DocPos view_segment;
    DocPos line_scroll;
    DocPos scroll_line_start;
    DocPos dirty_start;
    DocPos dirty_end;
    int running;
    int dirty;
    int screen_dirty;
    int line_dirty;
    int status_dirty;
    int selection_active;
    int highlighting_enabled;
    int wrapping_enabled;
    int dark_theme;
    int graphics_mode;
} AppState;

#endif
