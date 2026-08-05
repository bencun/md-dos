#include "dialog.h"

#include <ctype.h>
#include <conio.h>
#include <dos.h>
#include <string.h>

#define DLG_ATTR 0x70
#define DLG_ATTR_TEXT 0x70
#define DLG_ATTR_FIELD 0x17
#define DLG_ATTR_SELECT 0x1f
#define DLG_ATTR_FOCUS 0x71
#define DLG_ATTR_SHADOW 0x08

#define BOX_TL 218
#define BOX_TR 191
#define BOX_BL 192
#define BOX_BR 217
#define BOX_H 196
#define BOX_V 179
#define FRAME_TL 201
#define FRAME_TR 187
#define FRAME_BL 200
#define FRAME_BR 188
#define FRAME_H 205
#define FRAME_V 186

static Dialog message_dialog;

static void put_cell(int row, int col, int ch, int attr)
{
    unsigned offset;
    unsigned char far *video = (unsigned char far *)MK_FP(0xB800, 0x0000);

    if (row < 1 || row > 25 || col < 1 || col > 80) {
        return;
    }
    offset = (unsigned)(((row - 1) * 80 + col - 1) * 2);
    video[offset] = (unsigned char)ch;
    video[offset + 1] = (unsigned char)attr;
}

static void fill_rect(int row, int col, int width, int height, int attr)
{
    int x;
    int y;

    for (y = 0; y < height; ++y) {
        for (x = 0; x < width; ++x) {
            put_cell(row + y, col + x, ' ', attr);
        }
    }
}

static void draw_text(int row, int col, const char *text,
                      int width, int attr)
{
    int i;
    int ended = text == 0;

    for (i = 0; i < width; ++i) {
        if (!ended && text[i] != '\0') {
            put_cell(row, col + i, (unsigned char)text[i], attr);
        } else {
            ended = 1;
            put_cell(row, col + i, ' ', attr);
        }
    }
}

static void draw_box(int row, int col, int width, int height, int attr)
{
    int x;
    int y;

    put_cell(row, col, BOX_TL, attr);
    put_cell(row, col + width - 1, BOX_TR, attr);
    put_cell(row + height - 1, col, BOX_BL, attr);
    put_cell(row + height - 1, col + width - 1, BOX_BR, attr);
    for (x = 1; x < width - 1; ++x) {
        put_cell(row, col + x, BOX_H, attr);
        put_cell(row + height - 1, col + x, BOX_H, attr);
    }
    for (y = 1; y < height - 1; ++y) {
        put_cell(row + y, col, BOX_V, attr);
        put_cell(row + y, col + width - 1, BOX_V, attr);
    }
}

static void set_cursor(int row, int col)
{
    union REGS regs;

    regs.h.ah = 0x01;
    regs.h.ch = 0x06;
    regs.h.cl = 0x07;
    int86(0x10, &regs, &regs);
    regs.h.ah = 0x02;
    regs.h.bh = 0;
    regs.h.dh = (unsigned char)(row - 1);
    regs.h.dl = (unsigned char)(col - 1);
    int86(0x10, &regs, &regs);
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

void dialog_flush_input(void)
{
    discard_pending_keys();
}

static int shift_is_down(void)
{
    union REGS regs;

    regs.h.ah = 0x02;
    int86(0x16, &regs, &regs);
    return (regs.h.al & 0x03) != 0;
}

static DialogControl *add_control(Dialog *dialog, int type, int id,
                                  int row, int col, int width, int height)
{
    DialogControl *control;

    if (dialog->control_count >= DIALOG_MAX_CONTROLS) {
        return 0;
    }
    control = &dialog->controls[dialog->control_count++];
    memset(control, 0, sizeof(*control));
    control->type = type;
    control->id = id;
    control->row = row;
    control->col = col;
    control->width = width;
    control->height = height;
    return control;
}

void dialog_init(Dialog *dialog, const char *title,
                 int row, int col, int width, int height)
{
    memset(dialog, 0, sizeof(*dialog));
    dialog->title = title;
    dialog->row = row;
    dialog->col = col;
    dialog->width = width;
    dialog->height = height;
    dialog->focus = -1;
}

DialogControl *dialog_add_label(Dialog *dialog, int row, int col,
                                int width, const char *label)
{
    DialogControl *control;

    control = add_control(dialog, DIALOG_LABEL, -1, row, col, width, 1);
    if (control != 0) {
        control->label = label;
    }
    return control;
}

DialogControl *dialog_add_input(Dialog *dialog, int id, int row, int col,
                                int width, char *text, unsigned text_cap)
{
    DialogControl *control;

    control = add_control(dialog, DIALOG_INPUT, id, row, col, width, 1);
    if (control != 0) {
        control->text = text;
        control->text_cap = text_cap;
        control->cursor = strlen(text);
    }
    return control;
}

DialogControl *dialog_add_list(Dialog *dialog, int id, int row, int col,
                               int width, int height)
{
    return add_control(dialog, DIALOG_LIST, id, row, col, width, height);
}

DialogControl *dialog_add_button(Dialog *dialog, int id, int row, int col,
                                 int width, const char *label)
{
    DialogControl *control;

    control = add_control(dialog, DIALOG_BUTTON, id, row, col, width, 1);
    if (control != 0) {
        control->label = label;
    }
    return control;
}

DialogControl *dialog_get_control(Dialog *dialog, int id)
{
    int i;

    for (i = 0; i < dialog->control_count; ++i) {
        if (dialog->controls[i].id == id) {
            return &dialog->controls[i];
        }
    }
    return 0;
}

void dialog_set_list(DialogControl *control, const char *items,
                     unsigned count, unsigned stride)
{
    control->items = items;
    control->item_count = count;
    control->item_stride = stride;
    control->selected = 0;
    control->top = 0;
}

void dialog_set_focus(Dialog *dialog, int id)
{
    int i;

    for (i = 0; i < dialog->control_count; ++i) {
        if (dialog->controls[i].id == id &&
            dialog->controls[i].type != DIALOG_LABEL) {
            dialog->focus = i;
            return;
        }
    }
}

static void draw_frame(Dialog *dialog)
{
    int x;
    int y;
    int title_len;
    int title_col;

    fill_rect(dialog->row + 1, dialog->col + 2,
              dialog->width, dialog->height, DLG_ATTR_SHADOW);
    fill_rect(dialog->row, dialog->col,
              dialog->width, dialog->height, DLG_ATTR);

    put_cell(dialog->row, dialog->col, FRAME_TL, DLG_ATTR);
    put_cell(dialog->row, dialog->col + dialog->width - 1,
             FRAME_TR, DLG_ATTR);
    put_cell(dialog->row + dialog->height - 1, dialog->col,
             FRAME_BL, DLG_ATTR);
    put_cell(dialog->row + dialog->height - 1,
             dialog->col + dialog->width - 1, FRAME_BR, DLG_ATTR);
    for (x = 1; x < dialog->width - 1; ++x) {
        put_cell(dialog->row, dialog->col + x, FRAME_H, DLG_ATTR);
        put_cell(dialog->row + dialog->height - 1,
                 dialog->col + x, FRAME_H, DLG_ATTR);
    }
    for (y = 1; y < dialog->height - 1; ++y) {
        put_cell(dialog->row + y, dialog->col, FRAME_V, DLG_ATTR);
        put_cell(dialog->row + y,
                 dialog->col + dialog->width - 1, FRAME_V, DLG_ATTR);
    }

    title_len = strlen(dialog->title);
    if (title_len > dialog->width - 6) {
        title_len = dialog->width - 6;
    }
    title_col = dialog->col + (dialog->width - title_len) / 2;
    draw_text(dialog->row, title_col, dialog->title, title_len, DLG_ATTR);
}

static void ensure_input_visible(DialogControl *control)
{
    if (control->cursor < control->scroll) {
        control->scroll = control->cursor;
    }
    if (control->cursor >= control->scroll + control->width) {
        control->scroll = control->cursor - control->width + 1;
    }
}

static void ensure_list_visible(DialogControl *control)
{
    unsigned rows = control->height > 2 ? control->height - 2 : 0;

    if (control->selected < control->top) {
        control->top = control->selected;
    }
    if (rows > 0 && control->selected >= control->top + rows) {
        control->top = control->selected - rows + 1;
    }
}

static void draw_list_item(Dialog *dialog, int index, unsigned item_index)
{
    DialogControl *control = &dialog->controls[index];
    const char *item = "";
    unsigned content_rows;
    unsigned item_row;
    int attr = DLG_ATTR_FIELD;
    int row;
    int col;

    content_rows = control->height > 2 ? control->height - 2 : 0;
    if (item_index < control->top ||
        item_index >= control->top + content_rows) {
        return;
    }
    item_row = item_index - control->top;
    if (item_index < control->item_count) {
        item = control->items + item_index * control->item_stride;
        if (item_index == control->selected) {
            attr = index == dialog->focus ? DLG_ATTR_FOCUS : DLG_ATTR_SELECT;
        }
    }
    row = dialog->row + control->row + (int)item_row + 1;
    col = dialog->col + control->col + 1;
    draw_text(row, col, item, control->width - 2, attr);
}

static void draw_control(Dialog *dialog, int index)
{
    DialogControl *control = &dialog->controls[index];
    int row = dialog->row + control->row;
    int col = dialog->col + control->col;
    int focused = index == dialog->focus;
    int attr;
    int item_row;
    int content_rows;
    unsigned item_index;
    const char *item;

    if (control->type == DIALOG_LABEL) {
        draw_text(row, col, control->label, control->width, DLG_ATTR_TEXT);
        return;
    }

    if (control->type == DIALOG_INPUT) {
        ensure_input_visible(control);
        draw_text(row, col, control->text + control->scroll,
                  control->width, DLG_ATTR_FIELD);
        return;
    }

    if (control->type == DIALOG_BUTTON) {
        attr = focused ? DLG_ATTR_FOCUS : DLG_ATTR_TEXT;
        draw_text(row, col, "", control->width, attr);
        put_cell(row, col, '[', attr);
        draw_text(row, col + 1, control->label, control->width - 2, attr);
        put_cell(row, col + control->width - 1, ']', attr);
        return;
    }

    ensure_list_visible(control);
    draw_box(row, col, control->width, control->height, DLG_ATTR_TEXT);
    content_rows = control->height - 2;
    for (item_row = 0; item_row < content_rows; ++item_row) {
        item_index = control->top + item_row;
        attr = DLG_ATTR_FIELD;
        item = "";
        if (item_index < control->item_count) {
            item = control->items + item_index * control->item_stride;
            if (item_index == control->selected) {
                attr = focused ? DLG_ATTR_FOCUS : DLG_ATTR_SELECT;
            }
        }
        draw_text(row + item_row + 1, col + 1, item,
                  control->width - 2, attr);
    }
}

static void place_focus_cursor(Dialog *dialog)
{
    DialogControl *control;
    unsigned row_offset;
    int row;
    int col;

    if (dialog->focus < 0) {
        set_cursor(dialog->row + dialog->height - 2, dialog->col + 1);
        return;
    }
    control = &dialog->controls[dialog->focus];
    row = dialog->row + control->row;
    col = dialog->col + control->col;
    if (control->type == DIALOG_INPUT) {
        ensure_input_visible(control);
        col += (int)(control->cursor - control->scroll);
    } else if (control->type == DIALOG_LIST) {
        ensure_list_visible(control);
        row_offset = control->item_count == 0 ? 0 :
                     control->selected - control->top;
        row += (int)row_offset + 1;
        ++col;
    } else {
        ++col;
    }
    set_cursor(row, col);
}

void dialog_draw(Dialog *dialog)
{
    int i;

    draw_frame(dialog);
    for (i = 0; i < dialog->control_count; ++i) {
        draw_control(dialog, i);
    }
    place_focus_cursor(dialog);
}

static void redraw_focus_control(Dialog *dialog, int index)
{
    DialogControl *control;

    if (index < 0 || index >= dialog->control_count) {
        return;
    }
    control = &dialog->controls[index];
    if (control->type == DIALOG_LIST && control->item_count > 0) {
        draw_list_item(dialog, index, control->selected);
    } else if (control->type == DIALOG_BUTTON) {
        draw_control(dialog, index);
    }
}

void dialog_redraw_control(Dialog *dialog, int id)
{
    int i;

    for (i = 0; i < dialog->control_count; ++i) {
        if (dialog->controls[i].id == id) {
            draw_control(dialog, i);
            place_focus_cursor(dialog);
            return;
        }
    }
}

static void redraw_focus_change(Dialog *dialog, int old_focus)
{
    redraw_focus_control(dialog, old_focus);
    if (dialog->focus != old_focus) {
        redraw_focus_control(dialog, dialog->focus);
    }
    place_focus_cursor(dialog);
}

static void move_focus(Dialog *dialog, int direction)
{
    int next;
    int count;

    if (dialog->control_count == 0) {
        return;
    }
    next = dialog->focus;
    for (count = 0; count < dialog->control_count; ++count) {
        next += direction;
        if (next < 0) {
            next = dialog->control_count - 1;
        } else if (next >= dialog->control_count) {
            next = 0;
        }
        if (dialog->controls[next].type != DIALOG_LABEL) {
            dialog->focus = next;
            return;
        }
    }
}

static void change_list_selection(DialogControl *control, int scan)
{
    unsigned rows;
    unsigned next;

    if (control->item_count == 0) {
        return;
    }
    rows = control->height > 2 ? control->height - 2 : 1;
    next = control->selected;
    switch (scan) {
    case 72:
        if (next > 0) --next;
        break;
    case 80:
        if (next + 1 < control->item_count) ++next;
        break;
    case 71:
        next = 0;
        break;
    case 79:
        next = control->item_count - 1;
        break;
    case 73:
        next = next > rows ? next - rows : 0;
        break;
    case 81:
        next += rows;
        if (next >= control->item_count) next = control->item_count - 1;
        break;
    default:
        break;
    }
    control->selected = next;
    ensure_list_visible(control);
}

static int select_list_prefix(DialogControl *control, int ascii)
{
    const char *item;
    unsigned index;
    unsigned count;

    if (control->item_count == 0) {
        return 0;
    }
    index = control->selected;
    for (count = 0; count < control->item_count; ++count) {
        ++index;
        if (index >= control->item_count) {
            index = 0;
        }
        item = control->items + index * control->item_stride;
        if (toupper((unsigned char)item[0]) ==
            toupper((unsigned char)ascii)) {
            control->selected = index;
            ensure_list_visible(control);
            return 1;
        }
    }
    return 0;
}

static void edit_input(DialogControl *control, int ascii, int scan)
{
    unsigned len = strlen(control->text);

    if (ascii == 8) {
        if (control->cursor > 0) {
            memmove(control->text + control->cursor - 1,
                    control->text + control->cursor,
                    len - control->cursor + 1);
            --control->cursor;
        }
    } else if (ascii >= 32 && ascii <= 126) {
        if (len + 1 < control->text_cap) {
            memmove(control->text + control->cursor + 1,
                    control->text + control->cursor,
                    len - control->cursor + 1);
            control->text[control->cursor++] = (char)ascii;
        }
    } else if (ascii == 0) {
        if (scan == 75 && control->cursor > 0) {
            --control->cursor;
        } else if (scan == 77 && control->cursor < len) {
            ++control->cursor;
        } else if (scan == 71) {
            control->cursor = 0;
        } else if (scan == 79) {
            control->cursor = len;
        } else if (scan == 83 && control->cursor < len) {
            memmove(control->text + control->cursor,
                    control->text + control->cursor + 1,
                    len - control->cursor);
        }
    }
    ensure_input_visible(control);
}

void dialog_read_event(Dialog *dialog, DialogEvent *event)
{
    DialogControl *control;
    unsigned old_selected;
    unsigned old_top;
    int old_focus;
    int shifted;

    memset(event, 0, sizeof(*event));
    read_key(&event->ascii, &event->scan);
    shifted = shift_is_down();
    discard_pending_keys();

    if (event->ascii == 27) {
        event->type = DIALOG_EVENT_CANCEL;
        return;
    }
    if (event->ascii == 9 ||
        (event->ascii == 0 && event->scan == 0x0f)) {
        old_focus = dialog->focus;
        move_focus(dialog, (shifted || event->ascii == 0) ? -1 : 1);
        redraw_focus_change(dialog, old_focus);
        return;
    }
    if (dialog->focus < 0) {
        return;
    }

    control = &dialog->controls[dialog->focus];
    event->control_id = control->id;
    event->index = control->selected;

    if (event->ascii == 13) {
        event->type = DIALOG_EVENT_ACTIVATE;
        return;
    }

    if (control->type == DIALOG_INPUT) {
        if (event->ascii == 8 ||
            (event->ascii >= 32 && event->ascii <= 126) ||
            (event->ascii == 0 &&
             (event->scan == 71 || event->scan == 75 ||
              event->scan == 77 || event->scan == 79 ||
              event->scan == 83))) {
            edit_input(control, event->ascii, event->scan);
            event->type = DIALOG_EVENT_CHANGE;
            draw_control(dialog, dialog->focus);
            place_focus_cursor(dialog);
        }
        return;
    }

    if (control->type == DIALOG_LIST && event->ascii == 0) {
        old_selected = control->selected;
        old_top = control->top;
        change_list_selection(control, event->scan);
        if (old_selected != control->selected) {
            event->type = DIALOG_EVENT_CHANGE;
            event->index = control->selected;
            if (old_top != control->top) {
                draw_control(dialog, dialog->focus);
            } else {
                draw_list_item(dialog, dialog->focus, old_selected);
                draw_list_item(dialog, dialog->focus, control->selected);
            }
            place_focus_cursor(dialog);
        }
        return;
    }

    if (control->type == DIALOG_LIST &&
        event->ascii >= 32 && event->ascii <= 126) {
        old_selected = control->selected;
        old_top = control->top;
        if (select_list_prefix(control, event->ascii)) {
            event->type = DIALOG_EVENT_CHANGE;
            event->index = control->selected;
            if (old_top != control->top) {
                draw_control(dialog, dialog->focus);
            } else {
                draw_list_item(dialog, dialog->focus, old_selected);
                draw_list_item(dialog, dialog->focus, control->selected);
            }
            place_focus_cursor(dialog);
        }
        return;
    }

    if (control->type == DIALOG_BUTTON && event->ascii == 0) {
        old_focus = dialog->focus;
        if (event->scan == 75) {
            move_focus(dialog, -1);
        } else if (event->scan == 77) {
            move_focus(dialog, 1);
        }
        redraw_focus_change(dialog, old_focus);
    }
}

void dialog_alert(const char *title, const char *message)
{
    DialogEvent event;

    dialog_init(&message_dialog, title, 8, 10, 60, 9);
    dialog_add_label(&message_dialog, 3, 3, 54, message);
    dialog_add_button(&message_dialog, 1, 6, 25, 10, "  OK");
    dialog_set_focus(&message_dialog, 1);
    dialog_draw(&message_dialog);
    for (;;) {
        dialog_read_event(&message_dialog, &event);
        if (event.type == DIALOG_EVENT_ACTIVATE ||
            event.type == DIALOG_EVENT_CANCEL) {
            return;
        }
    }
}

int dialog_confirm(const char *title, const char *message,
                   const char *accept_label, const char *cancel_label)
{
    DialogEvent event;

    dialog_init(&message_dialog, title, 8, 10, 60, 9);
    dialog_add_label(&message_dialog, 3, 3, 54, message);
    dialog_add_button(&message_dialog, 1, 6, 17, 12, accept_label);
    dialog_add_button(&message_dialog, 2, 6, 32, 12, cancel_label);
    dialog_set_focus(&message_dialog, 1);
    dialog_draw(&message_dialog);
    for (;;) {
        dialog_read_event(&message_dialog, &event);
        if (event.type == DIALOG_EVENT_CANCEL) {
            return 0;
        }
        if (event.type == DIALOG_EVENT_ACTIVATE) {
            return event.control_id == 1;
        }
    }
}

int dialog_choose_three(const char *title, const char *message,
                        const char *first_label,
                        const char *second_label,
                        const char *third_label)
{
    DialogEvent event;

    dialog_init(&message_dialog, title, 8, 10, 60, 9);
    dialog_add_label(&message_dialog, 3, 3, 54, message);
    dialog_add_button(&message_dialog, 1, 6, 10, 12, first_label);
    dialog_add_button(&message_dialog, 2, 6, 24, 12, second_label);
    dialog_add_button(&message_dialog, 3, 6, 38, 12, third_label);
    dialog_set_focus(&message_dialog, 1);
    dialog_draw(&message_dialog);
    for (;;) {
        dialog_read_event(&message_dialog, &event);
        if (event.type == DIALOG_EVENT_CANCEL) {
            return 0;
        }
        if (event.type == DIALOG_EVENT_ACTIVATE) {
            return event.control_id;
        }
    }
}
