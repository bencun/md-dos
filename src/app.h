#ifndef APP_H
#define APP_H

#define SCREEN_COLS 80
#define SCREEN_ROWS 25
#define TOOLBAR_ROW 1
#define EDIT_TOP_ROW 2
#define STATUS_ROW 25
#define TEXT_CAP 4096
#define FILENAME_CAP 64
#define MESSAGE_CAP 48

typedef struct AppState {
    char text_buf[TEXT_CAP];
    char filename[FILENAME_CAP];
    char message[MESSAGE_CAP];
    unsigned text_len;
    unsigned cursor_pos;
    unsigned sel_anchor;
    unsigned view_top;
    unsigned dirty_start;
    unsigned dirty_end;
    int running;
    int dirty;
    int screen_dirty;
    int line_dirty;
    int status_dirty;
    int selection_active;
    int graphics_mode;
} AppState;

#endif
