# MD-DOS Markdown Highlighting Showcase

This file exercises every Markdown construct currently recognized by the
MD-DOS syntax highlighter. It also includes editing, navigation, and scrolling
samples for testing the editor on DOS hardware.

## Editing Checklist

- Move with the arrow keys, Home, End, Page Up, and Page Down.
- Hold Shift with the arrow keys to select text.
- Hold Ctrl with Left or Right to move one word at a time.
- Hold Ctrl+Shift with Left or Right to select one word at a time.
- Insert text, press Enter, and try Backspace and Delete.
- Press F1, F2, and F3 to toggle heading prefixes.
- Press F4 to toggle a list marker.
- Press F5 to read this document in the VGA Markdown Preview.
- In Preview, press F5 repeatedly to cycle Retro, Light, and Dark themes;
  press Esc to return to the editor.
- Press Ctrl+B or Ctrl+I with and without a selection.
- Use Ctrl+L to open a file and Ctrl+S to save.
- Press Ctrl+M to compare highlighted and plain-text rendering.
- Press Ctrl+T to switch between the light and dark themes.
- Press Ctrl+H to open the complete keyboard shortcut list.
- Make a change and press Esc to test the Save, Exit, and Cancel choices.
- Make a change and press Ctrl+L to test the Save, Load, and Cancel choices.

## ATX Headings

# Heading Level 1
## Heading Level 2
### Heading Level 3
#### Heading Level 4
##### Heading Level 5
###### Heading Level 6

### Heading With *Italic*, **Bold**, and `Code`

## Paragraphs and Blank Lines

This is an ordinary paragraph. Paragraph text uses the normal editor color and
can continue across adjacent lines without requiring a blank line between them.

The blank line above separates this paragraph from the previous paragraph.

## Emphasis

This line contains *italic text* and **bold text**.

This **bold span starts on one line
and finishes on the following line** before normal text resumes.

This *italic span also starts on one line
and finishes on the following line* before normal text resumes.

## Inline Code

Use `MDDOS.EXE TEST.MD` to open this file from the DOS command line.

Double backticks can contain a single tick: ``code with a ` character``.

An inline code span can start with `code on one line
and finish on another line` before normal text resumes.

## Backslash Escapes

Escaped punctuation remains literal: \*not italic\*, \[not a link], \# not a
heading, \> not a quote, \`not code`, and \\ is a visible backslash pair.

## Inline Links

Open the [MD-DOS project](https://example.com/md-dos).

Link destinations may contain balanced parentheses, as in
[a nested destination](https://example.com/archive(test)).

Escapes also work in [link \[labels\]](https://example.com/escaped).

## Reference Links

This is a [full reference link][manual].
This is a [collapsed reference link][].
This is a [shortcut reference link].

[manual]: https://example.com/manual "MD-DOS manual"
[collapsed reference link]: https://example.com/collapsed
[shortcut reference link]: https://example.com/shortcut

Reference labels are highlighted syntactically. The editor does not resolve
them against a full-document reference map.

## Unordered Lists

- Dash marker
+ Plus marker
* Star marker

- First outer item
  This is an indented continuation of the first item.
  This is another continuation line.
  + Nested plus item
    Its text continues on a second indented line.
    * Deeper star item
      - Deepest dash item in this example
- Second outer item
This is a lazy continuation line without indentation.

The blank line above ends the list before this paragraph.

## Ordered Lists

1. First numbered item
2. Second numbered item
   Its text continues on another line.
   1) Nested item using a closing parenthesis
   2) Second nested item
3. Third numbered item
10. Markers may contain more than one digit

## Mixed Nested Lists

1. Prepare the editor
   - Open a Markdown file
     + Move through the document
       1. Use the arrow keys
       2. Use Page Up and Page Down
   - Save the edited file
2. Verify the output bytes

## Blockquotes

> This is a blockquote with the usual space after its marker.
>This blockquote has no space after the marker.
>>This is a compact nested blockquote.
> > This is a spaced nested blockquote.
> **Bold**, *italic*, `code`, and [links](https://example.com) work here.
> - Lists can also appear inside blockquotes.
>   - This quoted list has a nested item.

## Thematic Breaks

Three dashes:

---

Three stars with spaces:

* * *

Three underscores with spaces:

_ _ _

## Fenced Code Blocks

Backtick fences may include an information string:

```c
#include <stdio.h>

int main(void)
{
    puts("Markdown markers such as * and [ stay code");
    return 0;
}
```

Tilde fences are also supported:

~~~~text
# This is code, not a heading.
* This is code, not a list item.
[This is code, not a link](destination)
~~~~

Fenced code can be nested beneath a list item:

1. Example containing code
   ~~~
   fenced_code();
   ~~~
2. The list continues after the fence

## Four-Space Indented Code

    This line starts with four spaces and is highlighted as code.
    **Markdown markers** remain literal inside indented code.
        Additional indentation remains part of the code.

Normal paragraph text resumes after the indented block.

## Long Line Storage and Clipping

The following line intentionally exceeds the 80-column display width so horizontal cursor movement and rendering clipping can be tested without truncating the stored document: 0123456789 ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789 ABCDEFGHIJKLMNOPQRSTUVWXYZ END

## Scrolling Test

Line 01: The quick brown fox jumps over the lazy dog.
Line 02: Pack my box with five dozen liquor jugs.
Line 03: Sphinx of black quartz, judge my vow.
Line 04: How vexingly quick daft zebras jump.
Line 05: Bright vixens jump; dozy fowl quack.
Line 06: The five boxing wizards jump quickly.
Line 07: Jackdaws love my big sphinx of quartz.
Line 08: Waltz, bad nymph, for quick jigs vex.
Line 09: Glib jocks quiz nymph to vex dwarf.
Line 10: Quick zephyrs blow, vexing daft Jim.
Line 11: Two driven jocks help fax my big quiz.
Line 12: Five quacking zephyrs jolt my wax bed.
Line 13: The jay, pig, fox, zebra, and my wolves quack.
Line 14: Blowzy red vixens fight for a quick jump.
Line 15: Joaquin Phoenix was gazed by MTV for luck.
Line 16: A wizard's job is to vex chumps quickly in fog.
Line 17: Watch Jeopardy, Alex Trebek's fun TV quiz game.
Line 18: By Jove, my quick study of lexicography won a prize.
Line 19: Woven silk pyjamas exchanged for blue quartz.
Line 20: Brawny gods just flocked up to quiz and vex him.
Line 21: Adjusting quiver and bow, Zompyc killed the fox.
Line 22: My faxed joke won a pager in the cable TV quiz show.
Line 23: Amazingly few discotheques provide jukeboxes.
Line 24: Heavy boxes perform quick waltzes and jigs.
Line 25: This line tests repeated downward scrolling.
Line 26: This line tests repeated upward scrolling.
Line 27: This line tests Page Down.
Line 28: This line tests Page Up.
Line 29: This line tests selection across viewport boundaries.
Line 30: This line tests cursor placement after scrolling.

## End of Showcase

Edit this final paragraph, save the file, reopen it, and confirm that every byte
is preserved except for the changes you intentionally made.
