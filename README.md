# MD-DOS

MS-DOS text editor with Markdown syntax highlighting and previews.

## AI Usage
Basically fully written with Codex.

## Why?

I have an Amstrad ALT-386SX 16MHz with 4MB of RAM that has a great keyboard that I'd like to use for distraction-free writing.

## Hardware/emulation

Tested:
- on the aforementioned 386SX 16MHz/4MB
- on a Pentium MMX in Windows 98's DOS mode
- in Dosbox-X with 1MB memory limit in development

## Development
Developed on Mac, you'll have to set up your own development environment differently on other platforms.

Development environment setup:
- Put Open Watcom MS-DOS setup executable in `mount/c/ow/owsetup.exe`
- Put `dosbox-X.app` in `dosbox-x`
- Run `scripts/setup-open-watcom.sh` to start Dosbox-X and OW installation automatically
- Finish the OW setup and exit Dosbox-X

A very rough development workflow is in place:
- write some code
- run `scripts/build.sh` - this copies files over to `mount/c` and runs Dosbox-X and builds the code with OW.
- run `scripts/run.sh` - to run the built code

This workflow was setup so that agents can write and build the code and a human then tests it manually.


## Markdown Preview

F5 opens the current document, including unsaved edits, as a read-only
640x480x16 VGA Preview. It uses proportional Go bitmap faces for headings,
body emphasis, links, and monospaced code; hides Markdown syntax and link
destinations; and renders lists, blockquotes, rules, and code blocks. Light and
Dark use four-level antialiased glyph coverage, while Retro keeps deliberately
hard classic VGA edges. Page with
Left/Right or Page Up/Page Down and press Home for the first page. While in
Preview, F5 rotates through the vivid original “Retro” palette and subdued,
high-contrast Light and Dark palettes. Esc returns to the unchanged text-mode
editor.
