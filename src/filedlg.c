#include "filedlg.h"

#include "dialog.h"

#include <ctype.h>
#include <direct.h>
#include <dos.h>
#include <stdio.h>
#include <string.h>

#define FILE_LIST_MAX 512
#define DIR_LIST_MAX 128
#define DOS_NAME_CAP 13
#define PATH_CAP 128
#define NAME_CAP 64

#define ID_PATH 1
#define ID_NAME 2
#define ID_FILES 3
#define ID_DIRS 4
#define ID_ACTION 5
#define ID_CANCEL 6

static Dialog browser_dialog;
static char file_names[FILE_LIST_MAX][DOS_NAME_CAP];
static char dir_names[DIR_LIST_MAX][DOS_NAME_CAP];
static unsigned file_count;
static unsigned dir_count;
static char path_text[PATH_CAP];
static char name_text[NAME_CAP];
static char original_path[PATH_CAP];
static char help_text[68];
static struct find_t find_data;

static int name_compare(const char *left, const char *right)
{
    int a;
    int b;

    while (*left != '\0' || *right != '\0') {
        a = toupper((unsigned char)*left);
        b = toupper((unsigned char)*right);
        if (a != b) {
            return a - b;
        }
        if (*left != '\0') ++left;
        if (*right != '\0') ++right;
    }
    return 0;
}

static void sort_names(char names[][DOS_NAME_CAP],
                       unsigned first, unsigned count)
{
    char temp[DOS_NAME_CAP];
    unsigned gap;
    unsigned i;
    unsigned j;

    if (count <= first + 1) {
        return;
    }
    gap = (count - first) / 2;
    while (gap > 0) {
        for (i = first + gap; i < count; ++i) {
            strcpy(temp, names[i]);
            j = i;
            while (j >= first + gap &&
                   name_compare(names[j - gap], temp) > 0) {
                strcpy(names[j], names[j - gap]);
                j -= gap;
            }
            strcpy(names[j], temp);
        }
        gap /= 2;
    }
}

static int at_root(const char *path)
{
    return strlen(path) == 3 && path[1] == ':' &&
           (path[2] == '\\' || path[2] == '/');
}

static int change_directory(const char *path)
{
    char previous[PATH_CAP];
    int drive;
    int changed_drive = 0;

    if (getcwd(previous, sizeof(previous)) == 0) {
        return 0;
    }

    if (path[0] != '\0' && path[1] == ':') {
        drive = toupper((unsigned char)path[0]) - 'A' + 1;
        if (drive < 1 || drive > 26 || _chdrive(drive) != 0) {
            return 0;
        }
        changed_drive = 1;
        if (path[2] == '\0') {
            return 1;
        }
    }
    if (chdir(path) == 0) {
        return 1;
    }
    if (changed_drive && previous[1] == ':') {
        _chdrive(toupper((unsigned char)previous[0]) - 'A' + 1);
        chdir(previous);
    }
    return 0;
}

static void reset_input_cursor(DialogControl *control)
{
    control->cursor = strlen(control->text);
    control->scroll = 0;
}

static void add_name(char names[][DOS_NAME_CAP], unsigned *count,
                     unsigned max_count, const char *name)
{
    if (*count >= max_count) {
        return;
    }
    strncpy(names[*count], name, DOS_NAME_CAP - 1);
    names[*count][DOS_NAME_CAP - 1] = '\0';
    ++*count;
}

static void refresh_lists(void)
{
    unsigned result;
    unsigned dir_sort_first = 0;
    int files_truncated = 0;
    int dirs_truncated = 0;
    int search_started = 0;
    DialogControl *control;

    file_count = 0;
    dir_count = 0;
    getcwd(path_text, sizeof(path_text));

    if (!at_root(path_text)) {
        add_name(dir_names, &dir_count, DIR_LIST_MAX, "..");
        dir_sort_first = 1;
    }

    result = _dos_findfirst("*.*",
                            _A_NORMAL | _A_RDONLY | _A_ARCH | _A_SUBDIR,
                            &find_data);
    search_started = result == 0;
    while (result == 0) {
        if (find_data.attrib & _A_SUBDIR) {
            if (strcmp(find_data.name, ".") != 0 &&
                strcmp(find_data.name, "..") != 0) {
                if (dir_count < DIR_LIST_MAX) {
                    add_name(dir_names, &dir_count,
                             DIR_LIST_MAX, find_data.name);
                } else {
                    dirs_truncated = 1;
                }
            }
        } else {
            if (file_count < FILE_LIST_MAX) {
                add_name(file_names, &file_count,
                         FILE_LIST_MAX, find_data.name);
            } else {
                files_truncated = 1;
            }
        }
        result = _dos_findnext(&find_data);
    }
    if (search_started) {
        _dos_findclose(&find_data);
    }

    sort_names(file_names, 0, file_count);
    sort_names(dir_names, dir_sort_first, dir_count);

    control = dialog_get_control(&browser_dialog, ID_PATH);
    reset_input_cursor(control);
    control = dialog_get_control(&browser_dialog, ID_FILES);
    dialog_set_list(control, &file_names[0][0], file_count, DOS_NAME_CAP);
    control = dialog_get_control(&browser_dialog, ID_DIRS);
    dialog_set_list(control, &dir_names[0][0], dir_count, DOS_NAME_CAP);

    if (files_truncated || dirs_truncated) {
        strcpy(help_text, "Directory is large; only the first entries are shown.");
    } else {
        strcpy(help_text, "Tab switches  Enter selects  Esc cancels  Path accepts drives");
    }
    dialog_flush_input();
}

static void select_file_name(const char *name)
{
    DialogControl *files;
    unsigned i;

    files = dialog_get_control(&browser_dialog, ID_FILES);
    for (i = 0; i < file_count; ++i) {
        if (name_compare(file_names[i], name) == 0) {
            files->selected = i;
            return;
        }
    }
}

static void copy_selected_file(void)
{
    DialogControl *files;
    DialogControl *name;

    files = dialog_get_control(&browser_dialog, ID_FILES);
    if (files->item_count == 0 || files->selected >= file_count) {
        return;
    }
    strcpy(name_text, file_names[files->selected]);
    name = dialog_get_control(&browser_dialog, ID_NAME);
    reset_input_cursor(name);
}

static int navigate_to(const char *path)
{
    if (!change_directory(path)) {
        dialog_alert("Directory Error", "Cannot open the selected directory.");
        getcwd(path_text, sizeof(path_text));
        reset_input_cursor(dialog_get_control(&browser_dialog, ID_PATH));
        return 0;
    }
    refresh_lists();
    return 1;
}

static int selected_is_directory(const char *name)
{
    unsigned result;

    result = _dos_findfirst(name, _A_SUBDIR, &find_data);
    if (result != 0) {
        return 0;
    }
    _dos_findclose(&find_data);
    return (find_data.attrib & _A_SUBDIR) != 0;
}

static int file_exists(const char *name)
{
    unsigned result;

    result = _dos_findfirst(name,
                            _A_NORMAL | _A_RDONLY | _A_HIDDEN |
                            _A_SYSTEM | _A_ARCH,
                            &find_data);
    if (result != 0) {
        return 0;
    }
    _dos_findclose(&find_data);
    return (find_data.attrib & _A_SUBDIR) == 0;
}

static char *last_path_separator(char *path)
{
    char *slash;
    char *backslash;

    slash = strrchr(path, '/');
    backslash = strrchr(path, '\\');
    if (slash == 0) return backslash;
    if (backslash == 0) return slash;
    return slash > backslash ? slash : backslash;
}

static void prepare_initial_name(const char *initial_name)
{
    char initial_copy[PATH_CAP];
    char directory[PATH_CAP];
    char *separator;

    name_text[0] = '\0';
    if (initial_name == 0 || initial_name[0] == '\0') {
        return;
    }
    strncpy(initial_copy, initial_name, sizeof(initial_copy) - 1);
    initial_copy[sizeof(initial_copy) - 1] = '\0';
    separator = last_path_separator(initial_copy);
    if (separator != 0) {
        strncpy(name_text, separator + 1, sizeof(name_text) - 1);
        name_text[sizeof(name_text) - 1] = '\0';
        if (separator == initial_copy) {
            directory[0] = *separator;
            directory[1] = '\0';
            change_directory(directory);
        } else {
            *separator = '\0';
            strcpy(directory, initial_copy);
            if (strlen(directory) == 2 && directory[1] == ':') {
                strcat(directory, "\\");
            }
            change_directory(directory);
        }
    } else if (strlen(initial_copy) >= 2 && initial_copy[1] == ':') {
        directory[0] = initial_copy[0];
        directory[1] = ':';
        directory[2] = '\0';
        change_directory(directory);
        strncpy(name_text, initial_copy + 2, sizeof(name_text) - 1);
        name_text[sizeof(name_text) - 1] = '\0';
    } else {
        strncpy(name_text, initial_copy, sizeof(name_text) - 1);
        name_text[sizeof(name_text) - 1] = '\0';
    }
}

static int split_name_path(void)
{
    char copy[NAME_CAP];
    char directory[NAME_CAP];
    char *separator;

    strncpy(copy, name_text, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';
    separator = last_path_separator(copy);
    if (separator != 0) {
        strncpy(name_text, separator + 1, sizeof(name_text) - 1);
        name_text[sizeof(name_text) - 1] = '\0';
        if (separator == copy) {
            directory[0] = *separator;
            directory[1] = '\0';
            if (!navigate_to(directory)) {
                return 0;
            }
        } else {
            *separator = '\0';
            strcpy(directory, copy);
            if (strlen(directory) == 2 && directory[1] == ':') {
                strcat(directory, "\\");
            }
            if (!navigate_to(directory)) {
                return 0;
            }
        }
    } else if (strlen(copy) >= 2 && copy[1] == ':') {
        directory[0] = copy[0];
        directory[1] = ':';
        directory[2] = '\0';
        if (!navigate_to(directory)) {
            return 0;
        }
        strcpy(name_text, copy + 2);
    }
    reset_input_cursor(dialog_get_control(&browser_dialog, ID_NAME));
    return 1;
}

static int build_selected_path(char *selected_path, unsigned selected_cap)
{
    unsigned len;

    if (getcwd(selected_path, selected_cap) == 0) {
        return 0;
    }
    len = strlen(selected_path);
    if (len > 0 && selected_path[len - 1] != '\\' &&
        selected_path[len - 1] != '/') {
        if (len + 1 >= selected_cap) return 0;
        selected_path[len++] = '\\';
        selected_path[len] = '\0';
    }
    if (len + strlen(name_text) >= selected_cap) {
        return 0;
    }
    strcat(selected_path, name_text);
    return 1;
}

static int accept_name(int mode, char *selected_path, unsigned selected_cap)
{
    if (name_text[0] == '\0') {
        dialog_alert("File Name", "Enter or select a file name.");
        return 0;
    }
    if (strchr(name_text, '*') != 0 || strchr(name_text, '?') != 0) {
        dialog_alert("File Name", "Wildcards are not valid for this operation.");
        return 0;
    }
    if (!split_name_path()) {
        return 0;
    }
    if (name_text[0] == '\0') {
        return 0;
    }
    if (selected_is_directory(name_text)) {
        navigate_to(name_text);
        name_text[0] = '\0';
        reset_input_cursor(dialog_get_control(&browser_dialog, ID_NAME));
        return 0;
    }
    if (mode == FILE_DIALOG_OPEN && !file_exists(name_text)) {
        dialog_alert("Open Error", "The selected file does not exist.");
        return 0;
    }
    if (mode == FILE_DIALOG_SAVE && file_exists(name_text) &&
        !dialog_confirm("Confirm Save", "The file already exists. Replace it?",
                        " Replace", " Cancel")) {
        return 0;
    }
    if (!build_selected_path(selected_path, selected_cap)) {
        dialog_alert("Path Error", "The selected path is too long.");
        return 0;
    }
    return 1;
}

static void build_browser_dialog(int mode)
{
    const char *title = mode == FILE_DIALOG_SAVE ? "Save Markdown File" :
                                                    "Open Markdown File";
    const char *action = mode == FILE_DIALOG_SAVE ? " Save" : " Open";

    dialog_init(&browser_dialog, title, 2, 3, 74, 22);
    dialog_add_label(&browser_dialog, 2, 2, 6, "Path:");
    dialog_add_input(&browser_dialog, ID_PATH, 2, 8, 63,
                     path_text, sizeof(path_text));
    dialog_add_label(&browser_dialog, 4, 2, 6, "Name:");
    dialog_add_input(&browser_dialog, ID_NAME, 4, 8, 63,
                     name_text, sizeof(name_text));
    dialog_add_label(&browser_dialog, 6, 2, 32, "Files");
    dialog_add_label(&browser_dialog, 6, 38, 32, "Directories");
    dialog_add_list(&browser_dialog, ID_FILES, 7, 2, 34, 10);
    dialog_add_list(&browser_dialog, ID_DIRS, 7, 38, 34, 10);
    dialog_add_label(&browser_dialog, 18, 2, 68, help_text);
    dialog_add_button(&browser_dialog, ID_ACTION, 20, 24, 11, action);
    dialog_add_button(&browser_dialog, ID_CANCEL, 20, 39, 11, " Cancel");
    dialog_set_focus(&browser_dialog,
                     mode == FILE_DIALOG_SAVE ? ID_NAME : ID_FILES);
}

int file_dialog_run(int mode, const char *initial_name,
                    char *selected_path, unsigned selected_cap)
{
    DialogEvent event;
    DialogControl *control;
    unsigned index;
    int redraw_all;

    if (getcwd(original_path, sizeof(original_path)) == 0) {
        dialog_alert("Directory Error", "Cannot read the current directory.");
        return 0;
    }
    prepare_initial_name(initial_name);
    build_browser_dialog(mode);
    refresh_lists();
    select_file_name(name_text);
    dialog_draw(&browser_dialog);

    for (;;) {
        redraw_all = 0;
        dialog_read_event(&browser_dialog, &event);
        if (event.type == DIALOG_EVENT_CANCEL ||
            (event.type == DIALOG_EVENT_ACTIVATE &&
             event.control_id == ID_CANCEL)) {
            change_directory(original_path);
            return 0;
        }

        if (event.type == DIALOG_EVENT_CHANGE &&
            event.control_id == ID_FILES) {
            copy_selected_file();
            dialog_redraw_control(&browser_dialog, ID_NAME);
        } else if (event.type == DIALOG_EVENT_ACTIVATE &&
                   event.control_id == ID_PATH) {
            navigate_to(path_text);
            redraw_all = 1;
        } else if (event.type == DIALOG_EVENT_ACTIVATE &&
                   event.control_id == ID_DIRS) {
            control = dialog_get_control(&browser_dialog, ID_DIRS);
            index = control->selected;
            if (index < dir_count) {
                navigate_to(dir_names[index]);
            }
            redraw_all = 1;
        } else if (event.type == DIALOG_EVENT_ACTIVATE &&
                   event.control_id == ID_FILES) {
            copy_selected_file();
            if (accept_name(mode, selected_path, selected_cap)) {
                change_directory(original_path);
                return 1;
            }
            redraw_all = 1;
        } else if (event.type == DIALOG_EVENT_ACTIVATE &&
                   (event.control_id == ID_NAME ||
                    event.control_id == ID_ACTION)) {
            if (accept_name(mode, selected_path, selected_cap)) {
                change_directory(original_path);
                return 1;
            }
            redraw_all = 1;
        }
        if (redraw_all) {
            dialog_draw(&browser_dialog);
        }
    }
}
