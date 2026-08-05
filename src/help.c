#include "help.h"

#include "dialog.h"

#define HELP_CLOSE 1
#define HELP_LIST 2
#define HELP_ITEM_CAP 64

static Dialog help_dialog;

static const char help_items[][HELP_ITEM_CAP] = {
    "F1                         Toggle H1 on current/selected",
    "F2                         Toggle H2 on current/selected",
    "F3                         Toggle H3 on current/selected",
    "F4                         Toggle list on current/selected",
    "F5                         Open read-only VGA Preview",
    "Preview F5                 Cycle Retro/Light/Dark theme",
    "Preview Esc                Return to the text editor",
    "Ctrl+B                     Toggle bold markers",
    "Ctrl+I                     Toggle italic markers",
    "Ctrl+L                     Open file; prompts if dirty",
    "Ctrl+S                     Save using the file dialog",
    "Ctrl+M                     Toggle Markdown highlighting",
    "Ctrl+W                     Toggle whole-word wrapping",
    "Ctrl+T                     Switch light/dark theme",
    "Ctrl+H                     Show this help dialog",
    "Arrow keys                 Move the cursor",
    "Shift+Arrow                Extend or reduce selection",
    "Ctrl+Left/Right            Move by one word",
    "Ctrl+Shift+Left/Right      Select by one word",
    "Home / End                 Move to line start/end",
    "Shift+Home/End             Select to line start/end",
    "Page Up / Page Down        Move by most of one screen",
    "Shift+Page Up/Page Down    Select by most of one screen",
    "Backspace / Delete         Delete text or selection",
    "Enter                      Insert line / activate dialog",
    "Tab / Shift+Tab            Next/previous dialog control",
    "Esc                        Exit/prompt or close dialog"
};

void help_dialog_run(void)
{
    DialogControl *list;
    DialogEvent event;

    dialog_init(&help_dialog, "Keyboard Help", 2, 5, 70, 22);
    list = dialog_add_list(&help_dialog, HELP_LIST, 2, 2, 66, 15);
    dialog_set_list(list, &help_items[0][0],
                    sizeof(help_items) / sizeof(help_items[0]),
                    HELP_ITEM_CAP);
    dialog_add_button(&help_dialog, HELP_CLOSE, 18, 29, 12, "  Close");
    dialog_set_focus(&help_dialog, HELP_LIST);
    dialog_draw(&help_dialog);

    for (;;) {
        dialog_read_event(&help_dialog, &event);
        if (event.type == DIALOG_EVENT_CANCEL ||
            event.type == DIALOG_EVENT_ACTIVATE) {
            return;
        }
    }
}
