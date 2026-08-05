#ifndef EDITOR_H
#define EDITOR_H

#include "app.h"

void editor_init(AppState *app);
void editor_handle_key(AppState *app, int key);
void editor_handle_input(AppState *app, int ascii, int scan);

#endif
