#include "vga12.h"

#include <conio.h>
#include <dos.h>
#include <string.h>

#define VGA_SEGMENT 0xA000
#define VGA_BYTES_PER_LINE 80
#define VGA_PLANE_BYTES 38400U
#define VGA_SEQUENCE_INDEX 0x3C4
#define VGA_SEQUENCE_DATA 0x3C5
#define VGA_GRAPHICS_INDEX 0x3CE
#define VGA_GRAPHICS_DATA 0x3CF
#define VGA_ATTRIBUTE_INDEX_DATA 0x3C0
#define VGA_INPUT_STATUS_1 0x3DA
#define VGA_DAC_WRITE_INDEX 0x3C8
#define VGA_DAC_DATA 0x3C9
#define VGA_MAX_GLYPH_BYTES 33

static volatile unsigned char far *vga_memory =
    (volatile unsigned char far *)MK_FP(VGA_SEGMENT, 0x0000);

static void sequence_register(unsigned char index, unsigned char value)
{
    outp(VGA_SEQUENCE_INDEX, index);
    outp(VGA_SEQUENCE_DATA, value);
}

static void graphics_register(unsigned char index, unsigned char value)
{
    outp(VGA_GRAPHICS_INDEX, index);
    outp(VGA_GRAPHICS_DATA, value);
}

static unsigned char read_graphics_register(unsigned char index)
{
    outp(VGA_GRAPHICS_INDEX, index);
    return (unsigned char)inp(VGA_GRAPHICS_DATA);
}

static void prepare_mask_writes(unsigned char color)
{
    unsigned char mode;

    sequence_register(2, 0x0f);
    graphics_register(0, color & 0x0f);
    graphics_register(1, 0x0f);
    graphics_register(3, 0x00);
    mode = read_graphics_register(5);
    graphics_register(5, mode & 0xfc);
    graphics_register(8, 0xff);
}

static void write_mask(unsigned offset, unsigned char mask)
{
    unsigned char latch;

    if (mask == 0) {
        return;
    }
    graphics_register(8, mask);
    latch = vga_memory[offset];
    vga_memory[offset] = latch;
}

int vga12_enter(void)
{
    union REGS regs;

    regs.x.ax = 0x1a00;
    int86(0x10, &regs, &regs);
    if (regs.h.al != 0x1a ||
        (regs.h.bl != 0x07 && regs.h.bl != 0x08)) {
        return 0;
    }

    regs.h.ah = 0x00;
    regs.h.al = 0x12;
    int86(0x10, &regs, &regs);
    regs.h.ah = 0x0f;
    int86(0x10, &regs, &regs);
    return regs.h.al == 0x12;
}

void vga12_leave(void)
{
    union REGS regs;

    regs.h.ah = 0x00;
    regs.h.al = 0x03;
    int86(0x10, &regs, &regs);
}

void vga12_set_palette(const unsigned char *rgb)
{
    unsigned i;

    for (i = 0; i < 16; ++i) {
        (void)inp(VGA_INPUT_STATUS_1);
        outp(VGA_ATTRIBUTE_INDEX_DATA, i);
        outp(VGA_ATTRIBUTE_INDEX_DATA, i);
    }
    (void)inp(VGA_INPUT_STATUS_1);
    outp(VGA_ATTRIBUTE_INDEX_DATA, 0x20);

    outp(VGA_DAC_WRITE_INDEX, 0);
    for (i = 0; i < 16U * 3U; ++i) {
        outp(VGA_DAC_DATA, rgb[i] & 0x3f);
    }
}

void vga12_clear(unsigned char color)
{
    unsigned plane;
    unsigned char value;

    graphics_register(1, 0x00);
    graphics_register(3, 0x00);
    graphics_register(5, 0x00);
    graphics_register(8, 0xff);
    for (plane = 0; plane < 4; ++plane) {
        sequence_register(2, (unsigned char)(1U << plane));
        value = (color & (1U << plane)) ? 0xff : 0x00;
        _fmemset((void far *)vga_memory, value, VGA_PLANE_BYTES);
    }
    prepare_mask_writes(color);
}

void vga12_fill_rect(int x, int y, int width, int height,
                     unsigned char color)
{
    int left;
    int right;
    int first_byte;
    int last_byte;
    int row;
    int byte_index;
    unsigned char first_mask;
    unsigned char last_mask;
    unsigned char mask;

    if (width <= 0 || height <= 0 || x >= VGA12_WIDTH ||
        y >= VGA12_HEIGHT || x + width <= 0 || y + height <= 0) {
        return;
    }
    left = x < 0 ? 0 : x;
    right = x + width > VGA12_WIDTH ? VGA12_WIDTH : x + width;
    if (y < 0) {
        height += y;
        y = 0;
    }
    if (y + height > VGA12_HEIGHT) {
        height = VGA12_HEIGHT - y;
    }

    first_byte = left >> 3;
    last_byte = (right - 1) >> 3;
    first_mask = (unsigned char)(0xffU >> (left & 7));
    last_mask = (unsigned char)(0xffU << (7 - ((right - 1) & 7)));
    prepare_mask_writes(color);
    for (row = y; row < y + height; ++row) {
        for (byte_index = first_byte; byte_index <= last_byte; ++byte_index) {
            mask = 0xff;
            if (byte_index == first_byte) {
                mask &= first_mask;
            }
            if (byte_index == last_byte) {
                mask &= last_mask;
            }
            write_mask((unsigned)row * VGA_BYTES_PER_LINE +
                       (unsigned)byte_index,
                       mask);
        }
    }
}

void vga12_hline(int x, int y, int width, unsigned char color)
{
    vga12_fill_rect(x, y, width, 1, color);
}

void vga12_blit_glyph(const FontGlyph *glyph, int x, int baseline,
                      const unsigned char colors[4])
{
    unsigned char masks[VGA_MAX_GLYPH_BYTES];
    int left;
    int top;
    int source_row;
    int source_column;
    int screen_x;
    int screen_y;
    int first_byte;
    int last_byte;
    int byte_count;
    int mask_index;
    unsigned draw_level;
    const unsigned char *source;

    if (glyph == NULL || glyph->width == 0 || glyph->height == 0) {
        return;
    }
    left = x + glyph->x_bearing;
    top = baseline - glyph->top_bearing;
    if (left >= VGA12_WIDTH || left + glyph->width <= 0 ||
        top >= VGA12_HEIGHT || top + glyph->height <= 0) {
        return;
    }

    for (draw_level = glyph->bits_per_pixel == 1 ? 3U : 1U;
         draw_level <= 3U; ++draw_level) {
        unsigned prior_level;
        int duplicate_color = 0;

        if (colors[draw_level] == colors[0]) {
            continue;
        }
        for (prior_level = 1; prior_level < draw_level; ++prior_level) {
            if (colors[prior_level] != colors[0] &&
                colors[prior_level] == colors[draw_level]) {
                duplicate_color = 1;
                break;
            }
        }
        if (duplicate_color) {
            continue;
        }

        prepare_mask_writes(colors[draw_level]);
        for (source_row = 0; source_row < glyph->height; ++source_row) {
            screen_y = top + source_row;
            if (screen_y < 0 || screen_y >= VGA12_HEIGHT) {
                continue;
            }
            first_byte = left < 0 ? 0 : left >> 3;
            last_byte = left + glyph->width - 1;
            if (last_byte >= VGA12_WIDTH) {
                last_byte = VGA12_WIDTH - 1;
            }
            last_byte >>= 3;
            byte_count = last_byte - first_byte + 1;
            if (byte_count <= 0 || byte_count > VGA_MAX_GLYPH_BYTES) {
                continue;
            }
            memset(masks, 0, (unsigned)byte_count);
            source = glyph->bitmap +
                     (unsigned)source_row * glyph->row_bytes;
            for (source_column = 0; source_column < glyph->width;
                 ++source_column) {
                unsigned source_level;

                if (glyph->bits_per_pixel == 1) {
                    source_level =
                        (source[source_column >> 3] &
                         (0x80U >> (source_column & 7))) != 0 ? 3U : 0U;
                } else {
                    source_level =
                        (source[source_column >> 2] >>
                         (6U - ((unsigned)source_column & 3U) * 2U)) & 3U;
                }
                if (source_level == 0 ||
                    colors[source_level] != colors[draw_level]) {
                    continue;
                }
                screen_x = left + source_column;
                if (screen_x >= 0 && screen_x < VGA12_WIDTH) {
                    masks[(screen_x >> 3) - first_byte] |=
                        (unsigned char)(0x80U >> (screen_x & 7));
                }
            }
            for (mask_index = 0; mask_index < byte_count; ++mask_index) {
                write_mask((unsigned)screen_y * VGA_BYTES_PER_LINE +
                           (unsigned)(first_byte + mask_index),
                           masks[mask_index]);
            }
        }
    }
}
