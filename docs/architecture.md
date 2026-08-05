# MS-DOS Markdown Editor Architecture Notes

## Goals

- Run on MS-DOS 5.0 and newer.
- Keep the door open for older DOS versions when it does not complicate the design.
- Target 286-class machines, with a real 386SX 16 MHz, 4 MB laptop as an important performance reference.
- Implement in C with a DOS-capable 16-bit compiler.
- Prioritize high editing performance and predictable memory use.
- Explore richer Markdown display modes, including custom VGA font rendering, without making graphics mode a prerequisite for a usable editor.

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

This suggests an initial comfortable document size of roughly 64-192 KB, depending on undo and line count. Larger files can come later through chunking, overlays, EMS/XMS support, or a piece table, but those should not be required for the first usable editor.

## Display Strategy

The editor should have multiple display backends behind a common rendering interface.

Recommended order:

1. 80x25 text mode editor as a bootstrap and fallback.
2. VGA 640x480 16-color graphics-text editor as the main rich editing mode.
3. 80x43/80x50 VGA text mode as an alternate fast/dense mode.
4. VGA text mode with custom font as a lower-cost visual experiment.
5. Separate page-style preview after the editor is usable.

The important design rule is that editing should remain line-oriented and fast even when the primary UI is graphical. The rich editor mode should draw text itself in VGA graphics memory, but it should not become a full page layout engine while typing. Page-style preview can be separate.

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

This is the recommended main rich editing mode once the text-mode bootstrap works.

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

This mode is the best balance for the project: it provides WYSIWYG-ish Markdown styling while keeping the mental model closer to a fast editor than a word processor.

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

Suggested modules:

```text
src/
  core/
    buffer.c
    cursor.c
    editor.c
    line_index.c
    undo.c
    viewport.c
  markdown/
    block_scan.c
    inline_scan.c
    syntax.c
  platform/
    dos_file.c
    dos_input.c
    dos_memory.c
    dos_timer.c
    video_text.c
    video_vga.c
  ui/
    command.c
    status.c
```

The first version should use the simplest buffer that can be fast enough:

- Gap buffer for local edits.
- Line offset table for navigation and redraw.
- Full-file save.
- Undo as a bounded operation log.

A piece table is attractive for larger files and durable undo, but it is more complex. Defer it unless the gap buffer proves limiting.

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
9. Search and basic command prompt.
10. Bounded undo.
11. Text-mode split view or preview mode.
12. Experimental VGA graphics preview.
13. Font renderer profiling and optimization.
14. Real hardware performance pass.

## First Prototype

The first prototype should answer one question: can the editor core, buffer, line index, input loop, and text renderer feel instant on the target 386SX-class machine?

Scope:

- Build as a 16-bit DOS `.EXE`.
- Start in 80x25 color text mode.
- Accept a filename on the command line.
- Load a plain text or Markdown file into memory.
- Support basic insertion, deletion, Enter, Backspace, and Tab.
- Support arrow keys, Page Up, Page Down, Home, End, Ctrl+Home, and Ctrl+End.
- Save with a simple command such as Ctrl+S.
- Quit with a simple command such as Ctrl+Q.
- Show filename, dirty state, line, column, and free memory estimate in a status bar.
- Redraw by dirty lines, with full redraw available as a fallback.
- Highlight only cheap Markdown constructs at first: headings, list markers, blockquote markers, code fences, and inline backtick spans.

Out of scope for the first prototype:

- Mouse support.
- Split panes.
- Graphics preview.
- Proportional fonts.
- Full CommonMark behavior.
- Multiple open files.
- Files larger than the initial memory budget.
- Crash recovery.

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

The development loop should use DOSBox-X exclusively. macOS is the editor and launcher host, but compiling and running happen inside the DOS environment using Open Watcom for DOS.

Recommended repository-local environment:

```text
dosbox-x/
  readme.md
  <local DOSBox-X executable, ignored by git>
mount/
  ow/
    <local Open Watcom DOS install, ignored by git>
  src/
    <copy or mount-visible view of project source>
  build/
    <DOS build outputs, ignored by git>
```

The intended workflow is:

1. Edit C code on macOS.
2. Launch the repo-local DOSBox-X executable.
3. Mount `mount/` as the DOS `C:` drive.
4. Set Open Watcom DOS environment variables inside DOSBox-X.
5. Compile with `wcl`, `wmake`, or batch files inside DOSBox-X.
6. Execute the produced DOS program immediately inside DOSBox-X.

Example launch shape:

```text
dosbox-x/dosbox-x -c "mount c mount" -c "c:" -c "call build.bat"
```

The exact wrapper should become:

```text
scripts/run-dosbox-x.sh
```

The DOS-side build script can live under the mounted drive:

```text
mount/build.bat
```

or, if keeping generated/local environment files out of git:

```text
scripts/dos/build.bat
```

The key rule is that DOSBox-X should see short, DOS-friendly paths. Source and build paths should stay compatible with 8.3 filenames unless long filename behavior is intentionally tested.

### Open Watcom Size

An 80 MB Open Watcom DOS installation is plausible for a broad install. The full distribution can include many compilers, libraries, headers, tools, samples, documentation, debuggers, multiple memory models, and multiple targets. The actual subset needed for this project should be much smaller.

For this project, keep only the DOS-hosted pieces needed to build 16-bit DOS C programs:

- C compiler driver and compiler executables.
- Linker.
- Librarian if static libraries are used.
- Make tool if using `wmake`.
- DOS C headers.
- 16-bit DOS startup objects and libraries for the chosen memory model.
- Any required DLL/overlay/runtime files used by the tools.

Likely removable from the local repo environment:

- OS/2, Windows, Win32, Novell, QNX, and non-DOS target libraries.
- C++ libraries if the project stays C-only.
- Samples.
- Help files and documentation.
- Debuggers not used in the normal loop.
- Unused memory model libraries after the first build path is stable.

Do not prune blindly at first. Start with a working full install under `mount/ow/`, then remove folders incrementally only after `build.bat` still compiles and links a clean test program.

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

### Repository Scripts To Add

Early scripts should be boring and repeatable:

```text
scripts/run-dosbox-x.sh     # Launch DOSBox-X with mount/ as C:
scripts/dos/build.bat       # DOS-side Open Watcom build
scripts/dos/run.bat         # DOS-side build and execute command
scripts/make-testfile.sh    # Generate Markdown stress files into mount/
```

The first implementation should avoid requiring a full DOS install just to run the quick loop. The mounted DOSBox-X environment is the normal development target; real hardware remains the final performance check.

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

- Whether the first compiler target should be Open Watcom or Borland C.
- Whether to use small, medium, or large memory model.
- Whether v1 should require VGA or run in plain CGA/EGA-compatible text mode.
- Whether Markdown preview should be separate-screen, split-screen, or toggled inline.
- Whether mouse support matters.
- Whether files larger than conventional memory should be considered in the initial design.

## Recommended Initial Direction

Start with a fast text-mode editor and a rendering abstraction. Build enough editor core to be useful before investing in graphics mode. Then add VGA text enhancements, including a custom font, before attempting smooth graphics-mode rendering.

This path gives a usable DOS Markdown editor early and still leaves room for the custom VGA renderer as the project's distinctive feature.

## Current Working Defaults

Until proven otherwise, use these defaults for implementation:

- Open Watcom C/C++.
- 16-bit DOS large memory model.
- MS-DOS 5.0 target.
- 286 instruction compatibility.
- 80x25 text mode default.
- VGA mode 12h graphics-text as the main rich editing mode after bootstrap.
- VGA 80x50 optional fast/dense text mode.
- Gap buffer plus line index.
- Lightweight Markdown syntax styling.
- Separate page-style preview after the rich editor is usable.
