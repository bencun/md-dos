#include "screen.h"

#include "markdown.h"

#include <conio.h>
#include <dos.h>
#include <stdio.h>
#include <string.h>

#define GRAPHICS_COLS 80
#define GRAPHICS_ROWS 40
#define GLYPH_W 8
#define GLYPH_H 12
#define VGA_BYTES_PER_ROW 80
#define VGA_PLANE_BYTES 38400
#define GSTYLE_BOLD 1
#define GSTYLE_ITALIC 2
#define LINE_SCROLL_RIGHT 0x10
#define LINE_SCROLL_LEFT 0x11

typedef struct LineRenderInfo {
    unsigned len;
    unsigned content_start;
    int heading_level;
    int list_line;
    int quote_line;
    int rule_line;
} LineRenderInfo;

typedef struct ScreenLineCache {
    DocPos start;
    DocPos next;
    DocPos line_start;
    DocPos text_start;
    DocPos text_end;
    MarkdownState state;
    unsigned char continuation_style;
    unsigned char continuation_inline;
    unsigned char continuation_reset;
    unsigned char first_segment;
    unsigned char last_segment;
    int row;
    int height;
} ScreenLineCache;

typedef struct TextSegment {
    DocPos line_start;
    DocPos start;
    DocPos end;
    DocPos next;
    int first;
    int last;
} TextSegment;

typedef struct MarkdownSegmentContext {
    unsigned char style;
    unsigned char apply_inline;
    unsigned char reset_at_end;
} MarkdownSegmentContext;

typedef struct ScreenTheme {
    unsigned char edit;
    unsigned char markup;
    unsigned char heading1;
    unsigned char heading2;
    unsigned char heading3;
    unsigned char bold;
    unsigned char italic;
    unsigned char code;
    unsigned char list_marker;
    unsigned char quote_marker;
    unsigned char quote_text;
    unsigned char rule;
    unsigned char link;
    unsigned char link_dest;
    unsigned char selection;
    unsigned char chrome;
} ScreenTheme;

static const ScreenTheme light_theme = {
    0x17, 0x18, 0x1f, 0x1e, 0x1b, 0x1f, 0x1b, 0x1a,
    0x1e, 0x18, 0x19, 0x18, 0x1d, 0x1a, 0x71, 0x70
};

static const ScreenTheme dark_theme = {
    0x07, 0x08, 0x0f, 0x0e, 0x0b, 0x0f, 0x0b, 0x0a,
    0x0e, 0x08, 0x09, 0x08, 0x0d, 0x0a, 0x70, 0x17
};

static int graphics_active = 0;
static int last_cursor_row = -1;
static int last_cursor_col = -1;
static unsigned char far *font8x8 = 0;
static ScreenLineCache view_cache[GRAPHICS_ROWS];
static int view_cache_count = 0;
static int view_cache_valid = 0;
static int view_cache_graphics = 0;
static int view_cache_highlighting = 0;
static int view_cache_wrapping = 0;
static DocPos view_cache_top = 0;
static DocPos view_cache_doc_len = 0;
static unsigned long view_cache_revision = 0;
static DocPos visibility_ring[GRAPHICS_ROWS];
static DocPos visibility_line_ring[GRAPHICS_ROWS];
static unsigned short text_row_cells[SCREEN_COLS];

static const ScreenTheme *theme_for_app(const AppState *app)
{
    return app->dark_theme ? &dark_theme : &light_theme;
}

static int find_cached_line(DocPos start)
{
    int i;

    for (i = 0; i < view_cache_count; ++i) {
        if (view_cache[i].start == start) {
            return i;
        }
    }
    return -1;
}

static int adjust_cache_for_simple_edit(const AppState *app)
{
    long delta;
    int edit_line;
    int i;

    if (!view_cache_valid || view_cache_graphics || view_cache_wrapping ||
        app->graphics_mode ||
        view_cache_top != app->view_top || !app->line_dirty ||
        app->screen_dirty || app->doc.revision != view_cache_revision + 1) {
        return 0;
    }

    delta = (long)doc_len(&app->doc) - (long)view_cache_doc_len;
    if (delta != 1 && delta != -1) {
        return 0;
    }

    edit_line = find_cached_line(app->dirty_start);
    if (edit_line < 0) {
        for (i = 0; i < view_cache_count; ++i) {
            if (app->dirty_start >= view_cache[i].start &&
                app->dirty_start < view_cache[i].next) {
                edit_line = i;
                break;
            }
        }
    }
    if (edit_line < 0) {
        return 0;
    }

    view_cache[edit_line].next =
        (DocPos)((long)view_cache[edit_line].next + delta);
    for (i = edit_line + 1; i < view_cache_count; ++i) {
        view_cache[i].start =
            (DocPos)((long)view_cache[i].start + delta);
        view_cache[i].next =
            (DocPos)((long)view_cache[i].next + delta);
    }
    view_cache_revision = app->doc.revision;
    view_cache_doc_len = doc_len(&app->doc);
    return 1;
}

static int screen_rows_for_app(const AppState *app)
{
    return app->graphics_mode ? GRAPHICS_ROWS : SCREEN_ROWS;
}

static int status_row_for_app(const AppState *app)
{
    return screen_rows_for_app(app);
}

static void load_rom_font(void)
{
    union REGPACK regs;

    if (font8x8 != 0) {
        return;
    }

    regs.w.ax = 0x1130;
    regs.h.bh = 0x03;
    intr(0x10, &regs);
    font8x8 = (unsigned char far *)MK_FP(regs.w.es, regs.w.bp);
}

static void set_write_plane(int plane)
{
    outp(0x3c4, 0x02);
    outp(0x3c5, 1 << plane);
}

static void restore_write_planes(void)
{
    outp(0x3c4, 0x02);
    outp(0x3c5, 0x0f);
}

static void clear_graphics_screen(void)
{
    unsigned char far *video = (unsigned char far *)MK_FP(0xA000, 0x0000);
    unsigned offset;
    int plane;

    for (plane = 0; plane < 4; ++plane) {
        set_write_plane(plane);
        for (offset = 0; offset < VGA_PLANE_BYTES; ++offset) {
            video[offset] = 0x00;
        }
    }
    restore_write_planes();
}

static void set_mode_12h(void)
{
    union REGS regs;

    regs.h.ah = 0x00;
    regs.h.al = 0x12;
    int86(0x10, &regs, &regs);
    graphics_active = 1;
    last_cursor_row = -1;
    last_cursor_col = -1;
    load_rom_font();
    clear_graphics_screen();
}

static void apply_display_mode(const AppState *app)
{
    if (app->graphics_mode && !graphics_active) {
        set_mode_12h();
    } else if (!app->graphics_mode && graphics_active) {
        screen_set_mode_80x25();
    }
}

static void set_cursor_pos(int row, int col)
{
    union REGS regs;

    regs.h.ah = 0x02;
    regs.h.bh = 0x00;
    regs.h.dh = (unsigned char)(row - 1);
    regs.h.dl = (unsigned char)(col - 1);
    int86(0x10, &regs, &regs);
}

static void write_char_attr(int row, int col, char ch, int attr)
{
    unsigned offset;
    unsigned char far *video = (unsigned char far *)MK_FP(0xB800, 0x0000);

    if (row < 1 || row > SCREEN_ROWS || col < 1 || col > SCREEN_COLS) {
        return;
    }

    offset = (unsigned)(((row - 1) * SCREEN_COLS + (col - 1)) * 2);
    video[offset] = (unsigned char)ch;
    video[offset + 1] = (unsigned char)attr;
}

static void blit_text_row(int row, const unsigned short *cells)
{
    unsigned short far *video =
        (unsigned short far *)MK_FP(0xB800, (row - 1) * SCREEN_COLS * 2);
    unsigned col;

    for (col = 0; col < SCREEN_COLS; ++col) {
        video[col] = cells[col];
    }
}

static int graphics_attr(int attr)
{
    switch (attr) {
    case 0x17:
        return 0x1f;
    case 0x18:
        return 0x17;
    case 0x1f:
        return 0x1e;
    case 0x1e:
        return 0x1b;
    case 0x1b:
        return 0x1d;
    case 0x1a:
        return 0x1a;
    case 0x19:
        return 0x17;
    case 0x71:
        return 0x70;
    default:
        return attr;
    }
}

static unsigned expand_glyph_bits(unsigned char bits)
{
    unsigned out = 0;
    int bit;

    for (bit = 0; bit < 8; ++bit) {
        if (bits & (0x80 >> bit)) {
            out |= (unsigned)(0xc000 >> (bit * 2));
        }
    }

    return out;
}

static void write_graphics_styled_char_attr(int row,
                                            int col,
                                            char ch,
                                            int attr,
                                            int style,
                                            int scale_x,
                                            int scale_y)
{
    unsigned char far *video = (unsigned char far *)MK_FP(0xA000, 0x0000);
    unsigned char glyph_bits;
    unsigned char out_bits;
    unsigned glyph_mask;
    unsigned out_word;
    unsigned char fg;
    unsigned char bg;
    unsigned offset;
    int x;
    int y;
    int plane;
    int out_y;
    int font_y;
    int total_h;
    int italic_shift;

    if (font8x8 == 0) {
        load_rom_font();
    }
    if (font8x8 == 0) {
        return;
    }

    if (row < 1 || row > GRAPHICS_ROWS || col < 1 || col > GRAPHICS_COLS) {
        return;
    }
    if (scale_x < 1) {
        scale_x = 1;
    }
    if (scale_y < 1) {
        scale_y = 1;
    }
    if (scale_x > 2) {
        scale_x = 2;
    }
    if (scale_y > 2) {
        scale_y = 2;
    }
    if (col + scale_x - 1 > GRAPHICS_COLS) {
        return;
    }

    attr = graphics_attr(attr);
    fg = (unsigned char)(attr & 0x0f);
    bg = (unsigned char)((attr >> 4) & 0x0f);

    x = (col - 1) * GLYPH_W;
    y = (row - 1) * GLYPH_H;
    total_h = GLYPH_H * scale_y;
    if (y + total_h > 480) {
        total_h = 480 - y;
    }

    for (plane = 0; plane < 4; ++plane) {
        set_write_plane(plane);
        for (out_y = 0; out_y < total_h; ++out_y) {
            font_y = (out_y * 8) / total_h;
            glyph_bits = font8x8[((unsigned char)ch * 8) + font_y];
            if (style & GSTYLE_ITALIC) {
                italic_shift = (total_h - 1 - out_y) / 8;
                glyph_bits = (unsigned char)(glyph_bits >> italic_shift);
            }
            if (style & GSTYLE_BOLD) {
                glyph_bits = (unsigned char)(glyph_bits | (glyph_bits >> 1));
            }

            offset = (unsigned)((y + out_y) * VGA_BYTES_PER_ROW + (x / 8));
            if (scale_x == 1) {
                out_bits = (bg & (1 << plane)) ? 0xff : 0x00;
                if (fg & (1 << plane)) {
                    out_bits |= glyph_bits;
                } else {
                    out_bits &= (unsigned char)~glyph_bits;
                }
                video[offset] = out_bits;
            } else {
                glyph_mask = expand_glyph_bits(glyph_bits);
                out_word = (bg & (1 << plane)) ? 0xffff : 0x0000;
                if (fg & (1 << plane)) {
                    out_word |= glyph_mask;
                } else {
                    out_word &= (unsigned)~glyph_mask;
                }
                video[offset] = (unsigned char)(out_word >> 8);
                video[offset + 1] = (unsigned char)(out_word & 0xff);
            }
        }
    }
    restore_write_planes();
}

static void write_graphics_char_attr(int row, int col, char ch, int attr)
{
    write_graphics_styled_char_attr(row, col, ch, attr, 0, 1, 1);
}

static void write_cell_attr(int row, int col, char ch, int attr)
{
    if (graphics_active) {
        write_graphics_char_attr(row, col, ch, attr);
    } else {
        write_char_attr(row, col, ch, attr);
    }
}

static void fill_row(int row, int attr)
{
    int col;
    int cols = graphics_active ? GRAPHICS_COLS : SCREEN_COLS;

    for (col = 0; col < cols; ++col) {
        write_cell_attr(row, col + 1, ' ', attr);
    }
}

static void draw_padded(int row, int col, const char *text, int width, int attr)
{
    int i;
    int ended = 0;

    for (i = 0; i < width; ++i) {
        if (!ended && text[i] != '\0') {
            write_cell_attr(row, col + i, text[i], attr);
        } else {
            ended = 1;
            write_cell_attr(row, col + i, ' ', attr);
        }
    }
}

static DocPos line_start_before(const AppState *app, DocPos pos)
{
    return doc_line_start_before((Document *)&app->doc, pos);
}

static DocPos next_line_start(const AppState *app, DocPos pos)
{
    return doc_next_line((Document *)&app->doc, pos);
}

static int pos_is_selected(const AppState *app, DocPos pos)
{
    DocPos start;
    DocPos end;

    if (!app->selection_active || app->sel_anchor == app->cursor_pos) {
        return 0;
    }

    if (app->sel_anchor < app->cursor_pos) {
        start = app->sel_anchor;
        end = app->cursor_pos;
    } else {
        start = app->cursor_pos;
        end = app->sel_anchor;
    }

    return pos >= start && pos < end;
}

static int line_starts_with(const char *line, unsigned len, const char *prefix)
{
    unsigned i = 0;

    while (prefix[i] != '\0') {
        if (i >= len || line[i] != prefix[i]) {
            return 0;
        }
        ++i;
    }

    return 1;
}

static int is_rule_line(const char *line, unsigned len)
{
    unsigned i;
    unsigned marks = 0;

    for (i = 0; i < len; ++i) {
        if (line[i] == '-') {
            ++marks;
        } else if (line[i] != ' ') {
            return 0;
        }
    }

    return marks >= 3;
}

static void analyze_line(const char *line, unsigned len, LineRenderInfo *info)
{
    unsigned hashes = 0;

    info->len = len;
    info->content_start = 0;
    info->heading_level = 0;
    info->list_line = 0;
    info->quote_line = 0;
    info->rule_line = 0;

    if (len == 0) {
        return;
    }

    if (is_rule_line(line, len)) {
        info->rule_line = 1;
        return;
    }

    while (hashes < len && hashes < 6 && line[hashes] == '#') {
        ++hashes;
    }
    if (hashes > 0 && hashes < len && line[hashes] == ' ') {
        info->heading_level = (int)hashes;
        info->content_start = hashes + 1;
        return;
    }

    if (line_starts_with(line, len, "- ")) {
        info->list_line = 1;
        info->content_start = 2;
        return;
    }

    if (line_starts_with(line, len, "> ")) {
        info->quote_line = 1;
        info->content_start = 2;
    }
}

static int graphics_line_height_for_info(const LineRenderInfo *info)
{
    if (info->heading_level == 1 || info->heading_level == 2) {
        return 2;
    }

    return 1;
}

static DocPos read_line(const AppState *app,
                        DocPos pos,
                        char *line,
                        unsigned *len)
{
    return doc_read_line((Document *)&app->doc, pos, line, SCREEN_COLS, len);
}

static unsigned read_line_prefix(const AppState *app,
                                 DocPos pos,
                                 char *line)
{
    unsigned len;
    unsigned i;

    len = doc_read((Document *)&app->doc, pos, line, SCREEN_COLS);
    for (i = 0; i < len; ++i) {
        if (line[i] == '\n') {
            return i;
        }
    }
    return len;
}

static int text_wrap_active(const AppState *app)
{
    return app->wrapping_enabled && !app->graphics_mode;
}

static DocPos line_content_end(const AppState *app,
                               DocPos line_start,
                               DocPos line_next)
{
    char ch;

    if (line_next > line_start &&
        doc_get_byte((Document *)&app->doc, line_next - 1, &ch) &&
        ch == '\n') {
        return line_next - 1;
    }
    return line_next;
}

static void layout_text_segment(const AppState *app,
                                DocPos line_start,
                                DocPos segment_start,
                                int word_wrap,
                                TextSegment *segment)
{
    char bytes[SCREEN_COLS + 1];
    unsigned got;
    unsigned i;
    unsigned take;
    unsigned last_space = SCREEN_COLS + 1;
    DocPos length = doc_len(&app->doc);

    segment->line_start = line_start;
    segment->start = segment_start;
    segment->end = segment_start;
    segment->next = segment_start;
    segment->first = segment_start == line_start;
    segment->last = 1;

    got = doc_read((Document *)&app->doc, segment_start,
                   bytes, SCREEN_COLS + 1);
    for (i = 0; i < got; ++i) {
        if (bytes[i] == '\n') {
            if (i <= SCREEN_COLS) {
                segment->end = segment_start + i;
                segment->next = segment->end + 1;
                return;
            }
            break;
        }
    }

    if (got <= SCREEN_COLS && segment_start + got >= length) {
        segment->end = segment_start + got;
        segment->next = segment->end;
        return;
    }

    take = SCREEN_COLS;
    if (word_wrap) {
        for (i = 0; i < SCREEN_COLS; ++i) {
            if (bytes[i] == ' ' || bytes[i] == '\t') {
                last_space = i;
            }
        }
        if (last_space < SCREEN_COLS) {
            take = last_space + 1;
        }
    }

    segment->end = segment_start + take;
    segment->next = segment->end;
    segment->last = 0;
}

static void markdown_context_reset(MarkdownSegmentContext *context)
{
    context->style = MD_STYLE_TEXT;
    context->apply_inline = 1;
    context->reset_at_end = 0;
}

static void markdown_context_from_info(const MarkdownLineInfo *info,
                                       MarkdownSegmentContext *context)
{
    markdown_context_reset(context);
    if (info->heading_level == 1) {
        context->style = MD_STYLE_HEADING1;
        context->reset_at_end = 1;
    } else if (info->heading_level == 2) {
        context->style = MD_STYLE_HEADING2;
        context->reset_at_end = 1;
    } else if (info->heading_level > 0) {
        context->style = MD_STYLE_HEADING3;
        context->reset_at_end = 1;
    } else if (info->flags & MD_LINE_RULE) {
        context->style = MD_STYLE_RULE;
        context->apply_inline = 0;
        context->reset_at_end = 1;
    } else if (info->flags & MD_LINE_CODE) {
        context->style = MD_STYLE_CODE;
        context->apply_inline = 0;
        context->reset_at_end = 1;
    } else if (info->flags & MD_LINE_LIST) {
        context->style = MD_STYLE_LIST_TEXT;
    } else if (info->flags & MD_LINE_QUOTE) {
        context->style = MD_STYLE_QUOTE_TEXT;
    } else if (info->flags & MD_LINE_REFERENCE) {
        context->apply_inline = 0;
        context->reset_at_end = 1;
    }
}

static void finish_markdown_segment(const TextSegment *segment,
                                    MarkdownState *state,
                                    const MarkdownSegmentContext *context)
{
    if (segment->last && context->reset_at_end) {
        state->inline_code_ticks = 0;
        state->in_bold = 0;
        state->in_italic = 0;
    }
}

static void highlight_text_segment(const AppState *app,
                                   const TextSegment *segment,
                                   const char *text,
                                   unsigned len,
                                   unsigned char *styles,
                                   MarkdownState *state,
                                   MarkdownSegmentContext *context)
{
    MarkdownLineInfo info;
    unsigned i;

    if (!app->highlighting_enabled) {
        for (i = 0; i < len; ++i) {
            styles[i] = MD_STYLE_TEXT;
        }
        return;
    }

    if (segment->first) {
        markdown_highlight_line(text, len, styles, state, &info);
        markdown_context_from_info(&info, context);
    } else {
        markdown_highlight_continuation(text, len, styles, state,
                                        context->style,
                                        context->apply_inline);
    }
    finish_markdown_segment(segment, state, context);
}

static void advance_markdown_logical_line(const AppState *app,
                                          DocPos line_start,
                                          MarkdownState *state)
{
    char text[SCREEN_COLS];
    unsigned char styles[SCREEN_COLS];
    MarkdownSegmentContext context;
    TextSegment segment;
    DocPos pos = line_start;
    unsigned len;

    markdown_context_reset(&context);
    for (;;) {
        layout_text_segment(app, line_start, pos, 0, &segment);
        len = (unsigned)(segment.end - segment.start);
        if (len > 0) {
            doc_read((Document *)&app->doc, segment.start, text, len);
        }
        highlight_text_segment(app, &segment, text, len, styles,
                               state, &context);
        if (segment.last || segment.next <= pos) {
            break;
        }
        pos = segment.next;
    }
}

static int graphics_line_height_at(const AppState *app, DocPos pos)
{
    char line[SCREEN_COLS];
    unsigned len;
    LineRenderInfo info;

    if (!app->highlighting_enabled) {
        return 1;
    }
    read_line(app, pos, line, &len);
    analyze_line(line, len, &info);
    return graphics_line_height_for_info(&info);
}

static int markdown_attr(const AppState *app, unsigned char style)
{
    const ScreenTheme *theme = theme_for_app(app);

    switch (style) {
    case MD_STYLE_MARKUP:
        return theme->markup;
    case MD_STYLE_HEADING1:
        return theme->heading1;
    case MD_STYLE_HEADING2:
        return theme->heading2;
    case MD_STYLE_HEADING3:
        return theme->heading3;
    case MD_STYLE_BOLD:
        return theme->bold;
    case MD_STYLE_ITALIC:
        return theme->italic;
    case MD_STYLE_CODE:
        return theme->code;
    case MD_STYLE_LIST_MARKER:
        return theme->list_marker;
    case MD_STYLE_QUOTE_MARKER:
        return theme->quote_marker;
    case MD_STYLE_QUOTE_TEXT:
        return theme->quote_text;
    case MD_STYLE_RULE:
        return theme->rule;
    case MD_STYLE_LINK:
        return theme->link;
    case MD_STYLE_LINK_DEST:
        return theme->link_dest;
    default:
        return theme->edit;
    }
}

static void compute_markdown_state_at(const AppState *app,
                                      DocPos target_pos,
                                      MarkdownState *state)
{
    DocPos pos;
    DocPos next;

    markdown_state_reset(state);
    if (!app->highlighting_enabled) {
        return;
    }
    if (target_pos > DOC_PAGE_SIZE) {
        pos = target_pos - DOC_PAGE_SIZE;
        pos = line_start_before(app, pos);
    } else {
        pos = 0;
    }

    while (pos < target_pos && pos < doc_len(&app->doc)) {
        next = next_line_start(app, pos);
        advance_markdown_logical_line(app, pos, state);
        if (next <= pos) {
            break;
        }
        pos = next;
    }
}

static void prepare_markdown_segment(const AppState *app,
                                     DocPos line_start,
                                     DocPos segment_start,
                                     MarkdownState *state,
                                     MarkdownSegmentContext *context)
{
    char text[SCREEN_COLS];
    unsigned char styles[SCREEN_COLS];
    TextSegment segment;
    DocPos pos = line_start;
    unsigned len;

    compute_markdown_state_at(app, line_start, state);
    markdown_context_reset(context);
    while (pos < segment_start) {
        layout_text_segment(app, line_start, pos, 1, &segment);
        if (segment.next > segment_start) {
            break;
        }
        len = (unsigned)(segment.end - segment.start);
        if (len > 0) {
            doc_read((Document *)&app->doc, segment.start, text, len);
        }
        highlight_text_segment(app, &segment, text, len, styles,
                               state, context);
        if (segment.last || segment.next <= pos) {
            break;
        }
        pos = segment.next;
    }
}

static int segment_contains_position(const TextSegment *segment, DocPos pos)
{
    if (pos >= segment->start && pos < segment->end) {
        return 1;
    }
    return segment->last && pos == segment->end;
}

static int locate_wrapped_segment(const AppState *app,
                                  DocPos line_start,
                                  DocPos pos,
                                  TextSegment *found)
{
    TextSegment segment;
    DocPos scan = line_start;
    int i;

    if (view_cache_valid && view_cache_wrapping &&
        view_cache_revision == app->doc.revision) {
        for (i = 0; i < view_cache_count; ++i) {
            segment.line_start = view_cache[i].line_start;
            segment.start = view_cache[i].text_start;
            segment.end = view_cache[i].text_end;
            segment.next = view_cache[i].next;
            segment.first = view_cache[i].first_segment;
            segment.last = view_cache[i].last_segment;
            if (segment.line_start == line_start &&
                segment_contains_position(&segment, pos)) {
                *found = segment;
                return 1;
            }
        }
    }

    for (;;) {
        layout_text_segment(app, line_start, scan, 1, &segment);
        if (segment_contains_position(&segment, pos)) {
            *found = segment;
            return 1;
        }
        if (segment.last || segment.next <= scan || segment.next > pos) {
            break;
        }
        scan = segment.next;
    }
    *found = segment;
    return 0;
}

static DocPos position_on_segment(const TextSegment *segment,
                                  DocPos wanted_column)
{
    DocPos len = segment->end - segment->start;
    DocPos max_column;

    if (segment->last) {
        max_column = len;
    } else if (len > 0) {
        max_column = len - 1;
    } else {
        max_column = 0;
    }
    if (wanted_column > max_column) {
        wanted_column = max_column;
    }
    return segment->start + wanted_column;
}

DocPos screen_visual_cursor_column(const AppState *app)
{
    TextSegment segment;

    if (!text_wrap_active(app) ||
        !locate_wrapped_segment(app, app->cursor_line_start,
                                app->cursor_pos, &segment)) {
        return app->cursor_pos - app->cursor_line_start;
    }
    return app->cursor_pos - segment.start;
}

int screen_move_visual_row(AppState *app, int direction,
                           DocPos wanted_column, DocPos *new_pos)
{
    TextSegment current;
    TextSegment target;
    TextSegment scan_segment;
    DocPos previous_line;
    DocPos scan;

    if (!text_wrap_active(app) || direction == 0 ||
        !locate_wrapped_segment(app, app->cursor_line_start,
                                app->cursor_pos, &current)) {
        return 0;
    }

    if (direction < 0) {
        if (!current.first) {
            if (current.start == 0 ||
                !locate_wrapped_segment(app, app->cursor_line_start,
                                        current.start - 1, &target)) {
                return 0;
            }
        } else {
            previous_line = doc_prev_line(&app->doc,
                                          app->cursor_line_start);
            if (previous_line == app->cursor_line_start) {
                return 0;
            }
            scan = previous_line;
            for (;;) {
                layout_text_segment(app, previous_line, scan, 1,
                                    &scan_segment);
                target = scan_segment;
                if (scan_segment.last || scan_segment.next <= scan) {
                    break;
                }
                scan = scan_segment.next;
            }
        }
    } else {
        if (!current.last) {
            if (!locate_wrapped_segment(app, app->cursor_line_start,
                                        current.next, &target)) {
                return 0;
            }
        } else {
            if (current.next == current.end ||
                current.next > doc_len(&app->doc)) {
                return 0;
            }
            layout_text_segment(app, current.next, current.next, 1, &target);
        }
    }

    *new_pos = position_on_segment(&target, wanted_column);
    return 1;
}

void screen_shift_view_rows(AppState *app, int direction, unsigned rows)
{
    TextSegment current;
    TextSegment target;
    TextSegment scan_segment;
    DocPos previous_line;
    DocPos scan;

    if (!text_wrap_active(app) || direction == 0) {
        return;
    }

    while (rows > 0) {
        if (!locate_wrapped_segment(app, app->view_top,
                                    app->view_segment, &current)) {
            app->view_segment = app->view_top;
            if (!locate_wrapped_segment(app, app->view_top,
                                        app->view_segment, &current)) {
                break;
            }
        }

        if (direction < 0) {
            if (!current.first) {
                if (current.start == 0 ||
                    !locate_wrapped_segment(app, app->view_top,
                                            current.start - 1, &target)) {
                    break;
                }
            } else {
                previous_line = doc_prev_line(&app->doc, app->view_top);
                if (previous_line == app->view_top) {
                    break;
                }
                scan = previous_line;
                for (;;) {
                    layout_text_segment(app, previous_line, scan, 1,
                                        &scan_segment);
                    target = scan_segment;
                    if (scan_segment.last || scan_segment.next <= scan) {
                        break;
                    }
                    scan = scan_segment.next;
                }
            }
        } else {
            if (!current.last) {
                if (!locate_wrapped_segment(app, app->view_top,
                                            current.next, &target)) {
                    break;
                }
            } else {
                if (current.next == current.end ||
                    current.next > doc_len(&app->doc)) {
                    break;
                }
                layout_text_segment(app, current.next, current.next,
                                    1, &target);
            }
        }

        app->view_top = target.line_start;
        app->view_segment = target.start;
        --rows;
    }
}

static int cursor_row_from_view(const AppState *app)
{
    DocPos pos = app->view_top;
    int row = EDIT_TOP_ROW;
    int status_row = status_row_for_app(app);
    int i;

    if (text_wrap_active(app)) {
        TextSegment segment;
        DocPos line_start = app->view_top;
        DocPos scan = app->view_segment;

        if (view_cache_valid && view_cache_wrapping &&
            view_cache_top == app->view_top &&
            view_cache_revision == app->doc.revision) {
            for (i = 0; i < view_cache_count; ++i) {
                segment.line_start = view_cache[i].line_start;
                segment.start = view_cache[i].text_start;
                segment.end = view_cache[i].text_end;
                segment.last = view_cache[i].last_segment;
                if (segment.line_start == app->cursor_line_start &&
                    segment_contains_position(&segment, app->cursor_pos)) {
                    return view_cache[i].row;
                }
            }
        }

        while (row < status_row) {
            layout_text_segment(app, line_start, scan, 1, &segment);
            if (line_start == app->cursor_line_start &&
                segment_contains_position(&segment, app->cursor_pos)) {
                return row;
            }
            if ((segment.last && segment.next == segment.end) ||
                segment.next <= scan) {
                break;
            }
            scan = segment.next;
            if (segment.last) {
                line_start = scan;
            }
            ++row;
        }
        return row;
    }

    if (view_cache_valid && view_cache_top == app->view_top &&
        view_cache_revision == app->doc.revision &&
        view_cache_graphics == app->graphics_mode &&
        !view_cache_wrapping) {
        for (i = 0; i < view_cache_count; ++i) {
            if (view_cache[i].start == app->cursor_line_start) {
                return view_cache[i].row;
            }
        }
    }

    if (app->graphics_mode) {
        DocPos next_pos;

        while (pos < app->cursor_line_start && row < status_row) {
            next_pos = next_line_start(app, pos);
            if (app->cursor_line_start < next_pos || next_pos == pos) {
                break;
            }
            row += graphics_line_height_at(app, pos);
            pos = next_pos;
        }
        return row;
    }

    while (pos < app->cursor_line_start && row < status_row) {
        DocPos next_pos = next_line_start(app, pos);
        if (app->cursor_line_start < next_pos || next_pos == pos) {
            break;
        }
        pos = next_pos;
        ++row;
    }

    return row;
}

static void draw_toolbar(const AppState *app)
{
    int attr = theme_for_app(app)->chrome;

    fill_row(TOOLBAR_ROW, attr);
    draw_padded(TOOLBAR_ROW, 1,
                " F1 H1 | F2 H2 | F3 H3 | F4 List | ^B Bold | ^I Italic | ^H Help ",
                SCREEN_COLS, attr);
}

static const char *display_filename(const char *path)
{
    const char *name = path;

    if (path[0] == '\0') {
        return "UNTITLED";
    }
    while (*path != '\0') {
        if (*path == '\\' || *path == '/' || *path == ':') {
            name = path + 1;
        }
        ++path;
    }
    return name;
}

static void draw_status(const AppState *app)
{
    char status[SCREEN_COLS + 1];
    int status_row = status_row_for_app(app);
    int attr = theme_for_app(app)->chrome;

    sprintf(status,
            " %-10.10s%c | ^L Load ^S Save | ^M Hi:%-3s ^W Wrap:%-3s | ^T %-5s | %.11s",
            display_filename(app->filename),
            app->dirty ? '*' : ' ',
            app->highlighting_enabled ? "On" : "Off",
            app->wrapping_enabled ? "On" : "Off",
            app->dark_theme ? "Dark" : "Light",
            app->message);
    fill_row(status_row, attr);
    draw_padded(status_row, 1, status, SCREEN_COLS, attr);
}

static void highlight_logical_line_window(const AppState *app,
                                          DocPos line_start,
                                          DocPos line_end,
                                          DocPos window_start,
                                          unsigned window_len,
                                          unsigned char *window_styles,
                                          MarkdownState *state)
{
    char text[SCREEN_COLS];
    unsigned char styles[SCREEN_COLS];
    MarkdownSegmentContext context;
    TextSegment segment;
    DocPos pos = line_start;
    DocPos chunk_end;
    DocPos copy_start;
    DocPos copy_end;
    unsigned len;
    unsigned i;

    for (i = 0; i < window_len; ++i) {
        window_styles[i] = MD_STYLE_TEXT;
    }
    markdown_context_reset(&context);

    for (;;) {
        chunk_end = pos + SCREEN_COLS;
        if (chunk_end >= line_end) {
            chunk_end = line_end;
        }
        segment.line_start = line_start;
        segment.start = pos;
        segment.end = chunk_end;
        segment.next = chunk_end;
        segment.first = pos == line_start;
        segment.last = chunk_end >= line_end;
        len = (unsigned)(chunk_end - pos);
        if (len > 0) {
            doc_read((Document *)&app->doc, pos, text, len);
        }
        highlight_text_segment(app, &segment, text, len, styles,
                               state, &context);

        copy_start = pos > window_start ? pos : window_start;
        copy_end = chunk_end < window_start + window_len ?
                   chunk_end : window_start + window_len;
        if (copy_start < copy_end) {
            for (i = 0; i < (unsigned)(copy_end - copy_start); ++i) {
                window_styles[(unsigned)(copy_start - window_start) + i] =
                    styles[(unsigned)(copy_start - pos) + i];
            }
        }

        if (segment.last || chunk_end <= pos) {
            break;
        }
        pos = chunk_end;
    }
}

static DocPos draw_text_line(const AppState *app,
                             DocPos pos,
                             DocPos next_pos,
                             int row,
                             MarkdownState *state)
{
    char line[SCREEN_COLS];
    unsigned char styles[SCREEN_COLS];
    DocPos line_start = pos;
    DocPos line_end;
    DocPos visible_start;
    DocPos offset = 0;
    DocPos content_len;
    unsigned len = 0;
    unsigned capacity;
    unsigned col;
    int attr;
    int left_indicator;
    int right_indicator;
    DocPos sel_start = 0;
    DocPos sel_end = 0;
    int has_selection = 0;
    const ScreenTheme *theme = theme_for_app(app);

    line_end = line_content_end(app, line_start, next_pos);
    content_len = line_end - line_start;
    if (!app->wrapping_enabled &&
        line_start == app->cursor_line_start &&
        app->scroll_line_start == line_start) {
        offset = app->line_scroll;
        if (offset > content_len) {
            offset = content_len;
        }
    }
    left_indicator = offset > 0;
    capacity = SCREEN_COLS - (left_indicator ? 1U : 0U);
    right_indicator = content_len - offset > capacity;
    if (right_indicator) {
        --capacity;
    }
    visible_start = line_start + offset;
    len = (unsigned)(content_len - offset);
    if (len > capacity) {
        len = capacity;
    }
    if (len > 0) {
        doc_read((Document *)&app->doc, visible_start, line, len);
    }

    highlight_logical_line_window(app, line_start, line_end,
                                  visible_start, len, styles, state);

    if (app->selection_active && app->sel_anchor != app->cursor_pos) {
        if (app->sel_anchor < app->cursor_pos) {
            sel_start = app->sel_anchor;
            sel_end = app->cursor_pos;
        } else {
            sel_start = app->cursor_pos;
            sel_end = app->sel_anchor;
        }
        has_selection = 1;
    }

    for (col = 0; col < SCREEN_COLS; ++col) {
        text_row_cells[col] =
            (unsigned short)(' ' | ((unsigned)theme->edit << 8));
    }

    for (col = 0; col < len; ++col) {
        attr = has_selection && visible_start + col >= sel_start &&
               visible_start + col < sel_end ? theme->selection :
               (app->highlighting_enabled ?
                markdown_attr(app, styles[col]) : theme->edit);
        text_row_cells[col + (left_indicator ? 1U : 0U)] =
            (unsigned short)((unsigned char)line[col] | (attr << 8));
    }
    if (left_indicator) {
        text_row_cells[0] =
            (unsigned short)(LINE_SCROLL_LEFT | ((unsigned)theme->markup << 8));
    }
    if (right_indicator) {
        text_row_cells[SCREEN_COLS - 1] =
            (unsigned short)(LINE_SCROLL_RIGHT | ((unsigned)theme->markup << 8));
    }
    blit_text_row(row, text_row_cells);

    return next_pos;
}

static DocPos draw_graphics_text_line(const AppState *app,
                                      DocPos pos,
                                      int row,
                                      MarkdownState *state)
{
    char line[SCREEN_COLS];
    unsigned char md_styles[SCREEN_COLS];
    LineRenderInfo info;
    DocPos line_start = pos;
    unsigned len;
    unsigned i;
    DocPos next_pos;
    int height;
    int draw_col;
    int attr;
    int style;
    int scale_x;
    int scale_y;
    const ScreenTheme *theme = theme_for_app(app);

    next_pos = read_line(app, pos, line, &len);
    if (app->highlighting_enabled) {
        markdown_highlight_line(line, len, md_styles, state, 0);
        analyze_line(line, len, &info);
    } else {
        for (i = 0; i < len; ++i) {
            md_styles[i] = MD_STYLE_TEXT;
        }
        info.len = len;
        info.content_start = 0;
        info.heading_level = 0;
        info.list_line = 0;
        info.quote_line = 0;
        info.rule_line = 0;
    }
    height = graphics_line_height_for_info(&info);

    for (i = 0; i < (unsigned)height; ++i) {
        if (row + (int)i < status_row_for_app(app)) {
            fill_row(row + (int)i, theme->edit);
        }
    }

    if (info.rule_line) {
        for (draw_col = 1; draw_col <= GRAPHICS_COLS; ++draw_col) {
            write_graphics_styled_char_attr(row,
                                            draw_col,
                                            '-',
                                            theme->rule,
                                            GSTYLE_BOLD,
                                            1,
                                            1);
        }
        return next_pos;
    }

    draw_col = 1;
    if (info.list_line) {
        write_graphics_styled_char_attr(row,
                                        draw_col,
                                        7,
                                        theme->list_marker,
                                        GSTYLE_BOLD,
                                        1,
                                        1);
        draw_col = 3;
    } else if (info.quote_line) {
        write_graphics_styled_char_attr(row,
                                        draw_col,
                                        '|',
                                        theme->quote_marker,
                                        GSTYLE_BOLD,
                                        1,
                                        1);
        draw_col = 3;
    }

    i = info.content_start;
    while (i < len && draw_col <= GRAPHICS_COLS) {
        if (md_styles[i] == MD_STYLE_MARKUP &&
            (line[i] == '`' || line[i] == '*')) {
            ++i;
            continue;
        }

        attr = markdown_attr(app, md_styles[i]);
        style = 0;
        scale_x = 1;
        scale_y = 1;

        if (info.heading_level == 1) {
            attr = theme->heading1;
            style |= GSTYLE_BOLD;
            scale_x = 2;
            scale_y = 2;
        } else if (info.heading_level == 2) {
            attr = theme->heading2;
            style |= GSTYLE_BOLD;
            scale_y = 2;
        } else if (info.heading_level >= 3) {
            attr = theme->heading3;
            style |= GSTYLE_BOLD;
        }
        if (md_styles[i] == MD_STYLE_BOLD) {
            style |= GSTYLE_BOLD;
        } else if (md_styles[i] == MD_STYLE_ITALIC) {
            style |= GSTYLE_ITALIC;
        }

        if (pos_is_selected(app, line_start + i)) {
            attr = theme->selection;
            style = 0;
        }

        if (draw_col + scale_x - 1 <= GRAPHICS_COLS) {
            write_graphics_styled_char_attr(row,
                                            draw_col,
                                            line[i],
                                            attr,
                                            style,
                                            scale_x,
                                            scale_y);
        }
        draw_col += scale_x;
        ++i;
    }

    return next_pos;
}

static void draw_wrapped_text_segment(const AppState *app,
                                      const TextSegment *segment,
                                      int row,
                                      MarkdownState *state,
                                      MarkdownSegmentContext *context)
{
    char text[SCREEN_COLS];
    unsigned char styles[SCREEN_COLS];
    DocPos sel_start = 0;
    DocPos sel_end = 0;
    unsigned len = (unsigned)(segment->end - segment->start);
    unsigned col;
    int attr;
    int has_selection = 0;
    const ScreenTheme *theme = theme_for_app(app);

    if (len > 0) {
        doc_read((Document *)&app->doc, segment->start, text, len);
    }
    highlight_text_segment(app, segment, text, len, styles,
                           state, context);

    if (app->selection_active && app->sel_anchor != app->cursor_pos) {
        if (app->sel_anchor < app->cursor_pos) {
            sel_start = app->sel_anchor;
            sel_end = app->cursor_pos;
        } else {
            sel_start = app->cursor_pos;
            sel_end = app->sel_anchor;
        }
        has_selection = 1;
    }

    for (col = 0; col < SCREEN_COLS; ++col) {
        text_row_cells[col] =
            (unsigned short)(' ' | ((unsigned)theme->edit << 8));
    }
    for (col = 0; col < len; ++col) {
        attr = has_selection && segment->start + col >= sel_start &&
               segment->start + col < sel_end ? theme->selection :
               (app->highlighting_enabled ?
                markdown_attr(app, styles[col]) : theme->edit);
        text_row_cells[col] =
            (unsigned short)((unsigned char)text[col] | (attr << 8));
    }
    blit_text_row(row, text_row_cells);
}

static void draw_wrapped_editor(const AppState *app)
{
    DocPos pos = app->view_segment;
    DocPos line_start = app->view_top;
    MarkdownState state;
    MarkdownSegmentContext context;
    TextSegment segment;
    int row = EDIT_TOP_ROW;
    int status_row = status_row_for_app(app);
    int cache_index;
    int old_cache_count = view_cache_count;
    int state_found = 0;
    int stop_after_row = 0;

    markdown_state_reset(&state);
    markdown_context_reset(&context);
    if (view_cache_valid &&
        view_cache_revision == app->doc.revision &&
        !view_cache_graphics && view_cache_wrapping &&
        view_cache_highlighting == app->highlighting_enabled) {
        for (cache_index = 0; cache_index < old_cache_count; ++cache_index) {
            if (view_cache[cache_index].start == app->view_segment &&
                view_cache[cache_index].line_start == app->view_top) {
                state = view_cache[cache_index].state;
                context.style = view_cache[cache_index].continuation_style;
                context.apply_inline =
                    view_cache[cache_index].continuation_inline;
                context.reset_at_end =
                    view_cache[cache_index].continuation_reset;
                state_found = 1;
                break;
            }
        }
    }
    if (!state_found) {
        prepare_markdown_segment(app, line_start, pos, &state, &context);
    }

    view_cache_valid = 0;
    cache_index = 0;
    while (row < status_row && cache_index < GRAPHICS_ROWS) {
        layout_text_segment(app, line_start, pos, 1, &segment);
        view_cache[cache_index].start = segment.start;
        view_cache[cache_index].next = segment.next;
        view_cache[cache_index].line_start = line_start;
        view_cache[cache_index].text_start = segment.start;
        view_cache[cache_index].text_end = segment.end;
        view_cache[cache_index].state = state;
        view_cache[cache_index].continuation_style = context.style;
        view_cache[cache_index].continuation_inline = context.apply_inline;
        view_cache[cache_index].continuation_reset = context.reset_at_end;
        view_cache[cache_index].first_segment =
            (unsigned char)segment.first;
        view_cache[cache_index].last_segment =
            (unsigned char)segment.last;
        view_cache[cache_index].row = row;
        view_cache[cache_index].height = 1;

        draw_wrapped_text_segment(app, &segment, row, &state, &context);
        ++cache_index;
        ++row;

        stop_after_row = segment.last && segment.next == segment.end;
        if (stop_after_row || segment.next <= pos) {
            break;
        }
        pos = segment.next;
        if (segment.last) {
            line_start = pos;
            markdown_context_reset(&context);
        }
    }
    while (row < status_row) {
        fill_row(row, theme_for_app(app)->edit);
        ++row;
    }

    view_cache_count = cache_index;
    view_cache_top = app->view_top;
    view_cache_doc_len = doc_len(&app->doc);
    view_cache_revision = app->doc.revision;
    view_cache_graphics = 0;
    view_cache_highlighting = app->highlighting_enabled;
    view_cache_wrapping = 1;
    view_cache_valid = 1;
}

static void draw_editor(const AppState *app)
{
    DocPos pos = app->view_top;
    DocPos next_pos;
    MarkdownState state;
    int row;
    int height;
    int cache_index = 0;
    int state_found = 0;
    int status_row = status_row_for_app(app);

    if (text_wrap_active(app)) {
        draw_wrapped_editor(app);
        return;
    }

    markdown_state_reset(&state);
    if (app->highlighting_enabled && view_cache_valid &&
        view_cache_revision == app->doc.revision &&
        view_cache_graphics == app->graphics_mode &&
        !view_cache_wrapping &&
        view_cache_highlighting == app->highlighting_enabled) {
        for (cache_index = 0; cache_index < view_cache_count; ++cache_index) {
            if (view_cache[cache_index].start == app->view_top) {
                state = view_cache[cache_index].state;
                state_found = 1;
                break;
            }
        }
    }
    if (app->highlighting_enabled && !state_found) {
        compute_markdown_state_at(app, app->view_top, &state);
    }

    view_cache_valid = 0;
    cache_index = 0;
    row = EDIT_TOP_ROW;
    while (row < status_row && cache_index < GRAPHICS_ROWS) {
        view_cache[cache_index].start = pos;
        view_cache[cache_index].line_start = pos;
        view_cache[cache_index].text_start = pos;
        view_cache[cache_index].state = state;
        view_cache[cache_index].row = row;
        if (graphics_active) {
            height = graphics_line_height_at(app, pos);
            next_pos = draw_graphics_text_line(app, pos, row, &state);
            pos = next_pos;
            row += height;
        } else {
            next_pos = next_line_start(app, pos);
            pos = draw_text_line(app, pos, next_pos, row, &state);
            ++row;
            height = 1;
        }
        view_cache[cache_index].next = pos;
        view_cache[cache_index].text_end = pos;
        view_cache[cache_index].first_segment = 1;
        view_cache[cache_index].last_segment = 1;
        view_cache[cache_index].continuation_style = MD_STYLE_TEXT;
        view_cache[cache_index].continuation_inline = 1;
        view_cache[cache_index].continuation_reset = 0;
        view_cache[cache_index].height = height;
        ++cache_index;
    }
    view_cache_count = cache_index;
    view_cache_top = app->view_top;
    view_cache_doc_len = doc_len(&app->doc);
    view_cache_revision = app->doc.revision;
    view_cache_graphics = app->graphics_mode;
    view_cache_highlighting = app->highlighting_enabled;
    view_cache_wrapping = 0;
    view_cache_valid = 1;
}

static void advance_state_over_line(const AppState *app,
                                    DocPos pos,
                                    MarkdownState *state)
{
    if (!app->highlighting_enabled) {
        return;
    }
    advance_markdown_logical_line(app, pos, state);
}

static void draw_graphics_line_covering_row(const AppState *app, int row)
{
    DocPos pos = app->view_top;
    MarkdownState state;
    int scan_row = EDIT_TOP_ROW;
    int height;
    int status_row = status_row_for_app(app);

    compute_markdown_state_at(app, app->view_top, &state);

    while (scan_row < status_row) {
        height = graphics_line_height_at(app, pos);
        if (row >= scan_row && row < scan_row + height) {
            draw_graphics_text_line(app, pos, scan_row, &state);
            return;
        }

        advance_state_over_line(app, pos, &state);
        pos = next_line_start(app, pos);
        scan_row += height;
    }
}

static void draw_editor_line_at_row(const AppState *app, int row)
{
    DocPos pos = app->view_top;
    int scan_row = EDIT_TOP_ROW;
    MarkdownState state;

    if (graphics_active) {
        draw_graphics_line_covering_row(app, row);
        return;
    }

    compute_markdown_state_at(app, app->view_top, &state);

    while (scan_row < row && pos < doc_len(&app->doc)) {
        advance_state_over_line(app, pos, &state);
        pos = next_line_start(app, pos);
        ++scan_row;
    }

    draw_text_line(app, pos, next_line_start(app, pos), row, &state);
}

static int ranges_intersect(DocPos a_start,
                            DocPos a_end,
                            DocPos b_start,
                            DocPos b_end)
{
    if (a_end < a_start) {
        a_end = a_start;
    }
    if (b_end < b_start) {
        b_end = b_start;
    }

    return a_start < b_end && b_start < a_end;
}

static void draw_text_dirty_range(const AppState *app)
{
    MarkdownState state;
    int i;

    if (view_cache_revision != app->doc.revision) {
        adjust_cache_for_simple_edit(app);
    }
    if (!view_cache_valid || view_cache_top != app->view_top ||
        view_cache_revision != app->doc.revision || view_cache_graphics ||
        view_cache_wrapping ||
        view_cache_highlighting != app->highlighting_enabled) {
        draw_editor(app);
        return;
    }

    for (i = 0; i < view_cache_count; ++i) {
        if (ranges_intersect(view_cache[i].start, view_cache[i].next,
                             app->dirty_start, app->dirty_end)) {
            state = view_cache[i].state;
            draw_text_line(app, view_cache[i].start, view_cache[i].next,
                           view_cache[i].row, &state);
        }
    }
}

static void draw_graphics_dirty_range(const AppState *app)
{
    DocPos pos = app->view_top;
    DocPos line_start;
    DocPos line_end;
    MarkdownState state;
    int row = EDIT_TOP_ROW;
    int height;
    int status_row = status_row_for_app(app);

    compute_markdown_state_at(app, app->view_top, &state);

    while (row < status_row) {
        line_start = pos;
        line_end = next_line_start(app, pos);
        height = graphics_line_height_at(app, pos);

        if (ranges_intersect(line_start, line_end, app->dirty_start, app->dirty_end)) {
            draw_graphics_text_line(app, pos, row, &state);
        } else {
            advance_state_over_line(app, pos, &state);
        }

        pos = line_end;
        row += height;
    }
}

static int graphics_cursor_col_from_line(const AppState *app)
{
    char line[SCREEN_COLS];
    unsigned char md_styles[SCREEN_COLS];
    LineRenderInfo info;
    MarkdownState state;
    DocPos line_start;
    unsigned len;
    DocPos target;
    unsigned i;
    int draw_col;
    int scale_x;

    if (!app->highlighting_enabled) {
        draw_col = (int)(app->cursor_pos - app->cursor_line_start) + 1;
        return draw_col > GRAPHICS_COLS ? GRAPHICS_COLS : draw_col;
    }
    line_start = line_start_before(app, app->cursor_pos);
    read_line(app, line_start, line, &len);
    analyze_line(line, len, &info);
    compute_markdown_state_at(app, line_start, &state);
    markdown_highlight_line(line, len, md_styles, &state, 0);

    target = app->cursor_pos - line_start;
    if (target > len) {
        target = len;
    }

    draw_col = 1;
    if (info.list_line || info.quote_line) {
        draw_col = 3;
    }

    if (target <= info.content_start) {
        return draw_col;
    }

    i = info.content_start;
    while (i < target && draw_col <= GRAPHICS_COLS) {
        if (md_styles[i] == MD_STYLE_MARKUP &&
            (line[i] == '`' || line[i] == '*')) {
            ++i;
            continue;
        }

        scale_x = info.heading_level == 1 ? 2 : 1;
        draw_col += scale_x;
        ++i;
    }

    if (draw_col > GRAPHICS_COLS) {
        draw_col = GRAPHICS_COLS;
    }

    return draw_col;
}

static int graphics_cursor_char_visible(const AppState *app)
{
    char line[SCREEN_COLS];
    LineRenderInfo info;
    DocPos line_start;
    unsigned len;
    DocPos target;

    if (!app->highlighting_enabled) {
        return 1;
    }
    line_start = line_start_before(app, app->cursor_pos);
    read_line(app, line_start, line, &len);
    analyze_line(line, len, &info);
    target = app->cursor_pos - line_start;

    if (target >= len || target < info.content_start) {
        return 0;
    }
    if (line[target] == '`' || line[target] == '*') {
        return 0;
    }

    return 1;
}

void screen_set_mode_80x25(void)
{
    union REGS regs;

    regs.h.ah = 0x00;
    regs.h.al = 0x03;
    int86(0x10, &regs, &regs);
    graphics_active = 0;
    last_cursor_row = -1;
    last_cursor_col = -1;
}

static void add_dirty_line(AppState *app, DocPos start, DocPos next)
{
    if (!app->line_dirty) {
        app->dirty_start = start;
        app->dirty_end = next;
    } else {
        if (start < app->dirty_start) {
            app->dirty_start = start;
        }
        if (next > app->dirty_end) {
            app->dirty_end = next;
        }
    }
    app->line_dirty = 1;
}

static void ensure_line_scroll_cursor(AppState *app)
{
    DocPos old_line = app->scroll_line_start;
    DocPos line_end;
    DocPos line_len;
    DocPos cursor_col;
    DocPos limit;
    int left;
    int right;
    int changed = 0;
    int pass;

    if (app->wrapping_enabled || app->graphics_mode) {
        app->line_scroll = 0;
        app->scroll_line_start = app->cursor_line_start;
        return;
    }

    if (app->scroll_line_start != app->cursor_line_start) {
        if (app->line_scroll > 0 && old_line < doc_len(&app->doc)) {
            add_dirty_line(app, old_line, next_line_start(app, old_line));
        }
        app->line_scroll = 0;
        app->scroll_line_start = app->cursor_line_start;
        changed = 1;
    }

    line_end = line_content_end(app, app->cursor_line_start,
                                app->cursor_line_next);
    line_len = line_end - app->cursor_line_start;
    cursor_col = app->cursor_pos - app->cursor_line_start;
    if (app->line_scroll > line_len) {
        app->line_scroll = line_len;
        changed = 1;
    }
    if (cursor_col < app->line_scroll) {
        app->line_scroll = cursor_col;
        changed = 1;
    }

    for (pass = 0; pass < 2; ++pass) {
        left = app->line_scroll > 0;
        right = line_len - app->line_scroll >
                (DocPos)(SCREEN_COLS - (left ? 1 : 0));
        if (right) {
            limit = SCREEN_COLS - (left ? 3U : 2U);
        } else {
            limit = SCREEN_COLS - (left ? 2U : 1U);
        }
        if (cursor_col - app->line_scroll > limit) {
            app->line_scroll = cursor_col - limit;
            changed = 1;
        }
    }

    if (changed) {
        add_dirty_line(app, app->cursor_line_start,
                       app->cursor_line_next);
    }
}

static int ensure_wrapped_cursor_visible(AppState *app)
{
    TextSegment cursor_segment;
    TextSegment top_segment;
    TextSegment segment;
    DocPos old_top = app->view_top;
    DocPos old_segment = app->view_segment;
    DocPos line_start;
    DocPos scan;
    unsigned rows = (unsigned)(STATUS_ROW - EDIT_TOP_ROW);
    unsigned index = 0;
    int i;

    if (!locate_wrapped_segment(app, app->cursor_line_start,
                                app->cursor_pos, &cursor_segment)) {
        app->view_top = app->cursor_line_start;
        app->view_segment = app->cursor_line_start;
        return 1;
    }

    if (view_cache_valid && view_cache_wrapping &&
        view_cache_revision == app->doc.revision &&
        view_cache_count > 0 &&
        view_cache[0].line_start == app->view_top &&
        view_cache[0].start == app->view_segment) {
        for (i = 0; i < view_cache_count; ++i) {
            top_segment.line_start = view_cache[i].line_start;
            top_segment.start = view_cache[i].text_start;
            top_segment.end = view_cache[i].text_end;
            top_segment.last = view_cache[i].last_segment;
            if (top_segment.line_start == app->cursor_line_start &&
                segment_contains_position(&top_segment,
                                          app->cursor_pos)) {
                return 0;
            }
        }
    }

    if (app->view_top > doc_len(&app->doc) ||
        !locate_wrapped_segment(app, app->view_top,
                                app->view_segment, &top_segment)) {
        app->view_top = cursor_segment.line_start;
        app->view_segment = cursor_segment.start;
        return app->view_top != old_top ||
               app->view_segment != old_segment;
    }
    app->view_segment = top_segment.start;

    if (app->cursor_line_start < app->view_top ||
        (app->cursor_line_start == app->view_top &&
         cursor_segment.start < app->view_segment)) {
        app->view_top = cursor_segment.line_start;
        app->view_segment = cursor_segment.start;
        return 1;
    }

    line_start = app->view_top;
    scan = app->view_segment;
    for (;;) {
        layout_text_segment(app, line_start, scan, 1, &segment);
        visibility_ring[index % rows] = segment.start;
        visibility_line_ring[index % rows] = line_start;
        if (line_start == app->cursor_line_start &&
            segment_contains_position(&segment, app->cursor_pos)) {
            if (index >= rows) {
                app->view_segment =
                    visibility_ring[(index - rows + 1) % rows];
                app->view_top =
                    visibility_line_ring[(index - rows + 1) % rows];
            }
            break;
        }
        if ((segment.last && segment.next == segment.end) ||
            segment.next <= scan) {
            app->view_top = cursor_segment.line_start;
            app->view_segment = cursor_segment.start;
            break;
        }
        scan = segment.next;
        if (segment.last) {
            line_start = scan;
        }
        ++index;
    }

    return app->view_top != old_top ||
           app->view_segment != old_segment;
}

int screen_ensure_cursor_visible(AppState *app)
{
    DocPos pos;
    DocPos next;
    unsigned line_index;
    unsigned rows;
    int i;
    int top_index;
    int cursor_index;
    int status_row = status_row_for_app(app);
    DocPos old_view_top = app->view_top;

    ensure_line_scroll_cursor(app);
    if (text_wrap_active(app)) {
        return ensure_wrapped_cursor_visible(app);
    }
    app->view_segment = app->view_top;

    if (app->cursor_line_start < app->view_top) {
        app->view_top = app->cursor_line_start;
        return app->view_top != old_view_top;
    }

    if (view_cache_revision != app->doc.revision) {
        adjust_cache_for_simple_edit(app);
    }

    if (view_cache_valid &&
        view_cache_revision == app->doc.revision &&
        view_cache_graphics == app->graphics_mode &&
        !app->graphics_mode && !view_cache_wrapping) {
        top_index = find_cached_line(app->view_top);
        cursor_index = find_cached_line(app->cursor_line_start);
        rows = (unsigned)(status_row - EDIT_TOP_ROW);
        if (top_index >= 0 && cursor_index >= top_index &&
            (unsigned)(cursor_index - top_index) < rows) {
            return 0;
        }
        if (top_index >= 0 && view_cache_count > 0 &&
            app->cursor_line_start == view_cache[view_cache_count - 1].next &&
            (unsigned)(view_cache_count - top_index) < rows) {
            return 0;
        }
    }

    if (view_cache_valid && view_cache_top == app->view_top &&
        view_cache_revision == app->doc.revision &&
        view_cache_graphics == app->graphics_mode &&
        !view_cache_wrapping) {
        for (i = 0; i < view_cache_count; ++i) {
            if (view_cache[i].start == app->cursor_line_start) {
                return 0;
            }
        }
        if (!app->graphics_mode && view_cache_count > 1 &&
            app->cursor_line_start == view_cache[view_cache_count - 1].next) {
            app->view_top = view_cache[1].start;
            return 1;
        }
    }

    if (app->graphics_mode) {
        while (cursor_row_from_view(app) >= status_row) {
            app->view_top = next_line_start(app, app->view_top);
        }
        return app->view_top != old_view_top;
    }

    rows = (unsigned)(status_row - EDIT_TOP_ROW);
    pos = app->view_top;
    line_index = 0;
    while (pos < app->cursor_line_start) {
        visibility_ring[line_index % rows] = pos;
        next = next_line_start(app, pos);
        if (next == pos) {
            break;
        }
        pos = next;
        ++line_index;
    }
    if (line_index >= rows) {
        app->view_top =
            visibility_ring[(line_index - rows + 1) % rows];
    }

    return app->view_top != old_view_top;
}

void screen_place_cursor(const AppState *app)
{
    int row = cursor_row_from_view(app);
    int col = (int)(app->cursor_pos - app->cursor_line_start) + 1;
    TextSegment cursor_segment;
    char cursor_ch = ' ';
    char ch;
    int old_row;
    int status_row = status_row_for_app(app);

    if (!graphics_active && text_wrap_active(app) &&
        locate_wrapped_segment(app, app->cursor_line_start,
                               app->cursor_pos, &cursor_segment)) {
        col = (int)(app->cursor_pos - cursor_segment.start) + 1;
    } else if (!graphics_active && !app->wrapping_enabled &&
               app->scroll_line_start == app->cursor_line_start) {
        col = (int)(app->cursor_pos - app->cursor_line_start -
                    app->line_scroll) +
              (app->line_scroll > 0 ? 2 : 1);
    }

    if (row < EDIT_TOP_ROW) {
        row = EDIT_TOP_ROW;
    }
    if (row >= status_row) {
        row = status_row - 1;
    }
    if (col < 1) {
        col = 1;
    }
    if (col > SCREEN_COLS) {
        col = SCREEN_COLS;
    }

    if (!graphics_active) {
        set_cursor_pos(row, col);
        return;
    }

    col = graphics_cursor_col_from_line(app);

    old_row = last_cursor_row;
    if (last_cursor_row >= EDIT_TOP_ROW && last_cursor_row < status_row) {
        draw_editor_line_at_row(app, last_cursor_row);
    }

    if (old_row != row && row >= EDIT_TOP_ROW && row < status_row) {
        draw_editor_line_at_row(app, row);
    }

    if (graphics_cursor_char_visible(app) &&
        app->cursor_pos < doc_len(&app->doc) &&
        doc_get_byte((Document *)&app->doc, app->cursor_pos, &ch) &&
        ch != '\n') {
        cursor_ch = ch;
    }

    write_graphics_char_attr(row, col, cursor_ch,
                             theme_for_app(app)->selection);
    last_cursor_row = row;
    last_cursor_col = col;
}

void screen_redraw(AppState *app)
{
    apply_display_mode(app);
    screen_ensure_cursor_visible(app);
    draw_toolbar(app);
    draw_editor(app);
    draw_status(app);
    screen_place_cursor(app);
    app->screen_dirty = 0;
    app->line_dirty = 0;
    app->status_dirty = 0;
    app->dirty_start = 0;
    app->dirty_end = 0;
}

void screen_redraw_cursor_line(AppState *app)
{
    int row;
    int status_row;

    apply_display_mode(app);
    screen_ensure_cursor_visible(app);
    row = cursor_row_from_view(app);
    status_row = status_row_for_app(app);

    if (text_wrap_active(app)) {
        draw_editor(app);
    } else if (row >= EDIT_TOP_ROW && row < status_row) {
        draw_editor_line_at_row(app, row);
    } else {
        draw_editor(app);
    }

    screen_place_cursor(app);
    app->line_dirty = 0;
    app->dirty_start = 0;
    app->dirty_end = 0;
}

void screen_redraw_dirty_range(AppState *app)
{
    apply_display_mode(app);
    screen_ensure_cursor_visible(app);

    if (app->dirty_start <= app->dirty_end) {
        if (text_wrap_active(app)) {
            draw_editor(app);
        } else if (graphics_active) {
            draw_graphics_dirty_range(app);
        } else {
            draw_text_dirty_range(app);
        }
    } else {
        draw_editor(app);
    }

    screen_place_cursor(app);
    app->line_dirty = 0;
    app->dirty_start = 0;
    app->dirty_end = 0;
}

void screen_redraw_status(AppState *app)
{
    apply_display_mode(app);
    draw_status(app);
    screen_place_cursor(app);
    app->status_dirty = 0;
}
