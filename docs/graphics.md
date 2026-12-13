# Graphics (M14 Blocco B): `std/graphics.n3` + graphics pack

Software rendering we own, a real window when the platform offers
one cheaply, and headless output you can assert on. No SDL, no
vendored renderer, nothing linked at build time.

```nod3
import "std/graphics.n3";
capabilities graphics, file_write ".";
fn main() -> int {
    let opened: map = gfx_open(640, 480, "Game", "auto");
    let handle: int = opened["value"]["handle"];
    gfx_draw(handle, list(list("clear", 16, 24, 16),
                          list("rect", 20, 20, 100, 50, 255, 0, 0),
                          list("text", 12, 10, 2, 255, 255, 255,
                               "SCORE 42")));
    let presented: map = gfx_present(handle);
    print(presented["value"]["hash"]);   // deterministic frame hash
    try_gfx_save(handle, "frame.png", "png");
    gfx_close(handle);
    return 0;
}
```

## Surface

- `gfx_open(w, h, title, mode) -> map`: w 16..1920, h 16..1080,
  at most 1920x1080 pixels, at most 4 open handles. Mode is
  `"headless"`, `"window"` or `"auto"`. Value
  `{handle, width, height, window, backend}` where backend is
  `"win32"`, `"x11"` or `"headless"`. Errors: `invalid_size`, `invalid_title`,
  `invalid_mode`, `too_many_windows`, `window_unavailable`,
  `out_of_memory`.
- `gfx_draw(handle, commands) -> map`: one batch of at most 10000
  commands, validated whole before any pixel changes (a bad batch
  draws nothing, error `invalid_command`):
  `["clear",r,g,b]`, `["rect",x,y,w,h,r,g,b]`,
  `["box",x,y,w,h,thickness,r,g,b]`,
  `["line",x1,y1,x2,y2,thickness,r,g,b]`,
  `["circle",cx,cy,radius,filled,r,g,b]`, `["pixel",x,y,r,g,b]`,
  `["text",x,y,scale,r,g,b,"TEXT"]` (own 3x5 bitmap font, uppercase
  folded, scale 1..16, at most 256 chars). Everything is clipped to
  the framebuffer; coordinates may be off-screen.
- `gfx_present(handle) -> map`: value `{frame, hash, width, height,
  window, events}`. `hash` is a word-wise FNV-1a over the RGB framebuffer as
  16 hex digits (blocco 7: 8 bytes per step, little-endian
  assembly; values differ from the old byte-wise definition):
  the same scene hashes identically on every machine,
  which is what makes headless games testable. Window events are
  `{kind:"key",key,down}` (key is the typed character or `Left`,
  `Right`, `Up`, `Down`, `Escape`, `Return`, `space`),
  `{kind:"mouse",x,y,button,down}` (motion is button 0, down
  false) and `{kind:"close"}`; named keys include `Tab`,
  `BackSpace`, `Delete`, `Home`, `End`, `PageUp`, `PageDown`.
  Headless events are always empty: headless input is scripted
  by the app.
- `try_gfx_save(handle, path, "png"|"ppm") -> map`: builtin used
  directly (no std wrapper, so importing `std/graphics.n3` does not
  force `file_write` on window-only programs). PNG is our own
  encoder (stored zlib blocks, own CRC32/Adler32): files are larger
  than compressed PNG, valid everywhere. PPM is binary P6. Value is
  bytes written; errors `invalid_format`, `invalid_path`,
  `open_failed`, `write_failed`, `capability_denied`.
- `gfx_close(handle) -> map`: double close / forged handle is
  `invalid_handle` (generation-tagged handles).
- `gfx_run(handle, on_frame, fps, max_frames) -> map`:
  `on_frame(frame, events)` returns a command list or `nil` to stop;
  pacing by `sleep_ms`. Value `{frames, last_hash, closed}`.
- `std/graphics_event.n3` `gfx_event_run(...)`: same contract, but
  each frame is a `std/event.n3` timer (input through the Blocco A
  event loop). That module also needs `network` declared, only
  because `event.n3` contains `try_poll`; no socket is opened.

## Capability and targets

`capabilities graphics;` is mandatory: like `native`, legacy full
access does **not** cover graphics, because opening a window is an
outward act. `try_gfx_save` additionally needs `file_write`, and its
path obeys the declared write roots. The pack header
(`include/nod3_pack_graphics.h`) is included only when a program uses
a `try_gfx_*` builtin; other programs compile the pre-pack runtime.
General C11 only: PE64 IR79 rejects the five builtins at compile
time (declared divergence, `TARGETS.md`).

Window backends: on POSIX the system `libX11` is loaded at runtime
by base name through the native pack loader (never linked, no
headers needed, no SDL); on Windows a native Win32 backend
(`CreateWindowExW`, `StretchDIBits` blit of the same framebuffer,
`WM_*` events queued into the same event maps) is compiled in only
under `_WIN32`, linking user32/gdi32 by MSVC pragma (MinGW: add
`-luser32 -lgdi32`). `"window"` without a backend/display is the
defined error `window_unavailable`; `"auto"` falls back to
headless and says so in `backend`. macOS: headless works; there is
no Cocoa backend — driving AppKit through the objc runtime via
dlopen (creating an NSApplication delegate class at runtime,
owning the run loop from a frame loop that does not own the main
thread) was evaluated and rejected as too fragile to ship
untested, so macOS `"window"` is `window_unavailable` unless
XQuartz libX11 is present (X11 path, untested). Declared, not a
pretend window.

Limits, honestly: no GPU, no image loading, no vsync, fixed 3x5
font, RGB24 only, fixed-size native window.

## Evidence and measured advantage

`tests/m14_blocco_b_integration.py` (headless determinism, atomic
validation, PNG/PPM bytes, capability compile errors, declared
fallback, real X11 window under Xvfb, `examples/general/snake.n3`
deterministic headless + window). `bench/m14_blocco_b_bench.py`,
600 frames of a 640x480 scene (clear + 120 rects + 40 circles + 20
lines + text + hash), median of 3, local Linux 2026-12-12:

| | time | fps | executable | source |
|---|---|---|---|---|
| NOD3 graphics pack | 1.61 s | 373 | 98 KB | 40 lines |
| Python pure bytearray framebuffer | 26.7 s | 22 | interpreter + script | 32 lines |

pygame is not installed in this environment and installing it is the
dependency this design refuses; the Python arm is therefore the
honest no-dependency comparison, and it is ~16x slower. The real
advantage is not just fps: one small executable, a declared
capability, and a frame hash that makes rendering regression-testable
headless — none of which the Python script gives you.

## UI-as-data, input, audio, a real game (SUPERARE blocco 7)

- `std/ui.n3`: a screen is node data (`ui_node/ui_color/ui_label`);
  `ui_layout_row/col/grid` assign positions (padding/gap, pure);
  `ui_render`/`ui_render_focus` lower to draw commands (focus
  ring); `ui_hit` hit-tests; `ui_input_new`/`ui_input_event` fold
  graphics-pack key/mouse/close events into
  `{focus,pressed,clicked,closed}` state (Tab/arrows move focus,
  Return/space press, mouse clicks and focuses). No imports, so
  UI data drags no file capability into a graphics program.
- `std/audio.n3`: own synthesis, no samples/device: `audio_tone`
  (sine/square/triangle/seeded-noise, exponential decay envelope)
  to PCM16 bytes, `audio_mix`, `audio_wav`/`audio_save_wav`
  (RIFF/WAVE). Deterministic bytes on every machine. Playback on
  a real device goes through typed native declarations (FFI front,
  below); synthesis and the file format are ours.
- `examples/general/breakout.n3`: complete playable game (paddle/
  ball/40 bricks/lives/levels/score, HUD via UI layout, beeps via
  audio synthesis, PNG+WAV out). Headless deterministic autopilot
  (assertable score/hash), window mode with keyboard/mouse under
  X11, `fps 0` unpaced bench loop.
- Pack speed (blocco 7): rect/clear fill by memcpy pattern
  doubling + row memcpy (same pixels), frame hash word-wise.
  Measured (`bench/superare/blocco68_bench.py game`, 3600 frames
  640x480 headless, median of 3): NOD3 **2532 fps**, exe 174 KB;
  Python equivalent (same physics/autopilot, bytearray slice-fill
  rendering, no text glyphs and hash only at the end — both favor
  Python) 642 fps. Same final score/lives/bricks/beeps in both
  arms. X11 window verified under Xvfb (`backend x11`, 120 frames
  at 60 fps). pygame is not installed here; installing it is the
  dependency this design refuses.

## Refinements (SUPERARE2 blocco 6)

- UI: nodes may carry `"disabled": true` (`ui_set_disabled`):
  rendered dimmed, skipped by focus traversal and hit-testing
  (clicks/hover pass over them). Input state gains `"hover"`
  (id under the mouse, updated on move and down events);
  Home/End jump to first/last focusable. `ui_layout_wrap`
  flows nodes left-to-right wrapping past a max width and
  returns `{w,h,lines}`. `ui_render_state(nodes,bg,focus,hover)`
  lowers disabled/hover/focus in one pass.
- Audio: `audio_stats` (frames/peak/RMS), `audio_gain`
  (clamped), `audio_concat` over PCM16 byte lists make the
  synthesis verifiable without a device (the integration test
  decodes the WAV with Python `wave`, checks peak and the
  440 Hz zero-crossing rate). Playback (FFI front): the ALSA PCM
  API is pointer-based (`snd_pcm_open(&handle,...)`,
  `snd_pcm_writei(handle,buf,frames)`) and is now declared
  honestly with the `handle`/`bytes`/`out handle`/`i32` native
  types (docs/native.md) — no audio pack, no new builtin.
  `examples/general/native_audio.n3` synthesizes a tone with
  `std/audio.n3` and plays it: on this machine (no `/dev/snd`)
  the ALSA `null` plugin device accepts real frames
  (`played 11025 frames on null drain 0 close 0`), an absent
  device is a defined error with the ALSA code, exit 2, and the
  declarations verify against `/usr/include/alsa/pcm.h` with
  `tools/nod3ffi.py --check`. Linux/ALSA only in the example;
  WinMM/CoreAudio would be declared the same way, not faked.
  Synthesis + WAV remain the portable path.
- `examples/general/dashboard.n3`: the serious combined
  example — 200k string-labelled rows dictionary-encoded and
  aggregated, UI-as-data bars with wrap layout and scripted
  Tab/hover/click input, headless frame hash, synthesized
  tone measured and saved. Deterministic output.

## Sistema GUI: real widgets, software 3D, audio tools

`examples/general/gui_demo.n3` is the combined proof: widgets,
a rotating teapot, synthesized/mixed/decoded audio, deterministic
headless hash; `window`/`auto` opens the native window and the
same widgets answer real input. Evidence:
`tests/sistema_gui_integration.py` (61 in-program assertions +
Python `wave` oracle + X11 under Xvfb + Win32-branch compile),
bench `bench/sistema_gui/bench.py` -> `results.json`.

### Widgets (`std/ui.n3`)

Checkbox, grouped radio, slider (click + drag), textinput
(keyboard edit: printable keys, BackSpace/Delete, cursor keys,
Return submits), listbox (scroll offset follows selection),
scrollbar (vertical/horizontal by shape, track paging + thumb
drag), progress, menu dropdown, tabs — still node data, lowered
by `ui_render`/`ui_render_state` to the existing draw commands,
folded by `ui_input_event` with the same hit/focus/disabled
rules as buttons (progress never takes focus; an open menu's
dropdown is part of its hit area; disabled widgets are dimmed
and transparent to input). Constructors
(`ui_checkbox`, `ui_radio`, `ui_slider`, `ui_textinput`,
`ui_listbox`, `ui_scrollbar`, `ui_progress`, `ui_menu`,
`ui_tabs`) return result maps with defined errors
(`invalid_widget_id`, `invalid_widget_geometry`,
`invalid_slider_range`, `invalid_scrollbar_range`,
`invalid_items`, `invalid_selection`, `invalid_textinput`);
values clamp, selection indices do not. A node mutated into an
invalid state fails the whole render with
`invalid_widget:<id>:<reason>`. Input state gains `changed`,
`submitted` and `dragging`. A focused widget consumes its own
keys (arrows adjust a slider/listbox/tabs/radio, printable keys
edit a textinput); Tab always traverses, so no widget traps the
keyboard. Old node kinds keep their exact previous behavior.
Setters `ui_set_value`/`ui_set_checked`/`ui_select`/`ui_set_text`
and `ui_widget_value`/`ui_find` complete the surface.

### Native window (Win32)

The pack's `_WIN32` branch is conservative C11 for MSVC (no GNU
extensions): window class + `CreateWindowExW` at framebuffer
size, UTF-8 title converted with the runtime's wide helper,
`StretchDIBits` top-down BGRA blit each present, `WM_CLOSE`
queued as a `close` event (the app decides when to
`gfx_close`), mouse buttons 1/2/3 = left/middle/right, motion as
button 0. Printable keys arrive via `WM_CHAR` (down only, ASCII,
space reported as `"space"` to match X11); named keys arrive as
down/up pairs. Boundary, honestly: this branch is compile-proven
here only against a faithful stub SDK (`clang -Wall -Wextra
-Werror`, in the integration test) — mingw is not installed in
this environment and no real Windows run has happened yet; the
MSVC CI compile and a first real-Windows run are the remaining
proof. X11 gained PointerMotion events and the named keys above
(real window verified under Xvfb).

### Software 3D (`std/gfx3d.n3`)

Our own rasterizer in pure NOD3 — no GPU, no new pack builtin:
vectors/matrices (row-major, `g3_perspective`, `g3_look_at`,
rotations), meshes as data (`g3_cube`, `g3_pyramid`,
`g3_sphere`, `g3_lathe`, `g3_cone`, `g3_tube`, `g3_merge`,
`g3_teapot_simple`: lathe body + cone spout + tube handle, a
declared simplification, not the Utah dataset), and
`g3_render(mesh, model, view_proj, ox, oy, w, h, light, bg,
cull)` returning existing 2D commands: one `rect` span per
horizontal run of equal color, from a per-pixel z-buffer and
color buffer held in flat lists, flat shading from the
model-space normal. `gfx_draw_chunked` (std/graphics.n3) draws
command lists over the 10000-batch limit. Declared boundaries:
no near-plane polygon clipping (a triangle touching the camera
plane is skipped whole), no texture/per-vertex shading,
viewport at most 640x480, at most 4000 faces — beyond that the
honest step is a pack triangle command, which needs a frontend
builtin. Measured (`bench/sistema_gui/results.json`, median of
3, shared VM so absolute fps varies; identical algorithm/mesh
in both arms, command hashes equal): cube 320x240 NOD3
**64 fps** vs pure Python 51 fps (1.28x); teapot (632 faces)
NOD3 **41 fps** vs Python 22 fps (1.85x). Widget render+input:
~7.2k iterations/s for 7 widgets (44 commands/frame).

### Audio tools (`std/audio.n3`)

Everything before the device is ours: `audio_decode_wav`
(RIFF/WAVE PCM 8/16/24-bit, mono/stereo downmixed to mono
PCM16, unknown chunks skipped, `unsupported_wav_format` for
float/compressed — never a silent misread), `audio_resample`
(linear, any 4000..192000), ADSR (`audio_tone_adsr`,
`audio_envelope_adsr`), sawtooth/pulse oscillators and
`audio_chirp`, multi-channel mixer with gain/pan
(`audio_mix_channels`, `audio_mix_stereo` +
`audio_wav_stereo`), `audio_fade`/`audio_trim`/
`audio_reverse`/`audio_normalize`. Measured: decode 1 s stereo
+ resample 22050->44100 in ~60 ms per iteration (median of 3
runs of 20). Playback on a real device is the FFI-front example
above (examples/general/native_audio.n3); no draw-command hack
was used to fake it.
