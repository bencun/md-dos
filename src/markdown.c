#include "markdown.h"

#include <string.h>

static int is_space_tab(char ch)
{
    return ch == ' ' || ch == '\t';
}

static int is_ascii_punctuation(char ch)
{
    unsigned char value = (unsigned char)ch;

    return (value >= 0x21 && value <= 0x2f) ||
           (value >= 0x3a && value <= 0x40) ||
           (value >= 0x5b && value <= 0x60) ||
           (value >= 0x7b && value <= 0x7e);
}

static unsigned next_tab_stop(unsigned column)
{
    return (column + 4U) & ~3U;
}

static void set_style_range(unsigned char *styles, unsigned start,
                            unsigned end, unsigned char style)
{
    unsigned i;

    for (i = start; i < end; ++i) {
        styles[i] = style;
    }
}

static unsigned consume_indent(const char *line, unsigned len,
                               unsigned start, unsigned *columns)
{
    unsigned i = start;
    unsigned column = 0;

    while (i < len && is_space_tab(line[i])) {
        if (line[i] == '\t') {
            column = next_tab_stop(column);
        } else {
            ++column;
        }
        ++i;
    }
    *columns = column;
    return i;
}

static unsigned consume_small_indent(const char *line, unsigned len,
                                     unsigned start)
{
    unsigned i = start;
    unsigned columns = 0;
    unsigned next;

    while (i < len && is_space_tab(line[i])) {
        next = line[i] == '\t' ? next_tab_stop(columns) : columns + 1;
        if (next > 3) {
            break;
        }
        columns = next;
        ++i;
    }
    return i;
}

static int range_is_blank(const char *line, unsigned len, unsigned start)
{
    unsigned i;

    for (i = start; i < len; ++i) {
        if (!is_space_tab(line[i])) {
            return 0;
        }
    }
    return 1;
}

static unsigned parse_quote_prefix(const char *line, unsigned len,
                                   unsigned char *styles,
                                   unsigned *depth)
{
    unsigned i = 0;
    unsigned marker_start;
    unsigned content_start = 0;
    unsigned count = 0;

    for (;;) {
        marker_start = i;
        i = consume_small_indent(line, len, i);
        if (i >= len || line[i] != '>') {
            i = marker_start;
            break;
        }
        ++i;
        if (i < len && is_space_tab(line[i])) {
            ++i;
        }
        set_style_range(styles, marker_start, i, MD_STYLE_QUOTE_MARKER);
        content_start = i;
        ++count;
    }

    *depth = count;
    return count > 0 ? content_start : 0;
}

static unsigned marker_run(const char *line, unsigned len,
                           unsigned start, char marker)
{
    unsigned i = start;

    while (i < len && line[i] == marker) {
        ++i;
    }
    return i - start;
}

static int is_fence_at(const char *line, unsigned len, unsigned start,
                       char wanted, unsigned minimum, unsigned *run_len,
                       int closing)
{
    unsigned run;
    unsigned i;
    char marker;

    if (start >= len) {
        return 0;
    }
    marker = line[start];
    if ((marker != '`' && marker != '~') ||
        (wanted != 0 && marker != wanted)) {
        return 0;
    }
    run = marker_run(line, len, start, marker);
    if (run < minimum) {
        return 0;
    }
    if (closing) {
        for (i = start + run; i < len; ++i) {
            if (!is_space_tab(line[i])) {
                return 0;
            }
        }
    } else if (marker == '`') {
        for (i = start + run; i < len; ++i) {
            if (line[i] == '`') {
                return 0;
            }
        }
    }
    *run_len = run;
    return 1;
}

static int is_thematic_break(const char *line, unsigned len,
                             unsigned start)
{
    unsigned i;
    unsigned marks = 0;
    char marker = 0;

    for (i = start; i < len; ++i) {
        if (is_space_tab(line[i])) {
            continue;
        }
        if (marker == 0) {
            marker = line[i];
            if (marker != '-' && marker != '*' && marker != '_') {
                return 0;
            }
        } else if (line[i] != marker) {
            return 0;
        }
        ++marks;
    }
    return marks >= 3;
}

static int parse_list_marker(const char *line, unsigned len,
                             unsigned start, unsigned *marker_end,
                             unsigned *content_end)
{
    unsigned i = start;
    unsigned digits = 0;
    unsigned spaces = 0;

    if (i >= len) {
        return 0;
    }
    if (line[i] == '-' || line[i] == '+' || line[i] == '*') {
        ++i;
    } else {
        while (i < len && line[i] >= '0' && line[i] <= '9' && digits < 9) {
            ++i;
            ++digits;
        }
        if (digits == 0 || i >= len ||
            (line[i] != '.' && line[i] != ')')) {
            return 0;
        }
        ++i;
    }

    *marker_end = i;
    if (i == len) {
        *content_end = i;
        return 1;
    }
    if (!is_space_tab(line[i])) {
        return 0;
    }
    while (i < len && is_space_tab(line[i]) && spaces < 4) {
        ++i;
        ++spaces;
    }
    *content_end = i;
    return 1;
}

static unsigned update_list_stack(MarkdownState *state,
                                  unsigned marker_column,
                                  unsigned content_column)
{
    unsigned depth = state->list_depth;

    while (depth > 0 && marker_column < state->list_indent[depth - 1]) {
        --depth;
    }
    if (depth < MD_MAX_LIST_DEPTH) {
        state->list_indent[depth] =
            (unsigned char)(content_column > 255 ? 255 : content_column);
        ++depth;
    } else {
        state->list_indent[MD_MAX_LIST_DEPTH - 1] =
            (unsigned char)(content_column > 255 ? 255 : content_column);
    }
    state->list_depth = (unsigned char)depth;
    state->list_had_blank = 0;
    return depth;
}

static unsigned find_label_end(const char *line, unsigned len,
                               unsigned start)
{
    unsigned i;
    unsigned depth = 0;

    for (i = start; i < len; ++i) {
        if (line[i] == '\\' && i + 1 < len) {
            ++i;
            continue;
        }
        if (line[i] == '[') {
            ++depth;
        } else if (line[i] == ']') {
            if (depth == 0) {
                return i;
            }
            --depth;
        }
    }
    return len;
}

static unsigned find_link_paren_end(const char *line, unsigned len,
                                    unsigned start)
{
    unsigned i;
    unsigned depth = 1;

    for (i = start; i < len; ++i) {
        if (line[i] == '\\' && i + 1 < len) {
            ++i;
            continue;
        }
        if (line[i] == '(') {
            ++depth;
        } else if (line[i] == ')') {
            --depth;
            if (depth == 0) {
                return i;
            }
        }
    }
    return len;
}

static void style_escaped_label(const char *line, unsigned start,
                                unsigned end, unsigned char *styles)
{
    unsigned i;

    for (i = start; i < end; ++i) {
        styles[i] = MD_STYLE_LINK;
        if (line[i] == '\\' && i + 1 < end &&
            is_ascii_punctuation(line[i + 1])) {
            styles[i] = MD_STYLE_MARKUP;
            ++i;
            styles[i] = MD_STYLE_LINK;
        }
    }
}

static unsigned style_link(const char *line, unsigned len, unsigned start,
                           unsigned char *styles)
{
    unsigned label_end;
    unsigned ref_end;
    unsigned paren_end;
    unsigned next;

    if (line[start] != '[') {
        return start;
    }
    label_end = find_label_end(line, len, start + 1);
    if (label_end >= len) {
        return start;
    }

    styles[start] = MD_STYLE_MARKUP;
    style_escaped_label(line, start + 1, label_end, styles);
    styles[label_end] = MD_STYLE_MARKUP;
    next = label_end + 1;

    if (next < len && line[next] == '(') {
        paren_end = find_link_paren_end(line, len, next + 1);
        if (paren_end >= len) {
            return label_end;
        }
        styles[next] = MD_STYLE_MARKUP;
        set_style_range(styles, next + 1, paren_end, MD_STYLE_LINK_DEST);
        styles[paren_end] = MD_STYLE_MARKUP;
        return paren_end;
    }

    if (next < len && line[next] == '[') {
        ref_end = find_label_end(line, len, next + 1);
        if (ref_end >= len) {
            return label_end;
        }
        styles[next] = MD_STYLE_MARKUP;
        style_escaped_label(line, next + 1, ref_end, styles);
        styles[ref_end] = MD_STYLE_MARKUP;
        return ref_end;
    }

    return label_end;
}

static unsigned active_inline_style(const MarkdownState *state,
                                    unsigned char base)
{
    if (state->in_bold && state->in_italic) {
        return MD_STYLE_BOLD_ITALIC;
    }
    if (state->in_bold) {
        return MD_STYLE_BOLD;
    }
    if (state->in_italic) {
        return MD_STYLE_ITALIC;
    }
    return base;
}

static void apply_inline_styles(const char *line, unsigned len,
                                unsigned start, unsigned char *styles,
                                MarkdownState *state)
{
    unsigned i = start;
    unsigned run;
    unsigned link_end;
    unsigned char base;

    while (i < len) {
        base = styles[i];
        if (state->inline_code_ticks != 0) {
            if (line[i] == '`') {
                run = marker_run(line, len, i, '`');
                if (run == state->inline_code_ticks) {
                    set_style_range(styles, i, i + run, MD_STYLE_MARKUP);
                    state->inline_code_ticks = 0;
                } else {
                    set_style_range(styles, i, i + run, MD_STYLE_CODE);
                }
                i += run;
            } else {
                styles[i++] = MD_STYLE_CODE;
            }
            continue;
        }

        if (line[i] == '\\' && i + 1 < len &&
            is_ascii_punctuation(line[i + 1])) {
            styles[i] = MD_STYLE_MARKUP;
            styles[i + 1] = (unsigned char)active_inline_style(state,
                                                                styles[i + 1]);
            i += 2;
            continue;
        }

        if (line[i] == '`') {
            run = marker_run(line, len, i, '`');
            set_style_range(styles, i, i + run, MD_STYLE_MARKUP);
            state->inline_code_ticks =
                (unsigned char)(run > 255 ? 255 : run);
            i += run;
            continue;
        }

        if (line[i] == '[') {
            link_end = style_link(line, len, i, styles);
            if (link_end > i) {
                i = link_end + 1;
                continue;
            }
        }

        if (line[i] == '*') {
            run = marker_run(line, len, i, '*');
            set_style_range(styles, i, i + run, MD_STYLE_MARKUP);
            while (run >= 2) {
                state->in_bold = (unsigned char)!state->in_bold;
                run -= 2;
            }
            if (run != 0) {
                state->in_italic = (unsigned char)!state->in_italic;
            }
            i = i + marker_run(line, len, i, '*');
            continue;
        }

        styles[i] = (unsigned char)active_inline_style(state, base);
        ++i;
    }
}

static int style_reference_definition(const char *line, unsigned len,
                                      unsigned start,
                                      unsigned char *styles)
{
    unsigned label_end;

    if (start >= len || line[start] != '[') {
        return 0;
    }
    label_end = find_label_end(line, len, start + 1);
    if (label_end >= len || label_end + 1 >= len ||
        line[label_end + 1] != ':') {
        return 0;
    }
    styles[start] = MD_STYLE_MARKUP;
    style_escaped_label(line, start + 1, label_end, styles);
    styles[label_end] = MD_STYLE_MARKUP;
    styles[label_end + 1] = MD_STYLE_MARKUP;
    set_style_range(styles, label_end + 2, len, MD_STYLE_LINK_DEST);
    return 1;
}

void markdown_state_reset(MarkdownState *state)
{
    memset(state, 0, sizeof(*state));
}

void markdown_highlight_line(const char *line, unsigned len,
                             unsigned char *styles,
                             MarkdownState *state,
                             MarkdownLineInfo *info)
{
    MarkdownLineInfo local_info;
    unsigned quote_depth;
    unsigned old_quote_depth;
    unsigned quote_end;
    unsigned indent_end;
    unsigned indent_columns;
    unsigned leaf_start;
    unsigned candidate;
    unsigned run;
    unsigned marker_end;
    unsigned content_end;
    unsigned marker_column;
    unsigned content_column;
    unsigned hashes;
    unsigned i;
    int explicit_list = 0;
    int list_continuation = 0;
    int obvious_block = 0;

    if (info == 0) {
        info = &local_info;
    }
    info->content_start = 0;
    info->heading_level = 0;
    info->quote_depth = 0;
    info->list_depth = 0;
    info->flags = 0;
    for (i = 0; i < len; ++i) {
        styles[i] = MD_STYLE_TEXT;
    }

    old_quote_depth = state->quote_depth;
    quote_end = parse_quote_prefix(line, len, styles, &quote_depth);
    state->quote_depth = (unsigned char)quote_depth;
    info->quote_depth = quote_depth;
    if (quote_depth > 0) {
        info->flags |= MD_LINE_QUOTE;
        set_style_range(styles, quote_end, len, MD_STYLE_QUOTE_TEXT);
    }
    if (quote_depth != old_quote_depth) {
        state->list_depth = 0;
        state->list_had_blank = 0;
        state->inline_code_ticks = 0;
        state->in_bold = 0;
        state->in_italic = 0;
    }

    candidate = consume_small_indent(line, len, quote_end);
    if (state->fence_char != 0) {
        if (state->list_depth > 0) {
            indent_end = consume_indent(line, len, quote_end,
                                        &indent_columns);
            if (indent_columns >=
                    state->list_indent[state->list_depth - 1] &&
                indent_columns <=
                    state->list_indent[state->list_depth - 1] + 3) {
                candidate = indent_end;
            }
        }
        set_style_range(styles, quote_end, len, MD_STYLE_CODE);
        if (is_fence_at(line, len, candidate, (char)state->fence_char,
                        state->fence_len, &run, 1)) {
            set_style_range(styles, candidate, candidate + run,
                            MD_STYLE_MARKUP);
            state->fence_char = 0;
            state->fence_len = 0;
        }
        state->inline_code_ticks = 0;
        state->in_bold = 0;
        state->in_italic = 0;
        info->content_start = quote_end;
        info->flags |= MD_LINE_CODE | MD_LINE_FENCE;
        return;
    }

    if (range_is_blank(line, len, quote_end)) {
        if (state->list_depth > 0) {
            state->list_had_blank = 1;
        }
        state->inline_code_ticks = 0;
        state->in_bold = 0;
        state->in_italic = 0;
        return;
    }

    if (is_thematic_break(line, len, candidate)) {
        set_style_range(styles, quote_end, len, MD_STYLE_RULE);
        state->list_depth = 0;
        state->list_had_blank = 0;
        state->inline_code_ticks = 0;
        state->in_bold = 0;
        state->in_italic = 0;
        info->content_start = candidate;
        info->flags |= MD_LINE_RULE;
        return;
    }

    indent_end = consume_indent(line, len, quote_end, &indent_columns);
    if ((state->list_depth == 0 && indent_columns >= 4) ||
        (state->list_depth > 0 &&
         indent_columns >= state->list_indent[state->list_depth - 1] + 4)) {
        set_style_range(styles, quote_end, indent_end, MD_STYLE_MARKUP);
        set_style_range(styles, indent_end, len, MD_STYLE_CODE);
        state->inline_code_ticks = 0;
        state->in_bold = 0;
        state->in_italic = 0;
        info->content_start = indent_end;
        info->flags |= MD_LINE_CODE;
        return;
    }

    if (parse_list_marker(line, len, indent_end,
                          &marker_end, &content_end)) {
        explicit_list = 1;
        marker_column = indent_columns;
        content_column = indent_columns + (content_end - indent_end);
        info->list_depth = update_list_stack(state, marker_column,
                                             content_column);
        set_style_range(styles, quote_end, content_end, MD_STYLE_LIST_MARKER);
        set_style_range(styles, content_end, len, MD_STYLE_LIST_TEXT);
        info->content_start = content_end;
        info->flags |= MD_LINE_LIST;
        leaf_start = content_end;
        state->inline_code_ticks = 0;
        state->in_bold = 0;
        state->in_italic = 0;
    } else {
        candidate = consume_small_indent(line, len, quote_end);
        hashes = 0;
        while (candidate + hashes < len && hashes < 6 &&
               line[candidate + hashes] == '#') {
            ++hashes;
        }
        obvious_block = hashes > 0 &&
            (candidate + hashes == len ||
             is_space_tab(line[candidate + hashes]));
        if (state->list_depth > 0 &&
            indent_columns >= state->list_indent[state->list_depth - 1]) {
            list_continuation = 1;
            leaf_start = indent_end;
        } else if (state->list_depth > 0 &&
                   !state->list_had_blank && !obvious_block) {
            list_continuation = 1;
            leaf_start = quote_end;
        } else {
            state->list_depth = 0;
            state->list_had_blank = 0;
            leaf_start = quote_end;
        }
        if (list_continuation) {
            set_style_range(styles, quote_end, len, MD_STYLE_LIST_TEXT);
            info->list_depth = state->list_depth;
            info->flags |= MD_LINE_LIST;
        }
        info->content_start = leaf_start;
    }

    candidate = consume_small_indent(line, len, leaf_start);
    if (is_fence_at(line, len, candidate, 0, 3, &run, 0)) {
        state->fence_char = (unsigned char)line[candidate];
        state->fence_len = (unsigned char)(run > 255 ? 255 : run);
        set_style_range(styles, leaf_start, len, MD_STYLE_CODE);
        set_style_range(styles, candidate, candidate + run,
                        MD_STYLE_MARKUP);
        state->inline_code_ticks = 0;
        state->in_bold = 0;
        state->in_italic = 0;
        info->content_start = candidate + run;
        info->flags |= MD_LINE_CODE | MD_LINE_FENCE;
        return;
    }

    if (is_thematic_break(line, len, candidate)) {
        set_style_range(styles, leaf_start, len, MD_STYLE_RULE);
        state->inline_code_ticks = 0;
        state->in_bold = 0;
        state->in_italic = 0;
        info->content_start = candidate;
        info->flags |= MD_LINE_RULE;
        return;
    }

    hashes = 0;
    while (candidate + hashes < len && hashes < 6 &&
           line[candidate + hashes] == '#') {
        ++hashes;
    }
    if (hashes > 0 &&
        (candidate + hashes == len ||
         is_space_tab(line[candidate + hashes]))) {
        unsigned body = candidate + hashes;

        while (body < len && is_space_tab(line[body])) {
            ++body;
        }
        set_style_range(styles, candidate, body, MD_STYLE_MARKUP);
        if (hashes == 1) {
            set_style_range(styles, body, len, MD_STYLE_HEADING1);
        } else if (hashes == 2) {
            set_style_range(styles, body, len, MD_STYLE_HEADING2);
        } else {
            set_style_range(styles, body, len, MD_STYLE_HEADING3);
        }
        state->inline_code_ticks = 0;
        state->in_bold = 0;
        state->in_italic = 0;
        apply_inline_styles(line, len, body, styles, state);
        state->inline_code_ticks = 0;
        state->in_bold = 0;
        state->in_italic = 0;
        info->content_start = body;
        info->heading_level = hashes;
        return;
    }

    if (style_reference_definition(line, len, candidate, styles)) {
        state->inline_code_ticks = 0;
        state->in_bold = 0;
        state->in_italic = 0;
        info->content_start = candidate;
        info->flags |= MD_LINE_REFERENCE;
        return;
    }

    if (explicit_list) {
        state->list_had_blank = 0;
    }
    apply_inline_styles(line, len, leaf_start, styles, state);
}

void markdown_highlight_continuation(const char *text, unsigned len,
                                     unsigned char *styles,
                                     MarkdownState *state,
                                     unsigned char base_style,
                                     int apply_inline)
{
    unsigned i;

    for (i = 0; i < len; ++i) {
        styles[i] = base_style;
    }
    if (apply_inline) {
        apply_inline_styles(text, len, 0, styles, state);
    }
}
