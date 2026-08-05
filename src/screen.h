#ifndef SCREEN_H
#define SCREEN_H

#include "app.h"

void screen_set_mode_80x25(void);
void screen_redraw(AppState *app);
void screen_redraw_cursor_line(AppState *app);
void screen_redraw_dirty_range(AppState *app);
void screen_redraw_status(AppState *app);
void screen_place_cursor(const AppState *app);
int screen_ensure_cursor_visible(AppState *app);
DocPos screen_visual_cursor_column(const AppState *app);
int screen_move_visual_row(AppState *app, int direction,
                           DocPos wanted_column, DocPos *new_pos);
void screen_shift_view_rows(AppState *app, int direction, unsigned rows);

#endif
