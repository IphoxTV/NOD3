# NOD3 Studio — a complex desktop demo in NOD3

![NOD3 Studio, dark theme, Vista menu open](studio_00.png)

`studio.n3` is an IDE-shaped desktop application written in NOD3:
a menubar with brand mark, a twelve-action toolbar with search, a
project sidebar (tree plus symbol outline) separated from the
centre by a draggable split, a file table, editor tabs with real
per-tab buffers, a line-number gutter and a code textarea, an
output panel, a properties column (tabs, text input, checkboxes,
slider, progress, buttons, theme radios, build checks,
recent-files listbox), an informative statusbar and a modal
dialog — one 1440×864 logical window. (1440×864 rather than
1440×900 because the DPI 1.25 scenario scales to 1800×1080, the
largest frame the graphics pack accepts: width ≤ 1920,
height ≤ 1080.)

The screen is **nested layout containers**, not absolute
coordinates: a root `dk_vbox` (menubar, toolbar row, body,
statusbar), a body `dk_hbox` (sidebar, `dk_split` separator,
centre, properties) and `dk_vbox`/`dk_hbox`/`dk_grid` inside
each column, with flex weights and min/max sizes
(`std/desktop.n3`). Text is the proportional anti-aliased
`ptext` font — mixed-case Italian labels, punctuation, accented
letters — and surfaces are rounded `rrect` panels; the old 3×5
uppercase bitmap font is not emitted anywhere (the headless
script counts legacy `text` commands per theme: 0).
`dk_render` lowers the tree to framebuffer draw commands
(`std/graphics.n3`) under `dk_theme("dark" | "light" |
"high_contrast")`, whose text/background pairs pass WCAG
contrast ≥ 4.5, and `dk_event` folds every input event into the
same data, so the identical tree runs in a native window and
headlessly, where the frames are hash-verifiable PNGs.

Two deliberate exceptions to container layout: the dialog is an
overlay node after the root container (modal, centred, parked
offscreen while closed so ui delegation cannot let it steal
widget clicks), and the app paints the toolbar band, one
background card behind each body column and the brand mark as
overlay commands positioned from the laid-out container
geometry. Split dragging is app-level pointer maths over the
`dk_split` separator (`dk_split` itself does not lay out
panels); keyboard arrows on the focused separator go through
`dk_event`'s ratio and the app reflows the sidebar width.

This guide is plain about what is real and what is not (see
Boundaries): rendering is software, there is no IME, and the
accessibility tree is application data, not OS screen-reader
exposure. Project status in the top-level README applies
unchanged — release candidate, Apache-2.0 licensed
(`LICENSE`/`NOTICE`), no public release yet.

## Run it

Requirements are the repository's: a C11 compiler and Python 3
for the runner. No packages, no network. A display is needed
only for `window` and `clipboard-test` modes; `headless`
needs none.

From the repository root:

```sh
# Headless: script real interactions through dk_event, save the
# three screenshots, print every action, PASS/FAIL check and
# frame hash/bytes; exit 0 only if all checks pass
python3 tools/nod3.py run examples/app/studio.n3 headless examples/app/studio

# Window: open the native window (X11 / Cocoa / Win32) and use it
python3 tools/nod3.py run examples/app/studio.n3 window examples/app/studio

# Auto: window when a display is available, headless otherwise
python3 tools/nod3.py run examples/app/studio.n3 auto examples/app/studio

# Clipboard test: real window, one presented frame, OS clipboard
# read/write/read-back, 750 ms, close; exit 0 only on a full match
# (this overwrites the OS clipboard with the set-text)
python3 tools/nod3.py run examples/app/studio.n3 clipboard-test
python3 tools/nod3.py run examples/app/studio.n3 clipboard-test \
  "text expected already on the OS clipboard" "new sentinel text"

# Validate only, fast
python3 tools/nod3.py check examples/app/studio.n3

# Integration test (headless + CLI + X11 window when Xvfb present)
python3 tests/studio_integration.py
```

Paths are relative to the working directory: the app declares
file capability roots `"."`, and capability roots are lexical,
so absolute paths outside the working tree are refused
(`capability_denied`) by design — the same rule as `ledger.n3`.

### Command line

```
studio [headless|window|auto] [png-prefix]
studio clipboard-test [expected] [set-text]
```

Defaults are `headless` and `examples/app/studio`. A trailing
`.png` on the prefix is stripped; an empty prefix (or a bare
`.png`) is a usage error, exit 2. `clipboard-test` takes no
png-prefix and saves no screenshot; its `set-text` defaults to
the sentinel `NOD3 Studio clipboard test 2026-12-14`.

| Argument | Meaning |
|---|---|
| `headless` | Run the scripted interaction sequence (below) with a PASS/FAIL check per behaviour, save `<prefix>_00.png`, `_01.png`, `_02.png`, print actions and hashes, exit 0. Deterministic: no files are read, the demo data is in the source. |
| `window` | Open the native 1440×864 window and run the interactive loop until close/Escape. On close the last frame is saved as `<prefix>_00.png` (a failed save is declared, exit 1). With no display (or `NOD3_GFX_HEADLESS=1`) it fails defined (`open failed window_unavailable`, exit 1) and never degrades into the scripted headless sequence — only `auto` falls back, like ledger/island. |
| `auto` | Window if a display/GUI session is available, headless script otherwise (`NOD3_GFX_HEADLESS=1` forces headless). |
| `[png-prefix]` | Where the screenshots go: `<prefix>_00.png` etc. |
| `clipboard-test [expected] [set-text]` | Deterministic, non-interactive OS-clipboard check in a real window (below). |
| `[expected]` | Optional text that must already be on the OS clipboard before the test overwrites it. Omit it, or pass `""`, to skip that comparison (the before value is still read and printed). Quote it if it contains spaces. |
| `[set-text]` | Optional text written to the OS clipboard and read back; defaults to `NOD3 Studio clipboard test 2026-12-14`. Quote it if it contains spaces. |

`clipboard-test` opens the native window, presents one frame,
reads the OS clipboard, compares it with `expected` when that
argument is non-empty, writes `set-text`, reads it back, prints

```
backend <backend>
os_clipboard ok
clipboard_before <text before, possibly empty>
clipboard_after <text read back>
match true
expected_checked <true|false>
expected_match <true|false>
roundtrip_match <true|false>
```

stays open for 15 more presents with 50 ms sleeps between
them (750 ms of sleep; on X11 the owned selection is served
from that present pump, so one plain 750 ms sleep would leave
another process's read unanswered), closes and exits 0 —
only when the frame presented, the expected comparison (if
checked) and the set/get roundtrip all succeed. A headless fallback, an
unavailable OS clipboard, a failed present or any mismatch is
declared in the same fields (with `clipboard_before_error` /
`clipboard_set_error` / `clipboard_after_error` /
`present_error` lines when they apply) and exits 2; it never
falls back to the headless script or the application clipboard
and calls that a pass. An initially empty OS clipboard reads
as `clipboard_unavailable` in `clipboard_before_error`, which
fails the test only when a non-empty `expected` had to match
it. Note the side effect: a successful run leaves `set-text`
on the OS clipboard. On X11 the selection is served by its
owner and dies with the window, so an `expected` value left by
an earlier, already-closed process is gone unless a clipboard
manager persisted it — the expected text must come from an
owner that is still alive (or a platform, like Windows, whose
clipboard outlives the process that set it).

## The three screenshots

All three are rendered from the framebuffer (`gfx_draw` +
`gfx_present` + `try_gfx_save`), never drawn by hand:

| File | Scenario | Size | Frame hash | Bytes |
|---|---|---|---|---|
| `studio_00.png` | Dark theme, after the interaction script, Vista menu dropdown open | 1440×864 | `f398f35c3af9b630` | 124,410 |
| `studio_01.png` | Dark theme, modal About dialog open | 1440×864 | `a8eafb8f48c5de18` | 122,930 |
| `studio_02.png` | Light theme at DPI 1.25 (same logical tree scaled by `dk_dpi_scale`) | 1800×1080 | `06f4413ad0cb148f` | 148,720 |

Hashes measured 2026-12-15 on the reference VM with the
canonical command above (regeneration reproduced all three
frame hashes exactly). Bytes are the committed copies: the app
writes stored (uncompressed) PNGs of 3,733,692 / 3,733,692 /
5,833,593 bytes, and the copies kept here are losslessly
recompressed with `python3 tools/optimize_png.py
examples/app/studio_00.png examples/app/studio_01.png
examples/app/studio_02.png` (pixels and frame hashes identical,
only file bytes shrink). The screenshots are build artefacts: they may
be excluded from source snapshots (binary files are not part
of the source manifest), and a missing or stale PNG is never a
source of truth — regenerate them (below) and compare hashes.

## Headless script

Headless input is scripted by design, but every step is a real
event folded by `dk_event` (or the app-level split/modal/
shortcut handling) into the live node tree — the same events a
window delivers. Click coordinates are computed from the
laid-out node geometry, not hard-coded pixels. Each behaviour
has a printed `PASS`/`FAIL` check (64 checks); the run exits
non-zero if any fails:

- **Themes/a11y first**: all three themes render-checked
  (258 commands each, 164 `ptext`, 49 `rrect`, 0 legacy `text`),
  contrast errors 0, and `dk_a11y_audit` reports 44 nodes,
  0 errors (17 soft warnings: focusable nodes without a real
  shortcut — shortcuts are only declared where they work).
- **Tree**: select a file (tree/table/recent/editor tab stay
  in sync), collapse a folder by its marker — descendants
  really hide — re-expand, arrow-key move, reselect.
- **Table**: select a row, `PageDown` by one visible page,
  wheel scroll, header click sorts by size then by name
  (numeric-aware: `12,4 KB` < `1,7 MB`), selection follows
  the row.
- **Properties**: the Generale/Build/Debug tabs switch real
  panel content; edit the project name, toggle autosave and
  the a11y check, move the font-size slider (the editor and
  gutter fonts really change, 11–20 pt), select a recent
  file, run the a11y audit from the Debug panel, press
  Esegui (build progress 86%), `Ctrl+S`. Actions append to
  the Output log; dirty buffers carry a `•` on their tab.
- **Clipboard**: `Ctrl+A` in the project name selects it
  (it used to type the letter `a`), hover tracks the pointer
  from the field to the menubar and clears, `Ctrl+C` copies
  the selection, then in the editor `Ctrl+End`, type
  `// progetto: ` and `Ctrl+V` pastes at the cursor; `Ctrl+A`
  selects all, Left collapses the selection, typing/backspace
  in the read-only Output log do nothing and its `Ctrl+X`
  answers `readonly`, `Ctrl+X`/`Ctrl+V` in the name cut and
  restore. An
  explicit OS-clipboard get/set attempt on the headless
  handle returns the defined `clipboard_unavailable` for
  both — declared, never faked.
- **Editor**: tabs swap real buffers (`main.n3` ↔
  `editor.n3`) with per-buffer symbol outlines, click in,
  type, `Return`, wheel scroll, scroll-follows-cursor; the
  gutter renumbers and follows the scroll, the caret and
  current line are drawn when focused.
- **Search/focus**: `Ctrl+K` focuses search, typing `studio`
  selects the first matching file and reports the unique
  match count (6) in the statusbar, `Escape` clears, then
  `Tab`, `Tab`, shift-`Tab` traversal verified by focus id.
- **Drag-and-drop**: drag the `editor.n3` table row onto the
  tree (`drop:files->tree`, file name in the statusbar and
  Output log).
- **Split/layout**: drag the separator +36 px (sidebar
  300 → 336, centre x 348 → 384, verified from laid-out
  geometry), then keyboard Left/Right on the separator
  (336 → 312 → 336, fixed symmetric 24 px step; the old
  ratio step shrank the sidebar on every Left+Right cycle).
- **Menu/dialog**: menus carry per-title commands with
  shortcut labels and separators (`dk_menubar_menus`); open
  Vista (screenshot 00), hover to Aiuto, choose
  *Informazioni su NOD3 Studio* to open the modal dialog
  (screenshot 01), attempt a toolbar click outside it
  (refused: `modal-blocked`), `Tab` cycles the dialog
  buttons, close with Chiudi (`dialog:Chiudi`).
- **Theme/DPI**: toolbar Tema cycles dark → light, then the
  tree is scaled by `dk_dpi_scale(nodes, 1.25)`, a11y-audited
  again (0 errors) and rendered at 1800×1080 (screenshot 02).

## Interactions (window mode)

- **Mouse**: hover is live — a muted ring/fill follows the
  pointer over widgets, bar titles/items, tree/table rows,
  dialog buttons and the split (the accent ring is focus
  only, and no hover shows under an open menu or modal);
  click menus (clicking the open title closes it,
  hovering another title switches), toolbar, tree/table rows
  (marker clicks toggle folders, header clicks sort), tabs,
  checkboxes, radios, slider (click and drag), listboxes,
  buttons; drag table/tree rows onto other panes; drag the
  split separator; drag in the editor to select text; wheel
  scrolls table/tree/editor/output/listbox, fractional
  trackpad deltas accumulate. Native events carry
  shift/ctrl/alt/meta modifiers and wheel delta
  (positive = down).
- **Keyboard**: `Tab` / shift-`Tab` traverse focusable nodes
  in tree order; arrows move selection (tree Left/Right
  collapse/expand or go to parent/child, separator Left/Right
  resize, dialog Left/Right move the button, menu arrows move
  the command cursor skipping separators); `PageUp`/`PageDown`
  move by a visible page; typing a letter type-aheads in
  tree/table; `Return` activates; typing edits the focused
  text input/textarea (Up/Down by line, `Home`/`End` by line,
  `Ctrl+Home`/`Ctrl+End` by document, shift+arrows select,
  `Ctrl+A` select all, `Ctrl+Left`/`Right` jump by word in
  text inputs too, typing/paste replace the selection);
  `Escape` closes the menu, then the
  dialog, clears search, then (app-level) closes the window.
- **Shortcuts** (real, and the ones declared in the a11y
  data): `Ctrl+K` search, `Ctrl+N` new (demo), `Ctrl+S` save,
  `Ctrl+R` run, `Ctrl+B` build, `Ctrl+T` cycle theme,
  `Ctrl+O` open.
- **Clipboard**: `Ctrl+C`/`Ctrl+X` act on the selection when
  there is one (whole field otherwise), `Ctrl+V` inserts at
  the cursor or replaces the selection, and all three
  **sync with the real OS clipboard** through
  `gfx_clipboard_get/set`: copy/cut write it, paste reads it
  first. When the backend has no clipboard
  (or it is empty/non-text), the app falls back to its
  application clipboard and the statusbar says so, with the
  defined error (`clipboard_unavailable`). On X11 the
  selection is served from the present loop and dies with the
  window, as with any X11 owner.
- **Theme**: toolbar Tema or menu Vista cycles
  dark → light → high_contrast; the properties radios set it
  directly. Rebuilding for a theme/split change harvests
  widget values from the live tree first, so edits survive.
- **Statusbar**: last action, current buffer, cursor line/
  column, theme, DPI and focused node id; every status change
  is also announced on the a11y live region (`polite`).

Idle window cost was measured under Xvfb in the 2026-12-14
app audit: redrawing the static UI every loop burned ~40% of
one core; the window loop now redraws only when an event
actually changed something (hover motion that moves nothing,
key releases and refused modal clicks no longer redraw the
whole frame at motion rate; present still polls input and
serves the X11 clipboard, idle poll 20 Hz), measured ~8% of
one core idle, frame unchanged.
Ledger got the same treatment (~22% → ~4%).

Window mode was verified on this VM under Xvfb (X11 backend,
1440×864): synthetic click + `Ctrl+C` in the project name,
click + `End` + `Ctrl+V` in the editor, wheel, `Escape` —
copy/paste actions folded, `os_clipboard ok`, statusbar
"Incollato (appunti di sistema)", clean exit 0.
`clipboard-test` was verified the same way on 2026-12-14:
default sentinel roundtrip `match true`, exit 0; a second
process read `expected-from-first` from the first process's
still-open window and matched it before writing its own
sentinel, exit 0; a wrong `expected` printed
`expected_match false` with `roundtrip_match true`, exit 2;
and with `NOD3_GFX_HEADLESS=1` it declared
`backend headless` / `clipboard_unavailable`, exit 2. That is
a virtual display, not a physical one; Cocoa/Win32 window
runs are not verified here.

## Regenerating the screenshots

```sh
python3 tools/nod3.py check examples/app/studio.n3
python3 tools/nod3.py run examples/app/studio.n3 headless examples/app/studio
```

Same source, same frames: the three hashes in the table above
are the check. If a hash changes, the app, the demo data or
`std/desktop.n3`/`std/ui.n3` changed — update the measured
values from the run, do not hand-edit them.

## Boundaries — what this is not

- **Software rendering, proportional font.** Own framebuffer,
  embedded Liberation Sans SDF font (`ptext`, size 9..28,
  true lowercase, Italian accents and punctuation), rounded
  rects, RGB24, no GPU, no font shaping or fallback, no
  native look-and-feel widgets, no syntax highlighting (the
  editor is one text colour plus the gutter). See
  `docs/graphics.md`.
- **No IME.** Text arrives as finished key events only: no
  composition, no dead keys, no candidate window. CJK and
  other composed input cannot be entered; the
  textarea/textinput model is plain bytes with a cursor and
  a selection anchor; caret geometry uses an approximate
  advance table, not true glyph metrics.
- **Clipboard: OS in window, declared headless.** Window mode
  syncs with the real OS clipboard as described above, and
  `clipboard-test` exercises that same get/set path
  deterministically (real window, 750 ms, exit 0/2) instead of
  through synthetic key presses. Headless there is no OS
  clipboard: get/set return the defined
  `clipboard_unavailable` and only the application clipboard
  works — `clipboard-test` declares that and exits 2 rather
  than passing on the application clipboard. Drag-and-drop is
  likewise application state — nothing drags to or from other
  applications.
- **Accessibility data, not a screen reader.** Every node
  carries label/description (and a shortcut where one really
  works), `dk_a11y_tree`/`dk_a11y_validate`/`dk_a11y_audit`
  check the tree (0 errors; 17 soft warnings for focusable
  nodes without shortcuts), and status changes announce on a
  live region in the state data. None of this is exposed to
  OS assistive technology (no UI Automation/MSAA,
  NSAccessibility or AT-SPI).
- **Modal is app-enforced.** The dialog node is always in the
  tree (`open:false` draws nothing, parked offscreen); while
  it is open the app refuses events outside it and `Tab`
  cycles its buttons instead of leaving. `dk_event` itself
  does not trap input. The dialog body word-wraps; the pack
  dialog is not inherently modal.
- **Menus are one level.** `dk_menubar_menus` gives each
  title a command list (`"Label\tCtrl+N"`, `"-"` separator);
  there are no submenus, checkmarks or disabled items.
  Properties tabs switch real panels, editor tabs swap real
  buffers.
- **Pack simplifications show through.** Tree items are a
  flat list with depth/branch/expanded (collapsing hides
  descendants, leaves carry a `·` marker); table columns take
  weights (`dk_table_weights`) and header clicks sort, tabs
  stay equal-width; the focus ring is sized to the selected
  item/row; scrollbars are drawn thumbs, not draggable.
- **DPI scales geometry, not glyphs.** `dk_dpi_scale`
  multiplies node geometry and container gap/padding; font
  sizes and internal row heights stay put, so at 1.25 text is
  relatively smaller and panels show more rows. There is no
  OS DPI query; window mode runs at DPI 1 and the scaled
  scenario is headless. Themes do not follow OS settings.
- **Demo data, no persistence.** The project tree, file table
  and editor buffers are constants in the source; Salva/Esegui/
  Build/Apri say so in the statusbar (`(demo): … non scritto
  su disco`) instead of claiming a save/run that never
  happened, and nothing is read from or written to disk
  except the screenshots. Search is real over the demo data
  (first match selected, count reported); only the primary
  mouse button activates widgets. `ledger.n3` is the
  example with real storage (SQLite), threads and audio.
- **Not a product release.** Apache-2.0 licensed, no public
  release, no installer: the maintainer's decisions, recorded
  in the top-level README and `docs/RELEASE_GATE.md`, are unchanged
  by this example.
