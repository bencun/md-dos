#ifndef VGA12_H
#define VGA12_H

#include "fontpack.h"

#define VGA12_WIDTH 640
#define VGA12_HEIGHT 480

int vga12_enter(void);
void vga12_leave(void);
void vga12_set_palette(const unsigned char *rgb);
void vga12_clear(unsigned char color);
void vga12_fill_rect(int x, int y, int width, int height,
                     unsigned char color);
void vga12_hline(int x, int y, int width, unsigned char color);
void vga12_blit_glyph(const FontGlyph *glyph, int x, int baseline,
                      const unsigned char colors[4]);

#endif
