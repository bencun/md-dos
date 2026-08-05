#include "markdown.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static MarkdownState state;
static unsigned char styles[256];
static MarkdownLineInfo info;

static void fail(const char *message)
{
    fprintf(stderr, "markdown_test: %s\n", message);
    exit(1);
}

static void highlight(const char *line)
{
    markdown_highlight_line(line, strlen(line), styles, &state, &info);
}

static unsigned find_text(const char *line, const char *text)
{
    const char *found = strstr(line, text);

    if (found == 0) {
        fail("test substring not found");
    }
    return (unsigned)(found - line);
}

static void expect_span(const char *line, const char *text,
                        unsigned char style)
{
    unsigned start = find_text(line, text);
    unsigned i;

    for (i = 0; text[i] != '\0'; ++i) {
        if (styles[start + i] != style) {
            fail("unexpected span style");
        }
    }
}

static void test_inline(void)
{
    const char *line = "*italic* **bold** ***both*** \\*literal*";

    markdown_state_reset(&state);
    highlight(line);
    expect_span(line, "italic", MD_STYLE_ITALIC);
    expect_span(line, "bold", MD_STYLE_BOLD);
    expect_span(line, "both", MD_STYLE_BOLD_ITALIC);
    expect_span(line, "literal", MD_STYLE_TEXT);
    if (styles[find_text(line, "\\*")] != MD_STYLE_MARKUP) {
        fail("escape marker is not highlighted");
    }
}

static void test_links(void)
{
    const char *line = "[label](dest) [name][ref] [short]";
    const char *definition = "[ref]: /target \"title\"";

    markdown_state_reset(&state);
    highlight(line);
    expect_span(line, "label", MD_STYLE_LINK);
    expect_span(line, "dest", MD_STYLE_LINK_DEST);
    expect_span(line, "name", MD_STYLE_LINK);
    expect_span(line, "ref", MD_STYLE_LINK);
    expect_span(line, "short", MD_STYLE_LINK);

    highlight(definition);
    expect_span(definition, "ref", MD_STYLE_LINK);
    expect_span(definition, "/target", MD_STYLE_LINK_DEST);
    if ((info.flags & MD_LINE_REFERENCE) == 0) {
        fail("reference definition not recognized");
    }
}

static void test_code_blocks(void)
{
    const char *content = "code * stays literal";
    const char *nested_close = "     ~~~";

    markdown_state_reset(&state);
    highlight("```c");
    if (state.fence_char != '`' || (info.flags & MD_LINE_FENCE) == 0) {
        fail("backtick fence did not open");
    }
    highlight(content);
    expect_span(content, "*", MD_STYLE_CODE);
    highlight("```");
    if (state.fence_char != 0) {
        fail("backtick fence did not close");
    }

    highlight("~~~~");
    if (state.fence_char != '~') {
        fail("tilde fence did not open");
    }
    highlight("~~~~");
    if (state.fence_char != 0) {
        fail("tilde fence did not close");
    }

    markdown_state_reset(&state);
    highlight("    indented code");
    if ((info.flags & MD_LINE_CODE) == 0) {
        fail("indented code not recognized");
    }
    expect_span("    indented code", "indented code", MD_STYLE_CODE);

    markdown_state_reset(&state);
    highlight("1. item");
    highlight("   + ~~~");
    highlight("     nested code");
    expect_span("     nested code", "nested code", MD_STYLE_CODE);
    highlight(nested_close);
    if (state.fence_char != 0) {
        fail("nested list fence did not close");
    }
}

static void test_lists(void)
{
    const char *nested = "   + nested";
    const char *continued = "     continued";

    markdown_state_reset(&state);
    highlight("1. first");
    if (info.list_depth != 1 || styles[0] != MD_STYLE_LIST_MARKER) {
        fail("ordered list not recognized");
    }
    highlight(nested);
    if (info.list_depth != 2 ||
        styles[find_text(nested, "+")] != MD_STYLE_LIST_MARKER) {
        fail("nested plus list not recognized");
    }
    highlight(continued);
    if (info.list_depth != 2) {
        fail("multiline list continuation not recognized");
    }
    expect_span(continued, "continued", MD_STYLE_LIST_TEXT);
    highlight("2. second");
    if (info.list_depth != 1) {
        fail("ordered sibling list depth is wrong");
    }
    highlight("");
    highlight("paragraph");
    if ((info.flags & MD_LINE_LIST) != 0) {
        fail("list did not end after a blank line");
    }

    markdown_state_reset(&state);
    highlight("* star");
    if ((info.flags & MD_LINE_LIST) == 0) {
        fail("star list marker not recognized");
    }
    markdown_state_reset(&state);
    highlight("- dash");
    if ((info.flags & MD_LINE_LIST) == 0) {
        fail("dash list marker not recognized");
    }
}

static void test_quotes(void)
{
    const char *compact = ">>nested";
    const char *quoted_list = "> - item";

    markdown_state_reset(&state);
    highlight(compact);
    if (info.quote_depth != 2 || styles[0] != MD_STYLE_QUOTE_MARKER ||
        styles[1] != MD_STYLE_QUOTE_MARKER) {
        fail("compact nested quote not recognized");
    }
    expect_span(compact, "nested", MD_STYLE_QUOTE_TEXT);

    highlight(quoted_list);
    if (info.quote_depth != 1 || (info.flags & MD_LINE_LIST) == 0) {
        fail("list inside quote not recognized");
    }
}

int main(void)
{
    test_inline();
    test_links();
    test_code_blocks();
    test_lists();
    test_quotes();
    puts("markdown_test: OK");
    return 0;
}
