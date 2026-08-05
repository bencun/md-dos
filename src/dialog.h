#ifndef DIALOG_H
#define DIALOG_H

#define DIALOG_MAX_CONTROLS 12

enum DialogControlType {
    DIALOG_LABEL,
    DIALOG_INPUT,
    DIALOG_LIST,
    DIALOG_BUTTON
};

enum DialogEventType {
    DIALOG_EVENT_NONE,
    DIALOG_EVENT_CHANGE,
    DIALOG_EVENT_ACTIVATE,
    DIALOG_EVENT_CANCEL
};

typedef struct DialogControl {
    int type;
    int id;
    int row;
    int col;
    int width;
    int height;
    const char *label;
    char *text;
    unsigned text_cap;
    unsigned cursor;
    unsigned scroll;
    const char *items;
    unsigned item_count;
    unsigned item_stride;
    unsigned selected;
    unsigned top;
} DialogControl;

typedef struct Dialog {
    int row;
    int col;
    int width;
    int height;
    const char *title;
    DialogControl controls[DIALOG_MAX_CONTROLS];
    int control_count;
    int focus;
} Dialog;

typedef struct DialogEvent {
    int type;
    int control_id;
    int ascii;
    int scan;
    unsigned index;
} DialogEvent;

void dialog_init(Dialog *dialog, const char *title,
                 int row, int col, int width, int height);
DialogControl *dialog_add_label(Dialog *dialog, int row, int col,
                                int width, const char *label);
DialogControl *dialog_add_input(Dialog *dialog, int id, int row, int col,
                                int width, char *text, unsigned text_cap);
DialogControl *dialog_add_list(Dialog *dialog, int id, int row, int col,
                               int width, int height);
DialogControl *dialog_add_button(Dialog *dialog, int id, int row, int col,
                                 int width, const char *label);
DialogControl *dialog_get_control(Dialog *dialog, int id);
void dialog_set_list(DialogControl *control, const char *items,
                     unsigned count, unsigned stride);
void dialog_set_focus(Dialog *dialog, int id);
void dialog_draw(Dialog *dialog);
void dialog_redraw_control(Dialog *dialog, int id);
void dialog_read_event(Dialog *dialog, DialogEvent *event);
void dialog_flush_input(void);
void dialog_alert(const char *title, const char *message);
int dialog_confirm(const char *title, const char *message,
                   const char *accept_label, const char *cancel_label);
int dialog_choose_three(const char *title, const char *message,
                        const char *first_label,
                        const char *second_label,
                        const char *third_label);

#endif
