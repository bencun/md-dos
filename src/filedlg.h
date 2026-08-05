#ifndef FILEDIALOG_H
#define FILEDIALOG_H

enum FileDialogMode {
    FILE_DIALOG_OPEN,
    FILE_DIALOG_SAVE
};

int file_dialog_run(int mode, const char *initial_name,
                    char *selected_path, unsigned selected_cap);

#endif
