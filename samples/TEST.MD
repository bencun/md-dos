# MD-DOS Sample Document

This is a longer Markdown file for testing the editor viewport, cursor movement,
line redraw behavior, and simple load/save support.

The goal is not to be beautiful. The goal is to create enough ordinary text to
make screen updates and scrolling problems obvious on real DOS hardware.

## Editing Checklist

- Move around with the arrow keys.
- Type in the middle of a paragraph.
- Use Backspace and Delete inside a line.
- Press Enter in several places.
- Try F1, F2, and F3 to toggle heading prefixes.
- Try F4 to toggle list markers.
- Save with Ctrl+S, exit, then load again with Ctrl+L.

## Formatting Samples

This paragraph includes **bold markers**, *italic markers*, and `inline code`.
Right now the editor treats these as plain Markdown text, but later the rich
renderer should draw them with real visual styles.

### Lists

- Apples
- Bananas
- Cherries
- Dates
- Elderberries
- Figs
- Grapes

### Ordered Lists

1. First item
2. Second item
3. Third item
4. Fourth item
5. Fifth item

### Blockquotes

> This is a blockquote.
> It spans several lines.
> Later the renderer can draw a left rule instead of only showing markers.

### Code Block

```c
int main(void)
{
    return 0;
}
```

## Longer Text

Markdown editing should feel calm. The cursor should not jump around, the screen
should not flash, and simple cursor movement should only move the hardware
cursor. Text insertion should update the current line, not repaint the entire
screen.

On real machines this matters more than it does in an emulator. A 386SX laptop
will make wasteful rendering obvious. Direct writes to text video memory are a
good baseline because they match what classic DOS editors usually did.

The first graphics mode can come later. Before that, the text editor should have
a solid model for input, cursor movement, scrolling, line indexing, and dirty
redraw. Those decisions carry forward into the VGA graphics-text renderer.

## More Lines For Scrolling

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
Line 25: Back in June we delivered oxygen equipment of the same size.
Line 26: This line is here to push the viewport further.
Line 27: This line is here to test Page Down eventually.
Line 28: This line is here to test Page Up eventually.
Line 29: This line is here to test scrolling redraw.
Line 30: This line is here to test cursor placement after scroll.

## End

If you can edit here without flicker, the baseline text renderer is heading in
the right direction.
