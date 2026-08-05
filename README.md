# MD-DOS

A text editor for MS-DOS with markdown syntax highlighting.

## AI Usage
Basically fully written with Codex.

## Why?

I have an Amstrad ALT-386SX 16MHz with 4MB of RAM that has a great keyboard that I'd like to use for distraction-free writing.

## Hardware/emulation

Tested:
- on the aforementioned 386SX 16MHz/4MM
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


## Known issues
There's no line wrap or line scrolling... Yet.

## Other/future features

### [future improvement] Actual Markdown rendering

No actual markdown rendering. There is only syntax highlighting which can be disabled via Ctrl+M.

Everything is running in text mode.

There is an experimental graphical mode view but it's abandoned and incomplete, I might revisit this in the future once I prove this can work properly on the actual DOS hardware and try to add in proper VGA rendering with bitmap fonts or something.
