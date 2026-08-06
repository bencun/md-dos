#include "fontpack.h"
#include "prevlay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct MemorySource {
    const char *text;
    unsigned long length;
} MemorySource;

static const char *face_tags[PREVIEW_FONT_COUNT] = {
    "BODYR16", "BODYB16", "BODYI16", "BODYX16", "CODE15",
    "H3B19", "H3X19", "H2B24", "H2X24", "H1B30", "H1X30"
};

static void fail(FontPack *pack, const char *message)
{
    fontpack_free(pack);
    fprintf(stderr, "preview_layout_test: %s\n", message);
    exit(1);
}

static unsigned memory_read(void *context, unsigned long pos,
                            char *data, unsigned len)
{
    MemorySource *source = (MemorySource *)context;
    unsigned long available;

    if (pos >= source->length) {
        return 0;
    }
    available = source->length - pos;
    if (available < len) {
        len = (unsigned)available;
    }
    memcpy(data, source->text + pos, len);
    return len;
}

static int bytes_contain(const unsigned char *bytes, unsigned length,
                         const char *wanted)
{
    unsigned wanted_len = strlen(wanted);
    unsigned i;

    if (wanted_len == 0 || wanted_len > length) {
        return 0;
    }
    for (i = 0; i + wanted_len <= length; ++i) {
        if (memcmp(bytes + i, wanted, wanted_len) == 0) {
            return 1;
        }
    }
    return 0;
}

static int has_text_role(const PreviewPage *page, const char *wanted,
                         unsigned char role)
{
    unsigned i;
    const PreviewCommand *command;

    for (i = 0; i < page->command_count; ++i) {
        command = &page->commands[i];
        if (command->type == PREVIEW_COMMAND_TEXT &&
            command->font_role == role &&
            bytes_contain(page->text + command->text_offset,
                          command->text_length, wanted)) {
            return 1;
        }
    }
    return 0;
}

static int has_text_background(const PreviewPage *page, const char *wanted,
                               unsigned char background)
{
    unsigned i;
    const PreviewCommand *command;

    for (i = 0; i < page->command_count; ++i) {
        command = &page->commands[i];
        if (command->type == PREVIEW_COMMAND_TEXT &&
            command->background == background &&
            bytes_contain(page->text + command->text_offset,
                          command->text_length, wanted)) {
            return 1;
        }
    }
    return 0;
}

static int has_command(const PreviewPage *page, unsigned char type)
{
    unsigned i;

    for (i = 0; i < page->command_count; ++i) {
        if (page->commands[i].type == type) {
            return 1;
        }
    }
    return 0;
}

static int has_bullet(const PreviewPage *page)
{
    unsigned i;
    const PreviewCommand *command;

    for (i = 0; i < page->command_count; ++i) {
        command = &page->commands[i];
        if (command->type == PREVIEW_COMMAND_TEXT &&
            command->text_length == 1 &&
            page->text[command->text_offset] == 0x07) {
            return 1;
        }
    }
    return 0;
}

static void load_faces(FontPack *pack, PreviewFaces *faces)
{
    unsigned i;

    for (i = 0; i < PREVIEW_FONT_COUNT; ++i) {
        faces->face[i] = fontpack_find(pack, face_tags[i]);
    }
    if (!preview_faces_complete(faces)) {
        fail(pack, "required font face is missing");
    }
}

static void test_semantic_page(FontPack *pack, const PreviewFaces *faces)
{
    static const char markdown[] =
        "# Heading *one*\n"
        "Body **bold**, *italic*, ***both***, `code`, and [link](secret).\n"
        "> quoted text\n"
        "- bullet item\n"
        "1. ordered item\n"
        "---\n"
        "```c\n"
        "int main(void);\n"
        "```\n"
        "[ref]: /also-hidden\n";
    MemorySource memory;
    PreviewSource source;
    PreviewCheckpoint start;
    PreviewCheckpoint next;
    PreviewPage page;

    memory.text = markdown;
    memory.length = sizeof(markdown) - 1;
    source.context = &memory;
    source.read = memory_read;
    source.length = memory.length;
    preview_checkpoint_reset(&start);
    if (!preview_layout_page(&source, faces, &start, &page, &next)) {
        fail(pack, "semantic page layout failed");
    }
    if (!page.at_end || page.truncated || page.command_count == 0) {
        fail(pack, "semantic page did not complete");
    }
    if (!has_text_role(&page, "Heading", PREVIEW_FONT_H1_BOLD) ||
        !has_text_role(&page, "one", PREVIEW_FONT_H1_BOLD_ITALIC) ||
        !has_text_role(&page, "bold", PREVIEW_FONT_BODY_BOLD) ||
        !has_text_role(&page, "italic", PREVIEW_FONT_BODY_ITALIC) ||
        !has_text_role(&page, "both", PREVIEW_FONT_BODY_BOLD_ITALIC) ||
        !has_text_role(&page, "code", PREVIEW_FONT_CODE) ||
        !has_text_role(&page, "int main(void);", PREVIEW_FONT_CODE)) {
        fail(pack, "semantic font selection is wrong");
    }
    if (bytes_contain(page.text, page.text_length, "secret") ||
        bytes_contain(page.text, page.text_length, "also-hidden") ||
        bytes_contain(page.text, page.text_length, "```") ||
        bytes_contain(page.text, page.text_length, "***")) {
        fail(pack, "hidden Markdown syntax reached the display list");
    }
    if (!has_bullet(&page) ||
        !has_command(&page, PREVIEW_COMMAND_RECT) ||
        !has_command(&page, PREVIEW_COMMAND_HLINE)) {
        fail(pack, "block decorations are missing");
    }
    if (!has_text_background(&page, "Body", 1) ||
        !has_text_background(&page, "code", 8) ||
        !has_text_background(&page, "int main(void);", 8)) {
        fail(pack, "text surface colors are wrong");
    }
}

static void test_pagination(FontPack *pack, const PreviewFaces *faces)
{
    static const char line[] =
        "A line has enough words to exercise proportional wrapping.\n";
    char markdown[8192];
    char *output = markdown;
    unsigned i;
    MemorySource memory;
    PreviewSource source;
    PreviewCheckpoint first;
    PreviewCheckpoint second;
    PreviewCheckpoint third;
    PreviewPage page;

    for (i = 0; i < 80; ++i) {
        memcpy(output, line, sizeof(line) - 1);
        output += sizeof(line) - 1;
    }
    memory.text = markdown;
    memory.length = (unsigned long)(output - markdown);
    source.context = &memory;
    source.read = memory_read;
    source.length = memory.length;
    preview_checkpoint_reset(&first);
    if (!preview_layout_page(&source, faces, &first, &page, &second) ||
        page.at_end || second.source_pos == 0) {
        fail(pack, "first page did not produce a continuation");
    }
    if (!preview_layout_page(&source, faces, &second, &page, &third) ||
        third.source_pos <= second.source_pos) {
        fail(pack, "second page did not advance");
    }
}

static void test_long_line(FontPack *pack, const PreviewFaces *faces)
{
    char markdown[6000];
    unsigned length = 0;
    unsigned i;
    unsigned pages = 0;
    MemorySource memory;
    PreviewSource source;
    PreviewCheckpoint current;
    PreviewCheckpoint next;
    PreviewPage page;

    for (i = 0; i < 700; ++i) {
        memcpy(markdown + length, "word ", 5);
        length += 5;
    }
    markdown[length++] = '\n';
    memory.text = markdown;
    memory.length = length;
    source.context = &memory;
    source.read = memory_read;
    source.length = memory.length;
    preview_checkpoint_reset(&current);
    for (;;) {
        if (!preview_layout_page(&source, faces, &current, &page, &next)) {
            fail(pack, "long-line layout failed");
        }
        ++pages;
        if (page.at_end) {
            break;
        }
        if ((next.source_pos == current.source_pos &&
             next.skip_rows == current.skip_rows) || pages > 20) {
            fail(pack, "long-line pagination stopped advancing");
        }
        current = next;
    }
    if (pages < 2) {
        fail(pack, "long line did not span pages");
    }
}

static void test_markdown_file(FontPack *pack, const PreviewFaces *faces,
                               const char *path)
{
    FILE *input;
    long file_size = 0;
    char *markdown;
    unsigned pages = 0;
    MemorySource memory;
    PreviewSource source;
    PreviewCheckpoint current;
    PreviewCheckpoint next;
    PreviewPage page;

    input = fopen(path, "rb");
    if (input == NULL || fseek(input, 0L, SEEK_END) != 0 ||
        (file_size = ftell(input)) < 0 || fseek(input, 0L, SEEK_SET) != 0) {
        if (input != NULL) {
            fclose(input);
        }
        fail(pack, "cannot open Markdown integration sample");
    }
    markdown = (char *)malloc((unsigned long)file_size);
    if (markdown == NULL ||
        fread(markdown, 1, (unsigned long)file_size, input) !=
            (unsigned long)file_size) {
        free(markdown);
        fclose(input);
        fail(pack, "cannot read Markdown integration sample");
    }
    fclose(input);

    memory.text = markdown;
    memory.length = (unsigned long)file_size;
    source.context = &memory;
    source.read = memory_read;
    source.length = memory.length;
    preview_checkpoint_reset(&current);
    for (;;) {
        if (!preview_layout_page(&source, faces, &current, &page, &next) ||
            page.truncated) {
            free(markdown);
            fail(pack, "integration sample layout failed");
        }
        ++pages;
        if (page.at_end) {
            break;
        }
        if ((next.source_pos == current.source_pos &&
             next.skip_rows == current.skip_rows) || pages > 1000) {
            free(markdown);
            fail(pack, "integration sample pagination stopped advancing");
        }
        current = next;
    }
    free(markdown);
    if (pages < 3) {
        fail(pack, "integration sample produced too few pages");
    }
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "assets/MDFONT.DAT";
    FontPack pack;
    PreviewFaces faces;
    char error[80];

    fontpack_init(&pack);
    if (!fontpack_load(&pack, path, error, sizeof(error))) {
        fail(&pack, error);
    }
    load_faces(&pack, &faces);
    test_semantic_page(&pack, &faces);
    test_pagination(&pack, &faces);
    test_long_line(&pack, &faces);
    if (argc > 2) {
        test_markdown_file(&pack, &faces, argv[2]);
    }
    fontpack_free(&pack);
    puts("preview_layout_test: OK (semantics, hiding, pagination)");
    return 0;
}
