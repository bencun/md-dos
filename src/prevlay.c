#include "prevlay.h"

#include <string.h>

#define PREVIEW_CHUNK_CAP 256
#define PREVIEW_VISIBLE_CAP 1024
#define PREVIEW_LEFT 42
#define PREVIEW_RIGHT 610
#define PREVIEW_TOP 30
#define PREVIEW_BOTTOM 430

#define COLOR_BLUE 1
#define COLOR_LIGHT_GRAY 7
#define COLOR_DARK_GRAY 8
#define COLOR_LIGHT_BLUE 9
#define COLOR_LIGHT_GREEN 10
#define COLOR_LIGHT_CYAN 11
#define COLOR_LIGHT_MAGENTA 13
#define COLOR_YELLOW 14
#define COLOR_WHITE 15

typedef struct PreviewChunk {
    unsigned length;
    unsigned long next_pos;
    int ends_line;
} PreviewChunk;

static char chunk_bytes[PREVIEW_CHUNK_CAP + 1];
static unsigned char chunk_styles[PREVIEW_CHUNK_CAP];
static unsigned char visible_bytes[PREVIEW_VISIBLE_CAP];
static unsigned char visible_roles[PREVIEW_VISIBLE_CAP];
static unsigned char visible_colors[PREVIEW_VISIBLE_CAP];
static unsigned visible_length;

static unsigned face_advance(const PreviewFaces *faces,
                             unsigned char role,
                             unsigned char byte_value)
{
    FontGlyph glyph;

    if (role >= PREVIEW_FONT_COUNT ||
        !fontpack_glyph(faces->face[role], byte_value, &glyph)) {
        return 0;
    }
    return glyph.advance;
}

static unsigned text_width(const PreviewFaces *faces,
                           unsigned start, unsigned end)
{
    unsigned width = 0;
    unsigned i;

    for (i = start; i < end; ++i) {
        width += face_advance(faces, visible_roles[i], visible_bytes[i]);
    }
    return width;
}

static unsigned marker_width(const PreviewFaces *faces,
                             const unsigned char *marker, unsigned length)
{
    FontGlyph glyph;
    unsigned width = 0;
    unsigned i;

    for (i = 0; i < length; ++i) {
        if (fontpack_glyph(faces->face[PREVIEW_FONT_BODY_BOLD],
                           marker[i], &glyph)) {
            width += glyph.advance;
        }
    }
    return width;
}

static int add_command(PreviewPage *page, unsigned char type,
                       int x, int y, int width, int height,
                       unsigned char role, unsigned char color,
                       unsigned char background,
                       const unsigned char *text, unsigned length)
{
    PreviewCommand *command;

    if (page->command_count >= PREVIEW_PAGE_COMMAND_CAP ||
        page->text_length + length > PREVIEW_PAGE_TEXT_CAP) {
        return 0;
    }
    command = &page->commands[page->command_count++];
    command->type = type;
    command->x = (short)x;
    command->y = (short)y;
    command->width = (short)width;
    command->height = (short)height;
    command->font_role = role;
    command->color = color;
    command->background = background;
    command->text_offset = (unsigned short)page->text_length;
    command->text_length = (unsigned short)length;
    if (length > 0) {
        memcpy(page->text + page->text_length, text, length);
        page->text_length += length;
    }
    return 1;
}

static int add_text(PreviewPage *page, int x, int baseline,
                    unsigned char role, unsigned char color,
                    unsigned char background,
                    const unsigned char *text, unsigned length)
{
    return add_command(page, PREVIEW_COMMAND_TEXT, x, baseline, 0, 0,
                       role, color, background, text, length);
}

static int add_rect(PreviewPage *page, int x, int y, int width, int height,
                    unsigned char color)
{
    return add_command(page, PREVIEW_COMMAND_RECT, x, y, width, height,
                       0, color, 0, NULL, 0);
}

static int add_hline(PreviewPage *page, int x, int y, int width,
                     unsigned char color)
{
    return add_command(page, PREVIEW_COMMAND_HLINE, x, y, width, 1,
                       0, color, 0, NULL, 0);
}

void preview_checkpoint_reset(PreviewCheckpoint *checkpoint)
{
    memset(checkpoint, 0, sizeof(*checkpoint));
    markdown_state_reset(&checkpoint->markdown);
}

int preview_faces_complete(const PreviewFaces *faces)
{
    unsigned i;

    for (i = 0; i < PREVIEW_FONT_COUNT; ++i) {
        if (faces->face[i] == NULL) {
            return 0;
        }
    }
    return 1;
}

static int read_chunk(const PreviewSource *source, unsigned long pos,
                      PreviewChunk *chunk)
{
    unsigned got;
    unsigned i;

    if (pos >= source->length) {
        return 0;
    }
    got = source->read(source->context, pos, chunk_bytes,
                       PREVIEW_CHUNK_CAP + 1);
    if (got == 0) {
        return -1;
    }
    for (i = 0; i < got; ++i) {
        if (chunk_bytes[i] == '\n') {
            chunk->length = i;
            if (chunk->length > 0 &&
                chunk_bytes[chunk->length - 1] == '\r') {
                --chunk->length;
            }
            chunk->next_pos = pos + i + 1;
            chunk->ends_line = 1;
            return 1;
        }
    }
    if (got <= PREVIEW_CHUNK_CAP && pos + got >= source->length) {
        chunk->length = got;
        chunk->next_pos = pos + got;
        chunk->ends_line = 1;
        return 1;
    }
    chunk->length = PREVIEW_CHUNK_CAP;
    chunk->next_pos = pos + PREVIEW_CHUNK_CAP;
    chunk->ends_line = 0;
    return 1;
}

static void block_context_from_line(const MarkdownLineInfo *info,
                                    const MarkdownState *before,
                                    const MarkdownState *after,
                                    unsigned length,
                                    PreviewBlockContext *block)
{
    memset(block, 0, sizeof(*block));
    block->heading_level = (unsigned char)info->heading_level;
    block->flags = (unsigned char)info->flags;
    block->quote_depth = (unsigned char)info->quote_depth;
    block->list_depth = (unsigned char)info->list_depth;
    block->apply_inline = 1;
    block->base_style = MD_STYLE_TEXT;

    if (info->heading_level == 1) {
        block->base_style = MD_STYLE_HEADING1;
    } else if (info->heading_level == 2) {
        block->base_style = MD_STYLE_HEADING2;
    } else if (info->heading_level > 0) {
        block->base_style = MD_STYLE_HEADING3;
    } else if (info->flags & MD_LINE_CODE) {
        block->base_style = MD_STYLE_CODE;
        block->apply_inline = 0;
        block->code_block = 1;
    } else if (info->flags & MD_LINE_LIST) {
        block->base_style = MD_STYLE_LIST_TEXT;
    } else if (info->flags & MD_LINE_QUOTE) {
        block->base_style = MD_STYLE_QUOTE_TEXT;
    }

    if (info->flags & MD_LINE_REFERENCE) {
        block->hidden = 1;
    }
    if (info->flags & MD_LINE_RULE) {
        block->apply_inline = 0;
    }
    if (info->flags & MD_LINE_FENCE) {
        if ((before->fence_char == 0 && after->fence_char != 0) ||
            (before->fence_char != 0 && after->fence_char == 0)) {
            block->hidden = 1;
        }
    }
    if (length == 0 && info->flags == 0 && info->heading_level == 0) {
        block->apply_inline = 0;
    }
}

static unsigned char role_for_style(unsigned char style,
                                    const PreviewBlockContext *block)
{
    int italic = style == MD_STYLE_ITALIC ||
                 style == MD_STYLE_BOLD_ITALIC;

    if (style == MD_STYLE_CODE || block->code_block) {
        return PREVIEW_FONT_CODE;
    }
    if (block->heading_level == 1) {
        return (unsigned char)(italic ? PREVIEW_FONT_H1_BOLD_ITALIC :
                                        PREVIEW_FONT_H1_BOLD);
    }
    if (block->heading_level == 2) {
        return (unsigned char)(italic ? PREVIEW_FONT_H2_BOLD_ITALIC :
                                        PREVIEW_FONT_H2_BOLD);
    }
    if (block->heading_level > 0) {
        return (unsigned char)(italic ? PREVIEW_FONT_H3_BOLD_ITALIC :
                                        PREVIEW_FONT_H3_BOLD);
    }
    if (style == MD_STYLE_BOLD_ITALIC) {
        return PREVIEW_FONT_BODY_BOLD_ITALIC;
    }
    if (style == MD_STYLE_BOLD) {
        return PREVIEW_FONT_BODY_BOLD;
    }
    if (style == MD_STYLE_ITALIC) {
        return PREVIEW_FONT_BODY_ITALIC;
    }
    return PREVIEW_FONT_BODY_REGULAR;
}

static unsigned char color_for_style(unsigned char style,
                                     const PreviewBlockContext *block)
{
    if (style == MD_STYLE_LINK) {
        return COLOR_LIGHT_CYAN;
    }
    if (style == MD_STYLE_CODE || block->code_block) {
        return COLOR_LIGHT_GREEN;
    }
    if (block->heading_level == 1) {
        return COLOR_WHITE;
    }
    if (block->heading_level == 2) {
        return COLOR_YELLOW;
    }
    if (block->heading_level > 0) {
        return COLOR_LIGHT_GREEN;
    }
    if (style == MD_STYLE_BOLD_ITALIC) {
        return COLOR_YELLOW;
    }
    if (style == MD_STYLE_BOLD) {
        return COLOR_WHITE;
    }
    if (style == MD_STYLE_ITALIC ||
        (block->flags & MD_LINE_QUOTE)) {
        return COLOR_LIGHT_CYAN;
    }
    return COLOR_LIGHT_GRAY;
}

static void append_visible(unsigned char byte_value,
                           unsigned char role, unsigned char color)
{
    if (visible_length >= PREVIEW_VISIBLE_CAP) {
        return;
    }
    visible_bytes[visible_length] = byte_value;
    visible_roles[visible_length] = role;
    visible_colors[visible_length] = color;
    ++visible_length;
}

static void build_visible(const PreviewBlockContext *block,
                          unsigned start, unsigned length)
{
    unsigned i;
    unsigned spaces;
    unsigned column = 0;
    unsigned char style;
    unsigned char role;
    unsigned char color;
    int hide_reference = 0;
    int last_was_space = 0;

    visible_length = 0;
    for (i = start; i < length; ++i) {
        style = chunk_styles[i];
        if (hide_reference) {
            if (chunk_bytes[i] == ']' && style == MD_STYLE_MARKUP) {
                hide_reference = 0;
            }
            continue;
        }
        if (chunk_bytes[i] == '[' && style == MD_STYLE_MARKUP &&
            i > start && chunk_bytes[i - 1] == ']') {
            hide_reference = 1;
            continue;
        }
        if (style == MD_STYLE_MARKUP ||
            style == MD_STYLE_LINK_DEST ||
            style == MD_STYLE_LIST_MARKER ||
            style == MD_STYLE_QUOTE_MARKER ||
            style == MD_STYLE_RULE) {
            continue;
        }

        role = role_for_style(style, block);
        color = color_for_style(style, block);
        if (chunk_bytes[i] == '\t') {
            spaces = block->code_block ? 4U - (column & 3U) : 1U;
            while (spaces-- > 0) {
                if (block->code_block || !last_was_space) {
                    append_visible(' ', role, color);
                    last_was_space = 1;
                }
                ++column;
            }
        } else if (chunk_bytes[i] == ' ' && !block->code_block) {
            if (!last_was_space) {
                append_visible(' ', role, color);
                last_was_space = 1;
            }
            ++column;
        } else {
            append_visible((unsigned char)chunk_bytes[i], role, color);
            last_was_space = chunk_bytes[i] == ' ';
            ++column;
        }
    }
    if (!block->code_block) {
        while (visible_length > 0 &&
               visible_bytes[visible_length - 1] == ' ') {
            --visible_length;
        }
        start = 0;
        while (start < visible_length && visible_bytes[start] == ' ') {
            ++start;
        }
        if (start > 0) {
            memmove(visible_bytes, visible_bytes + start,
                    visible_length - start);
            memmove(visible_roles, visible_roles + start,
                    visible_length - start);
            memmove(visible_colors, visible_colors + start,
                    visible_length - start);
            visible_length -= start;
        }
    }
}

static int has_explicit_list_marker(unsigned content_start)
{
    unsigned i;

    for (i = 0; i < content_start; ++i) {
        if (chunk_styles[i] == MD_STYLE_LIST_MARKER &&
            chunk_bytes[i] != ' ' && chunk_bytes[i] != '\t') {
            return 1;
        }
    }
    return 0;
}

static unsigned make_list_marker(unsigned content_start,
                                 unsigned char *marker)
{
    unsigned end = content_start;
    unsigned start;
    unsigned len;

    while (end > 0 &&
           (chunk_bytes[end - 1] == ' ' || chunk_bytes[end - 1] == '\t')) {
        --end;
    }
    start = end;
    while (start > 0 && chunk_styles[start - 1] == MD_STYLE_LIST_MARKER &&
           chunk_bytes[start - 1] != ' ' &&
           chunk_bytes[start - 1] != '\t') {
        --start;
    }
    len = end - start;
    if (len == 1 && (chunk_bytes[start] == '-' ||
                     chunk_bytes[start] == '+' ||
                     chunk_bytes[start] == '*')) {
        marker[0] = 0x07;
        return 1;
    }
    if (len > 9) {
        len = 9;
    }
    if (len > 0) {
        memcpy(marker, chunk_bytes + start, len);
    }
    return len;
}

static unsigned block_role(const PreviewBlockContext *block)
{
    if (block->code_block) {
        return PREVIEW_FONT_CODE;
    }
    if (block->heading_level == 1) {
        return PREVIEW_FONT_H1_BOLD;
    }
    if (block->heading_level == 2) {
        return PREVIEW_FONT_H2_BOLD;
    }
    if (block->heading_level > 0) {
        return PREVIEW_FONT_H3_BOLD;
    }
    return PREVIEW_FONT_BODY_REGULAR;
}

static void row_bounds(const PreviewFaces *faces, unsigned start,
                       unsigned max_width, int preserve_spaces,
                       unsigned *end, unsigned *next)
{
    unsigned i = start;
    unsigned width = 0;
    unsigned advance;
    unsigned last_space = PREVIEW_VISIBLE_CAP + 1;

    while (i < visible_length) {
        advance = face_advance(faces, visible_roles[i], visible_bytes[i]);
        if (width + advance > max_width) {
            break;
        }
        width += advance;
        if (!preserve_spaces && visible_bytes[i] == ' ') {
            last_space = i;
        }
        ++i;
    }
    if (i == visible_length) {
        *end = i;
        *next = i;
        return;
    }
    if (i == start) {
        i = start + 1;
    } else if (last_space <= i && last_space >= start) {
        i = last_space;
    }
    *end = i;
    if (!preserve_spaces) {
        while (i < visible_length && visible_bytes[i] == ' ') {
            ++i;
        }
    }
    *next = i;
}

static unsigned row_command_count(const PreviewBlockContext *block,
                                  unsigned start, unsigned end,
                                  int marker_length)
{
    unsigned count = block->quote_depth;
    unsigned i = start;

    if (block->code_block) {
        ++count;
    }
    if (marker_length > 0) {
        ++count;
    }
    while (i < end) {
        unsigned char role = visible_roles[i];
        unsigned char color = visible_colors[i];

        if (!block->code_block && role == PREVIEW_FONT_CODE) {
            ++count;
        }
        ++count;
        ++i;
        while (i < end && visible_roles[i] == role &&
               visible_colors[i] == color) {
            ++i;
        }
    }
    return count;
}

static int emit_row(PreviewPage *page, const PreviewFaces *faces,
                    const PreviewBlockContext *block,
                    unsigned start, unsigned end, int x, int y,
                    const unsigned char *marker, unsigned marker_length)
{
    const FontFace *line_face = faces->face[block_role(block)];
    unsigned i;
    unsigned run_end;
    unsigned run_width;
    unsigned char role;
    unsigned char color;
    unsigned list_width;
    int baseline = y + line_face->ascent;
    int pen = x;

    if (block->code_block &&
        !add_rect(page, x - 7, y, PREVIEW_RIGHT - x + 14,
                  line_face->line_advance, COLOR_DARK_GRAY)) {
        return 0;
    }
    for (i = 0; i < block->quote_depth; ++i) {
        if (!add_rect(page, PREVIEW_LEFT - 10 + (int)i * 10, y,
                      2, line_face->line_advance, COLOR_LIGHT_BLUE)) {
            return 0;
        }
    }
    if (marker_length > 0) {
        list_width = marker_width(faces, marker, marker_length);
        if (!add_text(page, x - (int)list_width - 6, baseline,
                      PREVIEW_FONT_BODY_BOLD, COLOR_YELLOW, COLOR_BLUE,
                      marker, marker_length)) {
            return 0;
        }
    }

    i = start;
    while (i < end) {
        role = visible_roles[i];
        color = visible_colors[i];
        run_end = i + 1;
        while (run_end < end && visible_roles[run_end] == role &&
               visible_colors[run_end] == color) {
            ++run_end;
        }
        run_width = text_width(faces, i, run_end);
        if (!block->code_block && role == PREVIEW_FONT_CODE &&
            !add_rect(page, pen - 2, y, run_width + 4,
                      line_face->line_advance, COLOR_DARK_GRAY)) {
            return 0;
        }
        if (!add_text(page, pen, baseline, role, color,
                      (unsigned char)((block->code_block ||
                                       role == PREVIEW_FONT_CODE) ?
                                      COLOR_DARK_GRAY : COLOR_BLUE),
                      visible_bytes + i, run_end - i)) {
            return 0;
        }
        pen += run_width;
        i = run_end;
    }
    return 1;
}

static void advance_checkpoint(PreviewCheckpoint *checkpoint,
                               const PreviewChunk *chunk,
                               const MarkdownState *after,
                               const PreviewBlockContext *block)
{
    checkpoint->source_pos = chunk->next_pos;
    checkpoint->skip_rows = 0;
    checkpoint->markdown = *after;
    if (chunk->ends_line) {
        checkpoint->continuation = 0;
        memset(&checkpoint->block, 0, sizeof(checkpoint->block));
    } else {
        checkpoint->continuation = 1;
        checkpoint->block = *block;
    }
}

static void add_empty_message(PreviewPage *page, const PreviewFaces *faces,
                              int empty_document)
{
    static const unsigned char empty_text[] = "This document is empty.";
    static const unsigned char hidden_text[] =
        "This document has no visible Markdown content.";
    const FontFace *face = faces->face[PREVIEW_FONT_BODY_ITALIC];
    const unsigned char *text = empty_document ? empty_text : hidden_text;
    unsigned length = empty_document ? sizeof(empty_text) - 1 :
                                       sizeof(hidden_text) - 1;

    add_text(page, 210, PREVIEW_TOP + face->ascent + 30,
             PREVIEW_FONT_BODY_ITALIC, COLOR_LIGHT_CYAN, COLOR_BLUE,
             text, length);
}

int preview_layout_page(const PreviewSource *source,
                        const PreviewFaces *faces,
                        const PreviewCheckpoint *start,
                        PreviewPage *page,
                        PreviewCheckpoint *next)
{
    PreviewCheckpoint current = *start;
    PreviewChunk chunk;
    PreviewBlockContext block;
    MarkdownState before;
    MarkdownState after;
    MarkdownLineInfo info;
    unsigned content_start;
    unsigned row_start;
    unsigned row_end;
    unsigned row_next;
    unsigned row_index;
    unsigned commands_needed;
    unsigned marker_length;
    unsigned char marker[10];
    unsigned line_role;
    unsigned line_advance;
    unsigned max_width;
    int x;
    int y = PREVIEW_TOP;
    int pre_gap;
    int read_result;
    int first_visible_row;

    memset(page, 0, sizeof(*page));
    *next = current;
    if (!preview_faces_complete(faces) || source->read == NULL) {
        return 0;
    }

    while (current.source_pos < source->length) {
        read_result = read_chunk(source, current.source_pos, &chunk);
        if (read_result < 0) {
            page->truncated = 1;
            break;
        }
        if (read_result == 0) {
            break;
        }

        before = current.markdown;
        after = before;
        if (!current.continuation) {
            markdown_highlight_line(chunk_bytes, chunk.length,
                                    chunk_styles, &after, &info);
            block_context_from_line(&info, &before, &after,
                                    chunk.length, &block);
            content_start = info.content_start;
            if (content_start > chunk.length) {
                content_start = chunk.length;
            }
        } else {
            block = current.block;
            markdown_highlight_continuation(chunk_bytes, chunk.length,
                                            chunk_styles, &after,
                                            block.base_style,
                                            block.apply_inline);
            content_start = 0;
        }

        if (block.hidden) {
            advance_checkpoint(&current, &chunk, &after, &block);
            continue;
        }
        if (!current.continuation && chunk.length == 0 && block.flags == 0) {
            if (y + 8 <= PREVIEW_BOTTOM) {
                y += 8;
            }
            advance_checkpoint(&current, &chunk, &after, &block);
            continue;
        }
        if (block.flags & MD_LINE_RULE) {
            if (y + 15 > PREVIEW_BOTTOM && page->command_count > 0) {
                *next = current;
                return 1;
            }
            if (y + 15 > PREVIEW_BOTTOM) {
                y = PREVIEW_TOP;
            }
            add_hline(page, PREVIEW_LEFT, y + 7,
                      PREVIEW_RIGHT - PREVIEW_LEFT, COLOR_DARK_GRAY);
            y += 15;
            advance_checkpoint(&current, &chunk, &after, &block);
            continue;
        }

        build_visible(&block, content_start, chunk.length);
        if (visible_length == 0 && block.code_block) {
            append_visible(' ', PREVIEW_FONT_CODE, COLOR_LIGHT_GREEN);
        }
        if (visible_length == 0) {
            advance_checkpoint(&current, &chunk, &after, &block);
            continue;
        }

        x = PREVIEW_LEFT + (int)block.quote_depth * 10 +
            (int)block.list_depth * 20;
        if (block.code_block) {
            x += 6;
        }
        if (x > PREVIEW_RIGHT - 40) {
            x = PREVIEW_RIGHT - 40;
        }
        max_width = (unsigned)(PREVIEW_RIGHT - x);
        line_role = block_role(&block);
        line_advance = faces->face[line_role]->line_advance;
        marker_length = 0;
        if (!current.continuation && block.list_depth > 0 &&
            has_explicit_list_marker(content_start)) {
            marker_length = make_list_marker(content_start, marker);
        }

        row_start = 0;
        row_index = 0;
        first_visible_row = 1;
        while (row_start < visible_length) {
            row_bounds(faces, row_start, max_width, block.code_block,
                       &row_end, &row_next);
            if (row_end <= row_start) {
                row_end = row_start + 1;
                row_next = row_end;
            }
            if ((unsigned long)row_index < current.skip_rows) {
                ++row_index;
                row_start = row_next;
                continue;
            }

            pre_gap = 0;
            if (first_visible_row && current.skip_rows == 0 &&
                !current.continuation && page->command_count > 0) {
                if (block.heading_level > 0) {
                    pre_gap = 7;
                }
            }
            if (y + pre_gap + (int)line_advance > PREVIEW_BOTTOM &&
                page->command_count > 0) {
                *next = current;
                next->skip_rows = row_index;
                return 1;
            }
            if (y + pre_gap + (int)line_advance > PREVIEW_BOTTOM) {
                y = PREVIEW_TOP;
                pre_gap = 0;
            }
            y += pre_gap;
            commands_needed = row_command_count(
                &block, row_start, row_end,
                row_index == 0 ? (int)marker_length : 0);
            if ((page->command_count + commands_needed >
                 PREVIEW_PAGE_COMMAND_CAP ||
                 page->text_length + (row_end - row_start) +
                 (row_index == 0 ? marker_length : 0) >
                 PREVIEW_PAGE_TEXT_CAP) && page->command_count > 0) {
                *next = current;
                next->skip_rows = row_index;
                return 1;
            }
            if (!emit_row(page, faces, &block, row_start, row_end, x, y,
                          marker, row_index == 0 ? marker_length : 0)) {
                page->truncated = 1;
                *next = current;
                next->skip_rows = row_index;
                return 1;
            }
            y += line_advance;
            first_visible_row = 0;
            ++row_index;
            row_start = row_next;
        }

        if (chunk.ends_line && block.heading_level > 0 &&
            y + 5 <= PREVIEW_BOTTOM) {
            y += 5;
        }
        advance_checkpoint(&current, &chunk, &after, &block);
    }

    *next = current;
    page->at_end = current.source_pos >= source->length;
    if (page->command_count == 0 && page->at_end) {
        add_empty_message(page, faces, source->length == 0);
        page->at_end = 1;
    }
    return 1;
}
