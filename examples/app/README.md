# NOD3 Ledger — a real native app in NOD3

![NOD3 Ledger, headless frame at 960×600](ledger.png)

`ledger.n3` is a complete, small desktop application written in
NOD3: a ledger (entries with amounts, categories and dates) with a
graphical interface, persistent storage, parallel statistics and
audio feedback, compiled to a **single native executable**. It
exists to prove composition — that the language, the standard
library packs and the compiler add up to a program a person would
actually open — and to be checkable: the same source renders the
same 960×600 frame headlessly, with a frame hash, so what a user
sees is testable in CI without a display.

This guide is deliberately plain about what is real and what is
not. Rendering is software, SQLite is the system library, threads
copy their data, and the project status in the top-level README
applies unchanged: release candidate under active development,
Apache-2.0 licensed (`LICENSE`/`NOTICE` at the root) with **no
public release yet** — publishing remains the maintainer's decision. Nothing in this directory changes that.

## Run it

Requirements are the repository's: a C11 compiler (`cc`/`gcc`/
`clang`, MSVC `cl` on Windows) and Python 3 for the runner. No
packages to install, no network. A display is needed only for
`window` mode; `headless` needs none. SQLite comes from the
system `libsqlite3` loaded at runtime (see Boundaries).

From the repository root:

```sh
# Headless: seed/open the database, render one 960x600 frame,
# write it as PNG, print the run summary (rows, total, hash)
python3 tools/nod3.py run examples/app/ledger.n3 headless examples/app/ledger.db examples/app/ledger.png

# Window: open the native window (X11 / Cocoa / Win32) and use it
python3 tools/nod3.py run examples/app/ledger.n3 window examples/app/ledger.db

# Auto: window when a display is available, headless otherwise
python3 tools/nod3.py run examples/app/ledger.n3 auto examples/app/ledger.db examples/app/ledger.png
```

Paths are relative to the working directory: the app declares
file capability roots `"."`, and capability roots are lexical,
so absolute paths outside the working tree are refused
(`capability_denied`) by design.

The first run also builds the NOD3 compiler itself into
`build_general/`; later runs reuse it and cache unchanged
programs, so the app starts fast after the first build.

### Build the standalone executable

```sh
python3 tools/nod3.py build examples/app/ledger.n3 -o /tmp/nod3-ledger
/tmp/nod3-ledger headless examples/app/ledger.db examples/app/ledger.png
/tmp/nod3-ledger window examples/app/ledger.db
/tmp/nod3-ledger auto examples/app/ledger.db examples/app/ledger.png
```

The executable carries no interpreter and no NOD3 runtime to
install next to it; it depends on the system C library (and
`libm` on Linux) and loads the system `libsqlite3` at runtime.
`std/...` imports are resolved at compile time when building
through `tools/nod3.py`, from any working directory.

### Command line

```
ledger [headless|window|auto|frames] [db] [png-or-frame-prefix]
```

| Argument | Meaning |
|---|---|
| `headless` | Render one 960×600 frame off-screen, write the PNG, print the summary, exit. No display; a scripted event sequence drives the widgets and adds one -12.50 EUR FOOD entry, so rerunning on the same database grows it by one row each time. Deterministic from a fresh database: this is the CI/test mode. |
| `window` | Open the native window and run the interactive loop until the window is closed. With no display (or `NOD3_GFX_HEADLESS=1`) it fails defined (`window_unavailable`, exit 1) and touches no database — it never degrades into the scripted headless run, which would insert an entry nobody typed. |
| `frames` | The headless script one step at a time, saving `<png>_00.png` … `_09.png` (the GIF source, see `GIF.md`); `[png]` is a frame prefix here (a trailing `.png` is stripped). Headless/frames preflight the PNG/WAV writes before the scripted insert, so an unwritable output fails without adding a row. |
| `auto` | Window if a display/GUI session is available, headless otherwise (the graphics pack's own fallback; `NOD3_GFX_HEADLESS=1` forces headless). |
| `[db]` | Path of the SQLite database file. Created and seeded only when the `transactions` table is first created (one `BEGIN IMMEDIATE` transaction, so parallel first runs cannot double-seed); an existing table is reopened as-is, even when empty (deleting every entry does not resurrect the seed). Pass an explicit path (as above) to control where state lives; delete the file to start from the seed data again. It must differ from `[png]` and the derived `.wav` path — including symlink/hardlink aliases and case/backslash variants — or the frame would overwrite the ledger (usage error, exit 2). Empty `[db]`/`[png]` are usage errors too. |
| `[png]` | Where the headless frame is written. In `window` mode it is not needed. |

Headless summary values are measured, not asserted here:
`24` rows, total `965.50 EUR (96,550 cents)`, frame hash
`3b498743cce8181b` (measured 2026-12-15 on the reference VM,
fresh database, canonical paths above; screenshot regenerated
and visually checked the same day). Executable size `757,008`
bytes (default `tools/nod3.py build`, re-measured
2026-12-15); the whole standalone headless run measured
~0.07 s CPU on the throttled shared VM (0.34 s wall is
throttling, not startup).

## What it proves

Each capability is exercised by the app itself, in one source
file, through the public standard library — no app-specific
native code:

- **GUI widgets as data** (`std/ui.n3` + `std/graphics.n3`). The
  screen is a list of node maps — labels, buttons, text input,
  listbox, checkbox/radio, slider, scrollbar, progress, tabs —
  lowered by a pure function to framebuffer draw commands.
  Hit-testing and input state are data too, so the identical tree
  renders in a native window and headlessly. Invalid widget
  parameters are defined errors (`invalid_widget:<id>:<reason>`),
  not crashes.
- **Real SQLite persistence** (`std/sqlite.n3`). Entries are
  stored with parameterised queries inside transactions; the file
  is an ordinary SQLite database you can open with any SQLite
  tool and audit independently of NOD3.
- **Parallel statistics** (`std/thread.n3`). Aggregates over the
  entries are computed with `thread_map` on real OS threads.
  Workers receive deep copies and return deep copies — no shared
  mutable heap — and results come back in input order, so the
  totals are deterministic regardless of scheduling.
- **Synthesised audio** (`std/audio.n3`). Confirmation tones are
  computed as deterministic PCM/WAV bytes (same parameters, same
  bytes, every machine): no sample files, no SDL, no audio
  assets to ship.
- **A hash-verifiable frame.** Headless mode presents one
  960×600 frame and reports its hash; the integration test
  compares rows, total and hash, so a rendering or data
  regression fails a test instead of silently changing a
  screenshot.
- **Declared capabilities.** Like other NOD3 programs the app
  declares what it may touch (graphics, threads, file access for
  its database/screenshot paths) in its own source; the compiled
  program enforces it mechanically. See `docs/TARGETS.md` for the
  capability model and its opt-in boundary.

## Architecture

One source file, layered strictly on the standard library:

```
ledger.n3
├── std/ui.n3          screen as widget-node data, layout,
│                      hit-testing, focus/input state (pure)
├── std/graphics.n3    software framebuffer, native window
│                      (X11/Cocoa/Win32) or headless, PNG save,
│                      frame hash, keyboard/mouse/close events
├── std/sqlite.n3      entries in the system libsqlite3:
│                      parameterised exec/query, transactions
├── std/thread.n3      thread_map statistics on real OS threads
│                      (copy semantics, ordered results)
└── std/audio.n3       deterministic tone synthesis (PCM/WAV)
```

Data flow, per frame:

1. **Load.** Open `[db]` (create + seed on first use), read the
   entries with a parameterised query.
2. **Compute.** Statistics (totals and per-category aggregates)
   are derived from the entries, the parallel part via
   `thread_map`; the UI never recomputes from raw SQL.
3. **Describe.** Build the widget tree for the current state —
   entry list, totals, controls — as plain node maps.
4. **Render.** Lower the tree to draw commands, draw into the
   960×600 framebuffer, present. Headless: save the PNG, print
   rows/total/hash, exit. Window: present to the native window
   and fold keyboard/mouse/close events back into the input
   state; an action that changes data writes through SQLite in a
   transaction, plays its confirmation tone, and the next frame
   is rebuilt from the new state.

State has exactly one durable home — the SQLite file. The widget
tree and the statistics are derived views, rebuilt from the
entries, so there is no second copy of the truth to drift.

## Interactions

In `window` (or `auto` with a display) mode:

- **Mouse**: click buttons and list rows, drag sliders and the
  scrollbar, toggle checkboxes/radio options. The topmost widget
  under the pointer receives the click (hit-testing is part of
  `std/ui.n3`, identical headless and in a window).
- **Keyboard**: `Tab` / `Down` / `Right` move focus to the next
  widget, `Up` / `Left` to the previous; `Return` or `Space`
  activates the focused widget; a focused text input consumes
  typing first (arrows/Home/End/Delete edit within it) and never
  traps the keyboard — focus traversal always escapes.
- **Editing**: adding or changing an entry writes through to
  SQLite immediately (parameterised, transactional) and the
  statistics and list update on the next frame; a short
  synthesised tone confirms the write.
- **Close**: closing the window ends the loop cleanly; the
  database file is the state, so reopening resumes exactly where
  you left off.

In `headless` mode input is scripted by design: the same event
sequence a window would deliver (tab, list row, checkbox, slider,
typing -12.50 and Return) adds one real entry, then one frame,
one PNG and the summary are produced, exit code 0 on success.
From a fresh database that is fully deterministic — it is what
the test asserts on. Rerunning on the same database adds one
more entry each time; delete the database to reseed.

## Data model

The durable model is a single SQLite database at `[db]`:

- **Entries** are the ledger rows: each has a stable id, a date,
  a label, a category and an amount. Amounts are stored as
  integer minor units (cents), never floats, so totals are exact
  and reproducible.
- **Seeding**: a fresh database is created with the schema and a
  small set of seed entries inside a transaction, so the first
  headless run, the screenshot and the test all start from the
  same known state (`24` rows, total
  `965.50 EUR (96,550 cents)`, re-verified 2026-12-15).
  An existing
  table is reopened as-is, even when empty — delete the file to
  reseed. A view or other object already owning the
  `transactions` name is the defined `invalid_db:...` error.
- **Writes** are parameterised (`?` placeholders, never string
  interpolation of user text) and transactional: a failed write
  rolls back instead of leaving a half-updated ledger. Errors
  are result maps (`["ok"]` / `["error"]`), surfaced in the UI
  and in the headless summary, never exceptions. Because SQLite
  is dynamically typed, a foreign or hand-edited database can
  hold NULL/text/real amounts: those rows are the defined
  `invalid_db_row:<id>:<field>` error at load, not a crash or a
  silently floored amount. Rows load in pages past the sqlite
  pack's 10000-row query cap, up to a declared 250,000 rows
  (`db_too_large:...` past that); the category chart shows the
  top 5 categories plus an aggregated OTHER bar past 6, instead
  of painting over the window. If the scripted headless insert
  or its WAV tone fails, the summary says so (`add failed ...` /
  `wav_error ...`) and the exit code is 1, never a green 0.
- **Statistics** (grand total, per-category aggregates) are
  derived from the entries at render time, the parallel part via
  `thread_map`; they are not stored, so they cannot disagree
  with the rows.

Because the file is plain SQLite, you can verify all of this
without trusting the app: open `[db]` with any SQLite tool and
compare its rows and sum against the headless summary.

## Regenerating the screenshot

`ledger.png` (960×600) is a build artefact. It may be excluded
from source snapshots, and a missing or stale PNG is never a
source of truth — regenerate it from a fresh seed database:

```sh
rm -f examples/app/ledger.db examples/app/ledger.wav
python3 tools/nod3.py run examples/app/ledger.n3 headless examples/app/ledger.db examples/app/ledger.png
python3 tools/optimize_png.py examples/app/ledger.png
```

The app writes a stored (uncompressed) PNG of 1,728,798 bytes;
the copy kept in the repository is losslessly recompressed to
41,560 bytes by `tools/optimize_png.py` (scanlines verified
identical, so pixels and frame hash are unchanged).

Same source, same seed, same frame: the reported frame hash
(`3b498743cce8181b` measured 2026-12-15) is the check that the
regenerated image is the one this guide shows. If the hash
changes, the app or the seed changed — update the measured
values from the test run, do not hand-edit them.

## Test

```sh
python3 tests/app_ledger_integration.py
```

The integration test builds/runs the app headlessly against a
temporary database and asserts the end-to-end contract: database
creation and seeding, row count and total, statistics via
`thread_map`, the 960×600 PNG and its frame hash, and a clean
exit. It needs no display. Like the other suites it compiles
programs, so allow minutes of wall clock on a throttled VM; on a
normal machine it is much faster.

## Boundaries — what this is not

- **Software rendering.** Own framebuffer, proportional
  anti-aliased `ptext` inside the `std/ui.n3` widgets (embedded
  metrics, no font files loaded) and the app's own 3×5 bitmap
  font for its labels, amounts and title (uppercase-folded;
  accented category/note text shows as `?` there),
  RGB24, fixed-size window: no GPU, no vsync, no text shaping,
  no native look-and-feel widgets, no accessibility tree. The widgets are NOD3-drawn
  controls, not OS controls. See `docs/graphics.md` and the GUI
  row of `docs/COVERAGE.md`.
- **System SQLite.** `libsqlite3` is loaded at runtime from the
  machine (`libsqlite3.so.0` / `libsqlite3.dylib` /
  `sqlite3.dll`); nothing is vendored or reimplemented, so the
  executable is not fully self-contained on a machine without
  SQLite. Absence is the defined `sqlite_unavailable` error, not
  a crash. The SQLite and graphics packs are General-backend
  (C11) features; the PE64 target's declared divergences are in
  `docs/TARGETS.md`.
- **Copy-semantics threads.** Workers get deep copies; there is
  no shared mutable heap, and the GC pauses while workers are
  alive. That is a deliberate, declared model, not POSIX threads
  with NOD3 syntax.
- **Synthesised audio, thin playback.** Tones are computed PCM/
  WAV bytes; audible playback on a real device goes through
  typed native declarations in the root program
  (`examples/general/native_audio.n3` shows the ALSA route),
  not a bundled cross-platform audio stack.
- **Language ceilings apply.** Recursion depth, heap budget and
  the other limits in `docs/TARGETS.md` bound this app like every
  NOD3 program; compile time for a program importing several
  `std/` packs is seconds of C compilation (paid once, cached),
  while the whole standalone headless run measured ~0.05 s CPU
  above.
- **Not a product release.** Apache-2.0 licensed, no public release,
  no installer, no auto-update: the maintainer's decisions,
  recorded in the top-level README and `docs/RELEASE_GATE.md`, are
  unchanged by this example. The claim is only the checkable
  one: one NOD3 source file → one native executable → GUI,
  database, threads, audio and a hash-verifiable headless frame.
