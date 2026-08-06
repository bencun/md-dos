#ifndef PREVLAY_H
#define PREVLAY_H

#include "fontpack.h"
#include "markdown.h"

#define PREVIEW_PAGE_COMMAND_CAP 512
#define PREVIEW_PAGE_TEXT_CAP 4096

enum PreviewFontRole {
    PREVIEW_FONT_BODY_REGULAR = 0,
    PREVIEW_FONT_BODY_BOLD,
    PREVIEW_FONT_BODY_ITALIC,
    PREVIEW_FONT_BODY_BOLD_ITALIC,
    PREVIEW_FONT_CODE,
    PREVIEW_FONT_H3_BOLD,
    PREVIEW_FONT_H3_BOLD_ITALIC,
    PREVIEW_FONT_H2_BOLD,
    PREVIEW_FONT_H2_BOLD_ITALIC,
    PREVIEW_FONT_H1_BOLD,
    PREVIEW_FONT_H1_BOLD_ITALIC,
    PREVIEW_FONT_COUNT
};

enum PreviewCommandType {
    PREVIEW_COMMAND_TEXT = 1,
    PREVIEW_COMMAND_RECT,
    PREVIEW_COMMAND_HLINE
};

typedef struct PreviewFaces {
    const FontFace *face[PREVIEW_FONT_COUNT];
} PreviewFaces;

typedef unsigned (*PreviewReadFn)(void *context, unsigned long pos,
                                  char *data, unsigned len);

typedef struct PreviewSource {
    void *context;
    PreviewReadFn read;
    unsigned long length;
} PreviewSource;

typedef struct PreviewBlockContext {
    unsigned char heading_level;
    unsigned char flags;
    unsigned char quote_depth;
    unsigned char list_depth;
    unsigned char base_style;
    unsigned char apply_inline;
    unsigned char code_block;
    unsigned char hidden;
} PreviewBlockContext;

typedef struct PreviewCheckpoint {
    unsigned long source_pos;
    unsigned long skip_rows;
    MarkdownState markdown;
    PreviewBlockContext block;
    unsigned char continuation;
} PreviewCheckpoint;

typedef struct PreviewCommand {
    short x;
    short y;
    short width;
    short height;
    unsigned short text_offset;
    unsigned short text_length;
    unsigned char type;
    unsigned char font_role;
    unsigned char color;
    unsigned char background;
} PreviewCommand;

typedef struct PreviewPage {
    PreviewCommand commands[PREVIEW_PAGE_COMMAND_CAP];
    unsigned char text[PREVIEW_PAGE_TEXT_CAP];
    unsigned command_count;
    unsigned text_length;
    int at_end;
    int truncated;
} PreviewPage;

void preview_checkpoint_reset(PreviewCheckpoint *checkpoint);
int preview_faces_complete(const PreviewFaces *faces);
int preview_layout_page(const PreviewSource *source,
                        const PreviewFaces *faces,
                        const PreviewCheckpoint *start,
                        PreviewPage *page,
                        PreviewCheckpoint *next);

#endif
