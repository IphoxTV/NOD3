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
only for `window` mode; `headless` needs none.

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
```

Defaults are `headless` and `examples/app/studio`. A trailing
`.png` on the prefix is stripped.

| Argument | Meaning |
|---|---|
| `headless` | Run the scripted interaction sequence (below) with a PASS/FAIL check per behaviour, save `<prefix>_00.png`, `_01.png`, `_02.png`, print actions and hashes, exit 0. Deterministic: no files are read, the demo data is in the source. |
| `window` | Open the native 1440×864 window and run the interactive loop until close/Escape. On close the last frame is saved as `<prefix>_00.png`. With no display the graphics pack falls back to headless and the scripted sequence runs instead. |
| `auto` | Window if a display/GUI session is available, headless script otherwise (`NOD3_GFX_HEADLESS=1` forces headless). |
| `[png-prefix]` | Where the screenshots go: `<prefix>_00.png` etc. |

## The three screenshots

All three are rendered from the framebuffer (`gfx_draw` +
`gfx_present` + `try_gfx_save`), never drawn by hand:

| File | Scenario | Size | Frame hash | Bytes |
|---|---|---|---|---|
| `studio_00.png` | Dark theme, after the interaction script, Vista menu dropdown open | 1440×864 | `88a427f2ed4fcf3c` | 3,733,692 |
| `studio_01.png` | Dark theme, modal About dialog open | 1440×864 | `4d61e17a615d53e5` | 3,733,692 |
| `studio_02.png` | Light theme at DPI 1.25 (same logical tree scaled by `dk_dpi_scale`) | 1800×1080 | `8c26f303b13b98de` | 5,833,593 |

Hashes and bytes measured 2026-12-14 on the reference VM with
the canonical command above; PNGs are stored (uncompressed),
hence the size. The screenshots are build artefacts: they may
be excluded from source snapshots (binary files are not part
of the source manifest), and a missing or stale PNG is never a
source of truth — regenerate them (below) and compare hashes.

## Headless script

Headless input is scripted by design, but every step is a real
event folded by `dk_event` (or the app-level split/modal/
shortcut handling) into the live node tree — the same events a
window delivers. Click coordinates are computed from the
laid-out node geometry, not hard-coded pixels. Each behaviour
has a printed `PASS`/`FAIL` check (47 checks); the run exits
non-zero if any fails:

- **Themes/a11y first**: all three themes render-checked
  (274 commands each, 172 `ptext`, 49 `rrect`, 0 legacy `text`),
  contrast errors 0, and `dk_a11y_audit` reports 52 nodes,
  0 errors (20 soft warnings: focusable nodes without a real
  shortcut — shortcuts are only declared where they work).
- **Tree**: select a file, collapse/re-expand a folder by its
  marker, arrow-key move, reselect.
- **Table**: select a row, `PageDown`, wheel scroll down and
  back, `Home`, reselect.
- **Properties**: switch tab, edit the project name, toggle
  autosave and the a11y check, click the font-size slider,
  select a recent file, press Esegui (build progress 86%),
  `Ctrl+S`.
- **Clipboard**: `Ctrl+C` copies the project name (whole-text
  model), then in the editor `End`, type `// progetto: ` and
  `Ctrl+V` pastes it; later `Ctrl+X`/`Ctrl+V` cut and restore
  the name. An explicit OS-clipboard get/set attempt on the
  headless handle returns the defined `clipboard_unavailable`
  for both — declared, never faked.
- **Editor**: tabs swap real buffers (`main.n3` ↔
  `editor.n3`), click in, type, `Return`, wheel scroll; the
  gutter renumbers and follows the scroll.
- **Search/focus**: `Ctrl+K` focuses search, type, then `Tab`,
  `Tab`, shift-`Tab` traversal verified by focus id.
- **Drag-and-drop**: drag the `editor.n3` table row onto the
  tree `tests` node (`drop:files->tree`, payload in the
  statusbar).
- **Split/layout**: drag the separator +36 px (sidebar
  300 → 336, centre x 348 → 384, verified from laid-out
  geometry), then keyboard Left/Right on the separator
  (336 → 282 → 333).
- **Menu/dialog**: open Vista (screenshot 00), choose Aiuto
  from the dropdown to open the modal dialog (screenshot 01),
  attempt a toolbar click and `Tab` outside it (both refused:
  `modal-blocked`), close with Chiudi (`dialog:Chiudi`).
- **Theme/DPI**: toolbar Tema cycles dark → light, then the
  tree is scaled by `dk_dpi_scale(nodes, 1.25)`, a11y-audited
  again (0 errors) and rendered at 1800×1080 (screenshot 02).

## Interactions (window mode)

- **Mouse**: click menus, toolbar, tree/table rows (marker
  clicks toggle folders), tabs, checkboxes, radios, slider
  (click-to-position), listboxes, buttons; drag table/tree
  rows onto other panes; drag the split separator; wheel
  scrolls table/tree/editor/output/listbox. Native events
  carry shift/ctrl/alt/meta modifiers and wheel delta
  (positive = down).
- **Keyboard**: `Tab` / shift-`Tab` traverse focusable nodes
  in tree order; arrows move selection (tree Left/Right
  collapse/expand, separator Left/Right resize, dialog
  Left/Right move the button); `Return` activates; typing
  edits the focused text input/textarea; `Escape` closes the
  menu, then the dialog, then (app-level) the window.
- **Shortcuts** (real, and the ones declared in the a11y
  data): `Ctrl+K` search, `Ctrl+S` save, `Ctrl+R` run,
  `Ctrl+B` build, `Ctrl+T` cycle theme, `Ctrl+O` open.
- **Clipboard**: `Ctrl+C`/`Ctrl+X`/`Ctrl+V` move the whole
  field text (no selection model) and **sync with the real OS
  clipboard** through `gfx_clipboard_get/set`: copy/cut write
  it, paste reads it first. When the backend has no clipboard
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

Window mode was verified on this VM under Xvfb (X11 backend,
1440×864): synthetic click + `Ctrl+C` in the project name,
click + `End` + `Ctrl+V` in the editor, wheel, `Escape` —
copy/paste actions folded, `os_clipboard ok`, statusbar
"Incollato (appunti di sistema)", clean exit 0. That is a
virtual display, not a physical one; Cocoa/Win32 window runs
are not verified here.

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
  textarea/textinput model is plain bytes with a cursor, and
  there is no text-selection model (copy/cut take the whole
  field, paste inserts at the cursor).
- **Clipboard: OS in window, declared headless.** Window mode
  syncs with the real OS clipboard as described above.
  Headless there is no OS clipboard: get/set return the
  defined `clipboard_unavailable` and only the application
  clipboard works. Drag-and-drop is likewise application
  state — nothing drags to or from other applications.
- **Accessibility data, not a screen reader.** Every node
  carries label/description (and a shortcut where one really
  works), `dk_a11y_tree`/`dk_a11y_validate`/`dk_a11y_audit`
  check the tree (0 errors; 20 soft warnings for focusable
  nodes without shortcuts), and status changes announce on a
  live region in the state data. None of this is exposed to
  OS assistive technology (no UI Automation/MSAA,
  NSAccessibility or AT-SPI).
- **Modal is app-enforced.** The dialog node is always in the
  tree (`open:false` draws nothing, parked offscreen); while
  it is open the app refuses events outside it and `Tab`
  (which would leave it). `dk_event` itself does not trap
  input.
- **Menu model is flat.** A `dk_menubar`'s items are its
  titles, and the dropdown lists those same items
  (`menu:Aiuto`); there are no per-menu command lists in the
  desktop pack yet. The app reacts to `menu:Vista` (cycle
  theme), `menu:Aiuto`/`toolbar:Info` (About) and
  `menu:Esegui`; other choices only report in the statusbar.
  Properties tabs likewise switch selection/status, not the
  panel content (editor tabs do swap real buffers).
- **Pack simplifications show through.** The tree is flat
  with depth/expanded (collapsing does not hide rows, and
  files carry the same `>` marker as closed folders); table
  columns and tabs are equal-width; the slider is
  click-to-position (drag motion is not forwarded to ui
  widgets by `dk_event`); toolbar/menubar keep a selected
  item highlighted by construction.
- **DPI scales geometry, not glyphs.** `dk_dpi_scale`
  multiplies node geometry and container gap/padding; font
  sizes and internal row heights stay put, so at 1.25 text is
  relatively smaller and panels show more rows. There is no
  OS DPI query; window mode runs at DPI 1 and the scaled
  scenario is headless. Themes do not follow OS settings.
- **Demo data, no persistence.** The project tree, file table
  and editor buffers are constants in the source; Salva/Esegui
  update the statusbar and progress, nothing is read from or
  written to disk except the screenshots. `ledger.n3` is the
  example with real storage (SQLite), threads and audio.
- **Not a product release.** Apache-2.0 licensed, no public
  release, no installer: the maintainer's decisions, recorded
  in the top-level README and `RELEASE_GATE.md`, are unchanged
  by this example.
