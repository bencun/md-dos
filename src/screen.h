#ifndef SCREEN_H
#define SCREEN_H

#include "app.h"

void screen_set_mode_80x25(void);
void screen_redraw(AppState *app);
void screen_place_cursor(const AppState *app);
int screen_ensure_cursor_visible(AppState *app);

#endif
