# NOD3 Ledger — animated GIF (`ledger.gif`)

![NOD3 Ledger: opening, EXPENSES tab, typing -12.50, totals and chart updating](ledger.gif)

`ledger.gif` is an animation of the real app, not a mock-up: every
frame is a 960×600 frame rendered by `ledger.n3` itself, driven
headlessly through the same scripted events as `headless` mode,
one step at a time. No cursor, overlay, caption or other element
was added afterwards and nothing was rescaled. The current app
frame has ~1,000 colours (anti-aliased text, gradients), more
than a GIF palette holds, so frames are median-cut quantised to
255 colours before encoding: measured 2026-12-15, mean channel
error 0.02, max 7-10 (0-255 scale) — visually the rendered frame,
not pixel-identical to it. The PNG screenshot
(`ledger.png`) stays exact. (Until 2026-12-14 the app was
flat-coloured and the GIF was exact; regeneration then failed
loudly, as designed, and quantisation is the declared fix.)

## What it shows

10 frames, 9.8 s, looping, starting from a fresh seed database
(23 rows, balance 978.00 EUR):

| Frame | Delay | Step |
|---|---|---|
| 00 | 1200 ms | Opening frame: ALL tab, SALARY bar in the chart, status READY |
| 01 | 1000 ms | EXPENSES tab clicked: list filtered, status FILTER EXPENSES |
| 02 | 800 ms | A FOOD row (ID21 GROCERIES) selected |
| 03 | 1000 ms | CHART INCOME unchecked: the SALARY bar leaves the chart and the expense bars rescale |
| 04 | 800 ms | Budget slider set to 2100 (budget bar turns amber, 82%) |
| 05 | 700 ms | Amount field focused |
| 06 | 500 ms | Typed `-` |
| 07 | 500 ms | Typed `-12` |
| 08 | 900 ms | Typed `-12.50` |
| 09 | 2400 ms | Submitted: ID24 FOOD MANUAL ENTRY -12.50 inserted in SQLite, balance 978.00 → 965.50, expenses -1722.00 → -1734.50, FOOD (6) -291.64 → FOOD (7) -304.14 with a longer bar, rows 23 → 24, status ADDED FOOD -12.50 EUR |

The end state is the same one `headless` mode reaches and the
integration test asserts: 24 rows, total 965.50 EUR
(96,550 cents), one added -12.50 FOOD entry, EXPENSES tab,
budget 2100.

## Regenerating it

From the repository root:

```sh
python3 tools/make_ledger_gif.py
```

That is the whole recipe. Requirements are the repository's
(Python 3 and a C11 compiler for the app build; no packages, no
network, no display). The script:

1. clears `build_general/gif/` (generated area, safe to delete)
   and runs the app on a fresh seed database there:

   ```sh
   python3 tools/nod3.py run examples/app/ledger.n3 frames \
       build_general/gif/ledger.db build_general/gif/frame
   ```

   `frames` is a mode of the app itself: it runs the scripted
   events step by step and saves one rendered PNG per step
   (`frame_00.png` … `frame_09.png`), printing each frame's hash.
   The short paths keep the app's own DB/PNG/WAV footer line
   inside the frame untruncated.

2. checks the run before assembling anything: 10 frames, all
   frame hashes distinct (every step visibly changed something),
   and the final summary exactly rows 24, total_cents 96550,
   added 1, added_cents -1250, tab 1, budget 2100. If the app or
   the seed changes, regeneration fails loudly instead of
   publishing a stale animation; update the script's expectations
   and this file together.

3. median-cut quantises each frame to at most 255 colours
   (frames already under the limit pass through exact; the
   per-frame mean/max channel error is printed), then assembles
   the PNGs into `examples/app/ledger.gif` with a
   standard-library-only GIF89a encoder (PNG decoding and LZW
   encoding live in the script): native 960×600, per-frame
   palettes, frame differencing (only the changed bounding box is
   stored, unchanged pixels inside it transparent), per-frame
   delays as above, loop forever. `--out PATH` writes elsewhere.

Regeneration is deterministic: same app source and seed database
produce a byte-identical GIF (no timestamps are embedded).
Measured 2026-12-15 on the reference VM (regenerated against
the current UI):

- `ledger.gif`: 960×600, 10 frames, 9800 ms loop, 167,411 bytes
- SHA-256 `6cd9ad6e404ec0b87ea0e4bbc4258987c23a40bf9f9e61371eb7b8b8469406ed`
- final frame hash (as printed by the app) `41b590263aeb0ff5`

If the hash changes, the app, the seed or the frame sequence
changed — regenerate and update the measured values from the
script output, do not hand-edit them.

## Snapshot exclusion

`ledger.gif` is a build artefact, like `ledger.png`: **it is
excluded from source snapshots** (declared here and in
`tests/check_consistency.py`, next to the `ledger.png`
exemption). A missing or stale GIF is never a source of truth —
regenerate it with the command above. The intermediate frame
PNGs and database under `build_general/gif/` are generated too
and are not part of the source tree.
