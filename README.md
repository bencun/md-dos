# MD-DOS

A text editor for MS-DOS with markdown syntax highlighting.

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


## Other/future features

### [future improvement] Actual Markdown rendering

No actual document Markdown rendering yet. Editing and syntax highlighting
remain in text mode; the F5 graphics screen is currently a renderer diagnostic.

F5 now opens the first read-only Preview foundation in VGA mode 12h at
640x480x16. It loads the pinned, freely redistributable Go bitmap family from
`MDFONT.DAT` and displays typography and CP437 diagnostic pages through the
new planar VGA backend. It does not render the current Markdown document yet;
the semantic parser and paginated layout engine are the next phase.
