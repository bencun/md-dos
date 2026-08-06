# MS-DOS Markdown Editor Architecture Notes

## Goals

- Run on MS-DOS 5.0 and newer.
- Keep the door open for older DOS versions when it does not complicate the design.
- Target 286-class machines, with a real 386SX 16 MHz, 4 MB laptop as an important performance reference.
- Implement in C with a DOS-capable 16-bit compiler.
- Prioritize high editing performance and predictable memory use.
- Keep the active implementation focused on a fast, usable text-mode editor.

## Current Project State

The current implementation is a working text-mode prototype built with Open Watcom for DOS and run under DOSBox-X.

Implemented now:

- 80x25 text-mode UI.
- Direct writes to color text video memory at `B800:0000` for editor rendering.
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
- F5 renders the current document, including unsaved changes, in a synchronous,
  read-only VGA Preview and always returns to a full text-mode redraw without
  changing the editor cursor or viewport.
- The Preview includes pinned Go 2.010 TrueType sources, a host-side
  FreeType rasterizer, a validated 11-face CP437 bitmap pack, a defensive DOS
  loader, direct planar mode-12h primitives, streamed Markdown layout,
  proportional word wrapping, syntax elision, styled blocks, and bounded page
  checkpoints. Preview F5 rotates persistent Retro, Light, and Dark VGA themes.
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
| F5 | Open the read-only VGA Markdown Preview; inside Preview, cycle themes |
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

The practical baseline should be MS-DOS 5.0, 286 CPU, color text display, and conventional memory only for the first implementation. DOS 5 is a good target because it is common on late 286/386 systems and avoids spending early design effort on very old DOS behavior.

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
| Initial video requirement | 80x25 color text mode | Useful on broad hardware and matches the implemented renderer. |
| Preview video | VGA mode 12h, 640x480x16 | Implemented baseline for readable proportional type. |

Large model is the pragmatic first choice because the editor will quickly exceed tiny/small-model comfort if it has file buffers, line indexes, undo data, Markdown state, and rendering caches. The cost is larger pointers and slower far data access. To control that cost, hot structures should use compact indexes and offsets instead of storing far pointers everywhere.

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

Preview's large allocations exist only while it is active and are released on
return to the editor. Its fixed layout scratch remains part of the executable:

| Area | Current bound |
| --- | ---: |
| Loaded bitmap faces, Preview-only | about 169 KB plus allocator overhead |
| Current-page display list and text, Preview-only | about 12 KB |
| Recent page checkpoint ring, Preview-only | about 3 KB |
| Resident layout chunk/style/visible scratch | about 4 KB |

The generated Preview font pack is 169,193 bytes on disk. Its eleven face
blocks range from about 9.3 KB to 29 KB, and each block is independently below
the 64 KB large-model object limit. The implemented Preview loader seeks to and
allocates faces separately when Preview starts, then releases them when
returning to the editor. Normal text-mode editing therefore pays no resident
font-memory cost.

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

The primary display backend is the 80x25 color text-mode editor. It writes
complete cells and row buffers directly to `B800:0000`; BIOS video calls are
limited to selecting mode 03h and positioning the hardware cursor.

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

The separate read-only Preview has a small mode-12h graphics backend, modal
controller, external font loader, and streamed page-layout engine. It
intentionally has no persistent graphics flag in `AppState`.

## Markdown Preview

Preview is a synchronous modal operation entered from the text editor with F5.
It reads the live disk-backed `Document`, so unsaved changes are visible, but
it exposes no editing commands. The controller owns its graphics state locally:

```text
mode 03h editor -> preview_run(document) -> mode 12h read-only loop
                <- restore mode 03h and redraw editor <-
```

This design avoids a persistent graphics flag and graphics-mode branches
throughout the editor. Left/Right and PgUp/PgDn change Preview pages, Home
returns to page one, F5 rotates the Preview theme, and Esc exits. Preview owns
its reading position; entering and leaving it does not alter the editor cursor
or viewport.

### VGA Backend

- BIOS mode 12h provides the required 640x480, 16-color baseline.
- BIOS selects the mode, but rendering writes directly to planar video memory
  at `A000:0000`.
- The implemented primitive surface is deliberately small: screen clear,
  clipped rectangle fill, horizontal rule, and transparent four-level glyph
  blitting.
- Glyphs remain packed at two bits per pixel. The blitter processes each
  scanline into up to three mutually exclusive VGA write masks; there is no
  per-pixel BIOS output or expanded grayscale bitmap.
- No 153,600-byte conventional-memory framebuffer is allocated. Direct drawing
  or a small band buffer keeps memory bounded.
- Preview pages redraw as a whole on navigation. Optimization must
  be driven by measurements on the 16 MHz 386SX and the constrained 286 DOSBox-X
  profile.
- VESA modes may become an optional later backend, but are not a requirement.
- All normal/error exits from Preview converge on a text-mode restoration path.

### Preview Themes

Preview keeps semantic drawing indices stable and changes their VGA DAC RGB
values, so switching themes recolors the page without changing layout. Before
loading a palette, the backend maps the 16 attribute-controller palette
registers to DAC entries 0-15; this avoids BIOS-dependent EGA palette mappings:

- `Retro` exactly reproduces the original standard 16-color VGA palette and
  deliberately thresholds coverage back to hard edges.
- `Light` uses a warm near-white surface, near-black text, gray chrome and code
  panels, and restrained slate, green, and ochre accents.
- `Dark` uses a near-black blue-gray surface, off-white text, dark gray panels,
  and muted cool and warm accents.

Light and Dark remain deliberately close to monochrome while preserving enough
semantic distinction for links, code, headings, lists, and error messages.
Their four-level ramps interpolate foreground and actual surface colors, then
select the nearest available theme palette entries. This handles page text,
inline and block code panels, and chrome without allocating a framebuffer or
separate glyph copies. All three themes retain high foreground/background
contrast. The selected Preview theme persists between Preview sessions for the
lifetime of the application; it is independent of the Ctrl+T text-editor
theme.

### Font Assets

The Preview family uses the Go 2.010 fonts created by Bigelow & Holmes for the
Go project. Their BSD-style redistribution terms are retained in
`third_party/go-fonts/LICENSE.txt`. The repository vendors five pinned TrueType
inputs: proportional regular, bold, italic, and bold-italic plus monospaced
regular.

`tools/fontpack/fontpack.c` is a host-only FreeType program. Production uses
the light auto-hinter at exact pixel sizes, renders grayscale coverage, and
quantizes it into row-aligned two-bit glyphs. Host-only bakeoff modes can also
emit backward-compatible one-bit packs for rasterizer comparisons. CP437 bytes
are mapped to Unicode before rasterization;
the IBM display meanings are used for byte positions `01h` through `1Fh` and
`7Fh`. Every face contains 256 direct byte-indexed glyph records with bitmap
offset, size, bearings, advance, and stride.

The committed `assets/MDFONT.DAT` contains:

| Role | Face tags | Size |
| --- | --- | ---: |
| Body | `BODYR16`, `BODYB16`, `BODYI16`, `BODYX16` | 16 px |
| Code | `CODE15` | 15 px |
| H3 | `H3B19`, `H3X19` | 19 px |
| H2 | `H2B24`, `H2X24` | 24 px |
| H1 | `H1B30`, `H1X30` | 30 px |

The pack has a versioned little-endian header and directory. Each face is a
separate sub-64-KB block, so the implemented 16-bit loader never needs a huge
object. It validates file size, directory extents, duplicate tags, face
headers, metrics, record sizes, and glyph bitmap bounds before exposing any
face. The exact format and regeneration procedure are documented in
`tools/fontpack/README.md`. Normal DOS builds use the checked-in pack and do
not require FreeType. `scripts/sync-to-mount.sh` copies the pack and license to
both `C:\` and `C:\BUILD`; Preview first resolves the resource beside the
executable and then tries the working directory.

`tools/fontpack/build-specimens.sh` produces compatible candidate packs and
native 640x480 comparison images for native/automatic hinting, three coverage
thresholds, and 15/16/17 px body sizes. The chosen 16 px four-level result is
now the production DOS format; the numbered one-bit packs remain useful for
direct A/B testing.

### Markdown Layout

`prevlay.c` consumes the existing bounded Markdown style stream directly from
the disk-backed document. It reads at most 257 source bytes at a time and does
not construct a full-document AST. Each chunk becomes visible styled runs:

- Markdown delimiters, fence lines, reference definitions, and link
  destinations are omitted.
- H1, H2, and H3+ select the corresponding proportional heading family.
- Bold, italic, and bold-italic select independent body or heading faces.
- Inline and block code use the monospaced face with a dark background.
- Nested list depth controls indentation; unordered markers become a CP437
  bullet while ordered markers retain their source number.
- Nested blockquotes receive indented vertical rules.
- Thematic breaks become horizontal rules and links use a distinct color.
- Word wrapping measures the actual advance of every selected glyph. Code uses
  fixed wrapping and preserves spaces and four-column tab expansion.

A page contains at most 512 drawing commands and 4 KB of visible text. Layout
scratch is fixed-size. A checkpoint records source offset, Markdown state,
long-line continuation context, and an intra-chunk wrapped-row offset. The
controller keeps the most recent 64 page starts in a ring; an older page is
recovered by bounded replay from the document start. Thus document capacity is
not tied to the number of Preview pages.

Source lines longer than 256 bytes are retained and processed in continuation
chunks. Inline state continues across chunks, although a link whose delimiters
straddle a chunk boundary is treated as ordinary visible text rather than a
single link. This is the current deliberate bounded-parser edge case.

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
  fontpack.c  Validating DOS loader for versioned bitmap face blocks.
  fontpack.h
  help.c      Scrollable keyboard-shortcut help dialog.
  help.h
  preview.c   Modal read-only Preview controller, navigation, display-list draw.
  preview.h
  prevlay.c   Bounded Markdown-to-page layout and checkpoint engine.
  prevlay.h
  screen.c    Text-mode rendering, B800 writes, toolbar/status, cursor placement.
              Maps Markdown style classes to text-mode attributes.
  screen.h
  vga12.c     Mode-12h detection, planar drawing, clipping, glyph-mask blitting.
  vga12.h

assets/
  MDFONT.DAT Generated Preview bitmap family; checked in for DOS builds.

third_party/go-fonts/
  Pinned Go 2.010 TrueType inputs, license, provenance, and checksums.

tools/fontpack/
  Host-side FreeType converter, format documentation, and generation script.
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

The current implementation treats Markdown as syntax-aware styling and does not
build a document layout model.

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

## Milestones

1. Project skeleton and build system for 16-bit DOS C.
2. Text mode "hello editor" with keyboard input and status bar.
3. Open, view, edit, save one file.
4. Cursor movement, scrolling, page up/down, home/end.
5. Gap buffer and line index.
6. Markdown syntax styling in 80x25 text mode.
7. Save and Load dialogs. (implemented)
8. Search and basic command prompt.
9. Bounded Undo/Redo.
10. Read-only mode-12h Markdown Preview. (implemented)
11. Real hardware performance pass.

## First Prototype

The current prototype answers one question: can the text-mode UI, input loop, direct video-memory rendering, file I/O, selection, and Markdown toggles work under DOSBox-X as a useful editor?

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
- Render the current document in the paginated read-only VGA Preview with F5
  and return without changing document or editor navigation state.
- Exit with Esc, guarded by Save/Exit/Cancel when changes are unsaved.
- Show filename, dirty marker, file commands, and status message in the bottom bar.
- Show formatting commands in the top bar.
- Use direct color text-memory writes for editor rendering.
- Redraw by cursor line for simple edits, with full redraw available as a fallback.
- Toggle Markdown syntax markers for H1/H2/H3, list, bold, and italic.

Still out of scope:

- Mouse support.
- Split panes.
- Non-text display modes.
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
| File size pressure | Memory exhaustion | Publish clear v1 file-size limits and handle failures gracefully. |
| Compiler lock-in | Portability pain | Keep compiler-specific code inside `platform/` and build scripts. |

## Open Decisions

- Which text-mode editing improvements should take priority.
- Whether the next buffer should be a gap buffer or piece table.
- Whether mouse support matters.
- Whether files larger than conventional memory should be considered in the initial design.

## Recommended Initial Direction

Continue improving the fast text-mode editor and its editor core. Treat any
non-text renderer as a new design effort with its own requirements instead of
preserving assumptions from the removed experiment.

## Current Working Defaults

Until proven otherwise, use these defaults for implementation:

- Open Watcom C/C++.
- 16-bit DOS large memory model.
- MS-DOS 5.0 target.
- 286 instruction compatibility.
- 8-bit ASCII/DOS OEM code page text; no UTF-8 support.
- 80x25 text mode for editing; VGA mode 12h for the modal read-only Preview.
- Disk-backed 4 KB document pages with an eight-page conventional-memory cache.
- Bounded-state Markdown syntax highlighting without a full-document AST.
