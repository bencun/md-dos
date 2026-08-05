#ifndef MARKDOWN_H
#define MARKDOWN_H

#define MD_MAX_LIST_DEPTH 8

enum MarkdownStyle {
    MD_STYLE_TEXT = 0,
    MD_STYLE_MARKUP,
    MD_STYLE_HEADING1,
    MD_STYLE_HEADING2,
    MD_STYLE_HEADING3,
    MD_STYLE_BOLD,
    MD_STYLE_ITALIC,
    MD_STYLE_BOLD_ITALIC,
    MD_STYLE_CODE,
    MD_STYLE_LIST_MARKER,
    MD_STYLE_LIST_TEXT,
    MD_STYLE_QUOTE_MARKER,
    MD_STYLE_QUOTE_TEXT,
    MD_STYLE_RULE,
    MD_STYLE_LINK,
    MD_STYLE_LINK_DEST
};

#define MD_LINE_RULE          0x01
#define MD_LINE_FENCE         0x02
#define MD_LINE_CODE          0x04
#define MD_LINE_LIST          0x08
#define MD_LINE_QUOTE         0x10
#define MD_LINE_REFERENCE     0x20

typedef struct MarkdownState {
    unsigned char fence_char;
    unsigned char fence_len;
    unsigned char quote_depth;
    unsigned char list_depth;
    unsigned char list_had_blank;
    unsigned char inline_code_ticks;
    unsigned char in_bold;
    unsigned char in_italic;
    unsigned char list_indent[MD_MAX_LIST_DEPTH];
} MarkdownState;

typedef struct MarkdownLineInfo {
    unsigned content_start;
    unsigned heading_level;
    unsigned quote_depth;
    unsigned list_depth;
    unsigned flags;
} MarkdownLineInfo;

void markdown_state_reset(MarkdownState *state);
void markdown_highlight_line(const char *line, unsigned len,
                             unsigned char *styles,
                             MarkdownState *state,
                             MarkdownLineInfo *info);
void markdown_highlight_continuation(const char *text, unsigned len,
                                     unsigned char *styles,
                                     MarkdownState *state,
                                     unsigned char base_style,
                                     int apply_inline);

#endif
