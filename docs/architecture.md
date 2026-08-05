# MS-DOS Markdown Editor Architecture Notes

## Goals

- Run on MS-DOS 5.0 and newer.
- Keep the door open for older DOS versions when it does not complicate the design.
- Target 286-class machines, with a real 386SX 16 MHz, 4 MB laptop as an important performance reference.
- Implement in C with a DOS-capable 16-bit compiler.
- Prioritize high editing performance and predictable memory use.
- Explore richer Markdown display modes, including custom VGA font rendering, without making graphics mode a prerequisite for a usable editor.

## Current Project State

The current implementation is a working text-mode prototype built with Open Watcom for DOS and run under DOSBox-X.

Implemented now:

- 80x25 text-mode UI.
- Retained but paused VGA graphics rendering code with no user-facing shortcut.
- Direct writes to VGA text memory at `B800:0000` for editor rendering.
- BIOS calls only for setting video mode and cursor position.
- Top toolbar with formatting help.
- Bottom status bar with filename, dirty marker, file commands, and status message.
- Byte-oriented editing buffer with no UTF-8 handling.
- Modal DOS-style Open and Save dialogs with editable path/name fields.
- Separate sorted file and directory list boxes, parent-folder navigation, and drive paths.
- Save overwrite confirmation, guarded dirty-document loading, and modal filesystem errors.
- Esc protects dirty documents with Save, Exit-without-saving, and Cancel choices.
- Startup creates an empty untitled document unless a filename argument is given.
- Selection with Shift+Arrow and word selection with Ctrl+Shift+Left/Right.
- Markdown toggles for H1/H2/H3, list, bold, and italic.
- Text-mode visual Markdown styling for headings, nested bullet and ordered
  lists, nested blockquotes, thematic breaks, fenced and indented code, inline
  and reference links, backslash escapes, inline code, bold, and italic.
- Inline Markdown visual state can span lines, so `**bold` on one line and `bold**` on a later line renders as one bold range.
- Markdown syntax markers are dimmed rather than hidden in text mode.
- Soft whole-word wrapping is available but disabled by default. It changes only the visual
  layout and never inserts newline bytes. A word longer than 80 cells is split
  at the screen edge so every byte remains reachable.
- Ctrl+W toggles wrapping. With wrapping disabled, only the active logical line
  scrolls horizontally. Left/right edge markers show hidden content, and the
  temporary offset resets as soon as the cursor leaves that line.
- Ctrl+M disables or enables Markdown highlighting. When disabled, text rendering
  bypasses Markdown parsing and state reconstruction entirely.
- Ctrl+T switches between the original light theme and a dark text-surface theme.
  Both themes apply whether Markdown highlighting is enabled or disabled.
- Ctrl+H opens a scrollable generic-dialog help view containing all shortcuts.
- Graphics mode development is abandoned for now. The existing mode 12h code remains in the tree without a user-facing shortcut and is not part of the active product direction.
- The retained graphics mode uses VGA mode 12h, 640x480, 16 colors, with a direct planar glyph blitter as an 80x40 fixed character grid using 8x12 cells.
- The retained graphics renderer uses the BIOS 8x8 ROM font pointer, scales glyphs to 8x12, maps text attributes to a graphics palette, and contains an experimental WYSIWYG Markdown pass.
- Dirty redraw model: cursor-only movement, dirty line-range redraw for selection/formatting/simple edits, full redraw for scrolling or layout-affecting changes.
- Frame-based keyboard input: after each action and redraw, pending BIOS keyboard events are discarded so typematic repeats or keys entered during a slow operation are not replayed as a backlog.
- DOSBox-X-only build workflow using `scripts/build.sh`.
- Interactive runs through `scripts/run.sh` use `dosbox-x/run-286.conf`, limiting DOSBox-X to 1 MB with XMS, EMS, and UMB disabled to approximate a constrained 286-class runtime. Build scripts do not use this profile.

Current key bindings:

| Key | Action |
| --- | --- |
| F1 | Toggle H1 on current/selected line(s) |
| F2 | Toggle H2 on current/selected line(s) |
| F3 | Toggle H3 on current/selected line(s) |
| F4 | Toggle list marker on current/selected line(s) |
| Ctrl+B | Toggle bold markers around selection or insert bold markers at cursor |
| Ctrl+I | Toggle italic markers around selection or insert italic markers at cursor |
| Ctrl+L | Open the file browser, with Save/Load/Cancel when dirty |
| Ctrl+S | Open the save dialog |
| Ctrl+M | Toggle Markdown syntax highlighting |
| Ctrl+W | Toggle whole-word wrapping; disabled mode scrolls the active line |
| Ctrl+T | Switch between light and dark themes |
| Ctrl+H | Show the keyboard help dialog |
| Shift+Arrow | Select text |
| Ctrl+Left/Right | Move by one word |
| Ctrl+Shift+Left/Right | Extend or reduce selection by one word |
| Page Up | Scroll up by about 80% of the editor viewport |
| Page Down | Scroll down by about 80% of the editor viewport |
| Esc | Exit, or show Save/Exit/Cancel when the document is dirty |

## Platform Baseline

The practical baseline should be MS-DOS 5.0, 286 CPU, VGA preferred, and conventional memory only for the first implementation. DOS 5 is a good target because it is common on late 286/386 systems and avoids spending early design effort on very old DOS behavior.

Older DOS support may be possible if the code avoids newer APIs. Treat DOS 3.3+ compatibility as a later audit, not a primary design constraint.

Recommended initial compiler targets:

- Open Watcom C/C++ 16-bit DOS
- Borland C or Turbo C as a secondary portability reference

The code should avoid compiler-specific features in core modules. Isolate compiler, memory model, interrupt, and video details under a platform layer.

### Recommended Initial Decisions

| Decision | Recommendation | Reason |
| --- | --- | --- |
| DOS version floor | MS-DOS 5.0 | Common on 286/386 machines and avoids early compatibility work. |
| Older DOS support | Audit later for DOS 3.3+ | Likely possible if file and console APIs stay conservative. |
| CPU floor | 286 | Keeps the real target honest and avoids assuming 386 instructions. |
| Compiler | Open Watcom C/C++ first | Good 16-bit DOS support and practical modern-host workflow. |
| Secondary compiler | Borland C/Turbo C later | Useful compatibility check, but should not drive v1. |
| Memory model | Large model first | Simpler access to code/data beyond one 64 KB segment. |
| Runtime allocation | Few long-lived arenas plus explicit scratch buffers | Reduces heap fragmentation and makes failures easier to handle. |
| Initial video requirement | Color text mode, VGA enhanced when present | Useful on broad hardware while allowing VGA-specific features. |

Large model is the pragmatic first choice because the editor will quickly exceed tiny/small-model comfort if it has file buffers, line indexes, undo data, Markdown state, and multiple renderers. The cost is larger pointers and slower far data access. To control that cost, hot structures should use compact indexes and offsets instead of storing far pointers everywhere.

Useful internal conventions:

- Prefer `uint16_t` or `uint32_t` offsets into owned buffers over raw pointers in persistent structures.
- Keep visible-line rendering data small and near when possible.
- Keep platform-specific far pointers out of core APIs.
- Do not assume one allocation can hold every possible document.
- Make file size limits explicit and friendly instead of failing unpredictably.

## Memory Budget

On a 4 MB 386SX laptop, conventional memory is still the relevant constraint for a normal DOS program. The first implementation should assume it may have only a few hundred KB free after DOS, drivers, and the executable.

Initial rough budget:

| Area | Target |
| --- | ---: |
| Program, stack, globals | 120-180 KB |
| Main file buffer and gap | 128-256 KB |
| Line index | 16-64 KB |
| Undo | 32-96 KB |
| Markdown/style cache | 16-64 KB |
| Render scratch | 8-32 KB |

The first prototype used a tiny fixed buffer, but the active editor core now uses disk-backed document pages so large file capacity is not tied to conventional memory. Conventional memory still matters for the executable, stack, page cache, and visible-line scratch buffers.

Current large-file budget:

| Area | Current default |
| --- | ---: |
| Disk page size | 4 KB |
| Resident page cache | 8 pages |
| Document cache data | about 32 KB |
| Visible line scratch | screen-width buffers |
| Position type | 32-bit byte offsets |

The scratch-page chain is doubly linked. Forward and backward navigation start
from the most recently located page, so nearby cursor movement does not restart
at the document head. Page cache entries retain dirty pages and use an LRU
replacement policy.

The text renderer keeps a compact cache for the visible viewport. In wrapping
mode each entry represents one visual segment and records its logical-line and
byte bounds, screen row, and incoming block/inline Markdown state. In unwrapped
mode an entry represents one logical line. Cursor line bounds are retained in
`AppState`, while the top-of-view anchor also records the first visible wrapped
segment. Sequential scrolling reuses Markdown state from the previous viewport.
Fallback state discovery scans at most one preceding 4 KB document-page window
by logical line and then advances through bounded screen-width chunks.

Wrapped layout reads at most 81 bytes to choose each segment: 80 display cells
plus one byte of lookahead. It remembers the last space or tab in that window,
so whole-word wrapping has effectively the same scan cost as a fixed-column
break. Long individual words use a fixed-column split. Wrapped Up/Down and Page
Up/Page Down navigation operate on visual rows; document positions and
Home/End remain logical-line based.

When wrapping is disabled, the active line owns a temporary horizontal byte
offset. Other lines remain at column zero. Direct row blits draw CP437 left and
right triangle markers in the edge cells only while content is hidden. Moving
to another logical line resets the offset and redraws the old line at column
zero.

Simple one-byte edits update visible line offsets in place. Structural edits
such as newline changes or multi-line formatting invalidate and rebuild the
small viewport cache.

The practical large-file limit should be DOS file capacity and available scratch/output disk space, not RAM. Editing very large files will be slower than a pure in-memory buffer because navigation and edits scan or touch disk-backed pages.

## Display Strategy

The editor should have multiple display backends behind a common rendering interface.

Recommended order:

1. 80x25 text mode editor as a bootstrap and fallback.
2. 80x43/80x50 VGA text mode as an alternate fast/dense mode.
3. VGA text mode with custom font as a lower-cost visual experiment.
4. Separate page-style preview after the editor is usable.
5. Parked VGA 640x480 16-color graphics-text editor, retained only as an experimental toggle for now.

The important design rule is that editing should remain line-oriented and fast. Active work should focus on making the text-mode editor useful before returning to pixel-rendered graphics work.

### Backend 1: Text Mode

This is the baseline editing surface.

Likely modes:

- 80x25 color text mode
- 80x43 or 80x50 on EGA/VGA

Advantages:

- Very fast on 286/386-class machines.
- Small memory footprint.
- Easy cursor handling.
- Direct writes to video memory are straightforward.
- Works well for actual editing.

Markdown support in this backend should focus on syntax styling:

- Headings in bright color
- Emphasis markers dimmed or highlighted
- Code spans and blocks in a distinct color
- Blockquotes and list markers styled
- Status bar and command line kept simple

### Backend 2: VGA Text Mode With Custom Font

This is likely the most useful enhanced mode.

Ideas:

- Load a custom 8x8, 8x14, or 8x16 font into VGA text mode.
- Use 80x50 for dense editing on VGA systems.
- Use color attributes for Markdown structure.

This gives a distinctive look while preserving text-mode speed.

### Backend 3: VGA Graphics-Text Editor

Development of this backend is abandoned for now. The code remains in the tree
so the experiment is not lost, but it has no user-facing shortcut and is not
part of the active UI or near-term roadmap.

Likely mode:

- VGA mode 12h, 640x480, 16 colors

The editor still operates on a scrollable text viewport, but the application draws all glyphs, Markdown styling, cursor, selection, and UI chrome as pixels. This is not a DOS feature and not a text/graphics hybrid mode. It is ordinary VGA graphics mode used as an editor surface.

Expected Markdown rendering:

- Headings use larger or bolder bitmap strikes.
- Bold, italic, and code use alternate bitmap strikes.
- Underline and link styling are drawn manually.
- Lists can use custom bullets or markers.
- Blockquotes can use a left rule.
- Code blocks can use a distinct background or border.

Performance rules:

- Keep the editing surface row/line based.
- Redraw dirty lines and damaged rectangles, not the whole screen.
- Cache parsed style spans for visible and nearby lines.
- Cache glyph runs after line wrapping.
- Avoid proportional page layout while typing.
- Use a fixed line grid first; add variable line heights only after measuring.

Do not invest more product work here until the text-mode editor has matured. If this backend is resumed later, it should get a bundled bitmap font and a cleaner rendering abstraction before additional WYSIWYG behavior.

### Backend 4: VGA Graphics Preview

This should be an optional preview backend, not the first editing surface.

Candidate modes:

- VGA mode 13h, 320x200, 256 colors
- VGA 640x480, 16 colors, planar

Mode 13h is simple and fast to address, but low resolution. The 640x480 planar mode has better text potential but more complex drawing and fewer colors.

Mode tradeoffs:

| Mode | Resolution | Colors | Fit for editor | Fit for preview |
| --- | ---: | ---: | --- | --- |
| Text 80x25 | 80x25 cells | 16 attrs | Excellent | Basic styling only |
| Text 80x43/50 | 80x43/50 cells | 16 attrs | Excellent | Better density |
| Mode 13h | 320x200 | 256 | Poor for long text | Good for experiments |
| VGA 640x480 planar | 640x480 | 16 | Possible but complex | Best classic VGA preview candidate |

For the smooth-font idea, 640x480 planar is more attractive visually, but mode 13h is much simpler for a first graphics renderer. A good sequence is: implement a mode 13h renderer to prove the backend and font cache, then decide whether planar 640x480 is worth the extra complexity.

For 286/386SX performance, avoid full-screen relayout and redraw on every keystroke. Prefer a separate preview command first, then consider live split preview later.

Font rendering should use precomputed bitmap glyphs first. Smooth or anti-aliased fonts should be explored only with strong caching:

- Single font face.
- Integer-only metrics.
- Pre-rendered glyph bitmaps.
- Line layout cache.
- Dirty line or dirty rectangle redraw.
- No floating point.

### Word-Like Pure DOS Font Rendering Target

Windows 3.1-era applications such as Word for Windows 2.x show that good proportional document text is possible on 386-class hardware in 640x480 16-color VGA. The practical target for this project is not a full Windows GDI or TrueType clone. It is a pure-DOS renderer that borrows the important visual and performance ideas:

- Use VGA mode 12h, 640x480, 16 colors, for graphical preview experiments.
- Use one carefully chosen font family rather than arbitrary installed fonts.
- Generate bitmap font strikes offline from a TrueType, BDF, or other source font.
- Include only the sizes and styles needed by the editor: body, bold, heading, and monospace/code.
- Keep glyphs as compact 1-bit masks first.
- Add pseudo-bold, underline, or alternate strikes before attempting runtime outline scaling.
- Use proportional advances and integer kerning pairs only if they visibly help.
- Cache laid-out Markdown lines as glyph runs.
- Cache rendered line bitmaps or dirty rectangles when memory allows.
- Optimize planar VGA blits by drawing byte-aligned spans where possible.

At 640x480, high-quality 1-bit glyphs can look much better than text mode even without anti-aliasing. The quality comes from resolution, proportional spacing, good glyph design, and consistent layout. Anti-aliasing in 16-color planar VGA is possible but should be treated as a later experiment because it increases memory traffic and complicates color choices.

Suggested font path:

1. Start with offline-generated 1-bit bitmap strikes.
2. Add proportional layout and line wrapping.
3. Add style variants as separate bitmap strikes.
4. Add a rendered-line cache.
5. Profile on the 386SX laptop.
6. Only then consider grayscale/anti-aliased glyphs using a small foreground/background palette ramp.

## Editor Core

The editor core should not depend on the display backend.

Current modules:

```text
src/
  app.h       Shared AppState, screen constants, buffer sizes.
  dialog.c    Generic modal controls, focus, events, alerts, confirmations.
  dialog.h
  filedlg.c   DOS file/folder enumeration and Open/Save browser UI.
  filedlg.h
  main.c      Program entry and event loop.
  markdown.c  Bounded-state block and inline syntax highlighter.
  markdown.h
  editor.c    Cursor movement, selection, editing, key handling, Markdown toggles.
  editor.h
  fileio.c    Document load/save workflows and dialog integration.
  fileio.h
  help.c      Scrollable keyboard-shortcut help dialog.
  help.h
  screen.c    Text-mode rendering, B800 writes, toolbar/status, cursor placement.
              Maps Markdown style classes to text and graphics attributes.
  screen.h
```

The current buffer is a disk-backed paged document:

- `AppState` owns a `Document` rather than a fixed text array.
- Document positions are 32-bit byte offsets.
- File load streams bytes into 4 KB scratch pages.
- The scratch page linked list is stored in a temporary DOS file.
- The editor keeps only an 8-page cache resident in conventional memory.
- Saves stream pages to a temporary output file beside the destination.
- Existing destinations are renamed to a same-directory backup until the new
  output rename succeeds, allowing restoration if replacement fails.
- Scratch files use the opened document's directory when a path is available.
- Closing or replacing a document closes and deletes its `MDDnnn.TMP` paging
  file, then removes any other exact `MDD000.TMP` through `MDD999.TMP` paging
  names in that document directory. This also clears leftovers from crashed
  sessions when a directory is used again. Program shutdown performs cleanup
  explicitly and through an `atexit` fallback for normal C runtime exits.

This is intentionally simpler than a full piece table. It gives bounded conventional-memory use and supports files much larger than RAM, while accepting slower page scans for previous-line navigation, Markdown state scans, and large edits. Undo remains out of scope.

## Dialog And File Browser

`dialog.c` is a reusable synchronous text-mode dialog layer. A dialog is a
framed window containing labels, editable text fields, list boxes, and buttons.
The layer owns focus traversal, cursor placement, input editing, list scrolling,
activation/cancel events, alerts, confirmations, and the editor-wide policy of
discarding stale queued input.

Steady-state dialog interaction is damage-based: focus changes redraw only the
old and new focus indicators, list movement redraws only the old and new rows
unless the list scroll position changes, and input changes redraw only their
field. Full modal redraws are reserved for directory refreshes and returning
from nested alerts or confirmations.

The file browser builds on those controls rather than drawing its own widgets.
It provides:

- Editable current path and file name fields.
- Separate alphabetically sorted file and directory lists.
- `..` parent navigation and explicit DOS drive paths such as `A:\` or `C:\`.
- Arrow, Home, End, Page Up, Page Down, Tab, Shift+Tab, Enter, and Escape.
- Open-file existence checks and Save overwrite confirmation.
- A 512-file and 128-directory conventional-memory listing budget. Oversized
  directories remain usable but report that only the first entries are shown.

The keyboard help view also uses the generic dialog controls. Its scrollable
list keeps the complete shortcut reference usable within an 80x25 display.

Exiting a dirty document uses a generic three-button choice dialog. Save opens
the normal Save browser and exits only after a successful write; Exit discards
the unsaved changes; Cancel and closing either dialog return to the editor.

Opening the Load browser while the current document is dirty first presents
Save, Load, and Cancel. Save must complete successfully before the Load browser
opens; Load proceeds without saving; Cancel returns directly to the editor.

The browser temporarily changes DOS's current drive/directory while navigating,
constructs an absolute selected path, and restores the editor's original working
directory before returning.

## Text Encoding

The editor is byte-oriented. It should not support UTF-8 in the initial design.

Working rules:

- Treat files as streams of 8-bit bytes.
- Target ASCII plus the active DOS OEM code page, such as CP437 or a regional DOS code page.
- Do not decode, validate, normalize, or emit UTF-8.
- Do not convert between UTF-8, Windows ANSI code pages, and DOS OEM code pages.
- Render bytes according to the active DOS text/font environment.
- Save the buffer bytes as-is.

This matches the MS-DOS target and keeps cursor movement, file offsets, selection, wrapping, and rendering simple. UTF-8 would make byte offsets differ from character positions and would complicate editing and display on 286-class hardware. If character conversion is ever added, it should be an explicit import/export feature, not the editor's internal text model.

## Markdown Scope

The editor should not start with a complete CommonMark implementation.

Initial Markdown support:

- ATX headings
- Paragraphs
- Blank lines
- Unordered lists
- Ordered lists
- Blockquotes
- Indented or fenced code blocks
- Inline code
- Basic emphasis
- Horizontal rules
- Inline and reference links
- Backslash escapes

The highlighter carries fence, quote, inline delimiter, and list continuation
state between visible lines. List nesting retains up to eight indentation levels.
Reference links are highlighted syntactically; labels are not resolved against a
full-document reference map. This remains highlighting rather than a CommonMark
AST or preview renderer.

Markdown should be parsed incrementally enough for editing:

- Re-scan the edited line.
- Re-scan nearby lines when block state can change.
- Cache block type and style spans per visible line.

The first implementation can treat Markdown as syntax-aware styling. A later preview backend can use a block model.

## Performance Rules

The target machine makes these rules important:

- Redraw only changed lines when possible.
- Avoid reparsing the full document after each keystroke.
- Keep allocations predictable.
- Avoid recursion in parsers.
- Avoid floating point.
- Prefer fixed-size or arena-style temporary memory.
- Keep hot paths near/far pointer aware.
- Measure on real hardware before optimizing aesthetics.

Text mode rendering should use direct video memory writes when available. BIOS output routines are useful as a compatibility fallback but should not be the normal redraw path.

Graphics mode rendering should start with:

- Full preview render on command.
- Cached laid-out lines.
- Incremental scroll.
- Optional manual refresh while editing.

Live graphical preview should be treated as an optimization goal, not a requirement for v1.

## Rendering Interface

Use a narrow rendering interface so editor code does not know whether it is drawing to text memory, a custom VGA text font, or a graphics framebuffer.

Sketch:

```c
typedef enum {
    STYLE_NORMAL,
    STYLE_HEADING,
    STYLE_EMPHASIS,
    STYLE_CODE,
    STYLE_QUOTE,
    STYLE_STATUS
} Style;

typedef struct {
    unsigned cols;
    unsigned rows;
    int color;
    int graphics;
} RenderInfo;

void render_init(void);
void render_shutdown(void);
RenderInfo render_info(void);
void render_clear(void);
void render_put_span(unsigned row, unsigned col,
                     const char *text, unsigned len,
                     Style style);
void render_present(void);
void render_set_cursor(unsigned row, unsigned col, int visible);
```

That API is intentionally cell-oriented for the first editor. A graphics preview backend can expose a separate block-rendering path later instead of forcing pixel concepts into the editing core too early.

## Milestones

1. Project skeleton and build system for 16-bit DOS C.
2. Text mode "hello editor" with keyboard input and status bar.
3. Open, view, edit, save one file.
4. Cursor movement, scrolling, page up/down, home/end.
5. Gap buffer and line index.
6. Markdown syntax styling in 80x25 text mode.
7. 80x43/80x50 VGA text support.
8. Custom VGA text font loading.
9. Save and Load dialogs. (implemented)
10. Search and basic command prompt.
11. Bounded Undo/Redo.
12. Text-mode split view or preview mode.
13. Optional revisit of the parked VGA graphics experiment.
14. Font renderer profiling and optimization.
15. Real hardware performance pass.

## First Prototype

The current prototype answers one question: can the text-mode UI, input loop, direct video-memory rendering, file I/O, selection, and Markdown toggles work under DOSBox-X before moving to richer rendering?

Implemented scope:

- Build as a 16-bit DOS `.EXE`.
- Start in 80x25 color text mode.
- Start with an empty untitled document, or load a command-line filename when given.
- Support basic insertion, deletion, Enter, Backspace, and Tab.
- Support arrow keys, Home, End, and Delete.
- Support Page Up and Page Down partial-page scrolling.
- Support Shift+Arrow text selection and Ctrl+Shift+Left/Right word selection.
- Save with Ctrl+S.
- Load with Ctrl+L, guarded by Save/Load/Cancel when changes are unsaved.
- Toggle syntax highlighting with Ctrl+M and bypass parser work while it is off.
- Toggle whole-word wrapping with Ctrl+W; use temporary active-line horizontal
  scrolling and edge indicators while wrapping is off.
- Switch between light and dark text themes with Ctrl+T.
- Show the complete keyboard help dialog with Ctrl+H.
- Exit with Esc, guarded by Save/Exit/Cancel when changes are unsaved.
- Show filename, dirty marker, file commands, and status message in the bottom bar.
- Show formatting commands in the top bar.
- Use direct VGA text-memory writes for editor rendering.
- Redraw by cursor line for simple edits, with full redraw available as a fallback.
- Toggle Markdown syntax markers for H1/H2/H3, list, bold, and italic.

Still out of scope:

- Mouse support.
- Split panes.
- Graphics preview.
- Proportional fonts.
- Full CommonMark behavior.
- Multiple open files.
- Crash recovery.
- Ctrl+Home/Ctrl+End.
- Undo/Redo.
- Real gap buffer and line index.

Acceptance criteria:

- Cursor movement through a 1,000-line Markdown file is visibly immediate on the 386SX laptop.
- Holding a normal character key does not cause obvious redraw lag.
- Scrolling redraws only the changed viewport or uses a strategy that feels equivalent on real hardware.
- Saving preserves the file bytes except for intentional edited content.
- Running out of memory produces a controlled message.
- Exiting restores the previous text mode state well enough for DOS use.

Instrumentation to add early:

- A debug build option that shows last redraw time in timer ticks.
- A counter for full redraws versus dirty-line redraws.
- A rough free-memory display.
- Optional synthetic test file generation for repeated testing.

## Development Experience on macOS

The development loop uses DOSBox-X exclusively for DOS builds and runs. macOS is the editing and orchestration host, but the project is compiled inside the DOS environment using Open Watcom for DOS.

Current repository-local environment:

```text
dosbox-x/
  readme.md
  dosbox-x.app/        ignored by git
mount/
  c/
    AUTOEXEC.BAT       generated by Open Watcom setup, ignored by git
    CONFIG.SYS         generated by Open Watcom setup, ignored by git
    TEST.MD            copied from samples/TEST.MD, ignored by git
    WATCOM/            Open Watcom install, ignored by git
    build.bat          tracked DOS-side build script
    run.bat            tracked DOS-side run script
    build/             DOS build output/logs, ignored by git
    ow/
      owsetup.exe      local installer, ignored by git
      readme.md        tracked placeholder
    src/
      mddos/           generated source copy, ignored by git
samples/
  TEST.MD              tracked manual test sample
scripts/
  sync-to-mount.sh     copies src/ and samples/TEST.MD into mount/c
  build.sh             builds through DOSBox-X and Open Watcom
  run.sh               runs the built app; user-owned manual step
```

Current workflow:

1. Edit C code on macOS.
2. Run `scripts/build.sh`.
3. `scripts/build.sh` calls `scripts/sync-to-mount.sh`.
4. The sync script copies `src/` to `mount/c/src/mddos/`.
5. The sync script copies `samples/TEST.MD` to both `mount/c/src/mddos/TEST.MD` and `mount/c/TEST.MD`.
6. The sync script generates large-file DOS test fixtures under `mount/c/`.
7. DOSBox-X mounts `mount/c` as the DOS `C:` drive.
8. `mount/c/build.bat` calls the Open Watcom environment setup and compiles the app.
9. Build logs and status markers are written under `mount/c/build/`.
10. The user manually runs `scripts/run.sh` to execute the app.

Agents may run:

```text
./scripts/build.sh
```

Agents must not run:

```text
./scripts/run.sh
```

Running the program is a manual user step because it opens the interactive DOSBox-X session.

### Open Watcom Install

Open Watcom is installed inside the mounted DOS C drive at:

```text
mount/c/WATCOM/
```

The generated `mount/c/AUTOEXEC.BAT` sets:

```text
PATH C:\WATCOM\BINW;%PATH%
SET INCLUDE=C:\WATCOM\H
SET WATCOM=C:\WATCOM
SET EDPATH=C:\WATCOM\EDDAT
SET WIPFC=C:\WATCOM\WIPFC
```

`mount/c/build.bat` calls `C:\AUTOEXEC.BAT` first, then falls back to `C:\WATCOM\OWSETENV.BAT` or `C:\OW\OWSETENV.BAT`.

### Real Hardware Loop

The real laptop remains the authority for performance.

Recommended transfer options:

- CompactFlash/IDE adapter if the laptop supports it.
- Serial transfer with a small receiver tool.
- Parallel/LapLink-style transfer.
- Floppy images only if the workflow is tolerable.

Real hardware test checklist:

- Startup and exit restore text mode.
- Keyboard handling matches the laptop keyboard.
- 80x25 text backend is instant.
- VGA mode 12h enters and exits reliably.
- Dirty-line redraw feels immediate while typing.
- Scrolling does not visibly tear or stall.
- Memory failure paths are controlled.

The mounted DOSBox-X environment is the normal development target; real hardware remains the final performance check.

## Risks

| Risk | Impact | Mitigation |
| --- | --- | --- |
| Far pointer overhead in large model | Slow hot paths | Store offsets/indexes in core structures and keep visible-line scratch data compact. |
| Heap fragmentation | Unstable behavior after editing | Prefer arenas and bounded buffers over many small allocations. |
| Markdown reparsing cost | Typing latency | Re-scan visible and nearby affected lines first; defer deeper block parsing. |
| Graphics preview cost | Slow or distracting UI | Keep graphics preview separate and manually refreshed until measured. |
| VGA custom font portability | Hardware-specific bugs | Keep standard text mode backend as default and fallback. |
| File size pressure | Memory exhaustion | Publish clear v1 file-size limits and handle failures gracefully. |
| Compiler lock-in | Portability pain | Keep compiler-specific code inside `platform/` and build scripts. |

## Open Decisions

- Whether to keep text mode as a fallback only or continue improving it as a primary mode.
- Whether the next buffer should be a gap buffer or piece table.
- Whether Markdown preview should be separate-screen, split-screen, or integrated into the graphics-text editor.
- Whether mouse support matters.
- Whether files larger than conventional memory should be considered in the initial design.
- Whether 640x480 16-color graphics-text should use fixed line height first or support variable heading heights early.

## Recommended Initial Direction

Start with a fast text-mode editor and a rendering abstraction. Build enough editor core to be useful before returning to graphics mode. VGA text enhancements, including a custom font, are now the preferred visual path.

This path gives a usable DOS Markdown editor early and keeps the custom VGA renderer as a parked experiment rather than the main product bet.

## Current Working Defaults

Until proven otherwise, use these defaults for implementation:

- Open Watcom C/C++.
- 16-bit DOS large memory model.
- MS-DOS 5.0 target.
- 286 instruction compatibility.
- 8-bit ASCII/DOS OEM code page text; no UTF-8 support.
- 80x25 text mode as the current implemented mode.
- VGA mode 12h graphics-text retained as hidden experimental code only.
- VGA 80x50 optional fast/dense text mode.
- Disk-backed 4 KB document pages with an eight-page conventional-memory cache.
- Bounded-state Markdown syntax highlighting without a full-document AST.
- Separate page-style preview after the rich editor is usable.
