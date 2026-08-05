#ifndef FILEIO_H
#define FILEIO_H

#include "app.h"

void file_load(AppState *app);
void file_open_dialog(AppState *app);
int file_save_dialog(AppState *app);
int file_request_exit(AppState *app);

#endif
